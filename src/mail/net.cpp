#include "net.h"
#include "certstore.h"
#include "mime.h"

#include <vmime/vmime.hpp>
#include <vmime/net/imap/IMAPFolder.hpp>
#include <vmime/platforms/posix/posixHandler.hpp>
#include <vmime/security/sasl/SASLMechanismFactory.hpp>
#include <vmime/security/sasl/XOAuth2SASLAuthenticator.hpp>
#include <vmime/security/sasl/XOAuth2SASLMechanism.hpp>

#include <openssl/ssl.h>

#include <QCoreApplication>
#include <QDebug>
#include <QElapsedTimer>
#include <QMutex>
#include <QSet>

#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <optional>
#include <poll.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

namespace mail::net
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("mail::net", s); }

// The journal gets the server's own words when it refuses a sign-in: never a
// password, a token or anything of a message, and not the address either.
void logRefusal(const QString &host, const std::string &words)
{
    qWarning().noquote() << "Mail:" << host << "refused the sign-in:" << QString::fromStdString(words).simplified().left(300);
}

// vmime's own words when a sign-in it made failed ("No SASL mechanism available"…)
void logSignInFailure(const QString &host, const std::string &words)
{
    qWarning().noquote() << "Mail: signing in to" << host << "failed in vmime:" << QString::fromStdString(words).simplified().left(300);
}

bool startsWithWord(const std::string &line, const char *word)   // "OK", "* OK"…, any case
{
    const size_t n = std::strlen(word);
    if (line.size() < n) return false;
    for (size_t i = 0; i < n; ++i)
        if (std::toupper(static_cast<unsigned char>(line[i])) != std::toupper(static_cast<unsigned char>(word[i]))) return false;
    return line.size() == n || line[n] == ' ';
}

std::string cleanWords(const std::string &s) { return QString::fromStdString(s).simplified().left(300).toStdString(); }

// Outlook's IMAP: the token is good, the mailbox didn't open (net.h)
bool notConnected(const std::string &words)
{
    return QString::fromStdString(words).contains(QLatin1String("authenticated but not connected"), Qt::CaseInsensitive);
}

// Outlook's SMTP: "5.7.139 Authentication unsuccessful, SmtpClientAuthentication is disabled for the Mailbox"
bool sendingDisabled(const std::string &reply)
{
    return QString::fromStdString(reply).contains(QLatin1String("5.7.139"));
}
}

ImapSignIn imapXOAuth2(const std::function<std::string()> &readLine, const std::function<void(const std::string &)> &write,
                       const std::string &user, const std::string &accessToken)
{
    ImapSignIn r;
    r.greeting = readLine();
    // "* PREAUTH" (signed in already) or "* BYE": vmime reads those as they are
    if (!startsWithWord(r.greeting, "* OK")) return r;
    r.tried = true;
    const std::string answer = QByteArray::fromStdString("user=" + user + "\x01" "auth=Bearer " + accessToken + "\x01\x01").toBase64().toStdString();
    write("Z1 AUTHENTICATE XOAUTH2\r\n");
    bool answered = false;
    std::string why;
    for (int lines = 0; lines < 100; ++lines) {
        const std::string line = readLine();
        if (line.empty()) {
            r.serverWords = "(it closed the connection)";
            return r;
        }
        if (line[0] == '+') {
            if (!answered) {
                write(answer + "\r\n");
                answered = true;
            } else {
                // Why it said no, as base64 JSON (Gmail); an empty line asks for its last word
                why = cleanWords(QByteArray::fromBase64(QByteArray::fromStdString(line.substr(1)).trimmed()).toStdString());
                write("\r\n");
            }
            continue;
        }
        if (line.rfind("Z1 ", 0) == 0) {
            const std::string rest = cleanWords(line.substr(3));
            r.ok = startsWithWord(rest, "OK");
            if (!r.ok) r.serverWords = why.empty() ? rest : rest + " " + why;
            return r;
        }
        // Untagged lines (a new CAPABILITY list) don't matter here
    }
    r.serverWords = "(no answer to AUTHENTICATE)";
    return r;
}

bool personalMicrosoft(const QString &email)
{
    const QString domain = email.section('@', -1).trimmed().toLower();
    if (domain == "msn.com" || domain == "passport.com") return true;
    // outlook.com, outlook.de, hotmail.co.uk, live.com.au…; not live.example.org
    const QStringList labels = domain.split('.');
    static const QStringList names{"outlook", "hotmail", "live", "windowslive"};
    return names.contains(labels.first()) && (labels.size() == 2 || (labels.size() == 3 && labels.at(1).size() <= 3));
}

QStringList signInTries(const Account &account)
{
    QStringList names{account.username.isEmpty() ? account.email : account.username};
    if (!account.email.isEmpty() && account.email.compare(names.first(), Qt::CaseInsensitive) != 0) names << account.email;
    if (account.auth != "oauth2" || account.imap.security == "starttls") return names.mid(0, 1);
    return names << names.first() << names.first();
}

namespace
{
// ---- a TLS socket for vmime, with SNI and OpenSSL's checks ----------------------

// Carries a sentence for the person through vmime's call stack.
class TlsFailure : public vmime::exceptions::tls_exception
{
  public:
    explicit TlsFailure(const QString &words) : vmime::exceptions::tls_exception(words.toStdString()), m_words(words) {}
    ~TlsFailure() noexcept override = default;
    QString words() const { return m_words; }
    vmime::exception *clone() const override { return new TlsFailure(*this); }

  private:
    QString m_words;
};

// An IMAP server's no to the sign-in Mail's socket made, in the server's words
class SignInRefused : public vmime::exceptions::authentication_error
{
  public:
    explicit SignInRefused(const std::string &serverWords) : vmime::exceptions::authentication_error(serverWords) {}
    ~SignInRefused() noexcept override = default;
    vmime::exception *clone() const override { return new SignInRefused(*this); }
};

// The refusal in what vmime threw, as it is or inside one of its own exceptions
const SignInRefused *refusalIn(const std::exception &e)
{
    for (const std::exception *x = &e; x;) {
        if (auto no = dynamic_cast<const SignInRefused *>(x)) return no;
        auto ve = dynamic_cast<const vmime::exception *>(x);
        x = ve ? ve->other() : nullptr;
    }
    return nullptr;
}

// Who signs in on an IMAP connection with OAuth, and the access token
struct ImapOAuth
{
    std::string user, token;
};

SSL_CTX *clientContext()
{
    static SSL_CTX *ctx = [] {
        SSL_CTX *c = SSL_CTX_new(TLS_client_method());
        SSL_CTX_set_min_proto_version(c, TLS1_2_VERSION);
        SSL_CTX_load_verify_file(c, CertStore::systemBundle().toLocal8Bit().constData());
        SSL_CTX_set_verify(c, SSL_VERIFY_PEER, nullptr);
        SSL_CTX_set_mode(c, SSL_MODE_AUTO_RETRY);
        return c;
    }();
    return ctx;
}

class TlsSocket : public vmime::net::socket
{
  public:
    explicit TlsSocket(vmime::shared_ptr<vmime::net::timeoutHandler> th, std::optional<ImapOAuth> signIn = std::nullopt)
        : m_timeout(std::move(th)), m_signIn(std::move(signIn)) {}
    ~TlsSocket() override { disconnect(); }

    void connect(const vmime::string &address, const vmime::port_t port) override
    {
        disconnect();
        m_host = address;
        addrinfo hints{};
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_STREAM;
        addrinfo *res = nullptr;
        if (getaddrinfo(address.c_str(), std::to_string(port).c_str(), &hints, &res) != 0 || !res)
            throw TlsFailure(tr("Mail couldn't find the server “%1”. Check the server name and the internet connection.").arg(QString::fromStdString(address)));
        int fd = -1;
        for (addrinfo *ai = res; ai && fd < 0; ai = ai->ai_next) {
            fd = ::socket(ai->ai_family, ai->ai_socktype | SOCK_CLOEXEC, ai->ai_protocol);
            if (fd < 0) continue;
            const int flags = fcntl(fd, F_GETFL, 0);
            fcntl(fd, F_SETFL, flags | O_NONBLOCK);
            int rc = ::connect(fd, ai->ai_addr, ai->ai_addrlen);
            if (rc < 0 && errno == EINPROGRESS) {
                pollfd p{fd, POLLOUT, 0};
                rc = -1;
                if (::poll(&p, 1, 15000) == 1) {
                    int err = 0;
                    socklen_t len = sizeof err;
                    getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len);
                    if (err == 0) rc = 0;
                }
            }
            if (rc != 0) { ::close(fd); fd = -1; continue; }
            fcntl(fd, F_SETFL, flags & ~O_NONBLOCK);
            char numeric[NI_MAXHOST] = {};
            getnameinfo(ai->ai_addr, ai->ai_addrlen, numeric, sizeof numeric, nullptr, 0, NI_NUMERICHOST);
            m_address = numeric;
        }
        freeaddrinfo(res);
        if (fd < 0)
            throw TlsFailure(tr("Mail couldn't connect to %1 on port %2. Check the internet connection, the server name and the port.")
                                 .arg(QString::fromStdString(address)).arg(port));
        timeval tv{60, 0};
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        m_fd = fd;
        m_ssl = SSL_new(clientContext());
        SSL_set_fd(m_ssl, fd);
        SSL_set_tlsext_host_name(m_ssl, address.c_str());
        SSL_set1_host(m_ssl, address.c_str());
        ERR_clear_error();
        if (SSL_connect(m_ssl) != 1) {
            const long verify = SSL_get_verify_result(m_ssl);
            const QString host = QString::fromStdString(address);
            disconnect();
            if (verify != X509_V_OK)
                throw TlsFailure(tr("The security certificate of %1 couldn't be confirmed (%2), so Mail didn't connect. Someone may be in the way, or the server is set up wrongly.")
                                     .arg(host, QString::fromLatin1(X509_verify_cert_error_string(verify))));
            throw TlsFailure(tr("A secure connection to %1 couldn't be made. Check the port: it may expect STARTTLS instead.").arg(host));
        }
        if (m_timeout) m_timeout->resetTimeOut();
        if (m_signIn) signInImap();
    }

    void disconnect() override
    {
        m_pending.clear();
        if (m_ssl) {
            SSL_shutdown(m_ssl);
            SSL_free(m_ssl);
            m_ssl = nullptr;
        }
        if (m_fd >= 0) { ::close(m_fd); m_fd = -1; }
    }
    bool isConnected() const override { return m_ssl != nullptr; }

    bool waitForRead(const int msecs) override
    {
        if (!m_pending.empty()) return true;
        if (!m_ssl) return false;
        if (SSL_pending(m_ssl) > 0) return true;
        pollfd p{m_fd, POLLIN, 0};
        return ::poll(&p, 1, msecs) == 1;
    }
    bool waitForWrite(const int msecs) override
    {
        if (!m_ssl) return false;
        pollfd p{m_fd, POLLOUT, 0};
        return ::poll(&p, 1, msecs) == 1;
    }

    void receive(vmime::string &buffer) override
    {
        vmime::byte_t chunk[16384];
        const size_t n = receiveRaw(chunk, sizeof chunk);
        buffer = vmime::utility::stringUtils::makeStringFromBytes(chunk, n);
    }

    size_t receiveRaw(vmime::byte_t *buffer, const size_t count) override
    {
        m_status &= ~STATUS_WOULDBLOCK;
        if (!m_pending.empty()) {   // what signInImap read or made for vmime first
            const size_t n = qMin(count, m_pending.size());
            std::memcpy(buffer, m_pending.data(), n);
            m_pending.erase(0, n);
            return n;
        }
        if (!m_ssl) throw vmime::exceptions::socket_not_connected_exception();
        if (!waitForRead(50)) {
            m_status |= STATUS_WOULDBLOCK;
            return 0;
        }
        ERR_clear_error();
        const int n = SSL_read(m_ssl, buffer, int(qMin<size_t>(count, INT_MAX)));
        if (n > 0) {
            if (m_timeout) m_timeout->resetTimeOut();
            return size_t(n);
        }
        const int err = SSL_get_error(m_ssl, n);
        if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) {
            m_status |= STATUS_WOULDBLOCK;
            return 0;
        }
        disconnect();
        throw vmime::exceptions::socket_exception("the server closed the connection");
    }

    void send(const vmime::string &buffer) override { sendRaw(reinterpret_cast<const vmime::byte_t *>(buffer.data()), buffer.size()); }
    void send(const char *str) override { sendRaw(reinterpret_cast<const vmime::byte_t *>(str), strlen(str)); }
    void sendRaw(const vmime::byte_t *buffer, const size_t count) override
    {
        size_t done = 0;
        while (done < count) {
            if (!m_ssl) throw vmime::exceptions::socket_not_connected_exception();
            ERR_clear_error();
            const int n = SSL_write(m_ssl, buffer + done, int(qMin<size_t>(count - done, 1 << 20)));
            if (n > 0) {
                done += size_t(n);
                if (m_timeout) m_timeout->resetTimeOut();
                continue;
            }
            const int err = SSL_get_error(m_ssl, n);
            if (err == SSL_ERROR_WANT_WRITE || err == SSL_ERROR_WANT_READ) {
                if (m_timeout && m_timeout->isTimeOut() && !m_timeout->handleTimeOut()) throw vmime::exceptions::operation_timed_out();
                continue;
            }
            disconnect();
            throw vmime::exceptions::socket_exception("sending failed");
        }
    }
    size_t sendRawNonBlocking(const vmime::byte_t *buffer, const size_t count) override
    {
        sendRaw(buffer, count);
        return count;
    }
    size_t getBlockSize() const override { return 16384; }
    unsigned int getStatus() const override { return m_status; }
    const vmime::string getPeerName() const override { return m_host; }
    const vmime::string getPeerAddress() const override { return m_address; }
    vmime::shared_ptr<vmime::net::timeoutHandler> getTimeoutHandler() override { return m_timeout; }
    void setTracer(vmime::shared_ptr<vmime::net::tracer> t) override { m_tracer = t; }
    vmime::shared_ptr<vmime::net::tracer> getTracer() override { return m_tracer; }

  private:
    // XOAUTH2 on IMAP, before vmime reads a byte (see net.h): the greeting,
    // AUTHENTICATE, then vmime gets "* PREAUTH" and finds the session signed in.
    void signInImap()
    {
        std::string unread;   // bytes past the line given out
        auto readLine = [this, &unread]() -> std::string {
            for (;;) {
                const size_t end = unread.find("\r\n");
                if (end != std::string::npos) {
                    std::string line = unread.substr(0, end);
                    unread.erase(0, end + 2);
                    return line;
                }
                if (unread.size() > 65536) throw vmime::exceptions::invalid_response("AUTHENTICATE", "a line without end");
                if (m_timeout && m_timeout->isTimeOut()) throw vmime::exceptions::operation_timed_out();
                if (!m_ssl) return std::string();
                if (!waitForRead(1000)) continue;
                ERR_clear_error();
                char chunk[4096];
                const int n = SSL_read(m_ssl, chunk, int(sizeof chunk));
                if (n > 0) {
                    unread.append(chunk, size_t(n));
                    if (m_timeout) m_timeout->resetTimeOut();
                    continue;
                }
                const int err = SSL_get_error(m_ssl, n);
                if (err == SSL_ERROR_WANT_READ || err == SSL_ERROR_WANT_WRITE) continue;
                return std::string();   // closed
            }
        };
        auto write = [this](const std::string &bytes) { sendRaw(reinterpret_cast<const vmime::byte_t *>(bytes.data()), bytes.size()); };
        const ImapSignIn r = imapXOAuth2(readLine, write, m_signIn->user, m_signIn->token);
        if (r.greeting.empty()) {
            disconnect();
            throw vmime::exceptions::socket_exception("the server closed the connection");
        }
        if (!r.tried) {
            m_pending = r.greeting + "\r\n" + unread;
            return;
        }
        if (!r.ok) {
            disconnect();
            throw SignInRefused(r.serverWords);
        }
        m_pending = "* PREAUTH Signed in by Zirah Mail with XOAUTH2\r\n" + unread;
    }

    vmime::shared_ptr<vmime::net::timeoutHandler> m_timeout;
    std::optional<ImapOAuth> m_signIn;
    std::string m_pending;   // handed to vmime before anything else
    vmime::shared_ptr<vmime::net::tracer> m_tracer;
    SSL *m_ssl = nullptr;
    int m_fd = -1;
    unsigned int m_status = 0;
    vmime::string m_host, m_address;
};

class TlsSocketFactory : public vmime::net::socketFactory
{
  public:
    TlsSocketFactory() = default;
    explicit TlsSocketFactory(ImapOAuth signIn) : m_signIn(std::move(signIn)) {}
    vmime::shared_ptr<vmime::net::socket> create() override { return vmime::make_shared<TlsSocket>(nullptr, m_signIn); }
    vmime::shared_ptr<vmime::net::socket> create(vmime::shared_ptr<vmime::net::timeoutHandler> th) override
    {
        return vmime::make_shared<TlsSocket>(th, m_signIn);
    }

  private:
    std::optional<ImapOAuth> m_signIn;
};

// What an SMTP server answered, for the journal when it refuses a sign-in:
// its replies only, never what Mail sends (that has the password or token).
class ReplyTracer : public vmime::net::tracer
{
  public:
    explicit ReplyTracer(std::shared_ptr<std::vector<std::string>> replies) : m_replies(std::move(replies)) {}
    void traceSend(const vmime::string &) override {}
    void traceReceive(const vmime::string &line) override
    {
        m_replies->push_back(line.substr(0, 300));
        if (m_replies->size() > 4) m_replies->erase(m_replies->begin());
    }

  private:
    std::shared_ptr<std::vector<std::string>> m_replies;
};

class ReplyTracerFactory : public vmime::net::tracerFactory
{
  public:
    explicit ReplyTracerFactory(std::shared_ptr<std::vector<std::string>> replies) : m_replies(std::move(replies)) {}
    vmime::shared_ptr<vmime::net::tracer> create(vmime::shared_ptr<vmime::net::service>, const int) override
    {
        return vmime::make_shared<ReplyTracer>(m_replies);
    }

  private:
    std::shared_ptr<std::vector<std::string>> m_replies;
};

// For STARTTLS, where vmime's GnuTLS does the TLS: check the server's
// certificate with OpenSSL against the system's authorities and the host name.
class Verifier : public vmime::security::cert::certificateVerifier
{
  public:
    void verify(vmime::shared_ptr<vmime::security::cert::certificateChain> chain, const vmime::string &hostname) override
    {
        if (!chain || chain->getCount() == 0) throw TlsFailure(tr("The server sent no certificate."));
        X509Ptr leaf;
        X509StackPtr rest = newStack();
        for (size_t i = 0; i < chain->getCount(); ++i) {
            const vmime::byteArray der = chain->getAt(i)->getEncoded();
            const unsigned char *p = der.data();
            X509 *x = d2i_X509(nullptr, &p, long(der.size()));
            if (!x) continue;
            if (!leaf) leaf.reset(x);
            else sk_X509_push(rest.get(), x);
        }
        if (!leaf) throw TlsFailure(tr("The server's certificate can't be read."));
        StorePtr store(X509_STORE_new());
        X509_STORE_load_file(store.get(), CertStore::systemBundle().toLocal8Bit().constData());
        StoreCtxPtr ctx(X509_STORE_CTX_new());
        X509_STORE_CTX_init(ctx.get(), store.get(), leaf.get(), rest.get());
        X509_STORE_CTX_set_purpose(ctx.get(), X509_PURPOSE_SSL_SERVER);
        X509_VERIFY_PARAM_set1_host(X509_STORE_CTX_get0_param(ctx.get()), hostname.c_str(), hostname.size());
        if (X509_verify_cert(ctx.get()) != 1) {
            const int err = X509_STORE_CTX_get_error(ctx.get());
            ERR_clear_error();
            throw TlsFailure(tr("The security certificate of %1 couldn't be confirmed (%2), so Mail didn't connect. Someone may be in the way, or the server is set up wrongly.")
                                 .arg(QString::fromStdString(hostname), QString::fromLatin1(X509_verify_cert_error_string(err))));
        }
    }
};

class Timeout : public vmime::net::timeoutHandler
{
  public:
    explicit Timeout(std::atomic_bool *cancel) : m_cancel(cancel) { m_clock.start(); }
    bool isTimeOut() override { return (m_cancel && m_cancel->load()) || m_clock.elapsed() > 60000; }
    void resetTimeOut() override { m_clock.restart(); }
    bool handleTimeOut() override { return false; }

  private:
    std::atomic_bool *m_cancel;
    QElapsedTimer m_clock;
};

class TimeoutFactory : public vmime::net::timeoutHandlerFactory
{
  public:
    explicit TimeoutFactory(std::atomic_bool *cancel) : m_cancel(cancel) {}
    vmime::shared_ptr<vmime::net::timeoutHandler> create() override { return vmime::make_shared<Timeout>(m_cancel); }

  private:
    std::atomic_bool *m_cancel;
};

// ---- shared set-up -----------------------------------------------------------

bool usesOAuth(const Account &a) { return a.auth == "oauth2"; }

void configure(const vmime::shared_ptr<vmime::net::service> &service, const Account &account, const Server &server,
               const QByteArray &secret, std::atomic_bool *cancel, const QString &signInName = QString())
{
    const std::string user = (!signInName.isEmpty() ? signInName : account.username.isEmpty() ? account.email : account.username).toStdString();
    service->setProperty("auth.username", user);
    if (usesOAuth(account)) service->setProperty("auth.accesstoken", secret.toStdString());
    else service->setProperty("auth.password", secret.toStdString());
    service->setProperty("options.sasl", true);
    service->setProperty("options.sasl.fallback", !usesOAuth(account));
    if (server.security == "starttls") {
        service->setProperty("connection.tls", true);
        service->setProperty("connection.tls.required", true);
    } else {
        // TLS from the first byte, in Mail's own socket; with OAuth on IMAP that
        // socket signs in too (net.h says why)
        service->setProperty("connection.tls", false);
        if (usesOAuth(account) && service->getType() == vmime::net::service::TYPE_STORE)
            service->setSocketFactory(vmime::make_shared<TlsSocketFactory>(ImapOAuth{user, secret.toStdString()}));
        else service->setSocketFactory(vmime::make_shared<TlsSocketFactory>());
    }
    service->setCertificateVerifier(vmime::make_shared<Verifier>());
    service->setTimeoutHandlerFactory(vmime::make_shared<TimeoutFactory>(cancel));
}

// Password accounts never offer the password as an OAuth token
class PasswordAuthenticator : public vmime::security::sasl::defaultSASLAuthenticator
{
  public:
    const std::vector<vmime::shared_ptr<vmime::security::sasl::SASLMechanism>> getAcceptableMechanisms(
        const std::vector<vmime::shared_ptr<vmime::security::sasl::SASLMechanism>> &available,
        vmime::shared_ptr<vmime::security::sasl::SASLMechanism> suggested) const override
    {
        auto list = defaultSASLAuthenticator::getAcceptableMechanisms(available, suggested);
        list.erase(std::remove_if(list.begin(), list.end(), [](const auto &m) {
                       const std::string n = m->getName();
                       return n == "XOAUTH2" || n == "OAUTHBEARER";
                   }), list.end());
        return list;
    }
};

vmime::shared_ptr<vmime::security::authenticator> authenticatorFor(const Account &a)
{
    if (usesOAuth(a))
        return vmime::make_shared<vmime::security::sasl::XOAuth2SASLAuthenticator>(
            vmime::security::sasl::XOAuth2SASLAuthenticator::MODE_EXCLUSIVE);
    return vmime::make_shared<PasswordAuthenticator>();
}

// What went wrong, in words, from whatever vmime threw.
Error explain(const std::exception &e, const Account &account, const QString &host)
{
    for (const std::exception *x = &e; x;) {
        if (auto tls = dynamic_cast<const TlsFailure *>(x)) return Error(tls->words());
        if (auto no = dynamic_cast<const SignInRefused *>(x)) {
            logRefusal(host, no->response());
            if (notConnected(no->response())) {
                // Signing in again won't help: the cause is on Microsoft's side (net.h)
                if (personalMicrosoft(account.email))
                    return Error(tr("Outlook took the sign-in for %1 but won't open the mailbox for mail apps. On outlook.com, open "
                                    "Settings › Mail › Forwarding and IMAP, turn IMAP on and save, then try again in a few minutes. "
                                    "If it's on already, Microsoft is holding the mailbox back for now: sign in at outlook.com, "
                                    "answer any check it shows, and try again later.").arg(account.email));
                return Error(tr("Microsoft took the sign-in for %1 but won't open the mailbox for mail apps. The school or company "
                                "that runs the account may have turned IMAP off for it: its IT people can turn it on.").arg(account.email));
            }
            return Error(tr("%1 didn't accept the sign-in for %2. Sign in again.").arg(host, account.email), true);
        }
        auto ve = dynamic_cast<const vmime::exception *>(x);
        x = ve ? ve->other() : nullptr;
    }
    if (auto ae = dynamic_cast<const vmime::exceptions::authentication_error *>(&e)) logSignInFailure(host, ae->response());
    if (dynamic_cast<const vmime::exceptions::authentication_error *>(&e) || dynamic_cast<const vmime::exceptions::authentication_exception *>(&e)) {
        if (usesOAuth(account)) return Error(tr("%1 didn't accept the sign-in for %2. Sign in again.").arg(host, account.email), true);
        QString words = tr("%1 didn't accept the password for %2.").arg(host, account.email);
        if (account.provider == "google") words += " " + tr("Gmail needs an app password here: Google Account › Security › App passwords.");
        return Error(words, true);
    }
    if (auto ce = dynamic_cast<const vmime::exceptions::command_error *>(&e)) {
        const QString response = QString::fromStdString(ce->response()).simplified().left(200);
        if (response.contains("AUTHENTICATIONFAILED", Qt::CaseInsensitive) || response.contains("Invalid credentials", Qt::CaseInsensitive)
            || response.startsWith("535") || response.contains(" 535 "))
            return Error(tr("%1 didn't accept the sign-in for %2.").arg(host, account.email), true);
        return Error(tr("%1 refused: %2").arg(host, response.isEmpty() ? QString::fromStdString(ce->command()).section(' ', 0, 0) : response));
    }
    if (dynamic_cast<const vmime::exceptions::operation_timed_out *>(&e)) return Error(tr("%1 stopped answering.").arg(host));
    if (dynamic_cast<const vmime::exceptions::operation_cancelled *>(&e)) return Error(tr("Stopped."));
    if (dynamic_cast<const vmime::exceptions::folder_not_found *>(&e)) return Error(tr("That folder isn't on the server any more."));
    if (dynamic_cast<const vmime::security::cert::certificateException *>(&e))
        return Error(tr("The security certificate of %1 couldn't be confirmed, so Mail didn't connect.").arg(host));
    if (dynamic_cast<const vmime::exceptions::tls_exception *>(&e))
        return Error(tr("A secure connection to %1 couldn't be made.").arg(host));
    if (dynamic_cast<const vmime::exceptions::socket_exception *>(&e) || dynamic_cast<const vmime::exceptions::connection_error *>(&e)
        || dynamic_cast<const vmime::exceptions::connection_greeting_error *>(&e))
        return Error(tr("Mail lost the connection to %1. Check the internet connection.").arg(host));
    if (dynamic_cast<const vmime::exceptions::no_such_mechanism *>(&e))
        return Error(tr("%1 doesn't offer a way of signing in that Mail knows.").arg(host));
    return Error(tr("Something went wrong talking to %1 (%2).").arg(host, QString::fromUtf8(e.what()).left(160)));
}

bool isConnectionProblem(const std::exception &e)
{
    return dynamic_cast<const vmime::exceptions::socket_exception *>(&e) || dynamic_cast<const vmime::exceptions::not_connected *>(&e)
           || dynamic_cast<const vmime::exceptions::illegal_state *>(&e) || dynamic_cast<const vmime::exceptions::invalid_response *>(&e);
}

vmime::net::folder::path toPath(const QStringList &path)
{
    vmime::net::folder::path p;
    for (const QString &c : path) p.appendComponent(vmime::net::folder::path::component(c.toStdString(), vmime::charsets::UTF_8));
    return p;
}

QStringList fromPath(const vmime::net::folder::path &p)
{
    QStringList out;
    for (size_t i = 0; i < p.getSize(); ++i) out << QString::fromStdString(p[i].getConvertedText(vmime::charsets::UTF_8));
    return out;
}

QString useFor(int specialUse, const QStringList &path)
{
    using A = vmime::net::folderAttributes;
    switch (specialUse) {
    case A::SPECIALUSE_ALL: return "all";
    case A::SPECIALUSE_ARCHIVE: return "archive";
    case A::SPECIALUSE_DRAFTS: return "drafts";
    case A::SPECIALUSE_FLAGGED: return "flagged";
    case A::SPECIALUSE_JUNK: return "junk";
    case A::SPECIALUSE_SENT: return "sent";
    case A::SPECIALUSE_TRASH: return "trash";
    case A::SPECIALUSE_IMPORTANT: return "important";
    default: break;
    }
    if (path.size() == 1 && path[0].compare("INBOX", Qt::CaseInsensitive) == 0) return "inbox";
    // Servers without SPECIAL-USE: go by the usual names
    const QString n = path.value(path.size() - 1).toLower();
    if (n == "sent" || n == "sent items" || n == "sent messages" || n == "sent mail") return "sent";
    if (n == "drafts" || n == "draft") return "drafts";
    if (n == "trash" || n == "deleted items" || n == "deleted messages" || n == "bin") return "trash";
    if (n == "junk" || n == "junk email" || n == "junk e-mail" || n == "spam") return "junk";
    if (n == "archive") return "archive";
    return {};
}

QString nameFor(const QString &use, const QStringList &path)
{
    static const QHash<QString, const char *> names{
        {"inbox", QT_TRANSLATE_NOOP("mail::net", "Inbox")}, {"sent", QT_TRANSLATE_NOOP("mail::net", "Sent")},
        {"drafts", QT_TRANSLATE_NOOP("mail::net", "Drafts")}, {"trash", QT_TRANSLATE_NOOP("mail::net", "Trash")},
        {"junk", QT_TRANSLATE_NOOP("mail::net", "Junk")}, {"archive", QT_TRANSLATE_NOOP("mail::net", "Archive")},
        {"all", QT_TRANSLATE_NOOP("mail::net", "All mail")}, {"flagged", QT_TRANSLATE_NOOP("mail::net", "Starred")},
        {"important", QT_TRANSLATE_NOOP("mail::net", "Important")}};
    if (names.contains(use)) return tr(names.value(use));
    QStringList shown = path;
    if (shown.size() > 1 && shown.first().startsWith('[') && shown.first().endsWith(']')) shown.removeFirst();   // [Gmail]
    return shown.join(" / ");
}

void structureBadges(const vmime::shared_ptr<const vmime::net::messageStructure> &s, bool related, QVariantMap &row, int depth)
{
    if (!s || depth > 16) return;
    for (size_t i = 0; i < s->getPartCount(); ++i) {
        auto part = s->getPartAt(i);
        const QString type = QString::fromStdString(part->getType().generate()).toLower();
        if (type.startsWith("multipart/")) {
            structureBadges(part->getStructure(), type == "multipart/related", row, depth + 1);
            continue;
        }
        if (type.contains("pkcs7-signature")) continue;
        if (type == "application/x-microsoft-rpmsg-message") { row["protected"] = true; row["attachment"] = true; continue; }
        if (type == "text/plain" || type == "text/html") continue;
        if (related && type.startsWith("image/")) continue;
        if (type.contains("pkcs7-mime")) continue;
        row["attachment"] = true;
    }
}

QVariantMap rowFromEnvelope(const mime::Envelope &e)
{
    QVariantMap row;
    row["from"] = e.from.display();
    row["fromEmail"] = e.from.email;
    QStringList to;
    for (const mime::Address &a : e.to + e.cc) to << a.full();
    row["to"] = to.join(", ");
    row["subject"] = e.subject;
    row["time"] = e.date.isValid() ? e.date.toMSecsSinceEpoch() : qint64(0);
    row["messageId"] = e.messageId;
    const QString type = e.contentType.type;
    const QString smimeType = e.contentType.params.value("smime-type").toLower();
    const bool pkcs7 = type.contains("pkcs7-mime") || (type == "application/octet-stream" && e.contentType.params.value("name").endsWith(".p7m"));
    row["signed"] = (type == "multipart/signed") || (pkcs7 && smimeType == "signed-data");
    row["encrypted"] = pkcs7 && smimeType != "signed-data" && smimeType != "certs-only";
    row["attachment"] = type == "multipart/mixed";
    row["protected"] = false;
    row["unread"] = false;
    row["flagged"] = false;
    row["snippet"] = QString();
    return row;
}
}

void init()
{
    static bool done = false;
    if (done) return;
    done = true;
    vmime::platform::setHandler<vmime::platforms::posix::posixHandler>();
    // Debian's vmime 0.9.2 has the XOAUTH2 mechanism but doesn't offer it:
    // without this every OAuth sign-in stops at "No SASL mechanism available"
    auto mechanisms = vmime::security::sasl::SASLMechanismFactory::getInstance();
    if (!mechanisms->isMechanismSupported("XOAUTH2"))
        mechanisms->registerMechanism<vmime::security::sasl::XOAuth2SASLMechanism>("XOAUTH2");
}

int folderRank(const QString &use)
{
    static const QStringList order{"inbox", "flagged", "important", "sent", "drafts", "archive", "all", "junk", "trash"};
    const int i = int(order.indexOf(use));
    return i < 0 ? 100 : i;
}

QVariantMap rowFromMessage(const QByteArray &message)
{
    const mime::Envelope e = mime::envelopeOf(message);
    QVariantMap row = rowFromEnvelope(e);
    // Opaque signed-data hides its content inside the signature: known once opened
    const bool opaque = row.value("signed").toBool() && e.contentType.type.contains("pkcs7-mime");
    if (!row.value("encrypted").toBool() && !opaque) {
        const mime::Body body = mime::parseBody(message);
        const bool shielded = !mime::protectionOf(body).kind.isEmpty();
        // A protected message's own parts (message.html, message.rpmsg) aren't attachments to the person
        row["protected"] = shielded;
        row["attachment"] = !shielded && !body.attachments.isEmpty();
        row["snippet"] = shielded ? QString() : mime::snippetOf(body);
    }
    row["size"] = message.size();
    return row;
}

// ---- IMAP --------------------------------------------------------------------

struct Session::Impl
{
    Account account;
    std::atomic_bool *cancel = nullptr;
    QByteArray secret;
    vmime::shared_ptr<vmime::net::session> session;
    vmime::shared_ptr<vmime::net::store> store;
    vmime::shared_ptr<vmime::net::folder> open;
    QStringList openPath;

    QString host() const { return account.imap.host; }

    void reset()
    {
        try { if (open && open->isOpen()) open->close(false); } catch (const std::exception &) {}
        open.reset();
        openPath.clear();
        try { if (store && store->isConnected()) store->disconnect(); } catch (const std::exception &) {}
        store.reset();
        session.reset();
    }

    void ensureConnected()
    {
        if (store && store->isConnected()) return;
        reset();
        if (!account.imap.valid()) throw Error(tr("The incoming mail server of %1 isn't set up.").arg(account.email));
        const QStringList tries = signInTries(account);
        const int names = int(QSet<QString>(tries.begin(), tries.end()).size());   // the rest are the first again
        for (int i = 0;; ++i) {
            session = vmime::net::session::create();
            vmime::utility::url url("imap", account.imap.host.toStdString(), vmime::port_t(account.imap.port));
            store = session->getStore(url, authenticatorFor(account));
            configure(store, account, account.imap, secret, cancel, tries.at(i));
            try {
                store->connect();
                if (i > 0) qInfo().noquote() << "Mail:" << host() << "opened the mailbox on try" << i + 1 << "of" << tries.size();
                return;
            } catch (const std::exception &e) {
                // Outlook's "authenticated but not connected": the next name, or a moment later (net.h)
                const SignInRefused *no = refusalIn(e);
                if (!no || !notConnected(no->response()) || i + 1 >= int(tries.size()) || (cancel && cancel->load())) throw;
                const bool wait = i + 1 >= names;
                logRefusal(host(), no->response() + " (try " + std::to_string(i + 1) + " of " + std::to_string(tries.size())
                                       + (wait ? "; once more in a moment)" : "; next with the account's address)"));
                reset();
                if (wait)
                    for (int t = 0; t < 20 * (i + 2 - names); ++t) {
                        if (cancel && cancel->load()) throw vmime::exceptions::operation_cancelled();
                        std::this_thread::sleep_for(std::chrono::milliseconds(100));
                    }
            }
        }
    }

    vmime::shared_ptr<vmime::net::folder> folder(const QStringList &path)
    {
        ensureConnected();
        if (open && openPath == path && open->isOpen()) return open;
        if (open) {
            try { if (open->isOpen()) open->close(false); } catch (const std::exception &) {}
            open.reset();
        }
        auto f = store->getFolder(toPath(path));
        f->open(vmime::net::folder::MODE_READ_WRITE);
        open = f;
        openPath = path;
        return f;
    }

    template <typename F> auto run(F fn) -> decltype(fn())
    {
        try {
            try {
                return fn();
            } catch (const Error &) {
                throw;
            } catch (const std::exception &e) {
                if (!isConnectionProblem(e) || (cancel && cancel->load())) throw;
                reset();   // a dropped connection: once more on a fresh one
                return fn();
            }
        } catch (const Error &) {
            throw;
        } catch (const std::exception &e) {
            const Error err = explain(e, account, host());
            reset();
            throw err;
        }
    }
};

Session::Session(const Account &account, std::atomic_bool *cancel) : d(new Impl)
{
    init();
    d->account = account;
    d->cancel = cancel;
}

Session::~Session()
{
    d->reset();
}

void Session::setSecret(const QByteArray &secret)
{
    if (secret != d->secret) {
        d->secret = secret;
        d->reset();   // the next call signs in with it
    }
}

void Session::connect() { d->run([this] { d->ensureConnected(); }); }
void Session::disconnect() { d->reset(); }

QList<Folder> Session::folders()
{
    return d->run([this] {
        d->ensureConnected();
        QList<Folder> out;
        auto root = d->store->getRootFolder();
        for (const auto &f : root->getFolders(true)) {
            Folder info;
            info.path = fromPath(f->getFullPath());
            if (info.path.isEmpty()) continue;
            const vmime::net::folderAttributes attrs = f->getAttributes();
            info.selectable = !(attrs.getFlags() & vmime::net::folderAttributes::FLAG_NO_OPEN);
            info.use = useFor(attrs.getSpecialUse(), info.path);
            info.name = nameFor(info.use, info.path);
            out << info;
        }
        // INBOX isn't always listed under the root
        if (std::none_of(out.begin(), out.end(), [](const Folder &f) { return f.use == "inbox"; }))
            out.prepend(Folder{{"INBOX"}, tr("Inbox"), "inbox", true});
        std::stable_sort(out.begin(), out.end(), [](const Folder &a, const Folder &b) {
            const int ra = folderRank(a.use), rb = folderRank(b.use);
            if (ra != rb) return ra < rb;
            return a.name.localeAwareCompare(b.name) < 0;
        });
        // A second folder for the same use (two "Sent"s) is shown by its name
        QSet<QString> seen;
        for (Folder &f : out) {
            if (f.use.isEmpty()) continue;
            if (seen.contains(f.use)) { f.use.clear(); f.name = nameFor({}, f.path); }
            else seen.insert(f.use);
        }
        return out;
    });
}

SyncResult Session::sync(const QStringList &path, quint32 knownValidity, const QSet<QString> &known, int newest)
{
    return d->run([&] {
        SyncResult r;
        auto f = d->folder(path);
        if (auto imap = vmime::dynamicCast<vmime::net::imap::IMAPFolder>(f)) r.uidValidity = imap->getUIDValidity();
        const size_t count = f->getMessageCount();
        r.total = int(count);
        if (count == 0) return r;
        const size_t first = count > size_t(newest) ? count - size_t(newest) + 1 : 1;
        auto msgs = f->getMessages(vmime::net::messageSet::byNumber(first, count));
        f->fetchMessages(msgs, vmime::net::fetchAttributes(vmime::net::fetchAttributes::UID | vmime::net::fetchAttributes::FLAGS));
        const bool fresh = knownValidity != r.uidValidity;
        std::vector<vmime::shared_ptr<vmime::net::message>> unknown;
        for (const auto &m : msgs) {
            const QString uid = QString::fromStdString(static_cast<std::string>(m->getUID()));
            const int fl = m->getFlags();
            r.flags.insert(uid, ((fl & vmime::net::message::FLAG_SEEN) ? 1 : 0) | ((fl & vmime::net::message::FLAG_MARKED) ? 2 : 0));
            if (fresh || !known.contains(uid)) unknown.push_back(m);
        }
        if (!unknown.empty()) {
            // RFC822.HEADER doesn't mark messages as read (BODY[HEADER.FIELDS] would)
            vmime::net::fetchAttributes fa(vmime::net::fetchAttributes::FULL_HEADER | vmime::net::fetchAttributes::STRUCTURE
                                           | vmime::net::fetchAttributes::SIZE | vmime::net::fetchAttributes::UID
                                           | vmime::net::fetchAttributes::FLAGS);
            f->fetchMessages(unknown, fa);
            for (const auto &m : unknown) {
                QVariantMap row = rowFromEnvelope(mime::envelopeOf(*m->getHeader()));
                try { structureBadges(m->getStructure(), false, row, 0); } catch (const std::exception &) {}
                const QString uid = QString::fromStdString(static_cast<std::string>(m->getUID()));
                const int fl = r.flags.value(uid);
                row["uid"] = uid;
                row["unread"] = !(fl & 1);
                row["flagged"] = bool(fl & 2);
                row["size"] = qint64(m->getSize());
                r.fresh << row;
            }
        }
        return r;
    });
}

QByteArray Session::fetch(const QStringList &path, const QString &uid, bool peek)
{
    return d->run([&] {
        auto f = d->folder(path);
        auto msgs = f->getMessages(vmime::net::messageSet::byUID(uid.toStdString()));
        if (msgs.empty()) throw Error(tr("This message isn't on the server any more."));
        std::string raw;
        vmime::utility::outputStreamStringAdapter os(raw);
        msgs.front()->extract(os, nullptr, 0, size_t(-1), peek);
        return QByteArray::fromStdString(raw);
    });
}

void Session::setFlags(const QStringList &path, const QStringList &uids, bool seen, bool on)
{
    if (uids.isEmpty()) return;
    d->run([&] {
        auto f = d->folder(path);
        std::vector<vmime::net::message::uid> list;
        for (const QString &u : uids) list.emplace_back(u.toStdString());
        f->setMessageFlags(vmime::net::messageSet::byUID(list),
                           seen ? vmime::net::message::FLAG_SEEN : vmime::net::message::FLAG_MARKED,
                           on ? vmime::net::message::FLAG_MODE_ADD : vmime::net::message::FLAG_MODE_REMOVE);
    });
}

void Session::move(const QStringList &path, const QStringList &uids, const QStringList &to)
{
    if (uids.isEmpty()) return;
    d->run([&] {
        auto f = d->folder(path);
        std::vector<vmime::net::message::uid> list;
        for (const QString &u : uids) list.emplace_back(u.toStdString());
        const auto set = vmime::net::messageSet::byUID(list);
        f->copyMessages(toPath(to), set);
        f->setMessageFlags(set, vmime::net::message::FLAG_DELETED, vmime::net::message::FLAG_MODE_ADD);
        f->expunge();
    });
}

void Session::remove(const QStringList &path, const QStringList &uids)
{
    if (uids.isEmpty()) return;
    d->run([&] {
        auto f = d->folder(path);
        std::vector<vmime::net::message::uid> list;
        for (const QString &u : uids) list.emplace_back(u.toStdString());
        f->setMessageFlags(vmime::net::messageSet::byUID(list), vmime::net::message::FLAG_DELETED, vmime::net::message::FLAG_MODE_ADD);
        f->expunge();
    });
}

void Session::append(const QStringList &path, const QByteArray &message, bool seen)
{
    d->run([&] {
        auto f = d->folder(path);
        const std::string raw = message.toStdString();
        vmime::utility::inputStreamStringAdapter is(raw);
        f->addMessage(is, raw.size(), seen ? vmime::net::message::FLAG_SEEN : 0);
    });
}

QString probe(const QString &host, int port)
{
    init();
    std::atomic_bool cancel{false};
    TlsSocket socket(vmime::make_shared<Timeout>(&cancel));
    try {
        socket.connect(host.toStdString(), vmime::port_t(port));
        std::string line;
        for (int i = 0; i < 200 && line.find('\n') == std::string::npos; ++i) {
            std::string chunk;
            socket.receive(chunk);
            line += chunk;
        }
        socket.disconnect();
        return QString::fromStdString(line).trimmed();
    } catch (const TlsFailure &e) {
        throw Error(e.words());
    } catch (const std::exception &e) {
        throw Error(QString::fromUtf8(e.what()));
    }
}

// ---- SMTP --------------------------------------------------------------------

namespace
{
vmime::shared_ptr<vmime::net::transport> openTransport(const Account &account, const QByteArray &secret, std::atomic_bool *cancel)
{
    if (!account.smtp.valid()) throw Error(tr("The outgoing mail server of %1 isn't set up.").arg(account.email));
    auto session = vmime::net::session::create();
    vmime::utility::url url("smtp", account.smtp.host.toStdString(), vmime::port_t(account.smtp.port));
    auto transport = session->getTransport(url, authenticatorFor(account));
    configure(transport, account, account.smtp, secret, cancel);
    transport->setProperty("options.need-authentication", true);
    auto replies = std::make_shared<std::vector<std::string>>();
    transport->setTracerFactory(vmime::make_shared<ReplyTracerFactory>(replies));
    try {
        transport->connect();
    } catch (const vmime::exceptions::authentication_error &) {
        // vmime's words say only that every way failed; the server's last reply says why
        if (!replies->empty()) logRefusal(account.smtp.host, replies->back());
        if (!replies->empty() && sendingDisabled(replies->back()))
            throw SendingHeld(tr("Outlook doesn't let mail apps send from %1 for now: Microsoft keeps that off on some accounts, "
                                 "new ones most of all. Mail can read the mail; sending works once Microsoft allows it.").arg(account.email));
        throw;
    }
    return transport;
}
}

void send(const Account &account, const QByteArray &secret, const QString &from, const QStringList &recipients,
          const QByteArray &message, std::atomic_bool *cancel)
{
    init();
    if (recipients.isEmpty()) throw Error(tr("There's nobody to send it to."));
    try {
        auto transport = openTransport(account, secret, cancel);
        vmime::mailbox expeditor{vmime::emailAddress(from.toStdString())};
        vmime::mailboxList rcpts;
        for (const QString &r : recipients) rcpts.appendMailbox(vmime::make_shared<vmime::mailbox>(vmime::emailAddress(r.toStdString())));
        const std::string raw = message.toStdString();
        vmime::utility::inputStreamStringAdapter is(raw);
        transport->send(expeditor, rcpts, is, raw.size());
        try { transport->disconnect(); } catch (const std::exception &) {}
    } catch (const Error &) {
        throw;
    } catch (const std::exception &e) {
        throw explain(e, account, account.smtp.host);
    }
}

QString check(const Account &account, const QByteArray &secret, std::atomic_bool *cancel)
{
    init();
    {
        Session s(account, cancel);
        s.setSecret(secret);
        s.connect();
        s.disconnect();
    }
    try {
        auto transport = openTransport(account, secret, cancel);
        try { transport->disconnect(); } catch (const std::exception &) {}
    } catch (const SendingHeld &held) {
        return held.message();   // reading works: the account is worth having
    } catch (const Error &) {
        throw;
    } catch (const std::exception &e) {
        throw explain(e, account, account.smtp.host);
    }
    return QString();
}
}
