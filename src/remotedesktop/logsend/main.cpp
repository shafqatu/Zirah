// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-remote-logsend: Zirah Remote's log to a company's log server, syslog
// over TLS (RFC 5425), for the security service (src/securityd/remotelog.h
// has the feed's packets). The service never has an internet socket; this
// has nothing else: no files of anyone's, no D-Bus, no name lookups (it's
// given addresses), TCP only to those (its unit, the app firewall's rules
// linerules.h logRules, and its AppArmor profile zirah.remote-logsend).
//
// systemd gives it the feed's listening socket (zirah-remote-logsend.socket:
// root's, 0600, so only root can connect). It takes a connection only from
// the security service: root (SO_PEERCRED) and in zirah-securityd.service's
// cgroup; any other it closes at once. One feed at a time: a newer one from
// the service (it started again) takes the place of the old. When the feed
// goes, it goes.
//
// TLS 1.2 or later, the certificate checked against the system's CAs for the
// host the service gave (a name, or an address in the certificate), never
// anything else; each line framed as RFC 5425 says, "LENGTH SP MESSAGE".
#include <QCoreApplication>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QSocketNotifier>
#include <QSslConfiguration>
#include <QSslSocket>
#include <QTimer>

#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include <cerrno>
#include <cstdlib>
#include <cstring>

namespace {
constexpr int kListenFd = 3;   // SD_LISTEN_FDS_START
constexpr int kMostLine = 4096;
const char *const kService = "0::/system.slice/zirah-securityd.service";

// The security service, and nobody else: root, in its unit's cgroup
bool fromService(int fd)
{
    ucred cred{};
    socklen_t len = sizeof cred;
    if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.uid != 0 || cred.pid <= 1) return false;
    char path[64];
    std::snprintf(path, sizeof path, "/proc/%d/cgroup", int(cred.pid));
    FILE *f = std::fopen(path, "re");
    if (!f) return false;
    char line[512] = {};
    const bool read = std::fgets(line, sizeof line, f) != nullptr;
    // (cgroup v2: one line)
    const bool more = std::fgetc(f) != EOF;
    std::fclose(f);
    if (!read || more) return false;
    const size_t n = std::strlen(line);
    if (n > 0 && line[n - 1] == '\n') line[n - 1] = 0;
    return std::strcmp(line, kService) == 0;
}

class Sender : public QObject
{
public:
    explicit Sender(QObject *parent = nullptr) : QObject(parent)
    {
        m_listen = new QSocketNotifier(kListenFd, QSocketNotifier::Read, this);
        connect(m_listen, &QSocketNotifier::activated, this, [this] { accept(); });
        // (started for nobody: gone again)
        QTimer::singleShot(30000, this, [this] {
            if (m_feed < 0) QCoreApplication::exit(0);
        });
    }

private:
    void accept()
    {
        const int fd = ::accept4(kListenFd, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
        if (fd < 0) return;
        if (!fromService(fd)) {
            qWarning("zirah-remote-logsend: a connection not from the security service, closed");
            ::close(fd);
            return;
        }
        if (m_feed >= 0) dropFeed();
        m_feed = fd;
        m_read = new QSocketNotifier(fd, QSocketNotifier::Read, this);
        connect(m_read, &QSocketNotifier::activated, this, [this] { readFeed(); });
    }

    void dropFeed()
    {
        if (m_read) {
            m_read->setEnabled(false);
            m_read->deleteLater();
            m_read = nullptr;
        }
        if (m_feed >= 0) ::close(m_feed);
        m_feed = -1;
        stop();
    }

    void tell(const char *kind, const QJsonObject &body)
    {
        if (m_feed < 0) return;
        const QByteArray p = QByteArray(kind) + ' ' + QJsonDocument(body).toJson(QJsonDocument::Compact);
        ::send(m_feed, p.constData(), size_t(p.size()), MSG_NOSIGNAL | MSG_DONTWAIT);
    }

    void readFeed()
    {
        char buf[kMostLine + 512];
        for (;;) {
            const ssize_t n = ::recv(m_feed, buf, sizeof buf, MSG_DONTWAIT);
            if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) return;
            if (n <= 0) {
                // The service went: so does this
                dropFeed();
                QCoreApplication::exit(0);
                return;
            }
            const QByteArray p(buf, n);
            const qsizetype sp = p.indexOf(' ');
            if (sp < 0) continue;
            const QByteArray kind = p.left(sp);
            const QJsonObject v = QJsonDocument::fromJson(p.mid(sp + 1)).object();
            if (kind == "to") to(v);
            else if (kind == "line") line(v);
        }
    }

    // Where to: each address in turn, the certificate's name the host's
    void to(const QJsonObject &v)
    {
        stop();
        m_host = v.value(QLatin1String("host")).toString();
        m_port = v.value(QLatin1String("port")).toInt();
        m_addresses.clear();
        for (const QJsonValue &a : v.value(QLatin1String("addresses")).toArray()) {
            const QHostAddress h(a.toString());
            if (!h.isNull() && !h.isLoopback() && !h.isMulticast() && !h.isLinkLocal() && m_addresses.size() < 4) m_addresses << h;
        }
        static const auto plainHost = [](const QString &h) {
            if (h.isEmpty() || h.size() > 253) return false;
            for (const QChar c : h)
                if (!(c.isLetterOrNumber() && c.unicode() < 128) && c != u'.' && c != u'-' && c != u':') return false;
            return true;
        };
        if (!plainHost(m_host) || m_port < 1 || m_port > 65535 || m_addresses.isEmpty()) {
            tell("down", QJsonObject{{"why", "unreachable"}});
            return;
        }
        m_next = 0;
        m_worst.clear();
        tryNext();
    }

    void tryNext()
    {
        if (m_next >= m_addresses.size()) {
            tell("down", QJsonObject{{"why", m_worst.isEmpty() ? QStringLiteral("unreachable") : m_worst}});
            return;
        }
        const QHostAddress a = m_addresses.at(m_next++);
        m_tls = new QSslSocket(this);
        QSslConfiguration c = QSslConfiguration::defaultConfiguration();
        c.setProtocol(QSsl::TlsV1_2OrLater);
        c.setPeerVerifyMode(QSslSocket::VerifyPeer);
        m_tls->setSslConfiguration(c);
        // (nothing it might be sent is read: a server that talks a lot is cut off)
        m_tls->setReadBufferSize(65536);
        QSslSocket *s = m_tls;
        connect(s, &QSslSocket::encrypted, this, [this, s, a] {
            if (s != m_tls) return;
            m_up = true;
            m_timer.stop();
            // (counted from here: the handshake's bytes aren't lines)
            m_pending.clear();
            m_queued = 0;
            tell("up", QJsonObject{{"address", a.toString()}});
        });
        connect(s, &QSslSocket::errorOccurred, this, [this, s](QAbstractSocket::SocketError e) {
            if (s != m_tls) return;
            QString why;
            switch (e) {
            case QAbstractSocket::ConnectionRefusedError: why = QStringLiteral("refused"); break;
            case QAbstractSocket::SocketTimeoutError: why = QStringLiteral("time"); break;
            case QAbstractSocket::RemoteHostClosedError: why = QStringLiteral("closed"); break;
            case QAbstractSocket::SslHandshakeFailedError: why = s->sslHandshakeErrors().isEmpty() ? QStringLiteral("tls") : QStringLiteral("certificate"); break;
            case QAbstractSocket::SslInvalidUserDataError:
            case QAbstractSocket::SslInternalError: why = QStringLiteral("tls"); break;
            default: why = QStringLiteral("unreachable"); break;
            }
            lost(why);
        });
        connect(s, &QSslSocket::disconnected, this, [this, s] {
            if (s == m_tls) lost(QStringLiteral("closed"));
        });
        connect(s, &QSslSocket::readyRead, this, [this, s] {
            m_heard += s->bytesAvailable();
            s->readAll();
            if (m_heard > 65536 && s == m_tls) lost(QStringLiteral("closed"));
        });
        // A line is sent once all of it went to the network: encrypted (what Qt
        // hasn't encrypted yet is bytesToWrite, of the lines' own bytes) and
        // the encrypted bytes all written (encryptedBytesToWrite 0). Written
        // isn't counted, as it has TLS's own bytes in it (review L2)
        connect(s, &QSslSocket::encryptedBytesWritten, this, [this, s](qint64) {
            if (s != m_tls) return;
            m_drain.start();   // (it moves: a minute more)
            if (s->encryptedBytesToWrite() > 0) return;
            const qint64 done = m_queued - s->bytesToWrite();
            qint64 sent = -1;
            while (!m_pending.isEmpty() && m_pending.first().second <= done) sent = m_pending.takeFirst().first;
            if (sent >= 0) tell("sent", QJsonObject{{"n", sent}});
            if (m_pending.isEmpty()) m_drain.stop();
        });
        m_timer.disconnect();
        m_timer.setSingleShot(true);
        connect(&m_timer, &QTimer::timeout, this, [this, s] {
            if (s == m_tls) lost(QStringLiteral("time"));
        });
        m_timer.start(15000);
        // (up, with lines to go and none going for a minute: a server that
        // stopped reading; the line is given up, and the next address tried)
        m_drain.disconnect();
        m_drain.setSingleShot(true);
        m_drain.setInterval(60000);
        connect(&m_drain, &QTimer::timeout, this, [this, s] {
            if (s == m_tls && !m_pending.isEmpty()) lost(QStringLiteral("time"));
        });
        m_tls->connectToHostEncrypted(a.toString(), quint16(m_port), m_host);
    }

    // This address didn't work, or the line went: the next, or down
    void lost(const QString &why)
    {
        const bool wasUp = m_up;
        QSslSocket *s = m_tls;
        m_tls = nullptr;
        m_up = false;
        m_timer.stop();
        m_drain.stop();
        m_pending.clear();
        m_queued = m_heard = 0;
        if (s) {
            s->disconnect(this);
            s->abort();
            s->deleteLater();
        }
        // (a wrong certificate says most: it's kept over "can't reach" for another address)
        if (m_worst != QLatin1String("certificate")) m_worst = why;
        if (wasUp) {
            tell("down", QJsonObject{{"why", why}});
            return;
        }
        tryNext();
    }

    void stop()
    {
        if (m_tls) {
            m_tls->disconnect(this);
            m_tls->abort();
            m_tls->deleteLater();
            m_tls = nullptr;
        }
        m_up = false;
        m_timer.stop();
        m_drain.stop();
        m_pending.clear();
        m_queued = m_heard = 0;
    }

    void line(const QJsonObject &v)
    {
        if (!m_up || !m_tls) return;   // (the service sends it again once up)
        const QByteArray msg = v.value(QLatin1String("msg")).toString().toUtf8();
        const qint64 n = v.value(QLatin1String("n")).toInteger(-1);
        if (msg.isEmpty() || msg.size() > kMostLine || !msg.startsWith('<') || n < 0) return;
        const QByteArray framed = QByteArray::number(msg.size()) + ' ' + msg;
        m_queued += framed.size();
        m_pending.append({n, m_queued});
        m_tls->write(framed);
        if (!m_drain.isActive()) m_drain.start();
    }

    QSocketNotifier *m_listen = nullptr, *m_read = nullptr;
    int m_feed = -1;
    QString m_host, m_worst;
    int m_port = 0;
    QList<QHostAddress> m_addresses;
    int m_next = 0;
    QSslSocket *m_tls = nullptr;
    QTimer m_timer, m_drain;
    bool m_up = false;
    // Each line's number and where it ends in the lines' bytes given to TLS, to say it's sent
    QList<QPair<qint64, qint64>> m_pending;
    qint64 m_queued = 0, m_heard = 0;
};
}   // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    // Only as systemd starts it: one listening socket, for this process
    const char *fds = std::getenv("LISTEN_FDS"), *pid = std::getenv("LISTEN_PID");
    if (!fds || !pid || std::strcmp(fds, "1") != 0 || std::atol(pid) != long(getpid())) {
        std::fputs("zirah-remote-logsend: started by zirah-remote-logsend.socket only\n", stderr);
        return 2;
    }
    if (!QSslSocket::supportsSsl()) {
        std::fputs("zirah-remote-logsend: Qt has no TLS here\n", stderr);
        return 1;
    }
    Sender s;
    return app.exec();
}
