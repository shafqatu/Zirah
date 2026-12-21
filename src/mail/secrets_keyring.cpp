// The keyring side of SecretStore: Zirah's keyring over its control socket
// ($XDG_RUNTIME_DIR/zirah-keyring/control; the frames and the ops 'P', 'G'
// and 'D' are in src/keyring/control.h), not the session bus: Mail's
// AppArmor profile keeps it off the bus, because on Zirah's kernel AppArmor
// can't limit what an app says there.
//
// The keyring names Mail by its executable (the kernel tells it which
// program is at the other end) and applies its usual rules: Mail reads what
// it saved; the person is asked when the keyring is locked. The attributes
// are the ones libsecret used (xdg:schema org.zirah.Mail, account, key), so
// passwords Mail kept before are found as they are.
#include "secrets.h"

#include <QByteArray>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutex>
#include <QObject>

#include <cerrno>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <chrono>

// The same code keeps the calendar service's passwords (src/pim), under its own name
#ifndef ZIRAH_SECRETS_SCHEMA
#define ZIRAH_SECRETS_SCHEMA "org.zirah.Mail"
#define ZIRAH_SECRETS_LABEL "Zirah Mail: "
#endif

namespace mail
{
namespace
{
constexpr int kReplyMs = 10 * 60 * 1000;   // the person may be asked (the keyring locked, or a prompt queued)
constexpr int kMaxReply = 64 * 1024;

void wipe(QByteArray &b)
{
    if (!b.isEmpty()) {
        volatile char *p = b.data();
        for (qsizetype i = 0; i < b.size(); ++i) p[i] = 0;
    }
    b.clear();
}

QByteArray attributes(const QString &account, const QString &key = QString())
{
    QJsonObject o{{"xdg:schema", ZIRAH_SECRETS_SCHEMA}, {"account", account}};
    if (!key.isEmpty()) o.insert("key", key);
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

void putBe32(QByteArray &out, quint32 v)
{
    out.append(char(v >> 24)).append(char(v >> 16)).append(char(v >> 8)).append(char(v));
}

qint64 nowMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// One request on its own connection; the reply's code, or -1 when nothing answered
int request(char op, QList<QByteArray> fields, QByteArray *text = nullptr)
{
    QByteArray frame("FKR1");
    frame.append(op);
    frame.append(char(fields.size()));
    for (QByteArray &f : fields) {
        putBe32(frame, quint32(f.size()));
        frame.append(f);
        wipe(f);
    }
    const QByteArray path = QFile::encodeName(keyringSocketPath());
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= qsizetype(sizeof addr.sun_path)) return -1;
    std::memcpy(addr.sun_path, path.constData(), size_t(path.size()));
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return -1;
    int code = -1;
    if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) == 0) {
        const char *p = frame.constData();
        size_t left = size_t(frame.size());
        while (left) {
            const ssize_t n = ::send(fd, p, left, MSG_NOSIGNAL);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            p += n;
            left -= size_t(n);
        }
        QByteArray reply;
        const qint64 until = nowMs() + kReplyMs;
        while (left == 0) {
            if (reply.size() >= 5) {
                const auto *b = reinterpret_cast<const unsigned char *>(reply.constData());
                const quint32 len = (quint32(b[1]) << 24) | (quint32(b[2]) << 16) | (quint32(b[3]) << 8) | quint32(b[4]);
                if (len > quint32(kMaxReply)) break;
                if (reply.size() >= 5 + qsizetype(len)) {
                    code = b[0];
                    if (text) *text = reply.mid(5, qsizetype(len));
                    break;
                }
            }
            const qint64 wait = until - nowMs();
            pollfd pfd{fd, POLLIN, 0};
            if (wait <= 0 || ::poll(&pfd, 1, int(wait)) <= 0) break;
            char buf[4096];
            const ssize_t n = ::recv(fd, buf, sizeof buf, 0);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            reply.append(buf, n);
            std::memset(buf, 0, sizeof buf);
        }
        wipe(reply);
    }
    ::close(fd);
    wipe(frame);
    return code;
}

class KeyringSecretStore : public SecretStore
{
  public:
    QString kind() const override { return QStringLiteral("keyring"); }
    QString description() const override
    {
        return QObject::tr("The system keyring, locked with your login.");
    }
    bool write(const QString &account, const QString &key, const QByteArray &secret) override
    {
        QMutexLocker lock(&m_mutex);
        const QByteArray label = (ZIRAH_SECRETS_LABEL + account + " " + key).toUtf8();
        return request('P', {attributes(account, key), label, secret}) == 0;
    }
    QByteArray read(const QString &account, const QString &key) override
    {
        QMutexLocker lock(&m_mutex);
        QByteArray text;
        if (request('G', {attributes(account, key)}, &text) == 0) return text;
        wipe(text);
        return {};
    }
    void removeAccount(const QString &account) override
    {
        QMutexLocker lock(&m_mutex);
        request('D', {attributes(account)});
    }

  private:
    QMutex m_mutex;
};
}

QString keyringSocketPath()
{
    QString dir = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (dir.isEmpty()) dir = QStringLiteral("/run/user/%1").arg(::getuid());
    return dir + QStringLiteral("/zirah-keyring/control");
}

bool keyringAvailable()
{
    // The keyring's socket (systemd holds it from the start of the session
    // and starts the keyring on the first connection)
    struct stat st;
    return ::stat(QFile::encodeName(keyringSocketPath()).constData(), &st) == 0 && S_ISSOCK(st.st_mode);
}

std::unique_ptr<SecretStore> makeKeyringSecretStore() { return std::make_unique<KeyringSecretStore>(); }
}
