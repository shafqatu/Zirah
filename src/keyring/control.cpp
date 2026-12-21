#include "control.h"

#include "broker.h"
#include "collection.h"
#include "testhooks.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSocketNotifier>
#include <QTimer>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace keyring
{
namespace
{
constexpr int kMaxFrame = 16 * 1024;
constexpr char kMagic[] = "FKR1";

quint32 be32(const unsigned char *p) { return (quint32(p[0]) << 24) | (quint32(p[1]) << 16) | (quint32(p[2]) << 8) | quint32(p[3]); }
void putBe32(unsigned char *p, quint32 v)
{
    p[0] = uchar(v >> 24);
    p[1] = uchar(v >> 16);
    p[2] = uchar(v >> 8);
    p[3] = uchar(v);
}

bool writeAll(int fd, const void *data, size_t size)
{
    const char *p = static_cast<const char *>(data);
    while (size) {
        const ssize_t n = ::send(fd, p, size, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) {
            pollfd pfd{fd, POLLOUT, 0};
            ::poll(&pfd, 1, 1000);
            continue;
        }
        if (n <= 0) return false;
        p += n;
        size -= size_t(n);
    }
    return true;
}

// A program's own secrets: limits on what a request may carry
constexpr int kMaxAttributes = 32;
constexpr qsizetype kMaxName = 256, kMaxValue = 1024, kMaxLabel = 1024;
constexpr size_t kMaxSecret = 8192;

using Attributes = QMap<QString, QString>;

// A JSON object of 1 to 32 strings, within the limits; false for anything else
bool parseAttributes(const SecureBytes &field, Attributes *out)
{
    QJsonParseError error{};
    const QJsonDocument doc = QJsonDocument::fromJson(QByteArray(field.chars(), qsizetype(field.size())), &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) return false;
    const QJsonObject o = doc.object();
    if (o.isEmpty() || o.size() > kMaxAttributes) return false;
    for (auto it = o.begin(); it != o.end(); ++it) {
        if (!it.value().isString()) return false;
        const QString value = it.value().toString();
        if (it.key().isEmpty() || it.key().toUtf8().size() > kMaxName || value.toUtf8().size() > kMaxValue) return false;
        out->insert(it.key(), value);
    }
    return true;
}

QJsonObject toJson(const Attributes &m)
{
    QJsonObject o;
    for (auto it = m.cbegin(); it != m.cend(); ++it) o.insert(it.key(), it.value());
    return o;
}

Attributes toAttributes(const QJsonObject &o)
{
    Attributes m;
    for (auto it = o.begin(); it != o.end(); ++it) m.insert(it.key(), it.value().toString());
    return m;
}

// Every wanted attribute there, with that value (as the Secret Service's SearchItems)
bool matches(const QJsonObject &have, const Attributes &want)
{
    for (auto it = want.cbegin(); it != want.cend(); ++it)
        if (!have.contains(it.key()) || have.value(it.key()).toString() != it.value()) return false;
    return true;
}

// Who the control socket answers: this user (a test build may name another uid, to see a stranger refused)
uid_t peerUid()
{
    if (keyringTestMode() && qEnvironmentVariableIsSet("ZIRAH_KEYRING_TEST_PEER_UID"))
        return uid_t(qEnvironmentVariableIntValue("ZIRAH_KEYRING_TEST_PEER_UID"));
    return ::getuid();
}

bool fillAddress(const QString &path, sockaddr_un *addr)
{
    const QByteArray p = QFile::encodeName(path);
    if (p.size() >= qsizetype(sizeof addr->sun_path)) return false;
    std::memset(addr, 0, sizeof *addr);
    addr->sun_family = AF_UNIX;
    std::memcpy(addr->sun_path, p.constData(), size_t(p.size()));
    return true;
}
}

QString controlSocketPath(const QString &runtimeDir)
{
    QString dir = runtimeDir.isEmpty() ? qEnvironmentVariable("XDG_RUNTIME_DIR") : runtimeDir;
    if (dir.isEmpty()) dir = QStringLiteral("/run/user/%1").arg(::getuid());
    return dir + "/zirah-keyring/control";
}

ControlServer::ControlServer(Broker &broker, StatusFn status, QObject *parent)
    : QObject(parent), m_broker(broker), m_status(std::move(status)), m_peerUid(peerUid())
{
    // Drop connections that never finish their message (not those waiting
    // for their answer: a prompt may be showing).
    // It runs only while somebody is connected.
    m_sweep.setInterval(5000);
    connect(&m_sweep, &QTimer::timeout, this, [this] {
        if (m_clients.isEmpty()) { m_sweep.stop(); return; }
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        QList<int> stale;
        for (const Client &c : std::as_const(m_clients))
            if (!c.waiting && now - c.since > 10000) stale.append(c.fd);
        for (int fd : stale) drop(fd);
    });
}

ControlServer::~ControlServer()
{
    const QList<int> fds = m_clients.keys();
    for (int fd : fds) drop(fd);
    if (m_listenFd >= 0) ::close(m_listenFd);
    if (m_ownSocket) ::unlink(QFile::encodeName(m_path).constData());
    if (m_testRootFd >= 0) {
        ::close(m_testRootFd);
        ::unlink(QFile::encodeName(m_testRootPath).constData());
    }
}

int ControlServer::bindSocket(const QString &path)
{
    const QString dir = QFileInfo(path).path();
    if (!makePrivateDir(dir)) {
        qWarning("zirah-keyring: can't make %s", qPrintable(dir));
        return -1;
    }
    const QByteArray p = QFile::encodeName(path);
    struct stat st;
    if (::lstat(p.constData(), &st) == 0) {
        if (!S_ISSOCK(st.st_mode) || st.st_uid != ::getuid()) return -1;
        ::unlink(p.constData());   // left over from a daemon that died
    }
    sockaddr_un addr;
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (fd < 0 || !fillAddress(path, &addr)) {
        if (fd >= 0) ::close(fd);
        return -1;
    }
    const mode_t old = ::umask(0177);
    const bool bound = ::bind(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) == 0;
    ::umask(old);
    if (!bound || ::chmod(p.constData(), 0600) != 0 || ::listen(fd, 8) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

bool ControlServer::listen(const QString &path)
{
    m_path = path.isEmpty() ? controlSocketPath() : path;
    // Socket activation: systemd hands the listening socket over as fd 3.
    if (qEnvironmentVariableIntValue("LISTEN_PID") == int(::getpid()) && qEnvironmentVariableIntValue("LISTEN_FDS") >= 1) {
        int accepting = 0, domain = 0;
        socklen_t len = sizeof accepting;
        ::getsockopt(3, SOL_SOCKET, SO_ACCEPTCONN, &accepting, &len);
        len = sizeof domain;
        ::getsockopt(3, SOL_SOCKET, SO_DOMAIN, &domain, &len);
        if (accepting && domain == AF_UNIX) {
            m_listenFd = 3;
            // Not for the prompts we start.
            ::fcntl(3, F_SETFD, FD_CLOEXEC);
            ::fcntl(3, F_SETFL, ::fcntl(3, F_GETFL) | O_NONBLOCK);
        }
        qunsetenv("LISTEN_PID");
        qunsetenv("LISTEN_FDS");
        qunsetenv("LISTEN_FDNAMES");
    }
    if (m_listenFd < 0) {
        m_listenFd = bindSocket(m_path);
        if (m_listenFd < 0) return false;
        m_ownSocket = true;
    }
    m_notifier = new QSocketNotifier(qintptr(m_listenFd), QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, [this] { onAccept(m_listenFd, false); });
    // Tests can't be root: a test build takes this socket's connections as root's
    if (keyringTestMode()) {
        m_testRootPath = QFileInfo(m_path).path() + "/" + QLatin1String(kTestRootSocket);
        m_testRootFd = bindSocket(m_testRootPath);
        if (m_testRootFd >= 0) {
            auto *n = new QSocketNotifier(qintptr(m_testRootFd), QSocketNotifier::Read, this);
            connect(n, &QSocketNotifier::activated, this, [this] { onAccept(m_testRootFd, true); });
        }
    }
    return true;
}

void ControlServer::onAccept(int listenFd, bool testRoot)
{
    const int fd = ::accept4(listenFd, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (fd < 0) return;
    ucred cred{};
    socklen_t len = sizeof cred;
    if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) {
        ::close(fd);
        return;
    }
    // This user's programs, and root: PAM's helper with the connection its
    // module opened before it became the user (see control.h). The user's
    // programs can't crowd PAM out: the limit is theirs.
    const bool root = cred.uid == 0 || (testRoot && cred.uid == m_peerUid);
    if ((cred.uid != m_peerUid && !root) || (!root && m_clients.size() >= 16)) {
        ::close(fd);
        return;
    }
    Client c;
    c.fd = fd;
    c.id = m_nextId++;
    c.since = QDateTime::currentMSecsSinceEpoch();
    c.root = root;
    c.notifier = new QSocketNotifier(qintptr(fd), QSocketNotifier::Read, this);
    connect(c.notifier, &QSocketNotifier::activated, this, [this, fd] { onReadable(fd); });
    m_clients.insert(fd, c);
    if (!m_sweep.isActive()) m_sweep.start();
}

void ControlServer::drop(int fd)
{
    auto it = m_clients.find(fd);
    if (it == m_clients.end()) return;
    it->notifier->setEnabled(false);
    it->notifier->deleteLater();
    wipe(it->buffer);
    ::close(fd);
    const bool waiting = it->waiting;
    const quint64 id = it->id;
    m_clients.erase(it);
    // Gone while its answer was being worked out: its prompts go too
    if (waiting) m_broker.cancelFor(QStringLiteral("control:%1").arg(id));
}

void ControlServer::onReadable(int fd)
{
    auto it = m_clients.find(fd);
    if (it == m_clients.end()) return;
    Client &c = *it;
    char chunk[4096];
    const ssize_t n = ::recv(fd, chunk, sizeof chunk, 0);
    if (n < 0 && (errno == EAGAIN || errno == EINTR)) return;
    // One request per connection: anything more while it's answered, or the
    // other end leaving, ends it
    if (n <= 0 || c.waiting || c.buffer.size() + n > kMaxFrame) {
        std::memset(chunk, 0, sizeof chunk);
        drop(fd);
        return;
    }
    c.buffer.append(chunk, n);
    std::memset(chunk, 0, sizeof chunk);
    // Wait for the whole message; anything malformed ends the connection.
    const auto *b = reinterpret_cast<const unsigned char *>(c.buffer.constData());
    const qsizetype size = c.buffer.size();
    if (size < 6) return;
    if (std::memcmp(b, kMagic, 4) != 0) {
        drop(fd);
        return;
    }
    const char op = char(b[4]);
    // Root's connection is PAM's helper: the hand-offs, nothing else
    if (c.root && op != 'U' && op != 'C' && op != 'K') {
        drop(fd);
        return;
    }
    const int count = b[5];
    qsizetype pos = 6;
    std::vector<SecureBytes> fields;
    for (int i = 0; i < count; ++i) {
        if (pos + 4 > size) return;
        const quint32 len = be32(b + pos);
        pos += 4;
        if (len > quint32(kMaxFrame)) {
            drop(fd);
            return;
        }
        if (pos + qsizetype(len) > size) return;
        fields.emplace_back(b + pos, len);
        pos += len;
    }
    if (op == 'P' || op == 'G' || op == 'D') {
        if (pos != size) {   // bytes after the last field: not a request a client sends
            drop(fd);
            return;
        }
        wipe(c.buffer);
        c.buffer.clear();
        c.waiting = true;
        // May answer (and close) at once, or after a prompt: c isn't used after this
        handleSecrets(c, op, fields);
        return;
    }
    handle(c, op, fields);
    drop(fd);
}

void ControlServer::handle(Client &c, char op, std::vector<SecureBytes> &fields)
{
    int code = 3;
    QByteArray text;
    if (op == 'U' && fields.size() == 1) {
        code = m_broker.handoffUnlock(std::move(fields[0]), c.root);
    } else if (op == 'K' && fields.size() == 1) {
        code = m_broker.handoffKeys(std::move(fields[0]), c.root);
    } else if (op == 'C' && fields.size() == 2) {
        code = m_broker.handoffChange(std::move(fields[0]), std::move(fields[1]), c.root);
    } else if (op == 'S') {
        code = 0;
        text = m_status ? m_status() : QByteArray();
    }
    unsigned char head[5];
    head[0] = uchar(code);
    putBe32(head + 1, quint32(text.size()));
    writeAll(c.fd, head, sizeof head);
    if (!text.isEmpty()) writeAll(c.fd, text.constData(), size_t(text.size()));
}

// ---- a program's own secrets ------------------------------------------------------------------------------
bool ControlServer::handleSecrets(Client &c, char op, std::vector<SecureBytes> &fields)
{
    const quint64 id = c.id;
    Attributes attributes;
    const size_t want = op == 'P' ? 3 : 1;
    if (fields.size() != want || !parseAttributes(fields[0], &attributes)
        || (op == 'P' && (fields[1].size() > size_t(kMaxLabel) || fields[2].size() > kMaxSecret))) {
        reply(id, Malformed);
        return false;
    }
    // Who asks, by the kernel's word, now that the whole request is here
    const Caller caller = m_broker.callers().resolvePeer(c.fd, QStringLiteral("control:%1").arg(id));
    if (op == 'P') {
        const QString label = QString::fromUtf8(fields[1].chars(), qsizetype(fields[1].size()));
        secretStore(id, caller, attributes, label, std::make_shared<SecureBytes>(std::move(fields[2])));
    } else if (op == 'G') {
        secretGet(id, caller, attributes);
    } else {
        secretDelete(id, caller, attributes);
    }
    return true;
}

QStringList ControlServer::matching(const Attributes &attributes) const
{
    QStringList out;
    const Collection *c = m_broker.keyring().collection(Keyring::kLogin);
    if (!c || !c->isMetaOpen()) return out;
    for (const Item &it : c->items)
        if (it.meta.value("deleted").toInteger() == 0 && matches(it.meta.value("attributes").toObject(), attributes)) out.append(it.id);
    return out;
}

bool ControlServer::connected(quint64 id) const
{
    for (const Client &c : m_clients)
        if (c.id == id) return true;
    return false;
}

void ControlServer::reply(quint64 id, int code, const QByteArray &text)
{
    for (auto it = m_clients.begin(); it != m_clients.end(); ++it) {
        if (it->id != id) continue;
        unsigned char head[5];
        head[0] = uchar(code);
        putBe32(head + 1, quint32(text.size()));
        writeAll(it->fd, head, sizeof head);
        if (!text.isEmpty()) writeAll(it->fd, text.constData(), size_t(text.size()));
        it->waiting = false;   // answered: nothing of its to cancel
        drop(it->fd);
        return;
    }
}

void ControlServer::secretStore(quint64 id, const Caller &caller, const Attributes &attributes, const QString &label,
                                std::shared_ptr<SecureBytes> secret)
{
    // As CreateItem with "replace" on the login collection
    m_broker.ensureOpen(caller, [this, id, caller, attributes, label, secret](bool ok) {
        if (!ok) {
            reply(id, NotAllowed);
            return;
        }
        Keyring &k = m_broker.keyring();
        QString iid;
        for (const QString &candidate : matching(attributes)) {
            const Item *it = k.collection(Keyring::kLogin)->item(candidate);
            // Only an item this program could read is replaced; another
            // program's item with the same attributes stays as it was
            if (toAttributes(it->meta.value("attributes").toObject()) == attributes && m_broker.mayRead(caller, Keyring::kLogin, candidate)) {
                iid = candidate;
                break;
            }
        }
        QByteArray value = secret->toByteArray();
        secret->clear();
        bool saved = false;
        if (!iid.isEmpty()) {
            QJsonObject meta = k.collection(Keyring::kLogin)->item(iid)->meta;
            meta.insert("label", label);
            meta.insert("attributes", toJson(attributes));
            meta.insert("contentType", QStringLiteral("text/plain"));
            saved = k.setItemMeta(Keyring::kLogin, iid, meta) && k.setItemSecret(Keyring::kLogin, iid, value);
        } else {
            QJsonObject meta{{"label", label},
                             {"attributes", toJson(attributes)},
                             {"contentType", QStringLiteral("text/plain")},
                             {"allowed", QJsonArray()}};
            Broker::setCreator(meta, caller);
            saved = !k.addItem(Keyring::kLogin, meta, value).isEmpty();
        }
        wipe(value);
        if (!saved) qWarning("zirah-keyring: a secret couldn't be saved: %s", qPrintable(k.lastError()));
        reply(id, saved ? Done : Malformed);
    });
}

void ControlServer::secretGet(quint64 id, const Caller &caller, const Attributes &attributes)
{
    // As libsecret's lookup: search, the first item it may read, else ask about the first match
    m_broker.ensureOpen(caller, [this, id, caller, attributes](bool ok) {
        if (!ok) {
            reply(id, NotAllowed);
            return;
        }
        const QStringList found = matching(attributes);
        if (found.isEmpty()) {
            reply(id, NoMatch);
            return;
        }
        auto send = [this, id, caller](const QString &iid) {
            SecureBytes plain;
            if (!m_broker.keyring().readSecret(Keyring::kLogin, iid, Keyring::kValue, &plain)) {
                reply(id, Malformed);
                return;
            }
            m_broker.consumeOnce(caller, Keyring::kLogin, iid);
            QByteArray text = plain.toByteArray();
            reply(id, Done, text);
            wipe(text);
        };
        for (const QString &iid : found)
            if (m_broker.mayRead(caller, Keyring::kLogin, iid)) {
                send(iid);
                return;
            }
        if (!connected(id)) return;   // gone: nobody to ask for
        const QString first = found.first();
        m_broker.askAccess(caller, Keyring::kLogin, first, [this, id, caller, first, send](bool allowed) {
            if (allowed && m_broker.mayRead(caller, Keyring::kLogin, first)) send(first);
            else reply(id, NotAllowed);
        });
    });
}

void ControlServer::secretDelete(quint64 id, const Caller &caller, const Attributes &attributes)
{
    // As libsecret's clear: every match this program may read; the others asked about one at a time
    m_broker.ensureOpen(caller, [this, id, caller, attributes](bool ok) {
        if (!ok) {
            reply(id, NotAllowed);
            return;
        }
        const QStringList found = matching(attributes);
        if (found.isEmpty()) {
            reply(id, NoMatch);
            return;
        }
        auto removed = std::make_shared<int>(0);
        auto asked = std::make_shared<QStringList>();
        // Holds itself only weakly; each pending answer holds it (as Unlock's asking does)
        auto next = std::make_shared<std::function<void()>>();
        std::weak_ptr<std::function<void()>> weak = next;
        *next = [this, id, caller, found, removed, asked, weak]() {
            Keyring &k = m_broker.keyring();
            for (const QString &iid : found) {
                const Collection *c = k.collection(Keyring::kLogin);
                if (!c || !c->item(iid)) continue;
                if (m_broker.mayRead(caller, Keyring::kLogin, iid)) {
                    if (k.removeItem(Keyring::kLogin, iid)) ++*removed;
                    m_broker.consumeOnce(caller, Keyring::kLogin, iid);
                    continue;
                }
                if (asked->contains(iid)) continue;   // asked already, and not allowed
                asked->append(iid);
                if (!connected(id)) return;   // gone: nobody to ask for
                auto self = weak.lock();
                m_broker.askAccess(caller, Keyring::kLogin, iid, [self](bool) { (*self)(); });
                return;
            }
            reply(id, Done, QByteArray::number(*removed));
        };
        (*next)();
    });
}

int controlRequest(const QString &path, char op, const QList<const SecureBytes *> &fields, int waitMs, int replyMs, QByteArray *text)
{
    sockaddr_un addr;
    if (!fillAddress(path, &addr)) return -1;
    const qint64 deadline = QDateTime::currentMSecsSinceEpoch() + waitMs;
    int fd = -1;
    for (;;) {
        fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
        if (fd < 0) return -1;
        if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) == 0) break;
        ::close(fd);
        fd = -1;
        if (QDateTime::currentMSecsSinceEpoch() >= deadline) return -1;
        ::usleep(200 * 1000);   // the user's service manager may still be starting
    }
    return controlRequestOn(fd, op, fields, replyMs, text);
}

int controlRequestOn(int fd, char op, const QList<const SecureBytes *> &fields, int replyMs, QByteArray *text)
{
    if (fd < 0) return -1;
    size_t total = 6;
    for (const SecureBytes *f : fields) total += 4 + f->size();
    SecureBytes frame(total);
    unsigned char *p = frame.data();
    std::memcpy(p, kMagic, 4);
    p[4] = uchar(op);
    p[5] = uchar(fields.size());
    p += 6;
    for (const SecureBytes *f : fields) {
        putBe32(p, quint32(f->size()));
        if (f->size()) std::memcpy(p + 4, f->data(), f->size());
        p += 4 + f->size();
    }
    if (!writeAll(fd, frame.data(), frame.size())) {
        ::close(fd);
        return -1;
    }
    frame.clear();
    QByteArray reply;
    const qint64 until = QDateTime::currentMSecsSinceEpoch() + replyMs;
    while (reply.size() < 5 || reply.size() < 5 + qsizetype(be32(reinterpret_cast<const unsigned char *>(reply.constData()) + 1))) {
        const qint64 left = until - QDateTime::currentMSecsSinceEpoch();
        pollfd pfd{fd, POLLIN, 0};
        if (left <= 0 || ::poll(&pfd, 1, int(left)) <= 0) break;
        char buf[4096];
        const ssize_t n = ::recv(fd, buf, sizeof buf, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        reply.append(buf, n);
        if (reply.size() > 1024 * 1024) break;
    }
    ::close(fd);
    if (reply.size() < 5) return -1;
    if (text) *text = reply.mid(5);
    return uchar(reply.at(0));
}
}
