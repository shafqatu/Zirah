#include "relay.h"

#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <cerrno>
#include <cstring>
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#ifndef SO_PEERPIDFD
#define SO_PEERPIDFD 77   // Linux 6.5; older C headers lack the name
#endif

namespace zirahopen
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("zirah::Open", s); }

constexpr qsizetype kMaxMessage = 64 * 1024;
const QString kOpener = QStringLiteral("/usr/libexec/zirah-open");

// The sealed apps (src/seal), by program, and their AppArmor profiles
const QHash<QString, QString> &sealedApps()
{
    static const QHash<QString, QString> apps{
        {QStringLiteral("/usr/bin/zirah-reader"), QStringLiteral("zirah-reader")},
        {QStringLiteral("/usr/bin/zirah-mail"), QStringLiteral("zirah-mail")},
        {QStringLiteral("/usr/bin/zirah-pictures"), QStringLiteral("zirah-pictures")},
        {QStringLiteral("/usr/bin/zirah-video"), QStringLiteral("zirah-video")},
        // Zirah Office's editor: a link someone clicked in LibreOffice, after
        // Zirah's "Open this website?" (zirah-office-link, in the editor's walls)
        {QStringLiteral("/usr/libexec/zirah-office-link"), QStringLiteral("zirah-office")},
        {QStringLiteral("/usr/bin/zirah-camera"), QStringLiteral("zirah-camera")},
        // Zirah Scan: its pages handed back to Zirah Reader, links and Files
        {QStringLiteral("/usr/bin/zirah-scan"), QStringLiteral("zirah-scan")},
    };
    return apps;
}

// One message: until a newline (or the end), at most kMaxMessage, waiting at most `ms`
QByteArray readMessage(int fd, int ms)
{
    QByteArray in;
    char buf[4096];
    while (in.size() < kMaxMessage && !in.contains('\n')) {
        pollfd p{fd, POLLIN, 0};
        const int r = ::poll(&p, 1, ms);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) break;
        const ssize_t n = ::read(fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        in.append(buf, n);
    }
    return in.left(in.indexOf('\n') < 0 ? in.size() : in.indexOf('\n'));
}

bool writeAll(int fd, const QByteArray &data)
{
    qsizetype done = 0;
    while (done < data.size()) {
        const ssize_t n = ::send(fd, data.constData() + done, size_t(data.size() - done), MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += n;
    }
    return true;
}

QString exeOf(qint64 pid)
{
    // readlink itself: QFile::symLinkTarget would also look at the program's
    // file, which lies in the app's own mount namespace (AppArmor logs that)
    char buf[4096];
    const QByteArray link = "/proc/" + QByteArray::number(pid) + "/exe";
    const ssize_t n = ::readlink(link.constData(), buf, sizeof buf - 1);
    if (n <= 0) return {};
    const QString exe = QFile::decodeName(QByteArray(buf, n));
    if (exe.endsWith(QLatin1String(" (deleted)"))) return {};   // replaced since: not trusted
    return exe;
}

qint64 parentOf(qint64 pid)
{
    QFile f(QStringLiteral("/proc/%1/status").arg(pid));
    if (!f.open(QIODevice::ReadOnly)) return 0;
    for (const QByteArray &line : f.readAll().split('\n'))
        if (line.startsWith("PPid:")) return line.mid(5).trimmed().toLongLong();
    return 0;
}

// The AppArmor label ("zirah-reader (enforce)"), or "" when AppArmor is off
QString labelOf(qint64 pid)
{
    QFile f(QStringLiteral("/proc/%1/attr/current").arg(pid));
    if (!f.open(QIODevice::ReadOnly)) return QStringLiteral("?");
    return QString::fromUtf8(f.readAll()).trimmed();
}

bool appArmorOn() { return QFileInfo::exists(QStringLiteral("/sys/kernel/security/apparmor/profiles")); }

bool alive(int pidfd)
{
    pollfd p{pidfd, POLLIN, 0};   // a pidfd turns readable when its process ends
    return ::poll(&p, 1, 0) == 0;
}

bool hasProfile(const QString &label, const QString &profile)
{
    return label == profile + QLatin1String(" (enforce)") || label == profile + QLatin1String(" (complain)");
}

// Who is asking: "" (and the app's name in `caller`) or why not
QString checkCaller(int fd, const QString &verb, QString *caller)
{
    const QString refused = tr("Only Zirah's sealed apps ask here.");
    ucred cred{};
    socklen_t len = sizeof cred;
    if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.pid <= 0 || cred.uid != ::getuid()) return refused;
    int pidfd = -1;
    len = sizeof pidfd;
    if (::getsockopt(fd, SOL_SOCKET, SO_PEERPIDFD, &pidfd, &len) != 0 || pidfd < 0) return refused;
    struct Closer
    {
        int fd;
        ~Closer() { ::close(fd); }
    } closer{pidfd};

    const bool apparmor = appArmorOn();
    // The client: zirah-open itself, run inside a sealed app
    if (exeOf(cred.pid) != kOpener) return refused;
    if (apparmor && !hasProfile(labelOf(cred.pid), QStringLiteral("zirah-open"))) return refused;
    *caller = QStringLiteral("zirah-open");
    if (verb != QLatin1String("printers")) {
        // …by one of the sealed apps, under its own profile
        const qint64 parent = parentOf(cred.pid);
        if (parent <= 1) return refused;
        const QString app = exeOf(parent);
        const QString profile = sealedApps().value(app);
        if (profile.isEmpty()) return refused;
        if (apparmor && !hasProfile(labelOf(parent), profile)) return refused;
        // Still the same parent (it didn't end and leave the number to another)
        if (parentOf(cred.pid) != parent) return refused;
        *caller = QFileInfo(app).fileName();
    }
    return alive(pidfd) ? QString() : refused;
}
}

QString relaySocketPath() { return QStringLiteral("/run/user/%1/zirah-open/socket").arg(::getuid()); }

Outcome forward(const QStringList &args, const QString &activationToken)
{
    const Outcome unreachable{3, tr("Zirah's opener can't be reached from here."), {}};
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return unreachable;
    struct Closer
    {
        int fd;
        ~Closer() { ::close(fd); }
    } closer{fd};
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    const QByteArray path = QFile::encodeName(relaySocketPath());
    if (path.size() >= qsizetype(sizeof addr.sun_path)) return unreachable;
    memcpy(addr.sun_path, path.constData(), size_t(path.size()));
    if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof addr) != 0) return unreachable;

    QJsonObject request{{QStringLiteral("args"), QJsonArray::fromStringList(args)}};
    if (!activationToken.isEmpty()) request.insert(QStringLiteral("token"), activationToken);
    if (!writeAll(fd, QJsonDocument(request).toJson(QJsonDocument::Compact) + '\n')) return unreachable;
    ::shutdown(fd, SHUT_WR);
    const QJsonObject answer = QJsonDocument::fromJson(readMessage(fd, 20000)).object();
    if (!answer.contains(QStringLiteral("code"))) return {3, tr("Zirah's opener didn't answer."), {}};
    Outcome o;
    o.code = answer.value(QStringLiteral("code")).toInt(3);
    o.error = answer.value(QStringLiteral("error")).toString().left(300);
    o.out = answer.value(QStringLiteral("out")).toString().left(8192);
    return o;
}

Request receive(int fd)
{
    Request r;
    const QJsonDocument doc = QJsonDocument::fromJson(readMessage(fd, 10000));
    const QJsonArray args = doc.object().value(QStringLiteral("args")).toArray();
    if (!doc.isObject() || args.isEmpty() || args.size() > 6) {
        r.error = tr("That isn't a request Zirah's opener knows.");
        return r;
    }
    for (const QJsonValue &a : args) {
        if (!a.isString() || a.toString().size() > 8192) {
            r.error = tr("That isn't a request Zirah's opener knows.");
            return r;
        }
        r.args << a.toString();
    }
    r.token = doc.object().value(QStringLiteral("token")).toString().left(256);
    const QString verb = r.args.value(r.args.value(0) == QLatin1String("--dry-run") ? 1 : 0);
    r.error = checkCaller(fd, verb, &r.caller);
    return r;
}

void reply(int fd, const Outcome &o)
{
    QJsonObject answer{{QStringLiteral("code"), o.code}};
    if (!o.error.isEmpty()) answer.insert(QStringLiteral("error"), o.error);
    if (!o.out.isEmpty()) answer.insert(QStringLiteral("out"), o.out);
    writeAll(fd, QJsonDocument(answer).toJson(QJsonDocument::Compact) + '\n');
}
}
