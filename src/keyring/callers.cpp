#include "callers.h"

#include "../capture/trust.hpp"
#include "testhooks.h"
#include "browsers.h"   // src/browser-helpers

#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSocketNotifier>
#include <QStandardPaths>

#include <algorithm>
#include <cerrno>
#include <iterator>
#include <csignal>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifndef SO_PEERPIDFD
#define SO_PEERPIDFD 77   // Linux 6.5; older C headers lack the name
#endif

namespace keyring
{
namespace
{
// The first word of an Exec= line, without quotes or "env VAR=value".
QString programOf(const QString &exec)
{
    QStringList words;
    QString w;
    bool quoted = false;
    for (QChar c : exec) {
        if (c == '"') { quoted = !quoted; continue; }
        if (c.isSpace() && !quoted) {
            if (!w.isEmpty()) words.append(w);
            w.clear();
            continue;
        }
        w += c;
    }
    if (!w.isEmpty()) words.append(w);
    int i = 0;
    if (!words.isEmpty() && QFileInfo(words.first()).fileName() == "env") {
        ++i;
        while (i < words.size() && (words.at(i).contains('=') || words.at(i).startsWith('-'))) ++i;
    }
    return i < words.size() ? words.at(i) : QString();
}

bool processAlive(int pidfd)
{
#ifdef SYS_pidfd_send_signal
    return ::syscall(SYS_pidfd_send_signal, pidfd, 0, nullptr, 0) == 0;
#else
    Q_UNUSED(pidfd);
    return true;
#endif
}

const QString kStorePrefix = QStringLiteral("flatpak:");

// Where Store apps' entries are: Exec=/usr/bin/flatpak run … <id>, so they
// name the app by its id (X-Flatpak=), never by that program
QStringList storeEntryDirs()
{
    return {QDir::homePath() + QStringLiteral("/.local/share/flatpak/exports/share/applications"),
            QStringLiteral("/var/lib/flatpak/exports/share/applications")};
}

bool isAppId(const QString &id)
{
    static const QRegularExpression re(QStringLiteral("^[A-Za-z_][A-Za-z0-9_-]*(\\.[A-Za-z_][A-Za-z0-9_-]*)+$"));
    return id.size() <= 255 && re.match(id).hasMatch();
}

// /proc/PID/exe as the kernel shows it, without " (deleted)": the file was
// replaced or removed since the process started (`replaced`)
QString shownExe(uint pid, bool *replaced)
{
    *replaced = false;
    if (pid == 0) return {};
    QString exe = QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(pid));
    if (exe.endsWith(QLatin1String(" (deleted)"))) {
        exe.chop(10);
        *replaced = true;
    }
    return exe;
}

bool sameMountNamespace(uint pid)
{
    struct stat ours, theirs;
    const QByteArray ns = "/proc/" + QByteArray::number(pid) + "/ns/mnt";
    return ::stat("/proc/self/ns/mnt", &ours) == 0 && ::stat(ns.constData(), &theirs) == 0 && ours.st_dev == theirs.st_dev
           && ours.st_ino == theirs.st_ino;
}

// A file of the person's (Podman's state), read with care: a plain file they
// own, not through a link, without waiting on a pipe, up to a limit
QByteArray readOwnFile(const QString &path, qint64 max)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) return {};
    struct stat st;
    QByteArray data;
    if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_uid == ::getuid() && st.st_size <= max) {
        data.resize(qsizetype(st.st_size));
        qsizetype got = 0;
        while (got < data.size()) {
            const ssize_t n = ::read(fd, data.data() + got, size_t(data.size() - got));
            if (n > 0) got += n;
            else if (n < 0 && errno == EINTR) continue;
            else break;
        }
        data.truncate(got);
    }
    ::close(fd);
    return data;
}

// The conmon programs Podman starts (Debian's, and Podman's own place)
const char *const kConmons[] = {"/usr/bin/conmon", "/usr/libexec/podman/conmon"};

const QString kBoxPrefix = QStringLiteral("box:"), kContainerPrefix = QStringLiteral("container:");

// The shell and the lock screen run setgid (their own groups), which makes
// them non-dumpable: their /proc/PID/exe is closed to this process. They're
// told by the group the kernel gave them instead, and keep the identity
// their path gave them before, so what they saved stays theirs.
QString protectedProgram(uint pid, int pidfd)
{
    using zirah_trust::protected_program;
    if (zirah_trust::is_protected(pid_t(pid), pidfd, protected_program::shell, ::getuid())) return QStringLiteral("/usr/bin/zirah-shell");
    if (zirah_trust::is_protected(pid_t(pid), pidfd, protected_program::lock, ::getuid())) return QStringLiteral("/usr/bin/zirah-lock");
    return {};
}
}

// ---- Zirah Store (Flatpak) apps ----------------------------------------------------------------------------
// bubblewrap gives each app its own /.flatpak-info, whose [Application] name=
// is the app's id; flatpak binds the same file into the sandbox of the app's
// D-Bus proxy (xdg-dbus-proxy), which is who the bus names for an app that
// hasn't the whole session bus. So the file is what tells Store apps apart,
// and it's required: a program outside any sandbox can name its own systemd
// scope app-flatpak-<id>-<n>.scope, so the scope proves nothing on its own;
// when it's there too it must name the same app. An app inside can't make a
// root of its own with another file there (Flatpak's seccomp filter refuses
// new namespaces and mounts); a program outside could do anything the user
// can anyway (see callers.h), `flatpak run` an app's own command included.
QString CallerResolver::flatpakInfoApp(const QByteArray &info)
{
    bool inApp = false;
    for (const QByteArray &raw : info.split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.startsWith('[')) {
            inApp = line == "[Application]";
            continue;
        }
        if (!inApp || !line.startsWith("name")) continue;
        const qsizetype eq = line.indexOf('=');
        if (eq < 0 || line.left(eq).trimmed() != "name") continue;
        const QString id = QString::fromUtf8(line.mid(eq + 1).trimmed());
        return isAppId(id) ? id : QString();
    }
    return {};
}

QString CallerResolver::flatpakScopeApp(const QByteArray &cgroup)
{
    static const QRegularExpression scopeRe(QStringLiteral("/app-flatpak-([A-Za-z0-9_.-]+)-[0-9]+\\.scope(/|$)"),
                                            QRegularExpression::MultilineOption);
    const QRegularExpressionMatch m = scopeRe.match(QString::fromUtf8(cgroup));
    return m.hasMatch() ? m.captured(1) : QString();
}

CallerResolver::Sandbox CallerResolver::flatpakAppOf(uint pid, QString *app)
{
    app->clear();
    if (pid == 0) return Sandbox::Unknown;
    // The process's own root: only an ordinary file, not through a symlink,
    // opened without waiting (a FIFO would) and read up to a limit
    constexpr qsizetype kMax = 16 * 1024;
    const QByteArray path = "/proc/" + QByteArray::number(pid) + "/root/.flatpak-info";
    const int fd = ::open(path.constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) return errno == ENOENT ? Sandbox::None : Sandbox::Unknown;
    QByteArray info;
    struct stat st;
    bool ok = ::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size <= kMax;
    if (ok) {
        info.resize(kMax + 1);
        qsizetype got = 0;
        while (got < info.size()) {
            const ssize_t n = ::read(fd, info.data() + got, size_t(info.size() - got));
            if (n > 0) got += n;
            else if (n < 0 && errno == EINTR) continue;
            else break;
        }
        info.truncate(got);
        ok = got <= kMax;
    }
    ::close(fd);
    const QString id = ok ? flatpakInfoApp(info) : QString();
    if (id.isEmpty()) return Sandbox::Unknown;
    QFile cgroup(QStringLiteral("/proc/%1/cgroup").arg(pid));
    const QString scope = cgroup.open(QIODevice::ReadOnly) ? flatpakScopeApp(cgroup.read(8192)) : QString();
    if (!scope.isEmpty() && scope != id) return Sandbox::Unknown;
    *app = id;
    return Sandbox::App;
}

// ---- Zirah's own programs ------------------------------------------------------------------------------------
bool CallerResolver::isZirahPath(const QString &exe)
{
    // The kernel's paths are clean already; an item's stored creator is held to the same
    if (exe.isEmpty() || !exe.startsWith(u'/') || QDir::cleanPath(exe) != exe) return false;
    static const QString bin = QStringLiteral("/usr/bin/zirah-"), libexec = QStringLiteral("/usr/libexec/zirah/");
    if (exe.startsWith(bin)) return exe.size() > bin.size() && exe.indexOf(u'/', bin.size()) < 0;
    if (exe.startsWith(libexec)) return exe.size() > libexec.size();
    if (keyringTestMode()) {
        const QString dir = qEnvironmentVariable("ZIRAH_KEYRING_TEST_ZIRAH_DIR");
        if (dir.startsWith(u'/')) {
            const QString prefix = QDir::cleanPath(dir) + u'/';
            return exe.startsWith(prefix) && exe.size() > prefix.size();
        }
    }
    return false;
}

bool CallerResolver::isZirahProgram(uint pid, const QString &exe)
{
    if (pid == 0 || !isZirahPath(exe)) return false;
    // Installed by the system: a file of root's, in a folder of root's, that only
    // root may change (a test build's stand-in folder is the tester's own)
    auto rootOnly = [](const QByteArray &path, bool file) {
        struct stat st;
        if (::stat(path.constData(), &st) != 0) return false;
        if (file ? !S_ISREG(st.st_mode) : !S_ISDIR(st.st_mode)) return false;
        if (st.st_mode & (S_IWGRP | S_IWOTH)) return false;
        return st.st_uid == 0 || (keyringTestMode() && st.st_uid == ::getuid());
    };
    const QByteArray path = QFile::encodeName(exe);
    if (!rootOnly(path, true) || !rootOnly(QFile::encodeName(QFileInfo(exe).path()), false)) return false;
    // That very file, run as it was built (as the compositor's gate checks its programs)
    return zirah_trust::runs(pid_t(pid), path.constData()) && zirah_trust::distrust(pid_t(pid), path.toStdString()).empty();
}

QString CallerResolver::exeOf(uint pid)
{
    bool replaced = false;
    return shownExe(pid, &replaced);
}

// ---- the program file a caller runs ---------------------------------------------------------------------------
bool CallerResolver::runsProgramAt(uint pid, const QString &path, bool replaced)
{
    // The kernel's paths are clean; anything else (a name of the kernel's own: "/memfd:…") is nobody's
    if (pid == 0 || !path.startsWith(u'/') || QDir::cleanPath(path) != path) return false;
    if (!replaced) return zirah_trust::runs(pid_t(pid), QFile::encodeName(path).constData());
    const QByteArray dir = QFile::encodeName(QFileInfo(path).path());
    struct stat st;
    return sameMountNamespace(pid) && ::stat(dir.constData(), &st) == 0 && S_ISDIR(st.st_mode) && ::access(dir.constData(), W_OK) == 0;
}

QString CallerResolver::programAt(uint pid, QString *shown, bool *replaced)
{
    bool deleted = false;
    const QString exe = shownExe(pid, &deleted);
    if (shown) *shown = exe;
    if (replaced) *replaced = deleted;
    if (runsProgramAt(pid, exe, deleted)) return exe;
    // From an earlier merge of /usr (callers.h). A path under /usr already,
    // or one runs() can't match there, names nobody.
    if (!deleted && exe.startsWith(u'/') && !exe.startsWith(QLatin1String("/usr/"))) {
        const QString usr = QStringLiteral("/usr") + exe;
        if (runsProgramAt(pid, usr)) return usr;
    }
    return {};
}

void CallerResolver::followSystemMerges(QObject *parent)
{
    // The mount table signals a change as POLLPRI (proc_namespace.c)
    const int fd = ::open("/proc/self/mountinfo", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return;
    auto *changes = new QSocketNotifier(qintptr(fd), QSocketNotifier::Exception, parent);
    QObject::connect(changes, &QSocketNotifier::activated, changes, [] { zirah_trust::pin_system_layers(); });
    QObject::connect(changes, &QObject::destroyed, [fd] { ::close(fd); });
}

// ---- programs in Podman containers -----------------------------------------------------------------------------
QString CallerResolver::conmonContainer(const QStringList &args, QString *bundle)
{
    // Podman's names: a letter or digit, then letters, digits, _ . -
    static const QRegularExpression nameRe(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.-]{0,127}$"));
    QString name;
    bundle->clear();
    for (qsizetype i = 1; i < args.size(); ++i) {
        const QString &a = args.at(i);
        auto value = [&](const char *shortName, const char *longName, QString *out) {
            const QString l = QString::fromLatin1(longName);
            if ((a == QLatin1String(shortName) || a == l) && i + 1 < args.size()) {
                *out = args.at(++i);
                return true;
            }
            if (a.startsWith(l + u'=')) {
                *out = a.mid(l.size() + 1);
                return true;
            }
            return false;
        };
        // conmon's own options come first (its exit command's arguments after them)
        QString v;
        if (value("-n", "--name", &v)) {
            if (name.isEmpty()) name = v;
        } else if (value("-b", "--bundle", &v)) {
            if (bundle->isEmpty()) *bundle = v;
        }
    }
    return nameRe.match(name).hasMatch() ? name : QString();
}

QString CallerResolver::containerOf(uint pid, bool *box)
{
    *box = false;
    uint p = pid;
    for (int depth = 0; depth < 32; ++depth) {
        p = parentOf(p);
        if (p <= 1) return {};
        QString shown;
        bool replaced = false;
        const QString exe = programAt(p, &shown, &replaced);
        auto conmon = [](const QString &path) {
            return std::any_of(std::begin(kConmons), std::end(kConmons), [&](const char *c) { return path == QLatin1String(c); });
        };
        // (One started before an add-on joined /usr shows "/bin/conmon": programAt)
        if (!conmon(shown) && !conmon(exe)) continue;
        // The system's conmon, or nobody's (a box's own program by that name, a lookalike)
        if (replaced || !conmon(exe)) return {};
        QFile cmdline(QStringLiteral("/proc/%1/cmdline").arg(p));
        if (!cmdline.open(QIODevice::ReadOnly)) return {};
        QStringList args;
        for (const QByteArray &arg : cmdline.read(64 * 1024).split('\0')) args.append(QFile::decodeName(arg));
        QString bundle;
        const QString name = conmonContainer(args, &bundle);
        if (name.isEmpty()) return {};
        // A Lockers box says so in its OCI file: the bundle's (an exec
        // session's bundle is a folder in its container's)
        const QString home = QDir::cleanPath(QDir::homePath()), run = QStringLiteral("/run/user/%1").arg(::getuid());
        const QString dir = QDir::cleanPath(bundle);
        if (dir.startsWith(home + u'/') || dir.startsWith(run + u'/')) {
            for (const QString &d : {dir, QFileInfo(dir).path()}) {
                const QJsonObject spec = QJsonDocument::fromJson(readOwnFile(d + QStringLiteral("/config.json"), 8 << 20)).object();
                if (spec.isEmpty()) continue;
                *box = spec.value(QLatin1String("annotations")).toObject().value(QLatin1String("org.zirah.box")).toString() == QLatin1String("1");
                break;
            }
        }
        return name;
    }
    return {};
}

bool CallerResolver::containerParts(const QString &identity, QString *name, QString *path, bool *box)
{
    *box = identity.startsWith(kBoxPrefix);
    if (!*box && !identity.startsWith(kContainerPrefix)) return false;
    const qsizetype start = *box ? kBoxPrefix.size() : kContainerPrefix.size();
    const qsizetype colon = identity.indexOf(u':', start);
    if (colon <= start || colon + 1 >= identity.size() || identity.at(colon + 1) != u'/') return false;
    *name = identity.mid(start, colon - start);
    *path = identity.mid(colon + 1);
    return true;
}

QString CallerResolver::askedByOther(const Caller &c)
{
    QString name, path;
    bool box = false;
    if (containerParts(c.exe, &name, &path, &box))
        return box ? QObject::tr("Asked by %1 in the Linux box “%2”").arg(path, name)
                   : QObject::tr("Asked by %1 in the container “%2”").arg(path, name);
    if (c.exe.isEmpty() && !c.claims.isEmpty())
        return QObject::tr("Asked by a program Zirah couldn’t identify: it runs as %1, but not the file that is there").arg(c.claims);
    return {};
}

uint CallerResolver::parentOf(uint pid)
{
    QFile f(QStringLiteral("/proc/%1/stat").arg(pid));
    if (!f.open(QIODevice::ReadOnly)) return 0;
    const QByteArray s = f.read(4096);
    // "pid (comm) state ppid …": the name may contain spaces and ")".
    const int close = s.lastIndexOf(')');
    const QList<QByteArray> fields = s.mid(close + 2).split(' ');
    return fields.size() > 1 ? fields.at(1).toUInt() : 0;
}

void CallerResolver::scan()
{
    // Read the .desktop files again at most once a minute (apps get installed).
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (m_scanned && now - m_scanned < 60) return;
    m_scanned = now;
    m_names.clear();
    QStringList dirs = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    const QStringList storeDirs = storeEntryDirs();
    for (const QString &dir : storeDirs)
        if (!dirs.contains(dir)) dirs << dir;
    for (const QString &dir : std::as_const(dirs)) {
        const QDir d(dir);
        const bool store = storeDirs.contains(dir);
        for (const QString &name : d.entryList({"*.desktop"}, QDir::Files)) {
            QFile f(d.filePath(name));
            if (!f.open(QIODevice::ReadOnly)) continue;
            QString appName, exec, tryExec, flatpak;
            bool inEntry = false;
            while (!f.atEnd()) {
                const QString line = QString::fromUtf8(f.readLine(4096)).trimmed();
                if (line.startsWith('[')) { inEntry = line == "[Desktop Entry]"; continue; }
                if (!inEntry) continue;
                if (line.startsWith("Name=") && appName.isEmpty()) appName = line.mid(5);
                else if (line.startsWith("Exec=") && exec.isEmpty()) exec = line.mid(5);
                else if (line.startsWith("TryExec=") && tryExec.isEmpty()) tryExec = line.mid(8);
                else if (line.startsWith("X-Flatpak=") && flatpak.isEmpty()) flatpak = line.mid(10).trimmed();
            }
            if (!flatpak.isEmpty()) {
                // A Store app: named by its id (its own entry first, if it has several)
                const QString key = kStorePrefix + flatpak;
                if (store && isAppId(flatpak) && !appName.isEmpty() && (!m_names.contains(key) || name == flatpak + ".desktop"))
                    m_names.insert(key, appName);
                continue;
            }
            for (const QString &prog : {programOf(exec), tryExec}) {
                if (prog.isEmpty() || appName.isEmpty()) continue;
                const QString path = prog.startsWith('/') ? prog : QStandardPaths::findExecutable(prog);
                const QString canonical = QFileInfo(path).canonicalFilePath();
                if (!canonical.isEmpty() && !m_names.contains(canonical)) m_names.insert(canonical, appName);
            }
        }
    }
    // Travel's window asks through its engine
    const QString travel = m_names.value(QStringLiteral("/usr/bin/zirah-travel"));
    if (!travel.isEmpty()) m_names.insert(QStringLiteral("/usr/libexec/zirah/zirah-travel-engine"), travel);
}

QString CallerResolver::appName(const QString &exe)
{
    if (exe.isEmpty()) return {};
    scan();
    return m_names.value(exe);
}

QString CallerResolver::nameOf(const QString &identity)
{
    if (identity.isEmpty()) return {};
    const QString name = appName(identity);
    if (!name.isEmpty()) return name;
    if (identity.startsWith(kStorePrefix)) return identity.mid(kStorePrefix.size());
    QString box, path;
    bool lockers = false;
    if (containerParts(identity, &box, &path, &lockers)) {
        const QString file = QFileInfo(path).fileName();
        return lockers ? QObject::tr("%1 in the Linux box “%2”").arg(file, box) : QObject::tr("%1 in the container “%2”").arg(file, box);
    }
    const QString file = QFileInfo(identity).fileName();
    // What Store apps saved before each was told apart was saved under their D-Bus proxy (see describe)
    if (file == QLatin1String("xdg-dbus-proxy")) return QObject::tr("a Zirah Store app");
    return file;
}

Caller CallerResolver::resolve(const QString &busName)
{
    Caller c = resolveBus(busName);
    const auto it = m_speakers.constFind(busName);
    // Only for the same bridge (a bus name is never another process's)
    if (it == m_speakers.cend() || c.exe.isEmpty() || c.exe != it->helper) return c;
    if (it->peer.storeApp().isEmpty()) {
        c.exe.clear();
        c.via.clear();
        c.app = QObject::tr("An unknown program");
        return c;
    }
    c.via = QFileInfo(c.exe).fileName();
    c.speaksFor = it->peer.exe;
    c.app = it->peer.app;
    return c;
}

// The bridges that may speak for a browser: only Zirah's own, by program
// (on the sealed, read-only /usr). Test builds can add one with
// ZIRAH_KEYRING_TEST_SPEAKER (testhooks.h).
bool CallerResolver::isSpeaker(const QString &exe)
{
#ifndef ZIRAH_KEYRING_SPEAKERS
#define ZIRAH_KEYRING_SPEAKERS "/usr/libexec/zirah/zirah-passwords-bridge"
#endif
    if (exe.isEmpty()) return false;
    if (QString::fromUtf8(ZIRAH_KEYRING_SPEAKERS).split(u';', Qt::SkipEmptyParts).contains(exe)) return true;
    return keyringTestMode() && qEnvironmentVariable("ZIRAH_KEYRING_TEST_SPEAKER") == exe;
}

bool CallerResolver::speakFor(const QString &busName, int socketFd, QString *why)
{
    const Caller self = resolveBus(busName);
    if (!isSpeaker(self.exe)) {
        *why = QObject::tr("Only Zirah’s browser bridges may speak for another program");
        return false;
    }
    Speaker s{self.exe, resolvePeer(socketFd, busName)};
    // Only for the Chrome-type browsers Zirah's helpers work in (zirah-browser-host lets no other through)
    const QByteArray store = s.peer.storeApp().toUtf8();
    const bool known = !store.isEmpty() && zirah_browser_find(store.constData()) != nullptr;
    if (!known) s.peer = Caller{};
    m_speakers.insert(busName, s);
    if (!known) *why = QObject::tr("The other end of that connection isn’t a browser Zirah Passwords works in");
    return known;
}

Caller CallerResolver::resolveBus(const QString &busName)
{
    Caller c;
    c.busName = busName;
    if (busName.isEmpty() || !m_bus.isConnected()) return c;
    // A pidfd (dbus-daemon 1.15+, dbus-broker) pins the process, so a PID
    // reused by another program after the caller exited can't be mistaken for it.
    QDBusMessage m = QDBusMessage::createMethodCall("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
                                                    "GetConnectionCredentials");
    m.setArguments({busName});
    const QDBusMessage reply = m_bus.call(m, QDBus::Block, 2000);
    int pidfd = -1;
    QDBusUnixFileDescriptor fdHolder;
    if (reply.type() == QDBusMessage::ReplyMessage && !reply.arguments().isEmpty()) {
        const QVariantMap creds = qdbus_cast<QVariantMap>(reply.arguments().constFirst());
        c.pid = creds.value("ProcessID").toUInt();
        if (creds.contains("ProcessFD")) {
            fdHolder = qdbus_cast<QDBusUnixFileDescriptor>(creds.value("ProcessFD"));
            pidfd = fdHolder.isValid() ? fdHolder.fileDescriptor() : -1;
        }
    }
    if (c.pid == 0) c.pid = m_bus.interface()->servicePid(busName).value();
    describe(c, pidfd);
    return c;
}

Caller CallerResolver::resolvePeer(int socketFd, const QString &owner)
{
    Caller c;
    c.busName = owner;
    ucred cred{};
    socklen_t len = sizeof cred;
    if (::getsockopt(socketFd, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || cred.pid <= 0) {
        c.app = QObject::tr("An unknown program");
        return c;
    }
    c.pid = uint(cred.pid);
    // The pidfd first, then the executable, then whether that process still
    // lives: if it does, the PID was still its own when exe was read
    int pidfd = -1;
    len = sizeof pidfd;
    if (::getsockopt(socketFd, SOL_SOCKET, SO_PEERPIDFD, &pidfd, &len) != 0) {
        // The peer is gone (ESRCH): nobody to name. An older kernel
        // (ENOPROTOOPT): the PID alone, as D-Bus without a pidfd.
        if (errno != ENOPROTOOPT && errno != EINVAL) {
            c.app = QObject::tr("An unknown program");
            return c;
        }
        pidfd = -1;
    }
    describe(c, pidfd);
    if (pidfd >= 0) ::close(pidfd);
    return c;
}

void CallerResolver::describe(Caller &c, int pidfd)
{
    // A Store app by its id; a sandbox that can't be named is nobody, whatever its paths say
    QString store, shown;
    bool unchecked = false;
    const Sandbox sandbox = flatpakAppOf(c.pid, &store);
    if (sandbox == Sandbox::App) c.exe = kStorePrefix + store;
    else if (sandbox == Sandbox::None) {
        // The program at a path only if it runs the file there (callers.h);
        // else a box's program, by its box; else nobody
        c.exe = programAt(c.pid, &shown);
        if (c.exe.isEmpty() && shown.startsWith(u'/')) {
            bool box = false;
            const QString container = containerOf(c.pid, &box);
            if (!container.isEmpty()) c.exe = (box ? kBoxPrefix : kContainerPrefix) + container + u':' + shown;
            unchecked = c.exe.isEmpty();
        }
    }
    bool byGroup = false;
    if (c.exe.isEmpty()) {
        c.exe = protectedProgram(c.pid, pidfd);
        byGroup = !c.exe.isEmpty();
    }
    // A D-Bus proxy speaks for whoever is behind it, so its own path names
    // nobody (Flatpak's are named by their app's file, above). Store apps'
    // items from before they were told apart were saved under its path: no
    // program reads those quietly now, each read is asked about.
    if (sandbox == Sandbox::None && QFileInfo(c.exe).fileName() == QLatin1String("xdg-dbus-proxy")) c.exe.clear();
    // One of Zirah's own: the shell and the lock screen by their group (the
    // kernel's word), the others by the file they run and how. Never a
    // browser bridge: it speaks for a browser (speakFor).
    if (!c.exe.isEmpty() && !isSpeaker(c.exe))
        c.zirah = byGroup || (sandbox == Sandbox::None && isZirahProgram(c.pid, c.exe));
    // Checked before this: a process that ended meanwhile (its PID reused) is nobody
    if (pidfd >= 0 && !processAlive(pidfd)) {
        c.exe.clear();
        unchecked = false;
    }
    if (c.exe.isEmpty()) {
        c.zirah = false;
        c.app = QObject::tr("An unknown program");
        // What it showed, for the prompt's small print (never who it is)
        if (unchecked) c.claims = shown;
        return;
    }
    if (!c.storeApp().isEmpty()) {
        c.app = appName(c.exe);
        if (c.app.isEmpty()) c.app = store.section(u'.', -1);
        return;
    }
    QString box, path;
    bool lockers = false;
    if (containerParts(c.exe, &box, &path, &lockers)) {
        c.app = nameOf(c.exe);   // "python3 in the Linux box “dev”"
        return;
    }
    c.app = appName(c.exe);
    if (c.app.isEmpty()) {
        // A helper (Firefox's native-messaging bridge, a script) is named
        // after the app that started it, when one of its parents is an app
        // (that app's file: one in a namespace of its own names nobody).
        uint pid = c.pid;
        for (int depth = 0; depth < 3 && c.app.isEmpty(); ++depth) {
            pid = parentOf(pid);
            if (pid <= 1) break;
            const QString exe = programAt(pid);
            if (exe.endsWith("/systemd") || exe.isEmpty()) break;
            const QString name = appName(exe);
            if (!name.isEmpty()) {
                c.app = name;
                c.via = QFileInfo(c.exe).fileName();
            }
        }
    }
    if (c.app.isEmpty()) c.app = QFileInfo(c.exe).fileName();
}
}
