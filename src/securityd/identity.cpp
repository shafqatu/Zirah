// SPDX-License-Identifier: GPL-3.0-or-later
#include "identity.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QRegularExpression>
#include <QStandardPaths>

#include <dirent.h>
#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <sys/statfs.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <algorithm>

// QT_LOGGING_RULES="zirah.securityd.containers.debug=true" shows how
// Podman's helpers were matched to containers
Q_LOGGING_CATEGORY(lcCtr, "zirah.securityd.containers", QtWarningMsg)

namespace {
QString shortened(const QString &s);

// Many of these paths are the person's to choose (their apps folder, a
// process's own root): only an ordinary file is read, and never in a way that
// can wait. A FIFO named like a .desktop file would otherwise stop the whole
// service (firewall questions, USB, every D-Bus call) as it waits for a writer.
QString readText(const QString &path, qint64 max = 1 << 20)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY);
    if (fd < 0) return {};
    struct stat st;
    QByteArray out;
    if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode)) {
        out.resize(qsizetype(std::min<qint64>(max, 1 << 24)));
        qsizetype got = 0;
        while (got < out.size()) {
            const ssize_t n = ::read(fd, out.data() + got, size_t(out.size() - got));
            if (n > 0) got += n;
            else if (n < 0 && errno == EINTR) continue;
            else break;
        }
        out.truncate(got);
    }
    ::close(fd);
    return QString::fromUtf8(out);
}

QString realPath(const QString &path)
{
    const QString r = QFileInfo(path).canonicalFilePath();
    return r.isEmpty() ? path : r;
}

// A small file of a process's (in its own root: /proc/<pid>/root/…), read
// with more care still: not through a link at its last step, a plain file,
// never waiting on a pipe, and whole only: one bigger than max isn't read.
QByteArray readSmallFile(const QString &path, qint64 max)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOCTTY | O_NOFOLLOW);
    if (fd < 0) return {};
    struct stat st{};
    QByteArray out;
    if (::fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size <= max) {
        out.resize(qsizetype(max) + 1);
        qsizetype got = 0;
        while (got < out.size()) {
            const ssize_t n = ::read(fd, out.data() + got, size_t(out.size() - got));
            if (n > 0) got += n;
            else if (n < 0 && errno == EINTR) continue;
            else break;
        }
        // (it grew past what it said its size was: not taken)
        out.truncate(got > max ? 0 : got);
    }
    ::close(fd);
    return out;
}

// Flatpak apps (Zirah Store): bubblewrap gives each sandbox /.flatpak-info,
// whose [Application] name is the app's id, and flatpak runs each in a
// systemd scope named app-flatpak-<app id>-<number>.scope. The file decides:
// any program of the person can start itself in a scope of that name
// (systemd-run --user --scope --unit=…), while the file has to be at the top
// of the process's own root, which takes a sandbox of its own. When the
// scope is there too the two must agree; a sub-sandbox (flatpak-spawn) has
// only the file. "" for anything else.
QString flatpakAppOf(uint pid)
{
    QString infoName;
    bool inApp = false;
    const QString info = QString::fromUtf8(readSmallFile(QStringLiteral("/proc/%1/root/.flatpak-info").arg(pid), 64 << 10));
    for (const QString &raw : info.split(u'\n')) {
        const QString line = raw.trimmed();
        if (line.startsWith(u'[')) { inApp = line == QLatin1String("[Application]"); continue; }
        if (inApp && line.startsWith(QLatin1String("name="))) { infoName = line.mid(5).trimmed(); break; }
    }
    // An app id as Flatpak makes them (it names files looked at below)
    static const QRegularExpression appId(QStringLiteral("^[A-Za-z0-9_-]+(\\.[A-Za-z0-9_-]+)+$"));
    if (infoName.size() > 255 || !appId.match(infoName).hasMatch()) return {};
    static const QRegularExpression scopeRe(QStringLiteral("/app-flatpak-([A-Za-z0-9_.-]+)-[0-9]+\\.scope"));
    const QRegularExpressionMatch m = scopeRe.match(readText(QStringLiteral("/proc/%1/cgroup").arg(pid), 8192));
    if (m.hasMatch() && m.captured(1) != infoName) return {};
    return infoName;
}

// The unit an app was started in by Zirah's launcher (src/common/opener.cpp):
// app-zirah-<desktop id>-<number>.scope. Other launchers use app-<them>-….
QString desktopIdOf(uint pid)
{
    const QString cg = readText(QStringLiteral("/proc/%1/cgroup").arg(pid));
    for (const QString &line : cg.split(u'\n', Qt::SkipEmptyParts)) {
        const QString path = line.section(u':', 2);
        for (const QString &part : path.split(u'/', Qt::SkipEmptyParts)) {
            if (!part.startsWith(QLatin1String("app-")) || !(part.endsWith(QLatin1String(".scope")) || part.endsWith(QLatin1String(".service"))))
                continue;
            QString id = part.mid(4).section(u'.', 0, -2);
            if (id.endsWith(QLatin1String(".desktop"))) id.chop(8);
            static const QRegularExpression tail(QStringLiteral("-[0-9a-f]+$"));
            id.remove(tail);
            if (const QLatin1String pre("zirah-"); id.startsWith(pre)) id = id.mid(pre.size());
            else if (id.contains(u'-')) id = id.section(u'-', 1);   // app-<launcher>-<id>
            if (!id.isEmpty()) return id;
        }
    }
    return {};
}

QHash<QString, QString> environOf(uint pid)
{
    QHash<QString, QString> env;
    QFile f(QStringLiteral("/proc/%1/environ").arg(pid));
    if (!f.open(QIODevice::ReadOnly)) return env;
    // (readAll: a /proc file says its size is 0, and read() with a size can stop short)
    for (const QByteArray &kv : f.readAll().split('\0')) {
        const int eq = kv.indexOf('=');
        if (eq > 0) env.insert(QString::fromUtf8(kv.left(eq)), QString::fromUtf8(kv.mid(eq + 1)));
    }
    return env;
}

// The program a desktop entry starts: Exec's first word after any "env A=B"
QString programOf(const QString &exec)
{
    const QStringList words = exec.split(u' ', Qt::SkipEmptyParts);
    int i = 0;
    if (i < words.size() && (words[i] == QLatin1String("env") || words[i].endsWith(QLatin1String("/env")))) {
        ++i;
        while (i < words.size() && words[i].contains(u'=')) ++i;
    }
    if (i >= words.size()) return {};
    QString prog = words[i];
    if (prog.startsWith(u'"')) prog = exec.section(u'"', 1, 1);
    if (!prog.startsWith(u'/')) prog = QStandardPaths::findExecutable(prog);
    return prog.isEmpty() ? QString() : realPath(prog);
}

// ---- Containers' processes ----

const QString kConmon = QStringLiteral("/usr/bin/conmon");
const QString kRootlessport = QStringLiteral("/usr/libexec/podman/rootlessport");

bool isPasta(const QString &exe)
{
    return exe == QLatin1String("/usr/bin/pasta") || exe == QLatin1String("/usr/bin/pasta.avx2");
}

QStringList cmdlineOf(uint pid)
{
    QFile f(QStringLiteral("/proc/%1/cmdline").arg(pid));
    if (!f.open(QIODevice::ReadOnly)) return {};
    QStringList out;
    for (const QByteArray &a : f.read(64 << 10).split('\0')) out << QString::fromLocal8Bit(a);
    if (!out.isEmpty() && out.last().isEmpty()) out.removeLast();
    return out;
}

// "--netns PATH" or "--netns=PATH"
QString argAfter(const QStringList &args, const QString &name)
{
    for (int i = 0; i < args.size(); ++i) {
        if (args[i] == name && i + 1 < args.size()) return args[i + 1];
        if (args[i].startsWith(name + u'=')) return args[i].mid(name.size() + 1);
    }
    return {};
}

// The network namespace a process is in: /proc/<pid>/ns/net → net:[inode]
quint64 netNsOf(uint pid)
{
    const QString t = QFile::symLinkTarget(QStringLiteral("/proc/%1/ns/net").arg(pid));
    const int open = t.indexOf(u'['), close = t.lastIndexOf(u']');
    return open > 0 && close > open ? t.mid(open + 1, close - open - 1).toULongLong() : 0;
}

// When it started (/proc/<pid>/stat, field 22): with the pid, one process
QString startOf(uint pid)
{
    const QString st = readText(QStringLiteral("/proc/%1/stat").arg(pid), 4096);
    return st.mid(st.lastIndexOf(u')') + 2).section(u' ', 19, 19);
}

// The container a process runs in: Podman puts it in libpod-<id>.scope
QString containerIdOf(uint pid)
{
    static const QRegularExpression scope(QStringLiteral("/libpod-([0-9a-f]{64})\\.scope"));
    const QRegularExpressionMatch m = scope.match(readText(QStringLiteral("/proc/%1/cgroup").arg(pid), 8192));
    return m.hasMatch() ? m.captured(1) : QString();
}

// A file of the person's (Podman's state), read with care: only a plain file
// they own, without following links or waiting on a pipe
QByteArray readOwned(const QString &path, uint uid, qint64 max)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return {};
    struct stat st{};
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || st.st_uid != uid || st.st_size > max) {
        ::close(fd);
        return {};
    }
    QFile f;
    if (!f.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        return {};
    }
    return f.read(max);
}

// A container's OCI file, in its bundle in the person's own storage
QJsonObject ociSpec(const QString &bundle, uint uid)
{
    const QString home = QDir::cleanPath(Identities::homeOf(uid));
    const QString dir = QDir::cleanPath(bundle);
    if (!((home.size() > 1 && dir.startsWith(home + u'/')) || dir.startsWith(QStringLiteral("/run/user/%1/").arg(uid)))) return {};
    return QJsonDocument::fromJson(readOwned(dir + QStringLiteral("/config.json"), uid, 8 << 20)).object();
}

// Who is on the shared networks (compose's and others with names): Podman's
// DNS helper keeps a file per network, a line per container: <id> <ip> … <name>
QHash<QString, QStringList> sharedNetworks(uint uid)
{
    QHash<QString, QStringList> out;   // container id → its networks
    const QDir dir(QStringLiteral("/run/user/%1/containers/networks/aardvark-dns").arg(uid));
    for (const QString &net : dir.entryList(QDir::Files)) {
        if (net.startsWith(u'.') || net.startsWith(QLatin1String("aardvark"))) continue;
        const QList<QByteArray> lines = readOwned(dir.filePath(net), uid, 1 << 20).split('\n');
        for (int i = 1; i < lines.size(); ++i) {   // the first line is the network's own address
            const QString id = QString::fromLatin1(lines[i].simplified().split(' ').value(0));
            if (id.size() == 64) out[id].append(net);
        }
    }
    return out;
}

// Whether a namespace has a network besides loopback (not --network none)
bool onlineNs(uint pid)
{
    const QString dev = readText(QStringLiteral("/proc/%1/net/dev").arg(pid), 64 << 10);
    for (const QString &line : dev.split(u'\n').mid(2)) {
        const QString name = line.section(u':', 0, 0).trimmed();
        if (!name.isEmpty() && name != QLatin1String("lo")) return true;
    }
    return false;
}

// Compose names containers <project>-<service>-<n> (podman-compose with
// "_"): their common start, up to a separator. Podman keeps labels out of
// the OCI file, so the name is what there is.
QString projectOf(const QStringList &names)
{
    static const QRegularExpression numbered(QStringLiteral("[-_][0-9]+$"));
    if (names.size() < 2) return {};
    QString prefix = names.first();
    for (const QString &n : names) {
        if (!numbered.match(n).hasMatch()) return {};
        int i = 0;
        while (i < prefix.size() && i < n.size() && prefix[i] == n[i]) ++i;
        prefix.truncate(i);
    }
    const int cut = qMax(prefix.lastIndexOf(u'-'), prefix.lastIndexOf(u'_'));
    return cut > 0 ? prefix.left(cut) : QString();
}

QString friendlyAppImageName(const QString &file)
{
    QString base = QFileInfo(file).completeBaseName();   // Weather-3.0-x86_64
    static const QRegularExpression version(QStringLiteral("[-_ ]v?[0-9][0-9.]*([-_].*)?$"));
    base.remove(version);
    base.replace(u'_', u' ');
    return base.isEmpty() ? QFileInfo(file).fileName() : base;
}

// ---- Virtual machines (Lockers) ----
//
// Lockers runs each VM as the person, in the user unit zirah-vm@NAME.service:
// QEMU is its main process, and its traffic leaves through passt, beside it in
// the same unit. A process counts as a VM's only when it's passt or QEMU from
// /usr, in such a unit, with QEMU running in it, and the VM's folder
// (~/Virtual machines/NAME/vm.json, the person's own) is there: so a program
// can't pass for a VM by naming a unit of its own after one.

// /proc and /sys files say they're empty (size 0): read to the end, then cut
QString readKernelFile(const QString &path, qsizetype max)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.readAll().left(max));
}

bool isPasst(const QString &exe)
{
    return exe == QLatin1String("/usr/bin/passt") || exe == QLatin1String("/usr/bin/passt.avx2");
}
bool isQemu(const QString &exe)
{
    return exe.startsWith(QLatin1String("/usr/bin/qemu-system-"));
}

// "Open it just this once" (src/once): everything of one runs in its own unit,
// and what it sends leaves through its pasta, started when the person pressed
// "Let it go online". Named after what was opened (its state file, the
// person's own), and only while its keeper runs in that unit too.
Identity onceIdentity(uint pid, uint uid, const QString &exe)
{
    static const QRegularExpression unitRe(QStringLiteral("^0::(/.*/app-zirah-once-([0-9a-f]{8})\\.service)(/.*)?$"));
    QString cgroup, once;
    for (const QString &line : readKernelFile(QStringLiteral("/proc/%1/cgroup").arg(pid), 8192).split(u'\n')) {
        const QRegularExpressionMatch m = unitRe.match(line.trimmed());
        if (m.hasMatch()) {
            cgroup = m.captured(1);
            once = m.captured(2);
        }
    }
    if (once.isEmpty() || cgroup.contains(QLatin1String(".."))) return {};
    bool keeper = false;
    for (const QString &p : readKernelFile(QStringLiteral("/sys/fs/cgroup") + cgroup + QStringLiteral("/cgroup.procs"), 65536).split(u'\n', Qt::SkipEmptyParts)) {
        const uint other = p.trimmed().toUInt();
        if (other && realPath(QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(other))) == QLatin1String("/usr/bin/zirah-once")) { keeper = true; break; }
    }
    if (!keeper) return {};
    const QJsonObject s = QJsonDocument::fromJson(readOwned(QStringLiteral("/run/user/%1/zirah-once/%2.json").arg(uid).arg(once), uid, 1 << 20)).object();
    const QString title = shortened(s.value(QLatin1String("title")).toString().simplified());
    Identity id;
    id.uid = uid;
    id.exe = exe;
    id.key = QStringLiteral("once:") + once;   // its answers are for this once only: the next has another number
    id.kind = QStringLiteral("once");
    id.name = title.isEmpty() ? QStringLiteral("Just this once") : QStringLiteral("%1, just this once").arg(title);
    id.icon = QStringLiteral("org.zirah.Once");
    id.origin = QStringLiteral("Opened just this once, in a locker of its own");
    return id;
}

Identity vmIdentity(uint pid, uint uid, const QString &exe)
{
    static const QRegularExpression unitRe(QStringLiteral("^0::(/.*/zirah-vm@([a-z0-9][a-z0-9-]{0,39})\\.service)$"));
    QString cgroup, name;
    for (const QString &line : readKernelFile(QStringLiteral("/proc/%1/cgroup").arg(pid), 8192).split(u'\n')) {
        const QRegularExpressionMatch m = unitRe.match(line.trimmed());
        if (m.hasMatch()) {
            cgroup = m.captured(1);
            name = m.captured(2);
        }
    }
    if (name.isEmpty() || cgroup.contains(QLatin1String(".."))) return {};
    // QEMU runs in that unit
    bool qemu = false;
    for (const QString &p : readKernelFile(QStringLiteral("/sys/fs/cgroup") + cgroup + QStringLiteral("/cgroup.procs"), 65536).split(u'\n', Qt::SkipEmptyParts)) {
        const uint other = p.trimmed().toUInt();
        // (resolved: a process started before /usr was merged again, as when an
        // add-on joins, shows its file by the old mount's path, /bin/…)
        if (other && isQemu(realPath(QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(other))))) { qemu = true; break; }
    }
    if (!qemu) return {};
    const QString home = QDir::cleanPath(Identities::homeOf(uid));
    if (home.size() < 2) return {};
    const QJsonObject cfg = QJsonDocument::fromJson(readOwned(home + QStringLiteral("/Virtual machines/") + name + QStringLiteral("/vm.json"), uid, 1 << 20)).object();
    if (cfg.isEmpty()) return {};
    Identity id;
    id.uid = uid;
    id.key = QStringLiteral("vm:") + name;
    // Answered as containers are (kept by the service, by name; Standard lets
    // them go online unless blocked, Strict asks)
    id.kind = QStringLiteral("container");
    id.name = name;
    id.icon = QStringLiteral("org.zirah.Lockers");
    id.exe = exe;
    id.file = exe;
    id.system = cfg.value(QLatin1String("os")).toString().left(80);
    id.origin = id.system.isEmpty() ? QStringLiteral("A virtual machine in Lockers") : QStringLiteral("A virtual machine in Lockers · %1").arg(id.system);
    return id;
}

// ---- A process's family ----

// The process it was started from (/proc/<pid>/stat, field 4); 0 once gone
uint parentOf(uint pid)
{
    const QString st = readText(QStringLiteral("/proc/%1/stat").arg(pid), 4096);
    return st.mid(st.lastIndexOf(u')') + 2).section(u' ', 1, 1).toUInt();
}

// Whose it is (the real user id); -1 once gone
uint userOf(uint pid)
{
    for (const QString &line : readText(QStringLiteral("/proc/%1/status").arg(pid), 16384).split(u'\n'))
        if (line.startsWith(QLatin1String("Uid:"))) return line.section(u'\t', 1, 1).toUInt();
    return uint(-1);
}

QByteArray procPath(uint pid, const char *what)
{
    return "/proc/" + QByteArray::number(pid) + '/' + what;
}

// A path as the process sees it: through its own root, so /tmp is its /tmp
// (this service's own is private: zirah-securityd.service)
QByteArray inRootOf(uint pid, const QString &path)
{
    return procPath(pid, "root") + QFile::encodeName(path);
}

// Someone is attached to it (a debugger, or a program steering it)
bool tracedNow(uint pid)
{
    for (const QString &line : readText(QStringLiteral("/proc/%1/status").arg(pid), 16384).split(u'\n'))
        if (line.startsWith(QLatin1String("TracerPid:"))) return line.mid(10).trimmed() != QLatin1String("0");
    return true;   // gone, or not readable: not vouched for
}

// Code mapped from outside /usr (a library of the person's, a memfd):
// someone else's code is in there
bool foreignCode(uint pid)
{
    const QString maps = readText(QStringLiteral("/proc/%1/maps").arg(pid), 8 << 20);
    if (maps.isEmpty()) return true;
    for (const QString &line : maps.split(u'\n', Qt::SkipEmptyParts)) {
        const QStringList f = line.split(u' ', Qt::SkipEmptyParts);
        if (f.size() < 6 || f[1].size() < 3 || f[1][2] != u'x') continue;
        const QString path = f.mid(5).join(u' ');
        if (!path.startsWith(u'/')) continue;   // [vdso] and the like
        if (!path.startsWith(QLatin1String("/usr/")) || path.startsWith(QLatin1String("/usr/local/"))) return true;
    }
    return false;
}

// The process sees the computer's own files: it's in the same mount namespace
// as the system's first process. One in a namespace of its own (a sandbox it
// made) could have a file of its own at any of /usr's paths.
bool hostMounts(uint pid)
{
    struct stat a{}, b{};
    return ::stat(procPath(pid, "ns/mnt").constData(), &a) == 0 && ::stat("/proc/1/ns/mnt", &b) == 0 && a.st_dev == b.st_dev
           && a.st_ino == b.st_ino;
}

// ---- Single-file apps (AppImages) ----

// statfs's name for FUSE, which an AppImage's programs run from
constexpr unsigned long kFuseMagic = 0x65735546;

// An AppImage's runtime mounts the app inside the file (FUSE, at
// /tmp/.mount_…), keeps a process of its own serving that mount, which runs
// the AppImage file, and starts the app from the mount with APPIMAGE set to
// the file. Any program can set that variable, so it only names a candidate,
// which counts when the process runs a program from a FUSE mount and the
// AppImage file is running in its family: the process itself, one it was
// started from, or a child of one of those (the runtime forks the process
// that serves the mount, then becomes the app). The file, or "".
QString verifiedAppImage(uint pid, uint uid, const QString &claimed)
{
    if (!claimed.startsWith(u'/')) return {};
    const QString file = realPath(claimed);
    struct stat want{};
    if (::stat(inRootOf(pid, file).constData(), &want) != 0 || !S_ISREG(want.st_mode) || (want.st_uid != uid && want.st_uid != 0)
        || (want.st_mode & S_IWOTH))
        return {};
    const auto onFuse = [](uint p) {
        struct statfs fs{};
        return ::statfs(procPath(p, "exe").constData(), &fs) == 0 && static_cast<unsigned long>(fs.f_type) == kFuseMagic;
    };
    if (!onFuse(pid)) return {};
    const auto runsIt = [&want](uint p) {
        struct stat st{};
        return ::stat(procPath(p, "exe").constData(), &st) == 0 && st.st_dev == want.st_dev && st.st_ino == want.st_ino;
    };
    // Up through the app's own processes (run from the mount), and the one
    // they were started from (an AppRun that's a script runs as bash): the
    // runtime's mount-serving process is a child of one of those
    uint p = pid;
    for (int depth = 0; depth < 16 && p > 1 && userOf(p) == uid; ++depth, p = parentOf(p)) {
        if (runsIt(p)) return file;
        for (const QString &kid : readText(QStringLiteral("/proc/%1/task/%1/children").arg(p), 65536).split(u' ', Qt::SkipEmptyParts))
            if (const uint k = kid.toUInt(); k && userOf(k) == uid && runsIt(k)) return file;
        if (!onFuse(p)) break;
    }
    return {};
}

// ---- Interpreters and network tools ----
//
// A script goes online as its interpreter: to the engine every Python script
// is /usr/bin/python3.13, which came with Zirah. So an interpreter is asked
// about per script ("python3 running backup.py", the answer kept for that
// script), and a network tool (curl, nc) per tool, or per the script that
// started it. A script that came with Zirah, run by an interpreter that came
// with Zirah with nothing of the person's loaded first, is part of Zirah.

enum class Lang { None, Python, Perl, Ruby, Node, Lua, Php, Tcl, Shell, Awk };

// By the program file's name
Lang langOf(const QString &name)
{
    static const QRegularExpression python(QStringLiteral("^(python|pypy)[0-9.]*$")), perl(QStringLiteral("^perl[0-9.]*$")),
        ruby(QStringLiteral("^ruby[0-9.]*$")), lua(QStringLiteral("^(lua|luajit)[-0-9.]*$")), php(QStringLiteral("^php[0-9.]*$")),
        tcl(QStringLiteral("^(tclsh|wish)[0-9.]*$")), shell(QStringLiteral("^(sh|dash|bash|zsh|ksh|ksh93|mksh|lksh|yash|posh)$"));
    if (python.match(name).hasMatch()) return Lang::Python;
    if (perl.match(name).hasMatch()) return Lang::Perl;
    if (ruby.match(name).hasMatch()) return Lang::Ruby;
    if (name == QLatin1String("node") || name == QLatin1String("nodejs")) return Lang::Node;
    if (lua.match(name).hasMatch()) return Lang::Lua;
    if (php.match(name).hasMatch()) return Lang::Php;
    if (tcl.match(name).hasMatch()) return Lang::Tcl;
    if (shell.match(name).hasMatch()) return Lang::Shell;
    // Of the awks, only GNU awk opens connections itself (/inet/tcp/…)
    if (name == QLatin1String("gawk")) return Lang::Awk;
    return Lang::None;
}

// Programs whose job is to connect wherever they're told
bool networkToolName(const QString &name)
{
    static const QSet<QString> tools{
        QStringLiteral("curl"), QStringLiteral("wget"), QStringLiteral("wget2"), QStringLiteral("nc"), QStringLiteral("ncat"),
        QStringLiteral("netcat"), QStringLiteral("nc.openbsd"), QStringLiteral("nc.traditional"), QStringLiteral("socat"),
        QStringLiteral("telnet"), QStringLiteral("telnet.netkit"), QStringLiteral("inetutils-telnet"), QStringLiteral("openssl"),
        QStringLiteral("gnutls-cli"), QStringLiteral("busybox"), QStringLiteral("aria2c"), QStringLiteral("axel"), QStringLiteral("lftp"),
        QStringLiteral("ftp"), QStringLiteral("tnftp"), QStringLiteral("tftp"), QStringLiteral("atftp"), QStringLiteral("nmap"),
        QStringLiteral("nping"), QStringLiteral("hping3"), QStringLiteral("http"), QStringLiteral("https"), QStringLiteral("xh"),
        QStringLiteral("websocat"), QStringLiteral("grpcurl"), QStringLiteral("cryptcat"),
        // written as scripts (libwww-perl's, yt-dlp): asked about like the rest
        // even though they're scripts
        QStringLiteral("lwp-request"), QStringLiteral("lwp-download"), QStringLiteral("lwp-mirror"), QStringLiteral("GET"),
        QStringLiteral("HEAD"), QStringLiteral("POST"), QStringLiteral("yt-dlp"), QStringLiteral("youtube-dl")};
    return tools.contains(name);
}

// Programs that only pass a command on (timeout 10 curl …): a tool started
// through one was started by whoever started it
bool passesOn(const QString &real)
{
    static const QSet<QString> names{QStringLiteral("env"), QStringLiteral("nice"), QStringLiteral("nohup"), QStringLiteral("timeout"),
                                     QStringLiteral("stdbuf"), QStringLiteral("setsid"), QStringLiteral("ionice"), QStringLiteral("chrt"),
                                     QStringLiteral("taskset"), QStringLiteral("xargs"), QStringLiteral("flock"), QStringLiteral("watch"),
                                     QStringLiteral("find"), QStringLiteral("time"), QStringLiteral("parallel")};
    return real.startsWith(QLatin1String("/usr/")) && !real.startsWith(QLatin1String("/usr/local/")) && names.contains(QFileInfo(real).fileName());
}

// The name people know it by: python3 for python3.13, perl for perl5.40.1,
// sh for dash (Debian's sh)
QString familyName(const QString &name)
{
    if (name == QLatin1String("dash")) return QStringLiteral("sh");
    static const QRegularExpression py(QStringLiteral("^(python|pypy)([0-9]?)[0-9.]*$")), other(QStringLiteral("^([a-z]+)[-0-9.]+$"));
    if (const auto m = py.match(name); m.hasMatch()) return m.captured(1) + m.captured(2);
    if (const auto m = other.match(name); m.hasMatch()) return m.captured(1);
    return name;
}

// How an interpreter's command line says what it runs
struct Syntax {
    const char *code = "";       // -c CODE, -e CODE: commands given on the command line
    const char *module = "";     // -m MODULE
    const char *file = "";       // -f FILE: the script
    const char *arg = "";        // take an argument: the rest of the word, or the next one
    const char *attached = "";   // take one only in the same word (perl -i.bak)
    const char *digits = "";     // take digits in the same word (perl -l, -0777)
    const char *harmless = "";   // of those with an argument, the ones that load no code from elsewhere
    const char *risky = "";      // flags that do (bash -i reads ~/.bashrc first)
    QStringList longCode, longFile, longArg, longHarmless, longRisky;
    bool firstIsCode = false;    // gawk: without -f the first word is the program itself
};

const Syntax &syntaxOf(Lang lang)
{
    static const Syntax python{"c", "m", "", "WX", "", "", "W", "", {}, {}, {QStringLiteral("--check-hash-based-pycs")},
                               {QStringLiteral("--check-hash-based-pycs")}, {}, false};
    // (perl -S and ruby -S look for the script in PATH, -x and -C change
    // folder first: the script's file isn't the one named, so not vouched for)
    static const Syntax perl{"eE", "", "", "I", "MmxFiCdDV", "l0", "FiCDV", "S", {}, {}, {}, {}, {}, false};
    static const Syntax ruby{"e", "", "", "IrCE", "FiKTWx0", "", "EFiKTW0", "S", {}, {}, {}, {}, {}, false};
    static const Syntax node{"ep", "", "", "rC", "", "", "C", "",
                             {QStringLiteral("--eval"), QStringLiteral("--print")}, {},
                             {QStringLiteral("--require"), QStringLiteral("--import"), QStringLiteral("--loader"), QStringLiteral("--experimental-loader"),
                              QStringLiteral("--conditions"), QStringLiteral("--input-type"), QStringLiteral("--title"), QStringLiteral("--env-file"),
                              QStringLiteral("--inspect-port"), QStringLiteral("--watch-path")},
                             {QStringLiteral("--conditions"), QStringLiteral("--input-type"), QStringLiteral("--title"), QStringLiteral("--inspect-port")},
                             {}, false};
    static const Syntax lua{"eb", "", "", "ljO", "", "", "O", "", {}, {}, {}, {}, {}, false};
    static const Syntax php{"rBREaS", "", "f", "cdzt", "", "", "t", "",
                            {QStringLiteral("--run"), QStringLiteral("--process-begin"), QStringLiteral("--process-code"),
                             QStringLiteral("--process-end"), QStringLiteral("--interactive")},
                            {QStringLiteral("--file")},
                            {QStringLiteral("--php-ini"), QStringLiteral("--define"), QStringLiteral("--zend-extension"), QStringLiteral("--docroot")},
                            {QStringLiteral("--docroot")}, {}, false};
    static const Syntax shell{"cs", "", "", "oO", "", "", "oO", "il", {}, {},
                              {QStringLiteral("--rcfile"), QStringLiteral("--init-file"), QStringLiteral("--emulate")},
                              {QStringLiteral("--emulate")}, {QStringLiteral("--login"), QStringLiteral("--debugger")}, false};
    static const Syntax awk{"e", "", "fE", "vFil", "", "", "vF", "", {QStringLiteral("--source")},
                            {QStringLiteral("--file"), QStringLiteral("--exec")},
                            {QStringLiteral("--assign"), QStringLiteral("--field-separator"), QStringLiteral("--include"), QStringLiteral("--load")},
                            {QStringLiteral("--assign"), QStringLiteral("--field-separator")}, {}, true};
    static const Syntax none;
    switch (lang) {
    case Lang::Python: return python;
    case Lang::Perl: return perl;
    case Lang::Ruby: return ruby;
    case Lang::Node: return node;
    case Lang::Lua: return lua;
    case Lang::Php: return php;
    case Lang::Shell: return shell;
    case Lang::Awk: return awk;
    default: return none;
    }
}

// What an interpreter runs, by its command line
struct Run {
    enum Kind { Typed, Script, Module } kind = Typed;
    QString what;          // the script as written, or the module
    QString flags;         // the plain flags it was given (python -s, zsh -f)
    bool given = false;    // typed commands given on the command line (-c, -e), not read from a terminal or a pipe
    bool risky = false;    // an option that loads code from elsewhere first (bash -i, perl -M, python -X)
};

Run parseRun(Lang lang, const QStringList &args)
{
    Run r;
    if (lang == Lang::None || args.isEmpty()) return r;
    // A login shell (its name starts with "-") reads the person's ~/.profile first
    if (lang == Lang::Shell && args.first().startsWith(u'-')) r.risky = true;
    // tclsh ?-encoding name? ?script?: anything else starting with "-" is the person typing
    if (lang == Lang::Tcl) {
        const int i = args.value(1) == QLatin1String("-encoding") ? 3 : 1;
        if (i < args.size() && !args[i].startsWith(u'-')) {
            r.kind = Run::Script;
            r.what = args[i];
        }
        return r;
    }
    const Syntax &s = syntaxOf(lang);
    const auto in = [](const char *set, QChar c) {
        const char l = c.toLatin1();
        return l != 0 && std::strchr(set, l) != nullptr;
    };
    for (int i = 1; i < args.size(); ++i) {
        const QString &a = args[i];
        if (a == QLatin1String("--")) {
            if (i + 1 < args.size() && !s.firstIsCode) {
                r.kind = Run::Script;
                r.what = args[i + 1];
            }
            return r;
        }
        if (a == QLatin1String("-")) return r;   // the program comes on its standard input
        const bool plus = lang == Lang::Shell && a.size() > 1 && a.startsWith(u'+');   // set +o name
        if (!plus && (a.size() < 2 || !a.startsWith(u'-'))) {
            if (!s.firstIsCode) {
                r.kind = Run::Script;
                r.what = a;
            }
            return r;
        }
        if (a.startsWith(QLatin1String("--"))) {
            const QString name = a.section(u'=', 0, 0);
            const bool inline_ = a.contains(u'=');
            if (s.longCode.contains(name)) {
                r.given = true;
                return r;
            }
            if (s.longFile.contains(name)) {
                const QString f = inline_ ? a.section(u'=', 1) : args.value(i + 1);
                if (!f.isEmpty()) {
                    r.kind = Run::Script;
                    r.what = f;
                }
                return r;
            }
            if (s.longRisky.contains(name)) r.risky = true;
            if (s.longArg.contains(name)) {
                if (!s.longHarmless.contains(name)) r.risky = true;
                if (!inline_) ++i;
            }
            continue;
        }
        // A cluster of short options: -Bc, -euo pipefail, -lne
        for (int j = 1; j < a.size(); ++j) {
            const QChar c = a[j];
            const QString rest = a.mid(j + 1);
            if (in(s.code, c)) {
                r.given = true;
                return r;
            }
            if (in(s.module, c) || in(s.file, c)) {
                const QString w = !rest.isEmpty() ? rest : args.value(i + 1);
                if (!w.isEmpty()) {
                    r.kind = in(s.module, c) ? Run::Module : Run::Script;
                    r.what = w;
                }
                return r;
            }
            if (in(s.arg, c) || in(s.attached, c)) {
                if (!in(s.harmless, c)) r.risky = true;
                if (in(s.arg, c) && rest.isEmpty()) ++i;
                break;
            }
            if (in(s.digits, c)) {
                while (j + 1 < a.size() && a[j + 1].isDigit()) ++j;
                continue;
            }
            if (in(s.risky, c)) r.risky = true;
            r.flags += c;
        }
    }
    return r;
}

// Where interpreters keep their libraries: a file there run as a script is
// asked about as -m is, as some connect wherever they're told (Python's
// ftplib and poplib, run with a host's name)
bool libraryFile(const QString &path)
{
    static const QRegularExpression lib(QStringLiteral(
        "^/usr/(lib|share)/((python|pypy)[0-9.]*|perl[0-9.]*|perl5|ruby|rubygems-integration|lua|nodejs|node_modules|php|tcltk|awk)/"
        "|^/usr/lib/[^/]+-linux-[^/]+/(perl[0-9.]*|perl5|perl-base|lua|ruby)/"));
    return lib.match(path).hasMatch();
}

// A script that came with Zirah: named by a path under /usr (or the merged
// /bin, /sbin, /lib) that still leads into /usr once links are followed, to a
// plain file of root's that nobody else may change, in a folder of root's
// that nobody else may change. Not /usr/local (the administrator's own), not
// a library file of an interpreter's, and not a network tool written as a
// script (HTTPie's http).
bool systemScriptFile(const QString &written, const QString &canonical)
{
    static const QRegularExpression under(QStringLiteral("^/(usr|bin|sbin|lib|lib64)/"));
    if (!under.match(QDir::cleanPath(written)).hasMatch() || !canonical.startsWith(QLatin1String("/usr/"))
        || canonical.startsWith(QLatin1String("/usr/local/")) || libraryFile(canonical) || networkToolName(QFileInfo(canonical).fileName()))
        return false;
    struct stat f{}, d{};
    return ::lstat(QFile::encodeName(canonical).constData(), &f) == 0 && S_ISREG(f.st_mode) && f.st_uid == 0 && !(f.st_mode & (S_IWGRP | S_IWOTH))
           && ::stat(QFile::encodeName(QFileInfo(canonical).path()).constData(), &d) == 0 && d.st_uid == 0 && !(d.st_mode & (S_IWGRP | S_IWOTH));
}

// Variables that make the loader or an interpreter run code from elsewhere
// before (or instead of) its script: with one set, even a script of Zirah's
// isn't only Zirah's
bool codeFromElsewhere(const QHash<QString, QString> &env)
{
    static const QStringList vars{
        QStringLiteral("LD_PRELOAD"), QStringLiteral("LD_LIBRARY_PATH"), QStringLiteral("LD_AUDIT"), QStringLiteral("GCONV_PATH"),
        QStringLiteral("PYTHONPATH"), QStringLiteral("PYTHONHOME"), QStringLiteral("PYTHONSTARTUP"), QStringLiteral("PYTHONUSERBASE"),
        QStringLiteral("PYTHONPYCACHEPREFIX"), QStringLiteral("PERL5LIB"), QStringLiteral("PERLLIB"), QStringLiteral("PERL5OPT"),
        QStringLiteral("PERL5DB"), QStringLiteral("RUBYOPT"), QStringLiteral("RUBYLIB"), QStringLiteral("NODE_OPTIONS"),
        QStringLiteral("NODE_PATH"), QStringLiteral("BASH_ENV"), QStringLiteral("ENV"), QStringLiteral("ZDOTDIR"),
        QStringLiteral("TCLLIBPATH"), QStringLiteral("PHPRC"), QStringLiteral("PHP_INI_SCAN_DIR"), QStringLiteral("AWKPATH"),
        QStringLiteral("AWKLIBPATH")};
    for (const QString &v : vars)
        if (env.contains(v)) return true;
    // Lua's LUA_INIT, LUA_PATH, LUA_CPATH, with or without a version
    for (auto it = env.cbegin(); it != env.cend(); ++it)
        if (it.key().startsWith(QLatin1String("LUA_"))) return true;
    return false;
}

// Nothing of the person's is loaded before the script: no option or variable
// that does it, and none of the person's own start-up files the interpreter
// reads by itself: Python's own site-packages (its modules and .pth files run
// in every Python, unless -s or -I), zsh's ~/.zshenv (unless -f)
bool startsClean(Lang lang, const Run &run, const QString &real, const QHash<QString, QString> &env, uint uid)
{
    if (run.risky || codeFromElsewhere(env)) return false;
    const QString home = Identities::homeOf(uid);
    if (home.size() < 2) return false;
    if (lang == Lang::Python && !run.flags.contains(u's') && !run.flags.contains(u'I') && !env.contains(QStringLiteral("PYTHONNOUSERSITE"))
        && QFileInfo::exists(home + QStringLiteral("/.local/lib/") + QFileInfo(real).fileName() + QStringLiteral("/site-packages")))
        return false;
    if (QFileInfo(real).fileName() == QLatin1String("zsh") && !run.flags.contains(u'f') && QFileInfo::exists(home + QStringLiteral("/.zshenv")))
        return false;
    return true;
}

// A shell reads its script as it goes, so it keeps the file open while it
// runs it: one that doesn't hold the script its command line names is
// running something else. (Each open file is only looked at, never opened.)
bool holdsOpen(uint pid, const QString &file)
{
    struct stat want{};
    if (::stat(inRootOf(pid, file).constData(), &want) != 0) return false;
    const QByteArray dir = procPath(pid, "fd/");
    DIR *d = ::opendir(dir.constData());
    if (!d) return false;
    bool found = false;
    int seen = 0;
    while (const dirent *e = ::readdir(d)) {
        if (e->d_name[0] == '.') continue;
        if (++seen > 4096) break;
        struct stat st{};
        if (::stat((dir + e->d_name).constData(), &st) == 0 && st.st_dev == want.st_dev && st.st_ino == want.st_ino) {
            found = true;
            break;
        }
    }
    ::closedir(d);
    return found;
}

// A script's file as an absolute path (relative ones from the folder the
// interpreter is in), and with links followed where that can be done: not
// in /tmp or /var/tmp, which this service sees only its own private copy of
struct ScriptPath {
    QString written, canonical;
    QString file() const { return canonical.isEmpty() ? written : canonical; }
};

ScriptPath scriptPath(const QString &what, const QString &folder)
{
    ScriptPath p;
    p.written = what.startsWith(u'/') ? QDir::cleanPath(what) : folder.startsWith(u'/') ? QDir::cleanPath(folder + u'/' + what) : what;
    static const QRegularExpression privateHere(QStringLiteral("^/(var/)?tmp(/|$)"));
    if (p.written.startsWith(u'/') && !privateHere.match(p.written).hasMatch()) p.canonical = QFileInfo(p.written).canonicalFilePath();
    return p;
}

// The folder a process is in
QString folderOf(uint pid)
{
    return QFile::symLinkTarget(QStringLiteral("/proc/%1/cwd").arg(pid));
}

// Its program file, links followed
QString exeOf(uint pid)
{
    return realPath(QFile::symLinkTarget(QStringLiteral("/proc/%1/exe").arg(pid)));
}

// A module's name or a script's, cut to a sane length for names and keys
QString shortened(const QString &s)
{
    return s.size() > 300 ? s.left(300) : s;
}

}   // namespace

QString Identities::homeOf(uint uid)
{
    char buf[4096];
    passwd pw{}, *res = nullptr;
    if (getpwuid_r(uid, &pw, buf, sizeof buf, &res) == 0 && res && res->pw_dir) return QString::fromLocal8Bit(res->pw_dir);
    return {};
}

bool Identities::isBuiltin(const QString &exe)
{
    if (!m_baseLoaded) {
        m_baseLoaded = true;
        const QString list = readText(QStringLiteral("/usr/share/zirah/base-programs"), 64 << 20);
        for (const QString &line : list.split(u'\n', Qt::SkipEmptyParts)) m_base.insert(line.trimmed());
    }
    return m_base.contains(exe) || m_base.contains(realPath(exe));
}

Identities::Entry Identities::desktopEntry(const QString &id, uint uid)
{
    const QString cacheKey = QString::number(uid) + u'/' + id;
    if (auto it = m_entries.constFind(cacheKey); it != m_entries.constEnd()) return *it;
    Entry e;
    QStringList dirs;
    const QString home = homeOf(uid);
    if (!home.isEmpty()) dirs << home + QStringLiteral("/.local/share/applications");
    if (!home.isEmpty()) dirs << home + QStringLiteral("/.local/share/flatpak/exports/share/applications");
    dirs << QStringLiteral("/var/lib/flatpak/exports/share/applications");
    dirs << QStringLiteral("/usr/local/share/applications") << QStringLiteral("/usr/share/applications");
    for (const QString &dir : dirs) {
        const QString text = readText(dir + u'/' + id + QStringLiteral(".desktop"));
        if (text.isEmpty()) continue;
        bool inMain = false;
        QString exec, tryExec;
        for (const QString &raw : text.split(u'\n')) {
            const QString line = raw.trimmed();
            if (line.startsWith(u'[')) { inMain = line == QLatin1String("[Desktop Entry]"); continue; }
            if (!inMain) continue;
            if (line.startsWith(QLatin1String("Name="))) e.name = line.mid(5);
            else if (line.startsWith(QLatin1String("Icon="))) e.icon = line.mid(5);
            else if (line.startsWith(QLatin1String("Exec="))) exec = line.mid(5);
            else if (line.startsWith(QLatin1String("TryExec="))) tryExec = line.mid(8);
            else if (const QLatin1String pre("X-Zirah-File="); line.startsWith(pre)) e.file = line.mid(pre.size());
        }
        e.program = programOf(exec);
        if (e.program.isEmpty() && !tryExec.isEmpty()) e.program = programOf(tryExec);
        e.found = true;
        break;
    }
    m_entries.insert(cacheKey, e);
    return e;
}

Identities::Entry Identities::appImageEntry(const QString &file, uint uid)
{
    Entry e;
    const QString home = homeOf(uid);
    if (home.isEmpty()) return e;
    QDir dir(home + QStringLiteral("/.local/share/applications"));
    for (const QString &name : dir.entryList({QStringLiteral("*.desktop")}, QDir::Files)) {
        const QString text = readText(dir.filePath(name));
        if (!text.contains(QStringLiteral("X-Zirah-File=") + file)) continue;
        e = desktopEntry(name.chopped(8), uid);
        break;
    }
    return e;
}

bool Identities::sharedProgram(const QString &exe)
{
    const QString name = QFileInfo(realPath(exe)).fileName();
    return langOf(name) != Lang::None || networkToolName(name);
}

// An interpreter: named by what it runs. "python3 running backup.py" (the
// script, its file with links followed), "python3 running module http.server"
// (-m), or "python3 running typed commands" (-c, -e, its standard input, a
// terminal): one of each per interpreter. Its command line is the one it was
// started with, as the engine saw it; a program can change its own later
// (Perl's $0, Python through ctypes), not that one.
Identity Identities::scriptIdentity(uint pid, uint uid, const QString &exe, const QString &real, const QHash<QString, QString> &env,
                                    const QStringList &args, const QString &cwd)
{
    Identity id;
    id.uid = uid;
    id.exe = exe;
    id.kind = QStringLiteral("program");
    id.kept = true;
    const QString base = QFileInfo(real).fileName();
    const Lang lang = langOf(base);
    const QString shown = familyName(base);
    const QStringList now = cmdlineOf(pid);
    const QStringList started = args.isEmpty() ? now : args;
    const QString folder = cwd.startsWith(u'/') ? cwd : folderOf(pid);
    const Run run = parseRun(lang, started);
    // One key for the system's interpreter whichever version it is (python3.13
    // and a later python3.14 are both python3); one of the person's is its file
    const QString interp = real.startsWith(QLatin1String("/usr/")) && !real.startsWith(QLatin1String("/usr/local/")) ? QStringLiteral("/usr/bin/") + shown : real;

    ScriptPath sp;
    bool confirmed = run.kind == Run::Script;
    if (confirmed) {
        sp = scriptPath(run.what, folder);
        // The engine's folder is the one the program was started from, as it
        // should be, but taken before the start when something changes folder
        // between its fork and its exec (a systemd unit's WorkingDirectory,
        // env -C, "(cd dir && python3 x.py)"): the parent's. A relative script
        // that isn't there is looked for in the folder the program is in now.
        if (!run.what.startsWith(u'/')) {
            struct stat st{};
            const QString here = folderOf(pid);
            if (::stat(inRootOf(pid, sp.written).constData(), &st) != 0 && here.startsWith(u'/') && here != folder) {
                const ScriptPath there = scriptPath(run.what, here);
                if (::stat(inRootOf(pid, there.written).constData(), &st) == 0 && S_ISREG(st.st_mode)) sp = there;
            }
        }
        // A shell reads its script as it goes, so it holds the file open while
        // it runs; one that doesn't is running something else (its typed commands)
        if (lang == Lang::Shell && !holdsOpen(pid, sp.written)) confirmed = false;
    }
    if (confirmed) {
        id.script = sp.file();
        id.file = sp.file();
        id.key = QStringLiteral("script:%1|%2").arg(interp, id.script);
        id.name = QStringLiteral("%1 running %2").arg(shown, shortened(QFileInfo(id.script).fileName()));
    } else if (run.kind == Run::Module) {
        id.key = QStringLiteral("script:%1|-m %2").arg(interp, shortened(run.what));
        id.name = QStringLiteral("%1 running module %2").arg(shown, shortened(run.what));
    } else {
        id.key = QStringLiteral("script:%1|typed").arg(interp);
        id.name = QStringLiteral("%1 running typed commands").arg(shown);
    }

    // A script that came with Zirah (systemScriptFile), named by its full
    // path, run by an interpreter that came with Zirah that sees the
    // computer's own files, with nothing of anyone else's loaded first or
    // since, nobody attached to it, and a command line that still says the
    // same: part of Zirah, so it goes online at Standard as Zirah's
    // programs do (at Strict it asks, as they do). A shell must hold the
    // script open too (above).
    bool system = confirmed && run.what.startsWith(u'/') && isBuiltin(real) && systemScriptFile(sp.written, sp.canonical) && hostMounts(pid)
                  && startsClean(lang, run, real, env, uid) && !tracedNow(pid) && !foreignCode(pid);
    if (system && !args.isEmpty()) {
        const Run again = parseRun(lang, now);
        system = again.kind == Run::Script && again.what == run.what;
    }
    id.builtin = system;
    id.origin = system ? QStringLiteral("Came with Zirah") : QString();
    if (system) id.file.clear();   // updates change it; the system's updates are checked, not this service
    return id;
}

// A network tool (curl, nc, openssl): named by the script that started it,
// through any typed commands (sh -c "curl …") and programs that only pass a
// command on (timeout, env, xargs): "curl, from backup.sh"; or, started any
// other way (typed in a terminal, by a program), by itself: one "curl" per
// person. It always asks when a person's program runs it: a script of
// Zirah's that starts a program it's told to (sensible-browser runs
// $BROWSER) would otherwise let anything through, and none of Zirah's own
// programs run these tools as a person.
Identity Identities::toolIdentity(uint pid, uint uid, const QString &exe, const QString &real)
{
    Identity id;
    id.uid = uid;
    id.exe = exe;
    id.kind = QStringLiteral("program");
    id.kept = true;
    const QString tool = QFileInfo(real).fileName();
    QString from, shownFrom;
    uint p = parentOf(pid);
    for (int depth = 0; depth < 8 && p > 1 && userOf(p) == uid; ++depth, p = parentOf(p)) {
        const QString pexe = exeOf(p);
        const Lang lang = langOf(QFileInfo(pexe).fileName());
        if (lang == Lang::None) {
            if (passesOn(pexe)) continue;
            break;
        }
        const Run run = parseRun(lang, cmdlineOf(p));
        if (run.kind == Run::Typed) continue;
        const QString shown = familyName(QFileInfo(pexe).fileName());
        if (run.kind == Run::Module) {
            from = shown + QStringLiteral(" -m ") + shortened(run.what);
            shownFrom = QStringLiteral("module ") + shortened(run.what);
            break;
        }
        const ScriptPath sp = scriptPath(run.what, folderOf(p));
        // A shell holds its script open while it runs it (above)
        if (lang == Lang::Shell && !holdsOpen(p, sp.written)) break;
        from = sp.file();
        shownFrom = shortened(QFileInfo(from).fileName());
        id.script = from;
        break;
    }
    if (!from.isEmpty()) {
        id.key = QStringLiteral("tool:%1|%2").arg(real, from);
        id.name = QStringLiteral("%1, from %2").arg(tool, shownFrom);
    } else {
        id.key = QStringLiteral("tool:") + real;
        id.name = tool;
    }
    // Noticed when it changes: the script that started it, or a tool of the person's own
    id.file = !id.script.isEmpty() ? id.script : isBuiltin(real) ? QString() : real;
    id.origin = isBuiltin(real) ? QStringLiteral("Came with Zirah: a network tool") : QString();
    return id;
}

Identity Identities::identify(uint pid, uint uid, const QString &exePath, const QHash<QString, QString> &envIn, const QStringList &args,
                              const QString &cwd)
{
    Identity id;
    id.uid = uid;
    QString exe = exePath;
    if (exe.isEmpty()) exe = QFileInfo(QStringLiteral("/proc/%1/exe").arg(pid)).symLinkTarget();
    id.exe = exe;
    const QHash<QString, QString> env = envIn.isEmpty() ? environOf(pid) : envIn;

    // Services of the system itself: system accounts (below 1000, and from
    // 60000 up, like nobody and systemd's dynamic users); people are 1000–59999
    if (uid < 1000 || uid >= 60000) {
        id.uid = 0;   // all of the system's services are one "Zirah", whichever account runs them
        id.key = QStringLiteral("system");
        id.kind = QStringLiteral("system");
        id.name = QStringLiteral("Zirah");
        id.icon = QStringLiteral("org.zirah.ControlPanel");
        id.origin = QStringLiteral("Part of Zirah");
        id.builtin = true;
        id.file = exe;
        // The VPN helpers that carry traffic of their own, by name (Network
        // Monitor, the app firewall's list): Rosenpass's post-quantum keys
        // for one VPN (zirah-rosenpass@ID.service), and Tailscale's daemon
        if (exe == QLatin1String("/usr/bin/rosenpass")) {
            static const QRegularExpression unit(QStringLiteral("zirah-rosenpass@([0-9a-f]+)\\.service"));
            const auto m = unit.match(readText(QStringLiteral("/proc/%1/cgroup").arg(pid), 8192));
            const QString vpn = m.hasMatch() ? readText(QStringLiteral("/run/zirah-rosenpass/%1.name").arg(m.captured(1)), 256).trimmed() : QString();
            id.key = QStringLiteral("system:rosenpass");
            id.name = vpn.isEmpty() ? QStringLiteral("Rosenpass") : QStringLiteral("Rosenpass (%1)").arg(vpn);
            id.origin = QStringLiteral("Part of Zirah: a VPN’s post-quantum keys");
        } else if (exe == QLatin1String("/usr/sbin/tailscaled")) {
            id.key = QStringLiteral("system:tailscale");
            id.name = QStringLiteral("Tailscale");
            id.origin = QStringLiteral("A Zirah add-on: your tailnet");
        }
        return id;
    }

    const QString realExe = realPath(exe);
    // Windows apps: every program of every app runs as the same runtime files, so a
    // process of the runtime is always named after its app, never after those files
    if (realExe.startsWith(QLatin1String("/usr/lib/zirah/windows/"))) return windowsIdentity(pid, uid, exe, env);

    // Virtual machines: their passt (and QEMU), named after the VM
    if (isPasst(realExe) || isQemu(realExe)) {
        const Identity v = vmIdentity(pid, uid, realExe);
        if (v.valid()) return v;
    }

    // Opened just this once: named after what was opened
    if (isPasta(realExe)) {
        const Identity o = onceIdentity(pid, uid, realExe);
        if (o.valid()) return o;
    }

    // Containers: Podman's helpers, and processes inside a container on the
    // host's network, are named after the container (or its project)
    if (Containers::isHelper(realExe) || readText(QStringLiteral("/proc/%1/cgroup").arg(pid), 8192).contains(QLatin1String("/libpod-"))) {
        const Identity c = m_containers.identify(pid, uid, realExe);
        if (c.valid()) return c;
    }

    // Store apps (Flatpak): named by their app id, whatever program inside the
    // sandbox makes the connection; installed for everyone in /var/lib/flatpak
    // (or by this person in ~/.local/share/flatpak)
    if (const QString flatpak = flatpakAppOf(pid); !flatpak.isEmpty()) {
        Entry e = desktopEntry(flatpak, uid);
        id.key = QStringLiteral("flatpak:") + flatpak;
        id.kind = QStringLiteral("flatpak");
        id.name = e.found && !e.name.isEmpty() ? e.name : flatpak.section(u'.', -1);
        id.icon = e.found && !e.icon.isEmpty() ? e.icon : flatpak;
        id.origin = QFileInfo::exists(QStringLiteral("/var/lib/flatpak/app/") + flatpak) ? QStringLiteral("From Zirah Store, in its own walls")
                                                                                       : QStringLiteral("A Flatpak app you installed, in its own walls");
        id.file.clear();   // its files change with every update; Flatpak checks them, not this service
        return id;
    }

    // APPIMAGE only names the single-file app a process may be from: any
    // program can set it, so it counts once checked (verifiedAppImage), and
    // an unchecked one isn't shown either: a question naming another app
    // would invite the person to allow the impostor
    const QString appimage = verifiedAppImage(pid, uid, env.value(QStringLiteral("APPIMAGE")));
    const QString desktopId = desktopIdOf(pid);
    const Entry app = desktopId.isEmpty() ? Entry() : desktopEntry(desktopId, uid);

    // Web apps (Control Panel › Web Apps, src/sites): Firefox in a profile of
    // its own, started by zirah-site in a unit named after the app
    // (app-zirah-org.zirah.Site.<id>-…), so it is named after the app and
    // its answers are its own, not Firefox's
    if (desktopId.startsWith(QLatin1String("org.zirah.Site.")) && realExe == QLatin1String("/usr/lib/firefox-esr/firefox-esr")) {
        id.key = QStringLiteral("site:") + desktopId.mid(QLatin1String("org.zirah.Site.").size());
        id.kind = QStringLiteral("site");
        id.name = app.found && !app.name.isEmpty() ? app.name : desktopId.mid(QLatin1String("org.zirah.Site.").size());
        id.icon = app.found && !app.icon.isEmpty() ? app.icon : desktopId;
        id.origin = QStringLiteral("A web app: Firefox in a wall of its own");
        id.builtin = true;
        id.file = realExe;
        return id;
    }

    if (!appimage.isEmpty()) {
        const Entry e = appImageEntry(appimage, uid);
        id.key = QStringLiteral("appimage:") + appimage;
        id.kind = QStringLiteral("appimage");
        id.name = e.found && !e.name.isEmpty() ? e.name : friendlyAppImageName(appimage);
        id.icon = e.icon;
        id.file = appimage;
        id.origin = QStringLiteral("Installed by you, a single-file app");
        // The engine could tell its programs apart only by the variable
        id.kept = true;
        return id;
    }

    const QString real = realPath(exe);
    // Interpreters and network tools: by the script they run or were started from
    if (sharedProgram(real)) {
        Identity s = langOf(QFileInfo(real).fileName()) != Lang::None ? scriptIdentity(pid, uid, exe, real, env, args, cwd)
                                                                     : toolIdentity(pid, uid, exe, real);
        s.from = app.found ? app.name : QString();
        return s;
    }
    id.builtin = isBuiltin(real);
    id.file = real;
    if (app.found && !app.program.isEmpty() && app.program == real) {
        id.key = QStringLiteral("app:") + desktopId;
        id.kind = QStringLiteral("app");
        id.name = app.name.isEmpty() ? desktopId : app.name;
        id.icon = app.icon.isEmpty() ? desktopId : app.icon;
        id.origin = id.builtin ? QStringLiteral("Came with Zirah") : QStringLiteral("Installed on this computer");
        return id;
    }
    // A program without a window of its own, named by its file and where it started
    id.key = QStringLiteral("exe:") + real;
    id.kind = QStringLiteral("program");
    id.name = QFileInfo(real).fileName();
    // Web Apps' helper: fetches an app's icon when it's turned on, and Google's video add-on
    if (real == QLatin1String("/usr/bin/zirah-site")) {
        id.name = QStringLiteral("Web Apps");
        id.icon = QStringLiteral("org.zirah.ControlPanel");
    }
    // Cloud drives in Files (src/clouds): rclone, the engine, and the service
    // that signs in and makes share links; one name for both, their own key
    if (real == QLatin1String("/usr/libexec/zirah/zirah-rclone") || real == QLatin1String("/usr/libexec/zirah-clouds")) {
        id.key = QStringLiteral("zirah:clouds");
        id.name = QStringLiteral("Cloud drives");
        id.icon = QStringLiteral("org.zirah.Files");
        id.origin = QStringLiteral("Came with Zirah: Files’ cloud drives, to the services you signed in to");
    }
    // Zirah Weather (src/weather): its fetcher, the only part of Weather that goes
    // online (to MET Norway, MeteoAlarm and the US National Weather Service only:
    // the rules 040/060-zirah-weather-*.json)
    if (real == QLatin1String("/usr/libexec/zirah-weather-fetch")) {
        id.key = QStringLiteral("zirah:weather");
        id.name = QStringLiteral("Weather");
        id.icon = QStringLiteral("org.zirah.Weather");
    }
    // Zirah Dictionary (src/dictionary): its online part, which asks Wiktionary
    // about one word not found on this computer (en.wiktionary.org only: the
    // rules 040/060-zirah-dictionary-*.json)
    if (real == QLatin1String("/usr/libexec/zirah-dictionary-fetch")) {
        id.key = QStringLiteral("zirah:dictionary");
        id.name = QStringLiteral("Dictionary");
        id.icon = QStringLiteral("org.zirah.Dictionary");
    }
    // Control Panel › Wallpaper (src/controlpanel/wallpaperfetch): its online
    // part, which fetches a picture from the More pictures shelf when someone
    // presses Get (zirah.org only: the rules 040/060-zirah-wallpapers-*.json)
    if (real == QLatin1String("/usr/libexec/zirah-wallpaper-fetch")) {
        id.key = QStringLiteral("zirah:wallpapers");
        id.name = QStringLiteral("Wallpapers");
        id.icon = QStringLiteral("org.zirah.ControlPanel");
    }
    // Windows apps (src/windows/fetch.cpp): their online part, which fetches a part of
    // Windows from Microsoft (the Visual Basic 6 runtime) when someone presses Get it
    // on its card (Microsoft Update's server only: 040/060-zirah-windows-parts-*.json)
    if (real == QLatin1String("/usr/libexec/zirah-windows-fetch")) {
        id.key = QStringLiteral("zirah:windows");
        id.name = QStringLiteral("Windows apps");
        id.icon = QStringLiteral("org.zirah.Installer");
    }
    // Zirah Chat (src/chat): its engine, Delta Chat's core, the only part of Chat
    // that goes online (to the chatmail relays it uses, and a second device nearby)
    if (real == QLatin1String("/usr/libexec/zirah/deltachat-rpc-server")) {
        id.key = QStringLiteral("zirah:chat");
        id.name = QStringLiteral("Chat");
        id.icon = QStringLiteral("org.zirah.Chat");
        id.origin = QStringLiteral("Came with Zirah: Zirah Chat’s sealed messages, through the relays it uses");
    }
    // Problem reports (src/problems): their sender, which takes a report the person
    // agreed to (or a question about one, by its number) to Zirah's report server
    // (reports.zirah.org only: the rules 045/065-zirah-problems-*.json)
    if (real == QLatin1String("/usr/libexec/zirah-problems-send")) {
        id.key = QStringLiteral("zirah:problems");
        id.name = QStringLiteral("Problem reports");
        id.icon = QStringLiteral("org.zirah.Help");
        id.origin = QStringLiteral("Came with Zirah: sends the problem reports you agreed to, to Zirah’s report server only");
    }
    // "Any VPN" (vpnrun/): asks an address which kind of VPN answers there, and how far
    // a provider's servers are. The VPN itself runs as the system, not as the person.
    if (real == QLatin1String("/usr/libexec/zirah/zirah-vpn-run")) {
        id.key = QStringLiteral("zirah:vpn");
        id.name = QStringLiteral("Add a VPN");
        id.icon = QStringLiteral("org.zirah.ControlPanel");
        id.origin = QStringLiteral("Came with Zirah: asks a VPN’s server which kind it is, and how far it is");
    }
    // Help from a friend (src/friend): the line to the other computer, and nothing but that
    if (real == QLatin1String("/usr/libexec/zirah/zirah-friend-line")) {
        id.key = QStringLiteral("zirah:friend");
        id.name = QStringLiteral("Help from a friend");
        id.icon = QStringLiteral("org.zirah.Friend");
        id.origin = QStringLiteral("Came with Zirah: finds a friend’s computer with a code, then goes straight there");
    }
    // Zirah Remote (src/remote): the line the shell starts while remote desktop is
    // on, for the Zirah Remote apps the person paired, and nothing but that
    if (real == QLatin1String("/usr/libexec/zirah/zirah-remote-line")) {
        id.key = QStringLiteral("zirah:remote");
        id.name = QStringLiteral("Remote desktop");
        id.icon = QStringLiteral("org.zirah.ControlPanel");
        id.origin = QStringLiteral("Came with Zirah: lets the Zirah Remote apps you paired reach this screen, while remote desktop is on");
    }
    // "Check for viruses" (src/viruscheck): ClamAV's own freshclam, in the checker's add-on,
    // which fetches the list of known viruses before a check (ClamAV's servers only: the
    // rules 040/060-zirah-viruses-*.json)
    if (real == QLatin1String("/usr/libexec/zirah/freshclam")) {
        id.key = QStringLiteral("zirah:viruses");
        id.name = QStringLiteral("Check for viruses");
        id.icon = QStringLiteral("org.zirah.VirusCheck");
        id.origin = QStringLiteral("Came with the virus check’s add-on: fetches ClamAV’s list of known viruses, before a check");
    }
    // Zirah Notes (src/notes): its picture helper, which fetches a Markdown
    // note's pictures from the sites the person allowed (by the bar over the page)
    if (real == QLatin1String("/usr/libexec/zirah-notes-pictures")) {
        id.key = QStringLiteral("zirah:notes");
        id.name = QStringLiteral("Notes");
        id.icon = QStringLiteral("org.zirah.Notes");
    }
    id.from = app.found ? app.name : QString();
    id.origin = id.builtin ? QStringLiteral("Came with Zirah") : QString();
    id.helper = Containers::isHelper(real);
    return id;
}

// Windows apps (src/windows/CONTRACT.md). Their programs run inside the app's walls
// with ZIRAH_WINDOWS_APP=<id> in their environment (the runtime gives their windows
// the app id zirah.windows.<id>.<program> by the same variable). The app's name and
// icon come from the person's own ~/.local/share/zirah/windows/apps/<id>/app.json,
// the home found from the process's owner, so a question reads "Notepad++ wants to
// go online". Its answers are kept by this service (kept): to the engine every Windows
// program is the same runtime file. Nor is it "Came with Zirah": the runtime did, the
// program it runs didn't. A program opened once (once-…), or one whose app isn't
// there, is named by its own file and asks for itself, run by run.
Identity Identities::windowsIdentity(uint pid, uint uid, const QString &exe, const QHash<QString, QString> &envIn)
{
    const QString cacheKey = QString::number(pid) + u'/' + startOf(pid);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (auto it = m_windows.constFind(cacheKey); it != m_windows.constEnd() && now - it->first < 60000 && it->second.uid == uid)
        return it->second;
    if (m_windows.size() > 512) m_windows.clear();

    Identity id;
    id.uid = uid;
    id.exe = exe;
    id.kind = QStringLiteral("app");
    id.kept = true;
    id.builtin = false;
    const QString win = (envIn.contains(QStringLiteral("ZIRAH_WINDOWS_APP")) ? envIn : environOf(pid)).value(QStringLiteral("ZIRAH_WINDOWS_APP"));
    static const QRegularExpression validId(QStringLiteral("^[a-z0-9-]{1,40}$"));
    const bool valid = validId.match(win).hasMatch();

    // The program's own file: the runtime starts a program with its Windows path as
    // argv[0] (C:\Program Files\Notepad++\notepad++.exe); anything else (the runtime's
    // own helpers) is just "a Windows program"
    const QString argv0 = cmdlineOf(pid).value(0);
    QString program = argv0.contains(u'\\') ? shortened(argv0.section(u'\\', -1).trimmed()) : QString();
    if (program.contains(u'/')) program.clear();

    const QString home = homeOf(uid);
    if (valid && !win.startsWith(QLatin1String("once-")) && !home.isEmpty()) {
        const QString dir = home + QStringLiteral("/.local/share/zirah/windows/apps/") + win;
        const QJsonObject o = QJsonDocument::fromJson(readSmallFile(dir + QStringLiteral("/app.json"), 4 << 20)).object();
        const QString name = o.value(QLatin1String("name")).toString().simplified();
        if (o.value(QLatin1String("id")).toString() == win && !name.isEmpty()) {
            id.key = QStringLiteral("windows:") + win;
            id.name = shortened(name);
            id.origin = QStringLiteral("A Windows app, in walls of its own");
            // The icon of the program that's running (by its file), else the app's first
            const QJsonArray programs = o.value(QLatin1String("programs")).toArray();
            QString icon;
            for (const QJsonValue &v : programs) {
                const QJsonObject pr = v.toObject();
                const QString file = pr.value(QLatin1String("exe")).toString().section(u'\\', -1);
                if (icon.isEmpty() || (!program.isEmpty() && file.compare(program, Qt::CaseInsensitive) == 0)) {
                    const QString rel = pr.value(QLatin1String("icon")).toString();
                    if (!rel.isEmpty() && !rel.startsWith(u'/') && !rel.split(u'/').contains(QStringLiteral("..")) && QFileInfo(dir + u'/' + rel).isFile())
                        icon = dir + u'/' + rel;
                }
            }
            id.icon = icon.isEmpty() ? QStringLiteral("application-x-ms-dos-executable") : icon;
            m_windows.insert(cacheKey, {now, id});
            return id;
        }
    }
    // Opened once, or an app that isn't (or is no longer) the person's: by its file,
    // its answers for this run only
    id.name = program.isEmpty() ? QStringLiteral("Windows program") : program;
    id.key = QStringLiteral("windows-once:") + (valid ? win : QStringLiteral("unknown")) + u'/' + id.name.toLower();
    id.icon = QStringLiteral("application-x-ms-dos-executable");
    id.origin = win.startsWith(QLatin1String("once-")) ? QStringLiteral("A Windows program opened once, in walls of its own")
                                                       : QStringLiteral("A Windows program");
    m_windows.insert(cacheKey, {now, id});
    return id;
}

Identity Identities::identifyPid(uint pid)
{
    uint uid = 0;
    const QString status = readText(QStringLiteral("/proc/%1/status").arg(pid));
    for (const QString &line : status.split(u'\n'))
        if (line.startsWith(QLatin1String("Uid:"))) { uid = line.section(u'\t', 1, 1).toUInt(); break; }
    return identify(pid, uid, QString(), {});
}

// ---- Containers ---------------------------------------------------------

bool Containers::isHelper(const QString &exe)
{
    // passt carries virtual machines' traffic (Lockers): one not matched to a
    // VM is never let through as a whole either
    return isPasta(exe) || exe == kRootlessport || isPasst(exe);
}

const Containers::Scan &Containers::scan(uint uid, bool fresh)
{
    const qint64 t = QDateTime::currentMSecsSinceEpoch();
    Scan &s = m_scans[uid];
    if (s.at && t - s.at < (fresh ? 250 : 2000)) return s;
    s = Scan();
    s.at = t;
    const QHash<QString, QStringList> shared = sharedNetworks(uid);
    s.dnsLists = !shared.isEmpty();
    const QDir proc(QStringLiteral("/proc"));
    for (const QString &name : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        const uint pid = name.toUInt(&ok);
        if (!ok || QFileInfo(proc.filePath(name)).ownerId() != uid) continue;
        const QString exe = QFile::symLinkTarget(proc.filePath(name) + QStringLiteral("/exe"));
        if (isPasta(exe)) {
            const QString ns = argAfter(cmdlineOf(pid), QStringLiteral("--netns"));
            if (!ns.isEmpty()) s.ownPasta.insert(ns);
            continue;
        }
        if (exe != kConmon) continue;
        const QStringList args = cmdlineOf(pid);
        Ctr c;
        QString bundle;
        for (int i = 0; i + 1 < args.size(); ++i) {
            if (args[i] == QLatin1String("-c") || args[i] == QLatin1String("--cid")) c.id = args[i + 1];
            else if (args[i] == QLatin1String("-n") || args[i] == QLatin1String("--name")) c.name = args[i + 1];
            else if (args[i] == QLatin1String("-b") || args[i] == QLatin1String("--bundle")) bundle = args[i + 1];
        }
        if (c.id.isEmpty() || c.name.isEmpty()) continue;
        c.networks = shared.value(c.id);
        // conmon's child runs in the container
        const uint kid = readText(QStringLiteral("/proc/%1/task/%1/children").arg(pid), 4096).simplified().section(u' ', 0, 0).toUInt();
        if (kid) {
            c.ns = netNsOf(kid);
            c.online = onlineNs(kid);
        }
        const QJsonObject spec = ociSpec(bundle, uid);
        if (!spec.isEmpty()) {
            bool netEntry = false;
            for (const QJsonValue &v : spec.value(QLatin1String("linux")).toObject().value(QLatin1String("namespaces")).toArray()) {
                const QJsonObject n = v.toObject();
                if (n.value(QLatin1String("type")).toString() != QLatin1String("network")) continue;
                netEntry = true;
                c.netns = n.value(QLatin1String("path")).toString();
            }
            c.hostNet = !netEntry;
            const QJsonObject ann = spec.value(QLatin1String("annotations")).toObject();
            c.box = ann.value(QLatin1String("org.zirah.box")).toString() == QLatin1String("1");
            c.system = ann.value(QLatin1String("org.zirah.box.system")).toString();
            c.project = ann.value(QLatin1String("com.docker.compose.project")).toString();
        }
        s.ctrs.append(c);
    }
    return s;
}

Identity Containers::identify(uint pid, uint uid, const QString &exe)
{
    const qint64 t = QDateTime::currentSecsSinceEpoch();
    const QString cacheKey = QString::number(pid) + u'/' + startOf(pid);
    if (auto it = m_byPid.constFind(cacheKey); it != m_byPid.constEnd()) {
        // Shared pastas and misses are looked at again soon: containers come and go
        const qint64 keep = !it->second.valid() ? 2 : it->second.key.startsWith(QLatin1String("container:")) ? 30 : 4;
        if (t - it->first < keep) return it->second;
    }
    if (m_byPid.size() > 512) m_byPid.clear();

    Identity id;
    QList<Ctr> found;
    bool shared = false;
    const QString netns = isPasta(exe) ? argAfter(cmdlineOf(pid), QStringLiteral("--netns")) : QString();
    const quint64 ownNs = exe == kRootlessport ? netNsOf(pid) : 0;
    const QString cid = !isPasta(exe) && exe != kRootlessport ? containerIdOf(pid) : QString();
    const auto match = [&](const Scan &s) {
        found.clear();
        if (isPasta(exe)) {
            if (netns.contains(QLatin1String("/containers/networks/rootless-netns/"))) {
                // The shared one: the containers on a network without a pasta of their own
                shared = true;
                for (const Ctr &c : s.ctrs)
                    if (s.dnsLists ? !c.networks.isEmpty() : (!c.hostNet && c.online && !c.netns.isEmpty() && !s.ownPasta.contains(c.netns))) found << c;
            } else if (!netns.isEmpty()) {
                for (const Ctr &c : s.ctrs)
                    if (c.netns == netns) found << c;
            }
        } else if (ownNs) {
            for (const Ctr &c : s.ctrs)
                if (c.ns == ownNs) found << c;
        } else if (!cid.isEmpty()) {
            for (const Ctr &c : s.ctrs)
                if (c.id == cid) found << c;
        }
    };
    if (netns.isEmpty() && !ownNs && cid.isEmpty()) {
        m_byPid.insert(cacheKey, {t, id});
        return id;
    }
    match(scan(uid, false));
    // A container just started (its first connection, or its port) may be
    // newer than the last look: look again before giving up
    if (found.isEmpty()) match(scan(uid, true));
    if (!found.isEmpty() || shared) id = named(found, uid, exe);
    qCDebug(lcCtr) << "pid" << pid << exe << (netns.isEmpty() ? (cid.isEmpty() ? QString::number(ownNs) : cid.left(12)) : netns)
                   << "->" << (id.valid() ? id.key : QStringLiteral("(none)")) << "of" << m_scans.value(uid).ctrs.size() << "containers";
    m_byPid.insert(cacheKey, {t, id});
    return id;
}

Identity Containers::named(const QList<Ctr> &ctrs, uint uid, const QString &exe) const
{
    Identity id;
    id.uid = uid;
    id.kind = QStringLiteral("container");
    id.icon = QStringLiteral("org.zirah.Lockers");
    id.exe = exe;
    // A pod's infra container only holds the network for the others; a
    // container restarting has two conmons for a moment (one leaving) that
    // share its bundle, so each name counts once
    QList<Ctr> list;
    QStringList names;
    for (const Ctr &c : ctrs) {
        if (names.contains(c.name) || (ctrs.size() > 1 && c.name.endsWith(QLatin1String("-infra")))) continue;
        list << c;
        names << c.name;
    }
    QSet<QString> projects;
    for (const Ctr &c : list) {
        QString p = c.project;
        // compose names its networks <project>_<network>
        for (const QString &net : c.networks)
            if (p.isEmpty() && net.lastIndexOf(u'_') > 0) p = net.left(net.lastIndexOf(u'_'));
        projects.insert(p);
    }
    names.sort();
    // One project, or none known (then the names are all there is); several stay apart
    QString project = projects.size() == 1 ? *projects.cbegin() : QString();
    if (project.isEmpty() && projects.contains(QString())) project = projectOf(names);

    if (list.size() == 1) {
        const Ctr &c = list.first();
        id.key = QStringLiteral("container:") + c.name;
        id.name = c.name;
        id.box = c.box;
        id.system = c.system;
        id.origin = c.box ? (c.system.isEmpty() ? QStringLiteral("A Linux box in Lockers") : QStringLiteral("A Linux box in Lockers · %1").arg(c.system))
                  : !project.isEmpty() && c.name.startsWith(project) ? QStringLiteral("A container in Lockers · project %1").arg(project)
                                                                     : QStringLiteral("A container in Lockers");
    } else if (!project.isEmpty()) {
        id.key = QStringLiteral("project:") + project;
        id.name = project;
        id.origin = QStringLiteral("A project in Lockers: %1").arg(names.join(QStringLiteral(", ")));
    } else {
        id.key = QStringLiteral("containers:shared");
        id.name = list.isEmpty() ? QStringLiteral("Containers") : QStringLiteral("Containers on shared networks");
        id.origin = list.isEmpty() ? QStringLiteral("Containers in Lockers") : QStringLiteral("In Lockers: %1").arg(names.join(QStringLiteral(", ")));
    }
    return id;
}
