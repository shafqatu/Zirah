#include "keybox.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace zirah::widgets {

namespace {
constexpr int kReplyMs = 10 * 60 * 1000;   // the person may be asked (the keyring locked)
constexpr int kMaxReply = 16 * 1024;

void putBe32(QByteArray &out, quint32 v)
{
    out.append(char(v >> 24)).append(char(v >> 16)).append(char(v >> 8)).append(char(v));
}

qint64 nowMs()
{
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

// One request on its own connection (as src/mail/secrets_keyring.cpp); the
// reply's code, or -1 when nothing answered
int request(char op, QList<QByteArray> fields, const std::atomic<bool> &quitting, QByteArray *text = nullptr)
{
    QByteArray frame("FKR1");
    frame.append(op);
    frame.append(char(fields.size()));
    for (QByteArray &f : fields) {
        putBe32(frame, quint32(f.size()));
        frame.append(f);
        wipe(f);
    }
    const QByteArray path = QFile::encodeName(KeyBox::socketPath());
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= qsizetype(sizeof addr.sun_path)) {
        wipe(frame);
        return -1;
    }
    std::memcpy(addr.sun_path, path.constData(), size_t(path.size()));
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        wipe(frame);
        return -1;
    }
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
        while (left == 0 && !quitting) {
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
            if (wait <= 0) break;
            const int r = ::poll(&pfd, 1, int(qMin<qint64>(wait, 500)));   // (and look whether the host is quitting)
            if (r < 0 && errno == EINTR) continue;
            if (r < 0) break;
            if (r == 0) continue;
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
} // namespace

void wipe(QByteArray &b)
{
    if (!b.isEmpty()) {
        b.detach();
        volatile char *p = b.data();
        for (qsizetype i = 0; i < b.size(); ++i) p[i] = 0;
    }
    b.clear();
}

KeyBox::KeyBox(QObject *parent) : QObject(parent)
{
    m_pool.setMaxThreadCount(1);   // one request at a time, in order
}

KeyBox::~KeyBox()
{
    m_quitting = true;
    m_pool.clear();
    m_pool.waitForDone(2000);
}

QString KeyBox::socketPath()
{
    QString dir = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (dir.isEmpty()) dir = QStringLiteral("/run/user/%1").arg(::getuid());
    return dir + QStringLiteral("/zirah-keyring/control");
}

QByteArray KeyBox::attributes(const QString &widget, const QString &id, const QString &host)
{
    QJsonObject o{{QStringLiteral("xdg:schema"), QStringLiteral("zirah-widget-key")}, {QStringLiteral("widget"), widget}, {QStringLiteral("id"), id}};
    if (!host.isEmpty()) o.insert(QStringLiteral("host"), host);
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

void KeyBox::get(const QString &widget, const QString &id, const QString &host, Got done)
{
    const QByteArray attrs = attributes(widget, id, host);
    QPointer<KeyBox> self(this);
    m_pool.start([this, self, attrs, done] {
        QByteArray text;
        const int code = request('G', {attrs}, m_quitting, &text);
        if (code != 0) wipe(text);
        if (!self) return;
        QMetaObject::invokeMethod(self, [code, text, done]() mutable {
            done(code, text);
            wipe(text);
        }, Qt::QueuedConnection);
        wipe(text);
    });
}

void KeyBox::put(const QString &widget, const QString &id, const QString &host, const QString &label, const QByteArray &key, Done done)
{
    const QByteArray attrs = attributes(widget, id, host);
    const QByteArray name = label.left(300).toUtf8();
    QByteArray secret = key;
    secret.detach();
    QPointer<KeyBox> self(this);
    m_pool.start([this, self, attrs, name, secret, done]() mutable {
        const bool ok = request('P', {attrs, name, secret}, m_quitting) == 0;
        wipe(secret);
        if (self && done) QMetaObject::invokeMethod(self, [ok, done] { done(ok); }, Qt::QueuedConnection);
    });
}

void KeyBox::remove(const QString &widget, const QString &id, const QString &host, Done done)
{
    const QByteArray attrs = attributes(widget, id, host);
    QPointer<KeyBox> self(this);
    m_pool.start([this, self, attrs, done] {
        const int code = request('D', {attrs}, m_quitting);
        if (self && done) QMetaObject::invokeMethod(self, [code, done] { done(code == 0 || code == 4); }, Qt::QueuedConnection);
    });
}

} // namespace zirah::widgets
