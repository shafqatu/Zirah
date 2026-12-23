#include "appcommands.h"
#include "commandsanitize.h"
#include "commandsocket.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QJSEngine>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QTimer>

#include <cerrno>
#include <climits>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <unistd.h>

#ifndef SO_PEERPIDFD
#define SO_PEERPIDFD 77   // Linux 6.5 (the same on arm64 and x86-64)
#endif

namespace
{
AppCommands *s_commands = nullptr;
bool s_anyProgram = false;
constexpr int kWait = 300;      // ms for an answer; the Window part shows meanwhile
constexpr int kMaxPeers = 64;   // sealed apps' connections
constexpr int kMaxAsked = 8;    // questions waiting on one of them

// The process a pidfd stands for, as /proc/self/fdinfo has it: -1 once it has ended
pid_t pidOfPidfd(int pidfd)
{
    QFile f(QStringLiteral("/proc/self/fdinfo/%1").arg(pidfd));
    if (!f.open(QIODevice::ReadOnly)) return -1;
    for (const QByteArray &line : f.readAll().split('\n'))   // (not atEnd(): /proc files have no size)
        if (line.startsWith("Pid:")) return pid_t(line.mid(4).trimmed().toLongLong());
    return -1;
}

// Every user id of the process (real, effective, saved, file system) is this user's
bool thisUsers(pid_t pid)
{
    QFile f(QStringLiteral("/proc/%1/status").arg(pid));
    if (!f.open(QIODevice::ReadOnly)) return false;
    for (const QByteArray &line : f.readAll().split('\n')) {
        if (!line.startsWith("Uid:")) continue;
        const QList<QByteArray> ids = line.mid(4).simplified().split(' ');
        if (ids.size() != 4) return false;
        for (const QByteArray &id : ids)
            if (id.toLongLong() != qint64(::getuid())) return false;
        return true;
    }
    return false;
}

// Someone turned away at the sealed apps' socket: said in the journal, at most every 10 s
void turnedAway(const char *why)
{
    static QElapsedTimer last;
    if (last.isValid() && last.elapsed() < 10000) return;
    last.start();
    qWarning("commands: a connection to the sealed apps' socket was turned away (%s)", why);
}
}

// A sealed app's connection (appcommands.h): its process, held by a pidfd, and what
// was asked on it, in turn (a list's number; 0 for a command)
struct AppCommands::Peer : QObject
{
    QLocalSocket *socket = nullptr;
    pid_t pid = 0;
    int pidfd = -1;
    QList<quint64> pending;
    bool gone = false;
    ~Peer() override
    {
        if (pidfd >= 0) ::close(pidfd);
    }
};

AppCommands::AppCommands(QObject *parent) : QObject(parent) { s_commands = this; }

AppCommands::~AppCommands()
{
    if (s_commands == this) s_commands = nullptr;
}

AppCommands *AppCommands::instance() { return s_commands; }

AppCommands *AppCommands::create(QQmlEngine *, QJSEngine *)
{
    if (!s_commands) new AppCommands(QCoreApplication::instance());
    QJSEngine::setObjectOwnership(s_commands, QJSEngine::CppOwnership);
    return s_commands;
}

void AppCommands::anyProgramForTests(bool any) { s_anyProgram = any; }

bool AppCommands::zirahApp(const QString &appId)
{
    static const QRegularExpression form(QStringLiteral("^org\\.zirah\\.[A-Za-z][A-Za-z0-9]{0,40}$"));
    return form.match(appId).hasMatch() && !appId.startsWith(QLatin1String("org.zirah.Site."));
}

bool AppCommands::zirahProgram(pid_t pid)
{
    if (pid <= 1) return false;
    const QByteArray link = "/proc/" + QByteArray::number(pid) + "/exe";
    char target[PATH_MAX];
    const ssize_t n = ::readlink(link.constData(), target, sizeof target - 1);
    if (n <= 0) return false;
    const QByteArray exe(target, n);
    if (!s_anyProgram) {
        // One of Zirah's programs by its name (no "..", not a file that's been replaced)...
        if (!(exe.startsWith("/usr/bin/zirah-") || exe.startsWith("/usr/libexec/zirah-")) || exe.contains("/.") || exe.contains("//")
            || exe.endsWith(" (deleted)") || exe.indexOf('/', exe.startsWith("/usr/bin/") ? 9 : 13) >= 0)
            return false;
    }
    // ... and that very file here: a box's or another namespace's "/usr/bin/zirah-x" is a different file
    struct stat running{}, here{};
    if (::stat(link.constData(), &running) != 0 || ::stat(exe.constData(), &here) != 0) return false;
    return running.st_dev == here.st_dev && running.st_ino == here.st_ino;
}

bool AppCommands::peerIs(int fd, pid_t pid)
{
    struct ucred cred{};
    socklen_t len = sizeof cred;
    if (fd < 0 || ::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0) return false;
    return cred.pid == pid && cred.uid == ::getuid();
}

QString AppCommands::socketFor(pid_t pid)
{
    if (pid <= 1) return {};
    QString run = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (run.isEmpty()) run = QStringLiteral("/run/user/%1").arg(::getuid());
    // (sealed apps don't listen: they come to the shell, listenForSealed)
    const QString path = run + QStringLiteral("/zirah-commands/%1.sock").arg(pid);
    struct stat st{};
    if (::lstat(QFile::encodeName(path).constData(), &st) == 0 && S_ISSOCK(st.st_mode) && st.st_uid == ::getuid()) return path;
    return {};
}

pid_t AppCommands::callerOf(int fd, int *pidfd)
{
    *pidfd = -1;
    struct ucred cred{};
    socklen_t len = sizeof cred;
    if (fd < 0 || ::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.uid != ::getuid() || cred.pid <= 1) return 0;
    // The process itself, not its number (which another may have once it ends): a
    // kernel without SO_PEERPIDFD (before 6.5) gives no sealed app menus
    int held = -1;
    len = sizeof held;
    if (::getsockopt(fd, SOL_SOCKET, SO_PEERPIDFD, &held, &len) != 0 || held < 0) return 0;
    ::fcntl(held, F_SETFD, FD_CLOEXEC);
    // The pidfd is that number's process; what's read of it under that number is
    // of that process if it's still running afterwards
    if (pidOfPidfd(held) != cred.pid || !thisUsers(cred.pid) || !zirahProgram(cred.pid) || !stillSame(held)) {
        ::close(held);
        return 0;
    }
    *pidfd = held;
    return cred.pid;
}

bool AppCommands::stillSame(int pidfd)
{
    return pidfd >= 0 && ::syscall(SYS_pidfd_send_signal, pidfd, 0, nullptr, 0) == 0;
}

bool AppCommands::listenForSealed()
{
    if (m_sealed) return true;
    // The kernel's answer (in the shell getresgid() is keptgroup.cpp's, which
    // leaves the kept group out): the shell's group is the saved one
    gid_t real = 0, effective = 0, kept = 0;
    if (::syscall(SYS_getresgid, &real, &effective, &kept) != 0 || kept == effective) {
        qInfo("commands: not the protected shell; sealed apps' menus stay in their windows");
        return false;
    }
    const char *folder = zirah::commands::kShellFolder;
    struct stat st{};
    if (::lstat(folder, &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != 0 || st.st_gid != kept || (st.st_mode & 07777) != 01771) {
        qWarning("commands: %s isn't root:zirah-shell 1771; no menus from sealed apps", folder);
        return false;
    }
    const std::string path = zirah::commands::shellSocket(::getuid());
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (path.size() >= sizeof addr.sun_path) return false;
    std::memcpy(addr.sun_path, path.c_str(), path.size());
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    // The group as the file-system one, for this alone and on this thread alone
    // (setfsgid, unlike setresgid, isn't passed to the other threads): the folder
    // lets only it make (and, sticky, only this user remove) this user's socket
    ::syscall(SYS_setfsgid, kept);
    const bool asGroup = gid_t(::syscall(SYS_setfsgid, gid_t(-1))) == kept;
    if (asGroup) ::unlink(path.c_str());   // the last shell's
    const bool bound = asGroup && ::bind(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof addr) == 0;
    const int error = errno;
    ::syscall(SYS_setfsgid, effective);
    if (gid_t(::syscall(SYS_setfsgid, gid_t(-1))) != effective) qFatal("commands: can't put the file-system group back");
    if (!bound) {
        qWarning("commands: can't make %s: %s", path.c_str(), std::strerror(error));
        ::close(fd);
        return false;
    }
    // This user's alone (before anyone could connect: it isn't listening yet)
    if (::chmod(path.c_str(), 0600) != 0 || ::listen(fd, 16) != 0) {
        qWarning("commands: can't listen on %s: %s", path.c_str(), std::strerror(errno));
        ::close(fd);
        return false;
    }
    m_sealed = new QLocalServer(this);
    if (!m_sealed->listen(qintptr(fd))) {
        ::close(fd);
        delete m_sealed;
        m_sealed = nullptr;
        return false;
    }
    connect(m_sealed, &QLocalServer::newConnection, this, &AppCommands::accepted);
    return true;
}

bool AppCommands::listenForSealedAt(const QString &path)
{
    if (m_sealed) return false;
    const QByteArray name = QFile::encodeName(path);
    struct sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if (size_t(name.size()) >= sizeof addr.sun_path) return false;
    std::memcpy(addr.sun_path, name.constData(), size_t(name.size()));
    const int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (fd < 0) return false;
    ::unlink(name.constData());
    if (::bind(fd, reinterpret_cast<const sockaddr *>(&addr), sizeof addr) != 0 || ::chmod(name.constData(), 0600) != 0 || ::listen(fd, 16) != 0) {
        ::close(fd);
        return false;
    }
    m_sealed = new QLocalServer(this);
    if (!m_sealed->listen(qintptr(fd))) {
        ::close(fd);
        delete m_sealed;
        m_sealed = nullptr;
        return false;
    }
    connect(m_sealed, &QLocalServer::newConnection, this, &AppCommands::accepted);
    return true;
}

void AppCommands::accepted()
{
    while (QLocalSocket *s = m_sealed->nextPendingConnection()) {
        int pidfd = -1;
        const pid_t pid = callerOf(int(s->socketDescriptor()), &pidfd);
        if (pid <= 0) {
            turnedAway("not one of Zirah's programs of this user, or gone");
            s->abort();
            s->deleteLater();
            continue;
        }
        // One a process: the new one in the old one's place
        if (Peer *old = m_peers.value(pid)) drop(old);
        if (m_peers.size() >= kMaxPeers) {
            turnedAway("too many");
            ::close(pidfd);
            s->abort();
            s->deleteLater();
            continue;
        }
        auto *p = new Peer;
        p->setParent(this);
        s->setParent(p);
        p->socket = s;
        p->pid = pid;
        p->pidfd = pidfd;
        m_peers.insert(pid, p);
        connect(s, &QLocalSocket::readyRead, p, [this, p] { heard(p); });
        connect(s, &QLocalSocket::disconnected, p, [this, p] { drop(p); });
        connect(s, &QLocalSocket::errorOccurred, p, [this, p] { drop(p); });
        // Its window in front already, asked before it came (the shell started again): asked again
        if (pid == m_pid && m_state == QLatin1String("none") && !m_sample) load(int(m_pid), m_appId);
    }
}

AppCommands::Peer *AppCommands::peerFor(pid_t pid)
{
    Peer *p = m_peers.value(pid);
    if (p && !stillSame(p->pidfd)) {
        drop(p);
        return nullptr;
    }
    return p;
}

void AppCommands::drop(Peer *peer)
{
    if (peer->gone) return;
    peer->gone = true;
    if (m_peers.value(peer->pid) == peer) m_peers.remove(peer->pid);
    peer->socket->disconnect(peer);
    peer->socket->abort();
    peer->deleteLater();
    if (peer->pid == m_pid && m_viaPeer) {
        m_viaPeer = false;
        ++m_asked;   // (no answer of its comes now)
        setState(QStringLiteral("none"));
    }
}

bool AppCommands::ask(Peer *peer, quint64 asked, const QByteArray &line)
{
    if (peer->pending.size() >= kMaxAsked) {
        drop(peer);
        return false;
    }
    peer->pending.append(asked);
    peer->socket->write(line);
    return true;
}

void AppCommands::heard(Peer *peer)
{
    QLocalSocket *s = peer->socket;
    while (!peer->gone && s->canReadLine()) {
        const QByteArray line = s->readLine(zirah::commands::kMaxMessage + 2);
        // Longer than a list may be, or nothing was asked: it's closed
        if (!line.endsWith('\n') || peer->pending.isEmpty()) return drop(peer);
        const quint64 asked = peer->pending.takeFirst();
        if (asked && m_viaPeer && peer->pid == m_pid) answered(asked, line);
    }
    if (!peer->gone && s->bytesAvailable() > zirah::commands::kMaxMessage) drop(peer);
}

void AppCommands::setState(const QString &state)
{
    m_state = state;
    if (state != QLatin1String("ready") && state != QLatin1String("asking")) {
        m_menus.clear();
        m_entries.clear();
        m_runnable.clear();
    }
    emit changed();
}

void AppCommands::sample(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return;
    ++m_asked;
    m_sample = true;
    answered(m_asked, f.read(zirah::commands::kMaxMessage));
    m_runnable.clear();
}

void AppCommands::forget()
{
    if (m_sample) return;
    ++m_asked;
    if (m_socket) m_socket->abort();
    m_pid = 0;
    m_appId.clear();
    m_path.clear();
    m_viaPeer = false;
    setState(QString());
}

void AppCommands::load(int pid, const QString &appId)
{
    if (m_sample) return;
    const quint64 asked = ++m_asked;
    if (m_socket) m_socket->abort();
    const bool same = pid_t(pid) == m_pid && appId == m_appId;
    if (!same) {
        m_menus.clear();
        m_entries.clear();
        m_runnable.clear();
    }
    m_pid = pid;
    m_appId = appId;
    m_path.clear();
    m_viaPeer = false;
    if (!zirahApp(appId) || !zirahProgram(pid)) return setState(QStringLiteral("none"));
    // A sealed app's connection (checked again: that very process, after the read above)
    if (Peer *p = peerFor(pid)) {
        m_viaPeer = true;
        setState(QStringLiteral("asking"));
        if (!ask(p, asked, "{\"get\":true}\n")) return;
        QTimer::singleShot(kWait, this, [this, asked] {
            if (asked != m_asked || m_state != QLatin1String("asking")) return;
            ++m_asked;   // (too late now)
            setState(QStringLiteral("none"));
        });
        return;
    }
    m_path = socketFor(pid);
    if (m_path.isEmpty()) return setState(QStringLiteral("none"));
    setState(QStringLiteral("asking"));

    auto *s = new QLocalSocket(this);
    m_socket = s;
    auto give = [this, s, asked] {
        s->deleteLater();
        if (asked == m_asked && m_state == QLatin1String("asking")) setState(QStringLiteral("none"));
    };
    QTimer::singleShot(kWait, s, [s, give] { s->disconnect(); s->abort(); give(); });
    connect(s, &QLocalSocket::disconnected, s, give);
    connect(s, &QLocalSocket::errorOccurred, s, give);
    connect(s, &QLocalSocket::connected, s, [this, s, pid] {
        if (!peerIs(int(s->socketDescriptor()), pid)) { s->abort(); return; }
        s->write("{\"get\":true}\n");
    });
    connect(s, &QLocalSocket::readyRead, s, [this, s, asked] {
        if (s->bytesAvailable() > zirah::commands::kMaxMessage) { s->abort(); return; }
        if (!s->canReadLine()) return;
        const QByteArray line = s->readLine(zirah::commands::kMaxMessage + 1);
        s->disconnect();   // (closing it isn't "no answer")
        s->abort();
        s->deleteLater();
        answered(asked, line);
    });
    s->connectToServer(m_path);
}

void AppCommands::answered(quint64 asked, const QByteArray &line)
{
    if (asked != m_asked) return;
    QSet<QString> runnable;
    const QJsonObject list = zirah::commands::sanitize(QJsonDocument::fromJson(line).toVariant().toMap(), &runnable);
    // (sanitize drops a menu "window" and its entries; ids like the shell's own go too)
    auto shells = [](const QString &id) {
        return id.startsWith(QLatin1String("window.")) || id.startsWith(QLatin1String("shell.")) || id.startsWith(QLatin1String("site."));
    };
    QVariantList entries;
    for (const QVariant &v : list.value(QLatin1String("entries")).toArray().toVariantList()) {
        QVariantMap e = v.toMap();
        if (shells(e.value(QStringLiteral("id")).toString())) { runnable.remove(e.value(QStringLiteral("id")).toString()); continue; }
        if (e.contains(QStringLiteral("submenu"))) {
            QVariantList sub;
            for (const QVariant &sv : e.value(QStringLiteral("submenu")).toList())
                if (const QString id = sv.toMap().value(QStringLiteral("id")).toString(); shells(id)) runnable.remove(id); else sub << sv;
            e.insert(QStringLiteral("submenu"), sub);
        }
        entries << e;
    }
    m_menus = list.value(QLatin1String("menus")).toArray().toVariantList();
    m_entries = entries;
    m_runnable = runnable;
    setState(m_menus.isEmpty() ? QStringLiteral("none") : QStringLiteral("ready"));
}

bool AppCommands::run(const QString &id)
{
    if (m_state != QLatin1String("ready") || !m_runnable.contains(id) || (m_path.isEmpty() && !m_viaPeer)) return false;
    const pid_t pid = m_pid;
    if (!zirahProgram(pid)) return false;
    const QByteArray request = QJsonDocument(QJsonObject{{QStringLiteral("run"), id}}).toJson(QJsonDocument::Compact) + '\n';
    if (m_viaPeer) {
        Peer *p = peerFor(pid);
        return p && ask(p, 0, request);
    }
    auto *s = new QLocalSocket(this);
    QTimer::singleShot(1000, s, [s] { s->abort(); });
    connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
    connect(s, &QLocalSocket::errorOccurred, s, &QObject::deleteLater);
    connect(s, &QLocalSocket::connected, s, [s, pid, request] {
        if (!peerIs(int(s->socketDescriptor()), pid)) { s->abort(); return; }
        s->write(request);
    });
    connect(s, &QLocalSocket::readyRead, s, [s] { if (s->canReadLine()) s->abort(); });
    s->connectToServer(m_path);
    return true;
}

void AppCommands::dropAt(const QString &menu, qreal x, bool whole)
{
    m_dropMenu = zirah::commands::validId(menu) ? menu : QString();
    m_dropX = x;
    m_dropWhole = whole;
    emit dropChanged();
}

void AppCommands::clearDrop()
{
    if (m_dropMenu.isEmpty() && m_dropX < 0 && !m_dropWhole) return;
    m_dropMenu.clear();
    m_dropX = -1;
    m_dropWhole = false;
    emit dropChanged();
}
