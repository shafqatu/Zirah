#include "monitor.h"
#include "opener.h"
#include "rowsmodel.h"
#include "sysfacts.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QMutex>
#include <QProcess>
#include <QRegularExpression>
#include <QSet>
#include <QThread>
#include <QtConcurrent>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <signal.h>
#include <sys/statvfs.h>
#include <unistd.h>

using ferrix::humanSize;
using ferrix::readLine;

struct SystemMonitor::Sample
{
    struct Proc
    {
        int pid = 0, ppid = 0, threads = 1;
        QString comm, cgroup;
        char state = 'S';
        quint64 ticks = 0;
        qint64 mem = 0;          // private memory (anonymous + shared memory), bytes
        qint64 io = -1;          // bytes read + written so far; -1 when not ours to read
        uint uid = 0;
        QString windowsApp;      // a Windows app's process (FERRIX_WINDOWS_APP): the app's id
    };
    struct WindowsApp { QString name, picture; };
    QHash<QString, WindowsApp> windowsApps;   // id → its name and icon (app.json)
    QList<Proc> procs;
    quint64 totalTicks = 0, idleTicks = 0;
    QHash<QString, qint64> mem;     // /proc/meminfo, bytes
    quint64 diskSectors = 0, diskBusyMs = 0, diskReadSectors = 0, diskWriteSectors = 0;
    qint64 diskTotal = 0, diskFree = 0;
    quint64 netIn = 0, netOut = 0;
    QStringList netNames, addresses;
    double mhz = 0, tempC = -1, uptime = 0;
    int gpuBusy = -1;
    QHash<int, QString> windowApps;   // pid → app id of a window it shows
    qint64 at = 0;
};

namespace
{
QByteArray readSmall(const QString &path, qint64 max = 16384)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.read(max);
}

// The disk "/" lives on, below partitions and device-mapper layers
QString rootDisk()
{
    QFile mounts("/proc/self/mountinfo");
    QString source;
    if (mounts.open(QIODevice::ReadOnly))
        // readAll, not atEnd(): /proc files report size 0 (QFile::atEnd() is true at once)
        for (const QByteArray &row : mounts.readAll().split('\n')) {
            const QStringList f = QString::fromUtf8(row).split(' ');
            if (f.size() < 10 || f.at(4) != "/") continue;
            const int dash = f.indexOf("-");
            if (dash > 0 && dash + 2 < f.size()) source = f.at(dash + 2);
        }
    QString dev = QFileInfo(QFileInfo(source).canonicalFilePath()).fileName();
    for (int depth = 0; depth < 6 && !dev.isEmpty(); ++depth) {
        const QStringList slaves = QDir("/sys/class/block/" + dev + "/slaves").entryList(QDir::NoDotAndDotDot | QDir::AllEntries);
        if (!slaves.isEmpty()) { dev = slaves.first(); continue; }
        if (QFileInfo::exists("/sys/class/block/" + dev + "/partition"))
            dev = QFileInfo(QFileInfo("/sys/class/block/" + dev).canonicalFilePath()).dir().dirName();
        break;
    }
    return dev;
}

// Windows apps (src/windows/CONTRACT.md): every process of one (its programs, the
// runtime's server and helpers) has FERRIX_WINDOWS_APP=<id> in its environment.
// Read once per process (pid and start time), only for the person's own.
QString windowsAppOf(int pid, const QByteArray &start)
{
    static QMutex lock;
    static QHash<QByteArray, QString> known;   // "pid/start" → id or ""
    const QByteArray key = QByteArray::number(pid) + '/' + start;
    QMutexLocker locked(&lock);
    if (auto it = known.constFind(key); it != known.constEnd()) return *it;
    if (known.size() > 4096) known.clear();
    QString id;
    QFile f(QStringLiteral("/proc/%1/environ").arg(pid));
    // readAll: /proc files say their size is 0
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &kv : f.readAll().split('\0'))
            if (kv.startsWith("FERRIX_WINDOWS_APP=")) { id = QString::fromUtf8(kv.mid(19)); break; }
    static const QRegularExpression valid(QStringLiteral("^[a-z0-9-]{1,40}$"));
    if (!valid.match(id).hasMatch()) id.clear();
    known.insert(key, id);
    return id;
}

// A Windows app's name and icon from its app.json; a program opened once has none
SystemMonitor::Sample::WindowsApp windowsAppInfo(const QString &id)
{
    SystemMonitor::Sample::WindowsApp a;
    if (id.startsWith(QLatin1String("once-"))) return a;
    const QString dir = QDir::homePath() + QStringLiteral("/.local/share/ferrix/windows/apps/") + id;
    QFile f(dir + QStringLiteral("/app.json"));
    if (!f.open(QIODevice::ReadOnly) || f.size() > 4 * 1024 * 1024) return a;
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    if (o.value("id").toString() != id) return a;
    a.name = o.value("name").toString().simplified();
    const QString icon = o.value("programs").toArray().first().toObject().value("icon").toString();
    if (!icon.isEmpty() && !icon.startsWith(u'/') && !icon.split(u'/').contains(QStringLiteral("..")) && QFileInfo(dir + u'/' + icon).isFile())
        a.picture = dir + u'/' + icon;
    return a;
}

SystemMonitor::Sample collect(const QString &disk)
{
    SystemMonitor::Sample s;
    s.at = QDateTime::currentMSecsSinceEpoch();
    const long pageSize = sysconf(_SC_PAGESIZE);
    Q_UNUSED(pageSize);
    // processor
    {
        const QList<QByteArray> f = readSmall("/proc/stat", 4096).split('\n').value(0).simplified().split(' ');
        for (int i = 1; i < f.size() && i <= 8; ++i) s.totalTicks += f.at(i).toULongLong();
        s.idleTicks = f.value(4).toULongLong() + f.value(5).toULongLong();
    }
    // processes
    for (const QString &name : QDir("/proc").entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool ok = false;
        const int pid = name.toInt(&ok);
        if (!ok) continue;
        const QString base = "/proc/" + name;
        const QByteArray stat = readSmall(base + "/stat", 2048);
        const int open = stat.indexOf('('), close = stat.lastIndexOf(')');
        if (open < 0 || close < open) continue;
        const QList<QByteArray> f = stat.mid(close + 2).split(' ');
        if (f.size() < 20) continue;
        const quint64 flags = f.at(6).toULongLong();
        if (flags & 0x00200000) continue;   // kernel threads
        SystemMonitor::Sample::Proc p;
        p.pid = pid;
        p.comm = QString::fromUtf8(stat.mid(open + 1, close - open - 1));
        p.state = f.at(0).isEmpty() ? 'S' : f.at(0).at(0);
        p.ppid = f.at(1).toInt();
        p.ticks = f.at(11).toULongLong() + f.at(12).toULongLong();
        p.threads = f.at(17).toInt();
        for (const QByteArray &l : readSmall(base + "/status", 4096).split('\n')) {
            if (l.startsWith("Uid:")) p.uid = l.mid(4).simplified().split(' ').value(0).toUInt();
            else if (l.startsWith("RssAnon:") || l.startsWith("RssShmem:")) p.mem += l.mid(l.indexOf(':') + 1).simplified().split(' ').value(0).toLongLong() * 1024;
        }
        for (const QByteArray &l : readSmall(base + "/cgroup", 4096).split('\n'))
            if (l.startsWith("0::")) { p.cgroup = QString::fromUtf8(l.mid(3)); break; }
        const QByteArray io = readSmall(base + "/io", 1024);
        if (!io.isEmpty()) {
            p.io = 0;
            for (const QByteArray &l : io.split('\n'))
                if (l.startsWith("read_bytes:") || l.startsWith("write_bytes:")) p.io += l.mid(l.indexOf(':') + 1).trimmed().toLongLong();
        }
        if (p.uid == getuid() && !p.cgroup.startsWith(QLatin1String("/system.slice/"))) {
            p.windowsApp = windowsAppOf(pid, f.at(19));
            if (!p.windowsApp.isEmpty() && !s.windowsApps.contains(p.windowsApp)) s.windowsApps.insert(p.windowsApp, windowsAppInfo(p.windowsApp));
        }
        if (p.comm.size() == 15) {   // the kernel cuts names at 15 characters; the command line has all of it
            const QByteArray cmd = readSmall(base + "/cmdline", 512);
            const QString arg0 = QFileInfo(QString::fromUtf8(cmd.left(cmd.indexOf('\0')))).fileName();
            if (arg0.startsWith(p.comm)) p.comm = arg0;
        }
        s.procs << p;
    }
    // memory
    for (const QByteArray &l : readSmall("/proc/meminfo", 8192).split('\n')) {
        const int colon = l.indexOf(':');
        if (colon > 0) s.mem.insert(QString::fromLatin1(l.left(colon)), l.mid(colon + 1).simplified().split(' ').value(0).toLongLong() * 1024);
    }
    // disk
    for (const QByteArray &l : readSmall("/proc/diskstats", 65536).split('\n')) {
        const QList<QByteArray> f = l.simplified().split(' ');
        if (f.size() < 14 || QString::fromLatin1(f.at(2)) != disk) continue;
        s.diskReadSectors = f.at(5).toULongLong();
        s.diskWriteSectors = f.at(9).toULongLong();
        s.diskSectors = s.diskReadSectors + s.diskWriteSectors;
        s.diskBusyMs = f.at(12).toULongLong();
    }
    struct statvfs vfs;
    if (statvfs("/", &vfs) == 0) {
        s.diskTotal = qint64(vfs.f_blocks) * vfs.f_frsize;
        s.diskFree = qint64(vfs.f_bavail) * vfs.f_frsize;
    }
    // network
    for (const QByteArray &l : readSmall("/proc/net/dev", 65536).split('\n')) {
        const int colon = l.indexOf(':');
        if (colon < 0) continue;
        const QString ifname = QString::fromLatin1(l.left(colon).trimmed());
        if (ifname == "lo") continue;
        const QList<QByteArray> f = l.mid(colon + 1).simplified().split(' ');
        if (f.size() < 9) continue;
        s.netIn += f.at(0).toULongLong();
        s.netOut += f.at(8).toULongLong();
        if (f.at(0).toULongLong() + f.at(8).toULongLong() > 0) s.netNames << ifname;
    }
    struct ifaddrs *ifs = nullptr;
    if (getifaddrs(&ifs) == 0) {
        for (auto *i = ifs; i; i = i->ifa_next) {
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || (i->ifa_flags & IFF_LOOPBACK)) continue;
            char buf[INET_ADDRSTRLEN] = {};
            inet_ntop(AF_INET, &reinterpret_cast<sockaddr_in *>(i->ifa_addr)->sin_addr, buf, sizeof buf);
            s.addresses << QString::fromLatin1(buf);
        }
        freeifaddrs(ifs);
    }
    // speed, temperature, uptime, GPU
    {
        double sum = 0; int n = 0;
        for (const QString &cpu : QDir("/sys/devices/system/cpu").entryList({"cpu[0-9]*"}, QDir::Dirs)) {
            const double khz = readLine("/sys/devices/system/cpu/" + cpu + "/cpufreq/scaling_cur_freq").toDouble();
            if (khz > 0) { sum += khz; ++n; }
        }
        if (n) s.mhz = sum / n / 1000.0;
        for (const QString &zone : QDir("/sys/class/thermal").entryList({"thermal_zone*"}, QDir::Dirs)) {
            const QString type = readLine("/sys/class/thermal/" + zone + "/type").toLower();
            if (!(type.contains("cpu") || type.contains("pkg") || type.contains("soc") || type.contains("k10temp") || type.contains("acpitz"))) continue;
            const double t = readLine("/sys/class/thermal/" + zone + "/temp").toDouble() / 1000.0;
            if (t > 0 && t < 150) { s.tempC = qMax(s.tempC, t); }
        }
        s.uptime = readLine("/proc/uptime").section(' ', 0, 0).toDouble();
        for (const QString &card : QDir("/sys/class/drm").entryList({"card[0-9]"}, QDir::Dirs | QDir::System)) {
            const QString busy = readLine("/sys/class/drm/" + card + "/device/gpu_busy_percent");
            if (!busy.isEmpty()) { s.gpuBusy = busy.toInt(); break; }
        }
    }
    // which processes show windows (the shell knows, from the compositor)
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (bus.isConnected()) {
        QDBusMessage m = QDBusMessage::createMethodCall("org.ferrix.Shell", "/org/ferrix/Shell", "org.ferrix.Shell", "Windows");
        const QDBusReply<QString> reply = bus.call(m, QDBus::Block, 800);
        if (reply.isValid())
            for (const QJsonValue &v : QJsonDocument::fromJson(reply.value().toUtf8()).array())
                s.windowApps.insert(v.toObject().value("pid").toInt(), v.toObject().value("app").toString());
    }
    return s;
}

// Names people know for parts of the desktop and the system
QString friendlyProcess(const QString &comm)
{
    static const QHash<QString, QString> names{
        {"wayfire", QT_TRANSLATE_NOOP("Monitor", "Window manager")}, {"ferrix-shell", QT_TRANSLATE_NOOP("Monitor", "Desktop (shell)")},
        {"swayidle", QT_TRANSLATE_NOOP("Monitor", "Screen lock timer")}, {"systemd-cat", QT_TRANSLATE_NOOP("Monitor", "Log helper")},
        {"ferrix-session", QT_TRANSLATE_NOOP("Monitor", "Session")}, {"greetd", QT_TRANSLATE_NOOP("Monitor", "Sign-in")},
        {"wlsunset", QT_TRANSLATE_NOOP("Monitor", "Night light")}, {"ferrix-lock", QT_TRANSLATE_NOOP("Monitor", "Lock screen")},
        {"ferrix-greeter", QT_TRANSLATE_NOOP("Monitor", "Sign-in screen")}};
    const QString n = names.value(comm);
    return n.isEmpty() ? comm : QCoreApplication::translate("Monitor", n.toUtf8().constData());
}
QString friendlyUnit(const QString &unit)
{
    static const QHash<QString, QString> names{
        {"pipewire.service", QT_TRANSLATE_NOOP("Monitor", "Sound server")}, {"wireplumber.service", QT_TRANSLATE_NOOP("Monitor", "Sound devices")},
        {"pipewire-pulse.service", QT_TRANSLATE_NOOP("Monitor", "Sound for older apps")}, {"dbus.service", QT_TRANSLATE_NOOP("Monitor", "Message bus")},
        {"dbus-broker.service", QT_TRANSLATE_NOOP("Monitor", "Message bus")},
        {"xdg-desktop-portal.service", QT_TRANSLATE_NOOP("Monitor", "Portals")}, {"xdg-document-portal.service", QT_TRANSLATE_NOOP("Monitor", "File portal")},
        {"xdg-permission-store.service", QT_TRANSLATE_NOOP("Monitor", "Permission store")}, {"at-spi-dbus-bus.service", QT_TRANSLATE_NOOP("Monitor", "Accessibility bus")},
        {"init.scope", QT_TRANSLATE_NOOP("Monitor", "Service manager")}};
    const QString n = names.value(unit);
    return n.isEmpty() ? QString() : QCoreApplication::translate("Monitor", n.toUtf8().constData());
}

// An app that left no name behind (removed while it runs): "org.example.PhotoFrame"
// is "Photo Frame", "foo-bar" stays
QString readableId(const QString &id)
{
    if (id.count(u'.') < 2) return id;
    QString last = id.section(u'.', -1);
    static const QRegularExpression word(QStringLiteral("(?<=[a-z0-9])(?=[A-Z])"));
    return last.replace(word, QStringLiteral(" "));
}

QString rate(double bytesPerSecond)
{
    if (bytesPerSecond < 1) return QStringLiteral("0 MB/s");
    if (bytesPerSecond < 1e6) return QLocale().toString(bytesPerSecond / 1e3, 'f', 0) + " kB/s";
    return QLocale().toString(bytesPerSecond / 1e6, 'f', 1) + " MB/s";
}
QString bits(double bytesPerSecond)
{
    const double b = bytesPerSecond * 8;
    if (b < 1e6) return QLocale().toString(b / 1e3, 'f', b < 1e4 ? 1 : 0) + " kbps";
    return QLocale().toString(b / 1e6, 'f', 1) + " Mbps";
}
QString gb(qint64 bytes) { return QLocale().toString(bytes / 1e9, 'f', bytes < 1e10 ? 1 : 0) + " GB"; }
QString duration(double seconds)
{
    const int m = int(seconds / 60), h = m / 60, d = h / 24;
    if (d > 0) return QObject::tr("%1 d %2 h").arg(d).arg(h % 24);
    if (h > 0) return QObject::tr("%1 h %2 min").arg(h).arg(m % 60);
    return QObject::tr("%1 min").arg(m);
}
}

SystemMonitor::SystemMonitor(QObject *parent)
    : QObject(parent),
      m_view(new ferrix::RowsModel({"key", "kind", "name", "category", "appId", "cpu", "mem", "memText", "disk", "diskText",
                                    "count", "note", "canEnd", "command", "energy", "label", "picture"}, this))
{
    // The processor's name, once
    QProcess p;
    p.start("lscpu", {"-J"});
    p.waitForFinished(3000);
    for (const QJsonValue &v : QJsonDocument::fromJson(p.readAllStandardOutput()).object().value("lscpu").toArray()) {
        const QJsonObject o = v.toObject();
        const QString f = o.value("field").toString();
        if ((f == "Model name:" || (f == "Vendor ID:" && m_cpuModel.isEmpty())) && o.value("data").toString() != "-")
            m_cpuModel = o.value("data").toString();
    }
    m_timer.setInterval(1500);
    connect(&m_timer, &QTimer::timeout, this, &SystemMonitor::tick);
    m_timer.start();
    tick();
    refreshServices();
}

void SystemMonitor::setPaused(bool p)
{
    if (p == m_paused) return;
    m_paused = p;
    emit pausedChanged();
}

void SystemMonitor::tick()
{
    if (m_busy || m_paused) return;
    m_busy = true;
    static const QString disk = rootDisk();
    auto *w = new QFutureWatcher<Sample>(this);
    connect(w, &QFutureWatcher<Sample>::finished, this, [this, w] {
        apply(w->result());
        w->deleteLater();
        m_busy = false;
    });
    w->setFuture(QtConcurrent::run([] { return collect(disk); }));
}

void SystemMonitor::apply(const Sample &s)
{
    const double dt = m_lastAt ? qMax<qint64>(1, s.at - m_lastAt) / 1000.0 : 0;
    const quint64 dTotal = m_lastTotalTicks && s.totalTicks > m_lastTotalTicks ? s.totalTicks - m_lastTotalTicks : 0;
    const quint64 dIdle = s.idleTicks > m_lastIdleTicks ? s.idleTicks - m_lastIdleTicks : 0;
    const double cpu = dTotal ? qBound(0.0, 100.0 * (dTotal - qMin(dIdle, dTotal)) / dTotal, 100.0) : 0;
    const uint me = getuid();

    // ---- process rows, grouped by app or service -----------------------------
    struct Row { QString key, name, category, appId, unit, note, picture; double cpu = 0; qint64 mem = 0; double disk = 0; bool diskKnown = true;
                 int count = 0, threads = 0; bool mine = true, window = false; QList<int> pids; QString comm; };
    QHash<QString, Row> rows;
    QHash<int, quint64> ticksNow, ioNow;
    int threads = 0;
    static const QRegularExpression trailingNumber("-\\d+$");
    static const QRegularExpression windowsEntry(QStringLiteral("^ferrix-windows-([a-z0-9-]{1,40})-\\d+$"));
    for (const Sample::Proc &p : s.procs) {
        ticksNow.insert(p.pid, p.ticks);
        if (p.io >= 0) ioNow.insert(p.pid, p.io);
        threads += p.threads;
        const QString unit = p.cgroup.section('/', -1);
        QString key, name, category = "system", appId, picture;
        // A Windows app: its programs, the runtime's server and helpers, and what started
        // them from its entries (app-ferrix-ferrix-windows-<id>-<n>-…), as one row
        QString windows = p.windowsApp;
        if (windows.isEmpty() && unit.startsWith("app-ferrix-ferrix-windows-")) {
            QString id = unit.mid(11);
            id.chop(id.endsWith(".service") ? 8 : (id.endsWith(".scope") ? 6 : 0));
            id.remove(trailingNumber);
            if (const auto m = windowsEntry.match(id); m.hasMatch()) windows = m.captured(1);
        }
        if (!windows.isEmpty()) {
            const Sample::WindowsApp a = s.windowsApps.value(windows, windowsAppInfo(windows));
            key = "windows:" + windows;
            appId = "ferrix-windows-" + windows + "-0";
            name = !a.name.isEmpty() ? a.name : windows.startsWith("once-") ? tr("Windows program") : ferrix::appName(appId);
            picture = a.picture;
            category = "background";
        } else if (unit.startsWith("app-ferrix-")) {
            QString id = unit.mid(11);
            id.chop(id.endsWith(".service") ? 8 : (id.endsWith(".scope") ? 6 : 0));
            id.remove(trailingNumber);
            key = unit;
            category = "background";
            if (id.startsWith("autostart-")) {
                id.remove(0, 10);
                name = ferrix::startupName(id);
            } else {
                appId = id;
                name = ferrix::appName(id);
                // A window opened just this once: "Just this once: photo.pdf", as it was started
                if (name == id && id.startsWith("once-")) name = m_unitNames.value("user:" + unit);
            }
            if (name.isEmpty() || name == id) name = readableId(id);
        } else if (unit.startsWith("session-") && unit.endsWith(".scope")) {
            key = "pid:" + QString::number(p.pid);
            name = friendlyProcess(p.comm);
        } else if (p.cgroup.contains("/user@")) {
            key = "user:" + unit;
            name = friendlyUnit(unit);
            if (unit == "init.scope") name = tr("Service manager (yours)");
            else if (unit == "dbus.service" || unit == "dbus-broker.service") name = tr("Message bus (yours)");
            if (name.isEmpty()) name = m_unitNames.value("user:" + unit);
            if (name.isEmpty()) name = unit.section('.', 0, -2);
        } else if (p.cgroup.startsWith("/system.slice/") || unit == "init.scope") {
            key = unit;
            name = friendlyUnit(unit);
            if (name.isEmpty()) name = m_unitNames.value(unit);
            if (name.isEmpty()) name = unit.section('.', 0, -2);
        } else {
            key = "pid:" + QString::number(p.pid);
            name = friendlyProcess(p.comm);
        }
        if (name.trimmed().isEmpty()) name = p.comm;
        Row &r = rows[key];
        if (r.key.isEmpty()) { r.key = key; r.name = name; r.category = category; r.appId = appId; r.unit = unit; r.comm = p.comm; r.mine = p.uid == me; r.picture = picture; }
        // A Windows app's command is the program the person knows (notepad++.exe), never
        // the runtime's own processes
        if (key.startsWith(QLatin1String("windows:")) && !r.comm.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive))
            r.comm = p.comm.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive) ? p.comm : QString();
        r.mine = r.mine && p.uid == me;
        r.pids << p.pid;
        ++r.count;
        r.threads += p.threads;
        r.mem += p.mem;
        if (s.windowApps.contains(p.pid)) { r.window = true; if (r.appId.isEmpty()) r.appId = s.windowApps.value(p.pid); }
        if (dTotal && m_lastProcTicks.contains(p.pid) && p.ticks >= m_lastProcTicks.value(p.pid))
            r.cpu += 100.0 * (p.ticks - m_lastProcTicks.value(p.pid)) / dTotal;
        if (p.io < 0) r.diskKnown = false;
        else if (dt > 0 && m_lastProcIo.contains(p.pid) && quint64(p.io) >= m_lastProcIo.value(p.pid))
            r.disk += (p.io - m_lastProcIo.value(p.pid)) / dt;
        if (p.state == 'Z') r.note = tr("Finished, not cleaned up");
        else if (p.state == 'T' && r.note.isEmpty()) r.note = tr("Paused");
        else if (p.state == 'D' && r.note.isEmpty()) r.note = tr("Waiting for the disk");
    }
    m_lastProcTicks = ticksNow;
    m_lastProcIo = ioNow;

    QVariantList groups;
    m_groupPids.clear();
    m_groupMine.clear();
    QList<Row> sorted = rows.values();
    for (Row &r : sorted) {
        if (r.category == "background" && r.window) r.category = "apps";
        if (r.category == "system" && r.window && r.key.startsWith("pid:")) { r.category = "apps"; r.name = ferrix::appName(r.appId); }
    }
    std::sort(sorted.begin(), sorted.end(), [](const Row &a, const Row &b) { return a.name.localeAwareCompare(b.name) < 0; });
    for (const Row &r : sorted) {
        m_groupPids.insert(r.key, r.pids);
        m_groupMine.insert(r.key, r.mine && r.category != "system");
        const double c = qMin(100.0, r.cpu);
        groups << QVariantMap{{"key", r.key}, {"name", r.name}, {"category", r.category}, {"appId", r.appId}, {"unit", r.unit}, {"picture", r.picture},
                              {"cpu", c}, {"mem", r.mem}, {"memText", humanSize(r.mem)},
                              {"disk", r.diskKnown ? r.disk : -1.0}, {"diskText", r.diskKnown ? rate(r.disk) : QStringLiteral("—")},
                              {"count", r.count}, {"threads", r.threads}, {"note", r.note}, {"mine", r.mine},
                              {"canEnd", r.mine && r.category != "system"}, {"command", r.comm},
                              {"energy", c < 0.5 ? tr("Very low") : c < 5 ? tr("Low", "energy") : c < 20 ? tr("Moderate") : tr("High", "energy")}};
    }
    m_groups = groups;
    m_processCount = s.procs.size();
    rebuildView();

    // ---- totals and history -------------------------------------------------------
    const qint64 memTotal = s.mem.value("MemTotal"), memAvail = s.mem.value("MemAvailable");
    const qint64 used = memTotal - memAvail;
    const qint64 cached = s.mem.value("Cached") + s.mem.value("Buffers") + s.mem.value("SReclaimable") - s.mem.value("Shmem");
    const double memPct = memTotal ? 100.0 * used / memTotal : 0;
    const double diskBusy = dt > 0 && s.diskBusyMs >= m_lastDiskBusyMs && m_lastDiskBusyMs ? qMin(100.0, (s.diskBusyMs - m_lastDiskBusyMs) / (dt * 10.0)) : 0;
    const double diskRate = dt > 0 && m_lastDiskSectors && s.diskSectors >= m_lastDiskSectors ? (s.diskSectors - m_lastDiskSectors) * 512.0 / dt : 0;
    const double netIn = dt > 0 && m_lastNetBytesIn && s.netIn >= m_lastNetBytesIn ? (s.netIn - m_lastNetBytesIn) / dt : 0;
    const double netOut = dt > 0 && m_lastNetBytesOut && s.netOut >= m_lastNetBytesOut ? (s.netOut - m_lastNetBytesOut) / dt : 0;
    static quint64 lastRead = 0, lastWrite = 0;
    const double readRate = dt > 0 && lastRead && s.diskReadSectors >= lastRead ? (s.diskReadSectors - lastRead) * 512.0 / dt : 0;
    const double writeRate = dt > 0 && lastWrite && s.diskWriteSectors >= lastWrite ? (s.diskWriteSectors - lastWrite) * 512.0 / dt : 0;
    lastRead = s.diskReadSectors; lastWrite = s.diskWriteSectors;
    m_lastTotalTicks = s.totalTicks; m_lastIdleTicks = s.idleTicks;
    m_lastDiskSectors = s.diskSectors; m_lastDiskBusyMs = s.diskBusyMs;
    m_lastNetBytesIn = s.netIn; m_lastNetBytesOut = s.netOut;
    m_lastAt = s.at;

    auto push = [this](const QString &id, double v) {
        QList<double> &h = m_history[id];
        h.append(v);
        while (h.size() > 60) h.removeFirst();
    };
    push("cpu", cpu); push("memory", memPct); push("disk", diskBusy); push("network", netIn + netOut);
    if (s.gpuBusy >= 0) push("gpu", s.gpuBusy);
    auto hist = [this](const QString &id) { QVariantList l; for (double v : m_history.value(id)) l << v; return l; };
    double netMax = 125000;   // at least 1 Mbps on the scale
    for (double v : m_history.value("network")) netMax = qMax(netMax, v * 1.2);

    m_totals = {{"cpu", cpu}, {"memory", memPct}, {"disk", diskBusy}, {"network", netIn + netOut},
                {"cpuText", QLocale().toString(cpu, 'f', 0) + "%"}, {"memoryText", QLocale().toString(memPct, 'f', 0) + "%"},
                {"diskText", QLocale().toString(diskBusy, 'f', 0) + "%"}, {"networkText", bits(netIn + netOut)}};

    int cores = QThread::idealThreadCount();
    auto stat = [](const QString &l, const QString &v) { return QVariantMap{{"label", l}, {"value", v}}; };
    QVariantList res;
    res << QVariantMap{{"id", "cpu"}, {"label", tr("CPU")}, {"color", "#2563EB"}, {"history", hist("cpu")}, {"max", 100.0},
                       {"short", QLocale().toString(cpu, 'f', 0) + "%" + (s.mhz > 0 ? " · " + QLocale().toString(s.mhz / 1000, 'f', 1) + " GHz" : QString())},
                       {"big", QLocale().toString(cpu, 'f', 0) + "%"}, {"scale", "100%"},
                       {"model", (m_cpuModel.isEmpty() ? tr("Processor") : m_cpuModel) + " · " + ferrix::plural(cores, tr("1 core"), tr("%1 cores"))},
                       {"stats", QVariantList{stat(tr("Speed"), s.mhz > 0 ? QLocale().toString(s.mhz / 1000, 'f', 2) + " GHz" : tr("Not reported")),
                                              stat(tr("Processes"), QLocale().toString(s.procs.size())), stat(tr("Threads"), QLocale().toString(threads)),
                                              stat(tr("Up for"), duration(s.uptime)), stat(tr("Temperature"), s.tempC > 0 ? QLocale().toString(s.tempC, 'f', 0) + " °C" : tr("Not reported")),
                                              stat(tr("Cores"), QLocale().toString(cores))}}};
    res << QVariantMap{{"id", "memory"}, {"label", tr("Memory")}, {"color", "#7C3AED"}, {"history", hist("memory")}, {"max", 100.0},
                       {"short", tr("%1 of %2 (%3%)").arg(gb(used), gb(memTotal), QLocale().toString(memPct, 'f', 0))},
                       {"big", gb(used)}, {"scale", gb(memTotal)}, {"model", tr("%1 of memory").arg(gb(memTotal))},
                       {"stats", QVariantList{stat(tr("In use"), gb(used)), stat(tr("Available"), gb(memAvail)), stat(tr("Cached"), gb(qMax<qint64>(0, cached))),
                                              stat(tr("Swap used"), s.mem.value("SwapTotal") ? tr("%1 of %2").arg(gb(s.mem.value("SwapTotal") - s.mem.value("SwapFree")), gb(s.mem.value("SwapTotal"))) : tr("No swap")),
                                              stat(tr("Committed"), gb(s.mem.value("Committed_AS"))), stat(tr("Total"), gb(memTotal))}}};
    res << QVariantMap{{"id", "disk"}, {"label", tr("Disk")}, {"color", "#059669"}, {"history", hist("disk")}, {"max", 100.0},
                       {"short", QLocale().toString(diskBusy, 'f', 0) + "% · " + rate(diskRate)}, {"big", rate(diskRate)}, {"scale", tr("100% busy")},
                       {"model", tr("%1 · %2 free").arg(gb(s.diskTotal), gb(s.diskFree))},
                       {"stats", QVariantList{stat(tr("Read"), rate(readRate)), stat(tr("Write"), rate(writeRate)), stat(tr("Busy"), QLocale().toString(diskBusy, 'f', 0) + "%"),
                                              stat(tr("Used"), gb(s.diskTotal - s.diskFree)), stat(tr("Free"), gb(s.diskFree)),
                                              stat(tr("Encrypted"), ferrix::rootIsEncrypted() ? tr("Yes") : tr("No"))}}};
    res << QVariantMap{{"id", "network"}, {"label", tr("Network")}, {"color", "#C2410C"}, {"history", hist("network")}, {"max", netMax},
                       {"short", tr("In %1 · Out %2").arg(bits(netIn), bits(netOut))}, {"big", bits(netIn + netOut)}, {"scale", bits(netMax)},
                       {"model", s.netNames.isEmpty() ? tr("Not connected") : s.netNames.join(", ")},
                       {"stats", QVariantList{stat(tr("Received"), bits(netIn)), stat(tr("Sent"), bits(netOut)),
                                              stat(tr("Address"), s.addresses.isEmpty() ? tr("None") : s.addresses.join(", ")),
                                              stat(tr("Received in all"), humanSize(s.netIn)), stat(tr("Sent in all"), humanSize(s.netOut))}}};
    if (s.gpuBusy >= 0)
        res << QVariantMap{{"id", "gpu"}, {"label", tr("GPU")}, {"color", "#DB2777"}, {"history", hist("gpu")}, {"max", 100.0},
                           {"short", QString::number(s.gpuBusy) + "%"}, {"big", QString::number(s.gpuBusy) + "%"}, {"scale", "100%"},
                           {"model", tr("Graphics")}, {"stats", QVariantList{stat(tr("Busy"), QString::number(s.gpuBusy) + "%")}}};
    m_resources = res;

    m_memoryParts = {QVariantMap{{"label", tr("In use")}, {"bytes", used}, {"text", gb(used)}, {"share", memTotal ? double(used) / memTotal : 0}, {"opacity", 1.0}},
                     QVariantMap{{"label", tr("Cached (given back when needed)")}, {"bytes", cached}, {"text", gb(qMax<qint64>(0, cached))},
                                 {"share", memTotal ? qMax(0.0, double(cached) / memTotal) : 0}, {"opacity", 0.35}},
                     QVariantMap{{"label", tr("Free")}, {"bytes", s.mem.value("MemFree")}, {"text", gb(s.mem.value("MemFree"))},
                                 {"share", memTotal ? double(s.mem.value("MemFree")) / memTotal : 0}, {"opacity", 0.0}}};
    QList<QVariantMap> byMem;
    for (const QVariant &g : m_groups) byMem << g.toMap();
    std::sort(byMem.begin(), byMem.end(), [](const QVariantMap &a, const QVariantMap &b) { return a.value("mem").toLongLong() > b.value("mem").toLongLong(); });
    m_topMemory.clear();
    const double top = byMem.isEmpty() ? 1 : qMax<qint64>(1, byMem.first().value("mem").toLongLong());
    for (int i = 0; i < qMin(5, byMem.size()); ++i)
        m_topMemory << QVariantMap{{"name", byMem.at(i).value("name")}, {"text", byMem.at(i).value("memText")},
                                   {"share", byMem.at(i).value("mem").toLongLong() / top}};
    emit updated();
}

QAbstractItemModel *SystemMonitor::processes() const { return m_view; }

void SystemMonitor::setFilter(const QString &f)
{
    if (f == m_filter) return;
    m_filter = f;
    emit viewChanged();
    rebuildView();
}

void SystemMonitor::setSortBy(const QString &s)
{
    if (s == m_sortBy) return;
    m_sortBy = s;
    emit viewChanged();
    rebuildView();
}

QVariantMap SystemMonitor::row(const QString &key) const
{
    for (const QVariant &g : m_groups)
        if (g.toMap().value("key").toString() == key) return g.toMap();
    return {};
}

// Headers and rows for the Processes table: apps, then what runs in the
// background, then Ferrix itself; each part sorted as asked.
void SystemMonitor::rebuildView()
{
    const QString f = m_filter.trimmed();
    QVariantList out;
    const QList<QPair<QString, QString>> parts{{"apps", tr("Apps")}, {"background", tr("Running in the background")}, {"system", tr("Ferrix itself")}};
    for (const auto &part : parts) {
        QList<QVariantMap> rows;
        for (const QVariant &g : m_groups) {
            const QVariantMap m = g.toMap();
            if (m.value("category") != part.first) continue;
            if (!f.isEmpty() && !m.value("name").toString().contains(f, Qt::CaseInsensitive)
                && !m.value("command").toString().contains(f, Qt::CaseInsensitive)) continue;
            rows << m;
        }
        if (rows.isEmpty()) continue;
        if (m_sortBy != "name") {
            const QString k = m_sortBy;
            std::stable_sort(rows.begin(), rows.end(), [k](const QVariantMap &a, const QVariantMap &b) {
                return a.value(k).toDouble() > b.value(k).toDouble();
            });
        }
        out << QVariantMap{{"key", "header:" + part.first}, {"kind", "header"}, {"label", QString("%1 (%2)").arg(part.second).arg(rows.size())},
                           {"category", part.first}, {"name", QString()}, {"appId", QString()}, {"cpu", 0.0}, {"mem", 0.0},
                           {"memText", QString()}, {"disk", 0.0}, {"diskText", QString()}, {"count", 0}, {"note", QString()},
                           {"canEnd", false}, {"command", QString()}, {"energy", QString()}, {"picture", QString()}};
        for (QVariantMap m : rows) { m["kind"] = "row"; m["label"] = QString(); m["mem"] = m.value("mem").toDouble(); out << m; }
    }
    m_view->setRows(out);
}

QString SystemMonitor::endTask(const QString &key, bool force)
{
    if (!m_groupPids.contains(key)) return tr("It has finished already.");
    if (!m_groupMine.value(key))
        return tr("This is part of Ferrix or belongs to the system, so it can't be ended from here.");
    int sent = 0;
    for (int pid : m_groupPids.value(key))
        if (pid > 1 && ::kill(pid, force ? SIGKILL : SIGTERM) == 0) ++sent;
    return sent ? QString() : tr("Couldn't end it.");
}

void SystemMonitor::refreshServices()
{
    auto *w = new QFutureWatcher<QVariantList>(this);
    connect(w, &QFutureWatcher<QVariantList>::finished, this, [this, w] {
        m_services = w->result();
        for (const QVariant &v : m_services) {
            const QVariantMap m = v.toMap();
            m_unitNames.insert((m.value("user").toBool() ? "user:" : "") + m.value("unit").toString(), m.value("description").toString());
        }
        w->deleteLater();
        emit servicesChanged();
    });
    w->setFuture(QtConcurrent::run([] {
        auto json = [](const QStringList &args) {
            QProcess p;
            p.start("systemctl", args);
            p.waitForFinished(6000);
            return QJsonDocument::fromJson(p.readAllStandardOutput()).array();
        };
        QVariantList out;
        for (bool user : {false, true}) {
            QStringList base{"--no-pager", "--output=json"};
            if (user) base.prepend("--user");
            QHash<QString, QString> fileState;
            for (const QJsonValue &v : json(base + QStringList{"list-unit-files", "--type=service"}))
                fileState.insert(v.toObject().value("unit_file").toString(), v.toObject().value("state").toString());
            for (const QJsonValue &v : json(base + QStringList{"list-units", "--type=service", "--all"})) {
                const QJsonObject o = v.toObject();
                const QString unit = o.value("unit").toString();
                if (unit.startsWith("app-ferrix-")) continue;   // apps: on the Processes tab
                const QString active = o.value("active").toString(), sub = o.value("sub").toString();
                const QString file = fileState.value(unit, fileState.value(unit.section('@', 0, 0) + "@.service"));
                if (active != "active" && active != "failed" && active != "activating" && file != "enabled") continue;
                QString state, kind;
                if (active == "failed") { state = QObject::tr("Failed"); kind = "bad"; }
                else if (active == "activating") { state = QObject::tr("Starting"); kind = "warn"; }
                else if (active == "active" && sub == "exited") { state = QObject::tr("Done"); kind = "none"; }
                else if (active == "active") { state = QObject::tr("Running"); kind = "ok"; }
                else { state = QObject::tr("Stopped"); kind = "none"; }
                QString starts;
                if (file == "enabled") starts = user ? QObject::tr("When you log in") : QObject::tr("At start");
                else if (file == "static" || file == "indirect" || file.isEmpty()) starts = QObject::tr("When needed");
                else if (file == "disabled") starts = QObject::tr("Never");
                else if (file == "masked") starts = QObject::tr("Blocked");
                else if (file == "transient") starts = QObject::tr("Started by Ferrix");
                else starts = file;
                out << QVariantMap{{"unit", unit}, {"description", o.value("description").toString()}, {"state", state},
                                   {"kind", kind}, {"starts", starts}, {"user", user}};
            }
        }
        std::stable_sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
            auto rank = [](const QVariantMap &m) { return m.value("kind") == "bad" ? 0 : (m.value("user").toBool() ? 2 : 1); };
            const QVariantMap x = a.toMap(), y = b.toMap();
            if (rank(x) != rank(y)) return rank(x) < rank(y);
            return x.value("unit").toString() < y.value("unit").toString();
        });
        return out;
    }));
}
