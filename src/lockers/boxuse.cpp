#include "boxuse.h"

#include <QDir>
#include <QFile>
#include <QHash>
#include <QSet>
#include <unistd.h>

namespace lockers
{
// By the kernel's name (cut at 15 characters)
static const QSet<QString> kHelpers{
    "xwayland-satell", "Xwayland",
    "dbus-daemon", "dbus-launch", "dbus-broker", "dbus-broker-lau",
    "at-spi-bus-laun", "at-spi2-registr", "dconf-service", "gconfd-2", "xfconfd",
    "xdg-desktop-por", "xdg-document-po", "xdg-permission-", "fusermount3", "fusermount",
    "kded5", "kded6", "kiod5", "kiod6", "kglobalacceld", "kglobalaccel5",
    "gpg-agent", "keyboxd", "dirmngr", "scdaemon"};

bool boxHelper(const QString &comm)
{
    return kHelpers.contains(comm) || comm.startsWith(QLatin1String("gvfsd")) || comm.startsWith(QLatin1String("gvfs-"));
}
static bool isHelper(const BoxProgram &p) { return boxHelper(p.comm); }

static QString nameOf(const BoxProgram &p)
{
    // "nginx: master process /usr/sbin/nginx", "/usr/bin/python3", "-bash"
    QString n = p.args.value(0).section(QLatin1Char(' '), 0, 0).section(QLatin1Char('/'), -1);
    while (n.endsWith(QLatin1Char(':'))) n.chop(1);
    if (n.startsWith(QLatin1Char('-'))) n.remove(0, 1);
    return n.isEmpty() ? p.comm : n;
}

// A shell waiting for what's typed, not one running a script or a command
static bool isPrompt(const BoxProgram &p)
{
    static const QSet<QString> shells{"sh", "bash", "zsh", "fish", "dash", "ash", "ksh", "mksh", "tcsh", "csh"};
    static const QSet<QString> options{"-l", "-i", "-il", "-li", "--login", "--norc", "--noprofile"};
    if (!p.terminal || !shells.contains(nameOf(p))) return false;
    for (qsizetype i = 1; i < p.args.size(); ++i)
        if (!options.contains(p.args.at(i))) return false;
    return true;
}

BoxUse judge(const QList<BoxProgram> &programs)
{
    BoxUse use;
    use.running = !programs.isEmpty();
    QSet<int> here, closed;
    for (const BoxProgram &p : programs) {
        here << p.pid;
        if (p.windowGone) closed << p.session;
    }
    // What keeps the box alive: "podman-init -- sleep infinity", the oldest
    // program here, and the sleep it started at once
    const BoxProgram *init = nullptr;
    for (const BoxProgram &p : programs)
        if (!here.contains(p.parent) && (!init || p.started < init->started || (p.started == init->started && p.pid < init->pid))) init = &p;
    const bool keeper = init && init->args.size() >= 2 && init->args.last() == QLatin1String("infinity")
        && init->args.at(init->args.size() - 2) == QLatin1String("sleep");
    for (const BoxProgram &p : programs) {
        if (p.state == 'Z' || p.state == 'X') continue;
        if (keeper && (&p == init || (p.parent == init->pid && p.started - init->started <= 300 && p.args == QStringList{"sleep", "infinity"}))) continue;
        if (isHelper(p)) continue;
        if (isPrompt(p)) {
            if (!closed.contains(p.session)) ++use.terminals;
            continue;
        }
        if (const QString n = nameOf(p); !use.programs.contains(n)) use.programs << n;
    }
    return use;
}

static QByteArray readAll(const QString &path)
{
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// /proc/PID/stat after the name (which may hold spaces and brackets):
// 0 state, 1 parent, 3 session, 4 terminal, 19 start time
static QList<QByteArray> statOf(int pid, QString *comm = nullptr)
{
    const QByteArray s = readAll(QStringLiteral("/proc/%1/stat").arg(pid));
    const int open = s.indexOf('('), close = s.lastIndexOf(')');
    if (open < 0 || close < open) return {};
    if (comm) *comm = QString::fromUtf8(s.mid(open + 1, close - open - 1));
    const QList<QByteArray> f = s.mid(close + 2).split(' ');
    return f.size() > 19 ? f : QList<QByteArray>();
}

static bool windowGone(int pid)
{
    // "PID:START": the podman that shows this session in a terminal window
    for (const QByteArray &e : readAll(QStringLiteral("/proc/%1/environ").arg(pid)).split('\0')) {
        if (!e.startsWith("ZIRAH_BOX_CLIENT=")) continue;
        const QList<QByteArray> v = e.mid(QByteArrayView("ZIRAH_BOX_CLIENT=").size()).split(':');
        if (v.size() != 2 || v.at(0).toInt() <= 0) return false;
        return statOf(v.at(0).toInt()).value(19) != v.at(1);
    }
    return false;   // not started by zirah-box, or by one before 12 Dec 2026: nobody knows
}

static QString containersDir()
{
    static const QString dir = QStringLiteral("/sys/fs/cgroup/user.slice/user-%1.slice/user@%1.service/user.slice/").arg(getuid());
    return dir;
}

QStringList runningContainers()
{
    QStringList ids;
    for (const QString &d : QDir(containersDir()).entryList({QStringLiteral("libpod-*.scope")}, QDir::Dirs)) {
        const QString id = d.mid(7, d.size() - 13);
        if (id.size() == 64) ids << id;   // not libpod-conmon-ID.scope
    }
    return ids;
}

static void programsIn(const QString &dir, QList<BoxProgram> *out)
{
    for (const QByteArray &l : readAll(dir + QStringLiteral("/cgroup.procs")).split('\n')) {
        BoxProgram p;
        p.pid = l.toInt();
        const QList<QByteArray> f = p.pid > 0 ? statOf(p.pid, &p.comm) : QList<QByteArray>();
        if (f.isEmpty()) continue;
        p.state = f.at(0).isEmpty() ? 'S' : f.at(0).at(0);
        p.parent = f.at(1).toInt();
        p.session = f.at(3).toInt();
        p.terminal = f.at(4).toInt() != 0;
        p.started = f.at(19).toULongLong();
        QByteArray args = readAll(QStringLiteral("/proc/%1/cmdline").arg(p.pid));
        while (args.endsWith('\0')) args.chop(1);
        for (const QByteArray &a : args.split('\0')) p.args << QString::fromUtf8(a);
        p.windowGone = p.terminal && p.pid == p.session && windowGone(p.pid);
        *out << p;
    }
    for (const QString &d : QDir(dir).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) programsIn(dir + QLatin1Char('/') + d, out);
}

BoxUse boxUse(const QString &containerId)
{
    const QString dir = containersDir() + QStringLiteral("libpod-%1.scope").arg(containerId);
    QList<BoxProgram> programs;
    programsIn(dir, &programs);
    BoxUse use = judge(programs);
    for (const QByteArray &l : readAll(dir + QStringLiteral("/cpu.stat")).split('\n'))
        if (l.startsWith("usage_usec ")) use.cpu = l.mid(11).toULongLong();
    return use;
}

static void pidsIn(const QString &dir, QList<int> *out)
{
    for (const QByteArray &l : readAll(dir + QStringLiteral("/cgroup.procs")).split('\n'))
        if (const int pid = l.toInt(); pid > 0) *out << pid;
    for (const QString &d : QDir(dir).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) pidsIn(dir + QLatin1Char('/') + d, out);
}
QList<int> boxPids(const QString &containerId)
{
    QList<int> pids;
    pidsIn(containersDir() + QStringLiteral("libpod-%1.scope").arg(containerId), &pids);
    return pids;
}

QString boxLockFile(const QString &box)
{
    QString run = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (run.isEmpty()) run = QStringLiteral("/run/user/%1").arg(getuid());
    return run + QStringLiteral("/zirah-lockers/") + box + QStringLiteral(".lock");
}
}
