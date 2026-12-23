#include "doorsnet.h"
#include "doorsrules.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <csignal>
#include <poll.h>
#include <sched.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace lockers::doors
{
namespace
{
QByteArray readSmall(const QString &path, qint64 most = 4 * 1024 * 1024)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.read(most);
}

bool sameAddress(const QHostAddress &a, const QHostAddress &b)
{
    if (a == b) return true;
    bool okA = false, okB = false;
    const quint32 va = a.toIPv4Address(&okA), vb = b.toIPv4Address(&okB);
    return okA && okB && va == vb;
}

// The child: only system calls (it was forked from a program with threads).
// One message back: an int (0 or an errno, -1: the namespaces) and, with 0, the socket.
[[noreturn]] void dialChild(int userFd, int netFd, int family, const sockaddr_storage *to, socklen_t toLen, int out)
{
    auto say = [out](int code, int fd) {
        int msg = code;
        iovec io{&msg, sizeof msg};
        msghdr m{};
        m.msg_iov = &io;
        m.msg_iovlen = 1;
        alignas(cmsghdr) char ctrl[CMSG_SPACE(sizeof(int))] = {};
        if (fd >= 0) {
            m.msg_control = ctrl;
            m.msg_controllen = sizeof ctrl;
            cmsghdr *c = CMSG_FIRSTHDR(&m);
            c->cmsg_level = SOL_SOCKET;
            c->cmsg_type = SCM_RIGHTS;
            c->cmsg_len = CMSG_LEN(sizeof(int));
            memcpy(CMSG_DATA(c), &fd, sizeof(int));
        }
        (void)!sendmsg(out, &m, MSG_NOSIGNAL);
        _exit(0);
    };
    if (setns(userFd, CLONE_NEWUSER) != 0) say(-1, -1);
    if (setns(netFd, CLONE_NEWNET) != 0) say(-1, -1);
    const int s = socket(family, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (s < 0) say(errno, -1);
    // (the kernel gives connect() up after SO_SNDTIMEO)
    timeval tv{3, 0};
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
    if (connect(s, reinterpret_cast<const sockaddr *>(to), toLen) != 0) say(errno, -1);
    say(0, s);
    _exit(0);
}

void reap(pid_t child)
{
    int status = 0;
    while (child > 0 && waitpid(child, &status, 0) < 0 && errno == EINTR) {}
}

bool sameNamespace(pid_t a, pid_t b, const char *kind)
{
    struct stat x, y;
    const QByteArray pa = "/proc/" + QByteArray::number(a) + "/ns/" + kind, pb = "/proc/" + QByteArray::number(b) + "/ns/" + kind;
    return ::stat(pa.constData(), &x) == 0 && ::stat(pb.constData(), &y) == 0 && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
}
}

bool startDial(pid_t conmonPid, pid_t boxPid, int boxPidFd, const QHostAddress &address, quint16 port, Dial *out)
{
    *out = {};
    sockaddr_storage to{};
    socklen_t toLen = 0;
    int family = AF_INET;
    bool v4 = false;
    const quint32 a4 = address.toIPv4Address(&v4);
    if (v4) {
        auto *s = reinterpret_cast<sockaddr_in *>(&to);
        s->sin_family = AF_INET;
        s->sin_port = htons(port);
        s->sin_addr.s_addr = htonl(a4);
        toLen = sizeof(sockaddr_in);
    } else {
        family = AF_INET6;
        auto *s = reinterpret_cast<sockaddr_in6 *>(&to);
        s->sin6_family = AF_INET6;
        s->sin6_port = htons(port);
        const Q_IPV6ADDR a6 = address.toIPv6Address();
        memcpy(&s->sin6_addr, a6.c, 16);
        toLen = sizeof(sockaddr_in6);
    }
    if (conmonPid <= 1 || boxPid <= 1) return false;
    const int userFd = open(QStringLiteral("/proc/%1/ns/user").arg(conmonPid).toLocal8Bit().constData(), O_RDONLY | O_CLOEXEC);
    const int netFd = open(QStringLiteral("/proc/%1/ns/net").arg(boxPid).toLocal8Bit().constData(), O_RDONLY | O_CLOEXEC);
    // …of the box's own first process still, not another that got its number since: its pidfd says it hasn't ended
    pollfd alive{boxPidFd, POLLIN, 0};
    const bool same = boxPidFd < 0 || poll(&alive, 1, 0) == 0;
    int sv[2] = {-1, -1};
    auto closeAll = [&] {
        for (int fd : {userFd, netFd, sv[1]})
            if (fd >= 0) close(fd);
    };
    if (userFd < 0 || netFd < 0 || !same || socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0) {
        closeAll();
        return false;
    }
    const pid_t child = fork();
    if (child < 0) {
        close(sv[0]);
        closeAll();
        return false;
    }
    if (child == 0) dialChild(userFd, netFd, family, &to, toLen, sv[1]);
    closeAll();
    fcntl(sv[0], F_SETFL, fcntl(sv[0], F_GETFL) | O_NONBLOCK);
    out->fd = sv[0];
    out->child = child;
    return true;
}

int finishDial(Dial &dial, int *error)
{
    *error = -1;
    int code = -1, got = -1;
    iovec io{&code, sizeof code};
    alignas(cmsghdr) char ctrl[CMSG_SPACE(sizeof(int))] = {};
    msghdr m{};
    m.msg_iov = &io;
    m.msg_iovlen = 1;
    m.msg_control = ctrl;
    m.msg_controllen = sizeof ctrl;
    if (recvmsg(dial.fd, &m, MSG_CMSG_CLOEXEC) == ssize_t(sizeof code)) {
        for (cmsghdr *c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) memcpy(&got, CMSG_DATA(c), sizeof(int));
        *error = code;
        if (code == 0 && got < 0) *error = EIO;
        if (code != 0 && got >= 0) {
            close(got);
            got = -1;
        }
    }
    close(dial.fd);
    reap(dial.child);
    dial = {};
    return got;
}

void abortDial(Dial &dial)
{
    if (dial.child > 0) kill(dial.child, SIGKILL);
    if (dial.fd >= 0) close(dial.fd);
    reap(dial.child);
    dial = {};
}

bool listensInBox(pid_t boxPid, quint16 port, bool *known)
{
    *known = false;
    bool any = false;
    for (const char *which : {"tcp", "tcp6"}) {
        const QByteArray text = readSmall(QStringLiteral("/proc/%1/net/%2").arg(boxPid).arg(QLatin1String(which)));
        if (text.isEmpty()) continue;
        *known = true;
        for (const TcpEntry &e : parseProcNetTcp(text))
            if (e.state == kTcpListen && e.localPort == port) any = true;
    }
    return any;
}

bool ownPeer(const QHostAddress &peer, quint16 peerPort, const QHostAddress &local, quint16 localPort, QString *why)
{
    const TcpEntry *found = nullptr;
    QList<TcpEntry> all;
    for (const char *which : {"tcp", "tcp6"}) all += parseProcNetTcp(readSmall(QStringLiteral("/proc/self/net/%1").arg(QLatin1String(which))));
    for (const TcpEntry &e : all)
        if (e.localPort == peerPort && e.remotePort == localPort && sameAddress(e.local, peer) && sameAddress(e.remote, local)
            && e.state == kTcpEstablished) {
            found = &e;
            break;
        }
    if (!found) {
        *why = QStringLiteral("no such connection in the kernel's table");
        return false;
    }
    if (found->uid != getuid()) {
        *why = QStringLiteral("another account's program (uid %1)").arg(found->uid);
        return false;
    }
    // Who holds its socket: one of the person's programs we can see, and not a
    // box's helper that passes its traffic to this computer's localhost (its
    // sockets are the person's too). Nobody seen: refused, as it can't be told.
    const QByteArray want = "socket:[" + QByteArray::number(found->inode) + "]";
    static const QStringList helpers{"pasta", "passt", "pasta.avx2", "passt.avx2", "slirp4netns", "rootlessport", "rootlessport-child", "conmon"};
    for (const QString &pid : QDir(QStringLiteral("/proc")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        if (pid.isEmpty() || !pid.at(0).isDigit()) continue;
        const QString fdDir = QStringLiteral("/proc/%1/fd").arg(pid);
        bool holds = false;
        for (const QString &fd : QDir(fdDir).entryList(QDir::System | QDir::NoDotAndDotDot)) {
            char target[64];
            const ssize_t n = readlink(QString(fdDir + u'/' + fd).toLocal8Bit().constData(), target, sizeof target - 1);
            if (n > 0 && QByteArray(target, int(n)) == want) {
                holds = true;
                break;
            }
        }
        if (!holds) continue;
        const QString exe = QFileInfo(QFileInfo(QStringLiteral("/proc/%1/exe").arg(pid)).symLinkTarget()).fileName().section(u' ', 0, 0);
        const QString comm = processName(pid_t(pid.toInt()));
        if (exe.isEmpty() || helpers.contains(exe) || helpers.contains(comm)) {
            *why = exe.isEmpty() ? QStringLiteral("a program whose name can't be read (%1)").arg(comm)
                                 : QStringLiteral("a box's network helper (%1)").arg(exe);
            return false;
        }
        return true;
    }
    *why = QStringLiteral("no program of the person's holds it");
    return false;
}

bool listensHere(quint16 port)
{
    for (const char *which : {"tcp", "tcp6"})
        for (const TcpEntry &e : parseProcNetTcp(readSmall(QStringLiteral("/proc/self/net/%1").arg(QLatin1String(which)))))
            if (e.state == kTcpListen && e.localPort == port) return true;
    return false;
}

bool sameBox(pid_t pid, pid_t boxPid)
{
    if (pid <= 1 || boxPid <= 1) return false;
    return sameNamespace(pid, boxPid, "mnt") && sameNamespace(pid, boxPid, "pid");
}

QString processName(pid_t pid)
{
    QString name = QString::fromUtf8(readSmall(QStringLiteral("/proc/%1/comm").arg(pid), 64)).trimmed();
    QString out;
    for (const QChar ch : name)
        if (ch.isLetterOrNumber() || ch == u'-' || ch == u'_' || ch == u'.' || ch == u' ') out += ch;
    return out.left(32);
}

static pid_t parentPid(pid_t pid)
{
    // /proc/PID/stat: "pid (comm) state ppid …", the name may hold spaces and brackets
    const QByteArray stat = readSmall(QStringLiteral("/proc/%1/stat").arg(pid), 512);
    const qsizetype close = stat.lastIndexOf(')');
    if (close < 0) return 0;
    const QList<QByteArray> rest = stat.mid(close + 2).split(' ');
    return rest.size() > 1 ? pid_t(rest.at(1).toInt()) : 0;
}

QString appName(pid_t pid, pid_t boxPid)
{
    static const QStringList go{QStringLiteral("xdg-open"), QStringLiteral("sh"), QStringLiteral("dash"), QStringLiteral("bash"),
                                QStringLiteral("zsh"), QStringLiteral("env"), QStringLiteral("sensible-browse"),
                                QStringLiteral("x-www-browser"), QStringLiteral("www-browser")};
    QString name = processName(pid);
    for (int i = 0; i < 3 && go.contains(name); ++i) {
        const pid_t up = parentPid(pid);
        if (up <= 1 || !sameBox(up, boxPid)) break;
        const QString above = processName(up);
        if (above.isEmpty()) break;
        pid = up;
        name = above;
    }
    return name;
}

pid_t peerPid(int fd)
{
    ucred cred{};
    socklen_t len = sizeof cred;
    if (getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) return 0;
    return cred.pid;
}
}
