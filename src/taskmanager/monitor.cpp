// SPDX-License-Identifier: GPL-3.0-or-later
#include "monitor.h"
#include "monitorparts.h"
#include "opener.h"
#include "rowsmodel.h"
#include "sysfacts.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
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
#include <QStandardPaths>
#include <QThread>
#include <QtConcurrent>

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <signal.h>
#include <unistd.h>

using zirah::memorySize;
using zirah::readLine;

namespace
{
constexpr int kEvery = 2000;     // ms between readings
constexpr int kKeep = 150;       // readings kept: 5 minutes

QByteArray readSmall(const QString &path, qint64 max = 16384)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    // read(): /proc and /sys files say their size is 0
    return f.read(max);
}

qint64 monotonicMs()
{
    static QElapsedTimer clock;
    if (!clock.isValid()) clock.start();
    return clock.elapsed();
}

// What Zirah puts in the environment of what it starts, read once per process (pid and
// start time), only for the person's own:
//   - Windows apps (src/windows/CONTRACT.md): every process of one (its programs, the
//     runtime's server and helpers) has ZIRAH_WINDOWS_APP=<id>;
//   - a Lockers box's apps: what `zirah-box run` starts in the box, and what that
//     starts, has ZIRAH_BOX_APP=<the app's desktop id> (src/lockers/zirah-box).
struct EnvMarks { QString windows, boxApp; };
EnvMarks envMarksOf(int pid, quint64 start)
{
    static QMutex lock;
    static QHash<QString, EnvMarks> known;   // "pid/start" → its marks
    const QString key = QString::number(pid) + u'/' + QString::number(start);
    QMutexLocker locked(&lock);
    if (auto it = known.constFind(key); it != known.constEnd()) return *it;
    if (known.size() > 4096) known.clear();
    EnvMarks m;
    QFile f(QStringLiteral("/proc/%1/environ").arg(pid));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &kv : f.readAll().split('\0')) {
            if (const QByteArrayView pre("ZIRAH_WINDOWS_APP="); kv.startsWith(pre)) m.windows = QString::fromUtf8(kv.mid(pre.size()));
            else if (const QByteArrayView box("ZIRAH_BOX_APP="); kv.startsWith(box)) m.boxApp = QString::fromUtf8(kv.mid(box.size()));
        }
    static const QRegularExpression valid(QStringLiteral("^[a-z0-9-]{1,40}$"));
    if (!valid.match(m.windows).hasMatch()) m.windows.clear();
    if (m.boxApp.size() > 255) m.boxApp.clear();   // (tmd::boxAppOf looks at it closely)
    known.insert(key, m);
    return m;
}

// A Windows app's name and icon from its app.json; a program opened once has none
SystemMonitor::Sample::WindowsApp windowsAppInfo(const QString &id)
{
    SystemMonitor::Sample::WindowsApp a;
    if (id.startsWith(QLatin1String("once-"))) return a;
    const QString dir = QDir::homePath() + QStringLiteral("/.local/share/zirah/windows/apps/") + id;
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

// An app's Comment (in the person's language) and Keywords, from its desktop entry, and
// the Lockers box it's in (X-Zirah-Box, for a box's apps)
struct AppWords { QString comment, keywords, icon, box; };
AppWords appWords(const QString &id)
{
    static QMutex lock;
    static QHash<QString, AppWords> known;
    QMutexLocker locked(&lock);
    if (auto it = known.constFind(id); it != known.constEnd()) return *it;
    AppWords w;
    const QString lang = QLocale().name(), short_ = lang.section(u'_', 0, 0);
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)) {
        QFile f(dir + u'/' + id + QStringLiteral(".desktop"));
        if (!f.open(QIODevice::ReadOnly)) continue;
        QHash<QString, QString> kv;
        bool inEntry = false;
        for (const QByteArray &raw : f.read(256 * 1024).split('\n')) {
            const QString l = QString::fromUtf8(raw).trimmed();
            if (l.startsWith(u'[')) { inEntry = l == QLatin1String("[Desktop Entry]"); continue; }
            const int eq = l.indexOf(u'=');
            if (inEntry && eq > 0) kv.insert(l.left(eq).trimmed(), l.mid(eq + 1).trimmed());
        }
        for (const QString &k : {QStringLiteral("Comment[%1]").arg(lang), QStringLiteral("Comment[%1]").arg(short_), QStringLiteral("Comment"),
                                 QStringLiteral("GenericName[%1]").arg(short_), QStringLiteral("GenericName")})
            if (w.comment.isEmpty()) w.comment = kv.value(k);
        w.keywords = (kv.value(QStringLiteral("Keywords[%1]").arg(short_)) + u';' + kv.value(QStringLiteral("Keywords"))).replace(u';', u' ').simplified();
        w.icon = kv.value(QStringLiteral("Icon"));
        w.box = kv.value(QStringLiteral("X-Zirah-Box"));
        break;
    }
    known.insert(id, w);
    return w;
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

QString bits(double bytesPerSecond)
{
    const double b = bytesPerSecond * 8;
    if (b < 1e6) return QLocale().toString(b / 1e3, 'f', b < 1e4 ? 1 : 0) + " kbps";
    return QLocale().toString(b / 1e6, 'f', 1) + " Mbps";
}
QString duration(double seconds)
{
    const int m = int(seconds / 60), h = m / 60, d = h / 24;
    if (d > 0) return QCoreApplication::translate("Monitor", "%1 d %2 h").arg(d).arg(h % 24);
    if (h > 0) return QCoreApplication::translate("Monitor", "%1 h %2 min").arg(h).arg(m % 60);
    return QCoreApplication::translate("Monitor", "%1 min").arg(m);
}
QString clock(qint64 secs) { return QLocale().toString(QDateTime::fromSecsSinceEpoch(secs).time(), QLocale::ShortFormat); }

SystemMonitor::Sample collect(const SystemMonitor::Request &r)
{
    SystemMonitor::Sample s;
    s.at = monotonicMs();
    const uint me = getuid();
    // processor
    for (const QByteArray &line : readSmall("/proc/stat", 65536).split('\n')) {
        if (line.startsWith("cpu ")) {
            const QList<QByteArray> f = line.simplified().split(' ');
            for (int i = 1; i < f.size() && i <= 8; ++i) s.totalTicks += f.at(i).toULongLong();
            s.idleTicks = f.value(4).toULongLong() + f.value(5).toULongLong();
        } else if (line.startsWith("btime ")) {
            s.bootTime = line.mid(6).trimmed().toLongLong();
        }
    }
    s.bootId = readLine(QStringLiteral("/proc/sys/kernel/random/boot_id"));
    // processes
    QSet<QString> paths;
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
        p.startTicks = f.at(19).toULongLong();
        const tmd::Status st = tmd::procStatus(readSmall(base + "/status", 4096));
        p.uid = st.uid;
        p.mem = st.mem;
        p.swap = st.swap;
        for (const QByteArray &l : readSmall(base + "/cgroup", 4096).split('\n'))
            if (l.startsWith("0::")) { p.cgroup = QString::fromUtf8(l.mid(3)); break; }
        p.place = tmd::placeOf(p.cgroup);
        if (!p.place.path.isEmpty()) paths.insert(p.place.path);
        if (p.uid == me) {
            p.exe = QFileInfo(base + "/exe").symLinkTarget();
            if (p.place.kind != QLatin1String("system")) {
                const EnvMarks m = envMarksOf(pid, p.startTicks);
                p.windowsApp = m.windows;
                if (p.place.kind == QLatin1String("box")) p.boxApp = m.boxApp;
            }
        }
        // … and what started from a Windows app's entries (app-zirah-zirah-windows-<id>-<n>-…)
        static const QRegularExpression windowsEntry(QStringLiteral("^zirah-windows-([a-z0-9-]{1,40})-\\d+$"));
        if (p.windowsApp.isEmpty() && p.place.kind == QLatin1String("app"))
            if (const auto m = windowsEntry.match(tmd::appIdOf(p.place.unit)); m.hasMatch()) p.windowsApp = m.captured(1);
        if (!p.windowsApp.isEmpty() && !s.windowsApps.contains(p.windowsApp)) s.windowsApps.insert(p.windowsApp, windowsAppInfo(p.windowsApp));
        if (p.comm.size() == 15) {   // the kernel cuts names at 15 characters; the command line has all of it
            const QByteArray cmd = readSmall(base + "/cmdline", 512);
            const QString arg0 = QFileInfo(QString::fromUtf8(cmd.left(cmd.indexOf('\0')))).fileName();
            if (arg0.startsWith(p.comm)) p.comm = arg0;
        }
        s.procs << p;
    }
    // each unit's own counters: everything in it, its programs that ended included
    for (const QString &path : std::as_const(paths)) {
        SystemMonitor::Sample::Cgroup c;
        const QString dir = QStringLiteral("/sys/fs/cgroup") + path;
        c.usage = tmd::cpuUsageUsec(readSmall(dir + "/cpu.stat", 2048));
        c.mem = tmd::cgroupPrivateMemory(readSmall(dir + "/memory.stat", 8192));
        c.swap = tmd::numberFile(readSmall(dir + "/memory.swap.current", 64));
        s.cgroups.insert(path, c);
    }
    // graphics: the person's own programs' DRM files (the kernel's client usage stats)
    s.drmScanned = r.scanDrm;
    if (r.scanDrm) {
        for (const auto &p : std::as_const(s.procs)) {
            if (p.uid != me) continue;
            const QString fdDir = QStringLiteral("/proc/%1/fd").arg(p.pid);
            QStringList found;
            for (const QString &fd : QDir(fdDir).entryList(QDir::System | QDir::NoDotAndDotDot)) {
                char target[64];
                const QByteArray link = QFile::encodeName(fdDir + u'/' + fd);
                const ssize_t n = ::readlink(link.constData(), target, sizeof target - 1);
                if (n > 9 && std::string_view(target, size_t(n)).starts_with("/dev/dri/"))
                    found << QStringLiteral("/proc/%1/fdinfo/%2").arg(p.pid).arg(fd);
            }
            if (!found.isEmpty()) s.drmFds.insert(p.pid, found);
        }
    } else {
        s.drmFds = r.drmFds;
    }
    for (auto it = s.drmFds.constBegin(); it != s.drmFds.constEnd(); ++it)
        for (const QString &file : it.value()) {
            const tmd::DrmClient c = tmd::drmClient(readSmall(file, 8192));
            if (!c.valid() || s.drm.contains(c.key())) continue;
            s.drm.insert(c.key(), c);
            s.drmPid.insert(c.key(), it.key());
        }
    // memory, swap and compressed memory
    s.mem = zirah::memoryNow();
    s.swaps = tmd::swapAreas(readSmall("/proc/swaps", 16384));
    for (const QString &z : QDir("/sys/block").entryList({"zram*"}, QDir::Dirs | QDir::System)) {
        const tmd::Zram zr = tmd::zram(readSmall("/sys/block/" + z + "/mm_stat", 512), readSmall("/sys/block/" + z + "/disksize", 64));
        if (zr.valid()) s.zrams << qMakePair(z, zr);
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
    // speed, temperature, uptime, the graphics chip
    {
        double sum = 0;
        int n = 0;
        for (const QString &cpu : QDir("/sys/devices/system/cpu").entryList({"cpu[0-9]*"}, QDir::Dirs)) {
            const double khz = readLine("/sys/devices/system/cpu/" + cpu + "/cpufreq/scaling_cur_freq").toDouble();
            if (khz > 0) { sum += khz; ++n; }
        }
        if (n) s.mhz = sum / n / 1000.0;
        for (const QString &zone : QDir("/sys/class/thermal").entryList({"thermal_zone*"}, QDir::Dirs)) {
            const QString type = readLine("/sys/class/thermal/" + zone + "/type").toLower();
            if (!(type.contains("cpu") || type.contains("pkg") || type.contains("soc") || type.contains("k10temp") || type.contains("acpitz"))) continue;
            const double t = readLine("/sys/class/thermal/" + zone + "/temp").toDouble() / 1000.0;
            if (t > 0 && t < 150) s.tempC = qMax(s.tempC, t);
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
        QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Shell", "/org/zirah/Shell", "org.zirah.Shell", "Windows");
        const QDBusReply<QString> reply = bus.call(m, QDBus::Block, 800);
        if (reply.isValid())
            for (const QJsonValue &v : QJsonDocument::fromJson(reply.value().toUtf8()).array()) {
                const QString app = v.toObject().value("app").toString();
                s.windowApps.insert(v.toObject().value("pid").toInt(), app);
                if (!app.isEmpty()) ++s.windowCount[app];
            }
    }
    // network per app: the security service's counts (Network Monitor's), today's
    s.netAsked = r.askNet;
    if (r.askNet) {
        QDBusConnection system = QDBusConnection::systemBus();
        if (system.isConnected()) {
            QDBusMessage m = QDBusMessage::createMethodCall("org.zirah.Security", "/org/zirah/Security", "org.zirah.Security1", "Monitor");
            m.setArguments({QStringLiteral("today")});
            const QDBusReply<QString> reply = system.call(m, QDBus::Block, 1500);
            if (reply.isValid()) s.net = tmd::netApps(reply.value().toUtf8(), &s.netOk);
        }
    }
    // the battery: not on a quick timer (each read can wake its controller), every 10 s while the window shows
    s.batteryRead = r.readBattery;
    if (r.readBattery) {
        const QDir dir(qEnvironmentVariable("ZIRAH_POWER_TEST_ROOT") + QStringLiteral("/sys/class/power_supply"));
        int batteries = 0, percents = 0;
        for (const QString &name : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
            const QHash<QString, QByteArray> files = tmd::powerFiles(dir.filePath(name));
            if (files.value(QStringLiteral("type")).trimmed() != "Battery") {
                if (files.value(QStringLiteral("scope")).trimmed() != "Device" && files.value(QStringLiteral("online")).trimmed().toInt() > 0) s.plugged = true;
                continue;
            }
            const tmd::Battery b = tmd::battery(files);
            if (!b.present) continue;
            ++batteries;
            percents += qMax(0, b.percent);
            if (batteries == 1) s.battery = b;
            else {   // two batteries: one computer
                s.battery.watts = b.watts >= 0 && s.battery.watts >= 0 ? s.battery.watts + b.watts : -1;
                s.battery.energyWh = b.energyWh >= 0 && s.battery.energyWh >= 0 ? s.battery.energyWh + b.energyWh : -1;
                s.battery.fullWh = b.fullWh >= 0 && s.battery.fullWh >= 0 ? s.battery.fullWh + b.fullWh : -1;
                if (b.discharging()) s.battery.status = b.status;
            }
        }
        if (batteries > 1) s.battery.percent = percents / batteries;
        s.unpluggedJson = readSmall(QStringLiteral("/run/zirah-unplugged/state.json"), 4 << 20);
    }
    // Lockers boxes are podman's containers, named after the box
    s.boxesRead = r.readBoxes;
    if (r.readBoxes)
        s.boxNames = tmd::boxNames(readSmall(QDir::homePath() + QStringLiteral("/.local/share/containers/storage/overlay-containers/containers.json"), 8 << 20));
    return s;
}
}

SystemMonitor::SystemMonitor(QObject *parent)
    : QObject(parent),
      m_live(new QList<Live>)
{
    static const QStringList rowRoles{"key", "kind", "group", "kindWord", "name", "sub", "appId", "icon", "picture", "glyph", "label", "names", "count", "open",
                                      "cpuText", "cpuHeat", "memText", "memHeat", "swapText", "netText", "netSub", "netHeat", "netTip",
                                      "gpuText", "gpuHeat", "gpuTip", "powerText", "powerHeat", "powerBars", "hit", "hitStart", "hitLength",
                                      "quote", "status", "stateKind", "canEnd", "unit"};
    m_rowsModel = new zirah::RowsModel(rowRoles, this);
    m_servicesModel = new zirah::RowsModel({"key", "kind", "group", "name", "sub", "unit", "glyph", "label", "names", "count", "open",
                                            "status", "stateKind", "reason", "cpuText", "cpuHeat", "memText", "memHeat", "swapText",
                                            "starts", "hit", "hitStart", "hitLength"}, this);
    m_sinceModel = new zirah::RowsModel({"key", "kind", "group", "name", "sub", "appId", "icon", "picture", "glyph", "label", "count",
                                         "kindWord", "cpuTime", "cpuBar", "netText", "netBar", "shareText", "shareBar"}, this);
    m_cores = qMax(1, QThread::idealThreadCount());
    // The choices of the last time (Opens on Busiest first, grouped; then as left)
    m_settings = new QSettings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/taskmanager.conf"),
                               QSettings::IniFormat, this);
    static const QStringList sorts{"busy", "name", "cpu", "mem", "swap", "net", "gpu", "power", "kind"};
    static const QStringList serviceSorts{"look", "name", "status", "cpu", "mem", "swap", "starts", "kind"};
    static const QStringList sinceSorts{"share", "cputime", "net", "name", "kind"};
    const auto pick = [this](const char *key, const QStringList &allowed, const QString &fallback) {
        const QString v = m_settings->value(QLatin1String(key), fallback).toString();
        return allowed.contains(v) ? v : fallback;
    };
    m_sortBy = pick("running/sort", sorts, QStringLiteral("busy"));
    m_sortUp = m_settings->value("running/up", false).toBool();
    m_grouped = m_settings->value("running/grouped", true).toBool();
    m_serviceSort = pick("services/sort", serviceSorts, QStringLiteral("look"));
    m_serviceSortUp = m_settings->value("services/up", false).toBool();
    m_serviceGrouped = m_settings->value("services/grouped", true).toBool();
    m_sinceSort = pick("since/sort", sinceSorts, QStringLiteral("share"));
    m_sinceSortUp = m_settings->value("since/up", false).toBool();
    m_sinceGrouped = m_settings->value("since/grouped", false).toBool();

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
    m_timer.setInterval(kEvery);
    connect(&m_timer, &QTimer::timeout, this, &SystemMonitor::tick);
    m_timer.start();
    // Services: every 10 s on their own view, every 30 s otherwise (names, walls, why one failed)
    m_servicesTimer.setInterval(30000);
    connect(&m_servicesTimer, &QTimer::timeout, this, &SystemMonitor::refreshServices);
    m_servicesTimer.start();
    tick();
    refreshServices();
}

void SystemMonitor::save()
{
    m_settings->setValue("running/sort", m_sortBy);
    m_settings->setValue("running/up", m_sortUp);
    m_settings->setValue("running/grouped", m_grouped);
    m_settings->setValue("services/sort", m_serviceSort);
    m_settings->setValue("services/up", m_serviceSortUp);
    m_settings->setValue("services/grouped", m_serviceGrouped);
    m_settings->setValue("since/sort", m_sinceSort);
    m_settings->setValue("since/up", m_sinceSortUp);
    m_settings->setValue("since/grouped", m_sinceGrouped);
}

void SystemMonitor::setPaused(bool p)
{
    if (p == m_paused) return;
    m_paused = p;
    emit pausedChanged();
    if (!p) tick();
}
void SystemMonitor::setHeld(bool h)
{
    if (h == m_held) return;
    m_held = h;
    emit pausedChanged();
    if (!h) tick();
    rebuildView();
}
void SystemMonitor::setView(const QString &v)
{
    if (v == m_view) return;
    m_view = v;
    m_servicesTimer.setInterval(v == QLatin1String("services") ? 10000 : 30000);
    if (v == QLatin1String("services")) refreshServices();
    emit viewChanged();
}

void SystemMonitor::tick()
{
    if (m_busy || m_paused || m_held) return;
    m_busy = true;
    Request r;
    r.scanDrm = m_tick % 5 == 0;
    r.drmFds = m_drmFds;
    r.askNet = m_tick % 2 == 0;
    r.readBattery = m_tick % 5 == 0;
    r.readBoxes = m_tick % 15 == 0;
    ++m_tick;
    auto *w = new QFutureWatcher<Sample>(this);
    connect(w, &QFutureWatcher<Sample>::finished, this, [this, w] {
        apply(w->result());
        w->deleteLater();
        m_busy = false;
    });
    w->setFuture(QtConcurrent::run([r] { return collect(r); }));
}

QAbstractItemModel *SystemMonitor::processes() const { return m_rowsModel; }
QAbstractItemModel *SystemMonitor::services() const { return m_servicesModel; }
QAbstractItemModel *SystemMonitor::since() const { return m_sinceModel; }

// ---- one reading: rows of Running now, the cards and Performance --------------------------

void SystemMonitor::apply(const Sample &s)
{
    const double dt = m_lastAt ? qMax<qint64>(1, s.at - m_lastAt) / 1000.0 : 0;
    const quint64 dTotal = m_lastTotalTicks && s.totalTicks > m_lastTotalTicks ? s.totalTicks - m_lastTotalTicks : 0;
    const quint64 dIdle = s.idleTicks > m_lastIdleTicks ? s.idleTicks - m_lastIdleTicks : 0;
    const double cpu = dTotal ? qBound(0.0, 100.0 * (dTotal - qMin(dIdle, dTotal)) / dTotal, 100.0) : 0;
    const uint me = getuid();
    const long hz = qMax(1L, sysconf(_SC_CLK_TCK));
    m_bootTime = s.bootTime;
    m_bootId = s.bootId;
    if (s.boxesRead) m_boxNames = s.boxNames;
    if (s.drmScanned) m_drmFds = s.drmFds;
    if (s.netAsked) {
        m_netOk = s.netOk;
        m_net = s.net;
    }
    if (s.batteryRead) {
        m_bat = s.battery;
        m_plugged = s.plugged;
        m_unplugged = tmd::unplugged(s.unpluggedJson, s.bootId);
    }

    // ---- which row each process belongs to ----------------------------------------
    QHash<QString, Live> rows;
    QHash<QString, QString> pathOwner;   // a cgroup → its row ("" when two rows share it)
    QHash<int, QString> rowOfPid;
    QHash<QString, QList<int>> procsOf;   // a row → its processes (indexes into s.procs)
    QHash<int, quint64> ticksNow;
    QHash<QString, quint64> boxBusiest; QHash<QString, QString> boxBusiestName;
    // A Lockers box's apps run in the box's cgroup, with the box's own programs (its keeper,
    // its X server): their programs are the app's row, and what the cgroup holds is shared out
    // between the box and them, below
    QHash<QString, QList<int>> guestsIn;   // a box's cgroup → its apps' processes (indexes into s.procs)
    QSet<int> guests;
    // What a program in a box was told it is (ZIRAH_BOX_APP), or the nearest of its parents in
    // that box: some apps start their helpers with an environment of their own (Firefox's
    // content processes have a cleaned-up one)
    QHash<int, int> indexOfPid;
    for (int pi = 0; pi < s.procs.size(); ++pi) indexOfPid.insert(s.procs.at(pi).pid, pi);
    const auto toldInBox = [&](int pi) {
        const QString &box = s.procs.at(pi).place.box;
        for (int i = pi, hop = 0; i >= 0 && hop < 24; ++hop) {
            const Sample::Proc &q = s.procs.at(i);
            if (q.place.kind != QLatin1String("box") || q.place.box != box || q.uid != me) break;
            if (!q.boxApp.isEmpty()) return q.boxApp;
            i = indexOfPid.value(q.ppid, -1);
        }
        return QString();
    };
    int threads = 0;
    static const QSet<QString> greeter{"zirah-greeter", "cage", "greetd", "zirah-greeter-session"};
    for (int pi = 0; pi < s.procs.size(); ++pi) {
        const Sample::Proc &p = s.procs.at(pi);
        ticksNow.insert(p.pid, p.ticks);
        threads += p.threads;
        const tmd::Place &pl = p.place;
        QString key, name, group = QStringLiteral("sys"), appId, picture, unit = pl.unit;
        bool user = false, box = false, desktop = false, others = false, autostart = false;
        // A Windows app: its programs, the runtime's server and helpers, and what started
        // them from its entries, as one row
        const QString windows = p.windowsApp;
        // A box's app (VS Code from its .deb): with the program the desktop opened it with
        // (zirah-box's podman), not with the box (31 Dec 2026: "debian-apps 1.3 GB" while
        // Visual Studio Code, open, said almost nothing)
        bool boxAutostart = false;
        QString boxApp;
        if (pl.kind == QLatin1String("box") && p.uid == me) {
            const QString inBox = m_boxNames.value(pl.box);
            boxApp = tmd::boxAppOf(toldInBox(pi), inBox, &boxAutostart);
            if (!boxApp.isEmpty() && appWords(boxApp).box != inBox) boxApp.clear();   // (its entry says which box)
        }
        // …and the box's network helper (pasta) stays where the box was started from: in the
        // unit of the box's app that started it. It is the box's (ending that app would cut
        // the box off the network)
        QString pastaOf;
        if (pl.kind == QLatin1String("app") && p.uid == me && (p.comm == QLatin1String("pasta") || p.comm == QLatin1String("pasta.avx2")))
            pastaOf = appWords(tmd::appIdOf(pl.unit)).box;
        const bool someoneElse = p.uid != me && pl.uid != 0 && pl.uid != me && (pl.kind == QLatin1String("app") || pl.kind == QLatin1String("user") || pl.kind == QLatin1String("box"));
        if (someoneElse) {
            key = QStringLiteral("others:%1").arg(pl.uid);
            name = tr("Another person’s apps");
            group = QStringLiteral("bg");
            others = true;
            unit.clear();   // (theirs together: no one unit of theirs names the row)
        } else if (!windows.isEmpty()) {
            const Sample::WindowsApp a = s.windowsApps.value(windows);
            key = "windows:" + windows;
            appId = "zirah-windows-" + windows + "-0";
            name = !a.name.isEmpty() ? a.name : windows.startsWith("once-") ? tr("Windows program") : zirah::appName(appId);
            picture = a.picture;
            group = QStringLiteral("bg");
        } else if ((pl.kind == QLatin1String("box") && boxApp.isEmpty()) || !pastaOf.isEmpty()) {
            const QString boxName = !pastaOf.isEmpty() ? pastaOf : m_boxNames.value(pl.box, pl.box.left(12));
            key = QStringLiteral("box:") + boxName;
            name = boxName;
            group = QStringLiteral("bg");
            box = true;
            // its busiest program now (inside it)
            const quint64 last = m_lastProcTicks.value(p.pid, p.ticks);
            const quint64 d = p.ticks >= last ? p.ticks - last : 0;
            if (pastaOf.isEmpty() && d > boxBusiest.value(key)) { boxBusiest[key] = d; boxBusiestName[key] = p.comm; }
        } else if (pl.kind == QLatin1String("app") || !boxApp.isEmpty()) {
            const QString id = boxApp.isEmpty() ? tmd::appIdOf(pl.unit, &autostart) : boxApp;
            if (!boxApp.isEmpty()) autostart = boxAutostart;
            key = (autostart ? QStringLiteral("autostart:") : QStringLiteral("app:")) + id;
            group = QStringLiteral("bg");
            if (autostart) {
                name = zirah::startupName(id);
            } else {
                appId = id;
                name = zirah::appName(id);
                // A window opened just this once: "Just this once: photo.pdf", as it was started
                if (name == id && id.startsWith("once-")) name = m_unitInfo.value("user:" + pl.unit).value("description").toString();
            }
            if (name.isEmpty() || name == id) name = readableId(id);
        } else if (pl.kind == QLatin1String("user")) {
            key = QStringLiteral("user:") + pl.unit;
            user = true;
            group = pl.unit.startsWith(QLatin1String("zirah-")) ? QStringLiteral("bg") : QStringLiteral("sys");
            name = tmwords::unitName(pl.unit, true);
            if (name.isEmpty()) name = m_unitInfo.value("user:" + pl.unit).value("description").toString();
            if (name.isEmpty()) name = pl.unit.section('.', 0, -2);
        } else if (pl.kind == QLatin1String("session")) {
            if (p.uid == me || pl.uid == me) {
                key = QStringLiteral("desktop");
                name = tr("The desktop");
                desktop = true;
            } else {
                key = QStringLiteral("session:%1").arg(pl.uid ? pl.uid : p.uid);
                name = greeter.contains(p.comm) ? tr("Sign-in screen") : tr("Another person’s desktop");
                others = !greeter.contains(p.comm);
            }
        } else if (pl.kind == QLatin1String("system")) {
            key = QStringLiteral("unit:") + pl.unit;
            name = tmwords::unitName(pl.unit, false);
            if (name.isEmpty()) name = m_unitInfo.value(pl.unit).value("description").toString();
            if (name.isEmpty()) name = pl.unit.section('.', 0, -2);
        } else {
            key = "pid:" + QString::number(p.pid);
            name = tmwords::processName(p.comm);
            group = p.uid == me ? QStringLiteral("bg") : QStringLiteral("sys");
            unit.clear();
        }
        if (name.trimmed().isEmpty()) name = p.comm;
        Live &r = rows[key];
        if (r.key.isEmpty()) {
            r.key = key; r.name = name; r.group = group; r.appId = appId; r.picture = picture;
            r.unit = !others && (pl.kind == QLatin1String("system") || pl.kind == QLatin1String("user")) ? unit : QString();
            r.user = user; r.box = box; r.desktop = desktop; r.others = others; r.autostart = autostart;
            r.command = pastaOf.isEmpty() ? p.comm : QString();   // (a box: by what's inside it)
        }
        if (box && pastaOf.isEmpty() && r.command.isEmpty()) r.command = p.comm;
        // A Windows app's command is the program the person knows (notepad++.exe), never
        // the runtime's own processes
        if (key.startsWith(QLatin1String("windows:")) && !r.command.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive))
            r.command = p.comm.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive) ? p.comm : QString();
        r.mine = r.mine && p.uid == me;
        r.anyMine = r.anyMine || p.uid == me;
        r.pids << p.pid;
        rowOfPid.insert(p.pid, key);
        procsOf[key] << pi;
        ++r.programs[p.comm];
        if (!p.exe.isEmpty()) r.exes.insert(p.exe);
        r.comms.insert(p.comm);
        ++r.count;
        r.threads += p.threads;
        if (s.windowApps.contains(p.pid)) { r.window = true; if (r.appId.isEmpty()) r.appId = s.windowApps.value(p.pid); }
        const qint64 started = s.bootTime + qint64(p.startTicks / hz);
        if (!r.startedAt || started < r.startedAt) { r.startedAt = started; r.earliestTicks = p.startTicks; }
        if (p.state == 'Z') r.note = tr("Finished, not cleaned up");
        else if (p.state == 'T' && r.note.isEmpty()) r.note = tr("Paused");
        else if (p.state == 'D' && r.note.isEmpty()) r.note = tr("Waiting for the disk");
        if (!pl.path.isEmpty() && !boxApp.isEmpty()) {
            guestsIn[pl.path] << pi;   // (the box's cgroup stays the box's)
            guests.insert(pi);
        } else if (!pl.path.isEmpty()) {
            const auto owner = pathOwner.constFind(pl.path);
            if (owner == pathOwner.constEnd()) pathOwner.insert(pl.path, key);
            else if (*owner != key) pathOwner[pl.path] = QString();
            if (!r.paths.contains(pl.path)) r.paths << pl.path;
        }
    }
    // ---- a box and its apps: what the box's cgroup holds, shared out ---------------------
    // Its apps' programs are theirs (processor time from their own ticks) and the rest is the
    // box's; memory and swap are shared out by what each one's programs hold (tmd::shareOut),
    // so the box and its apps add up to what the cgroup holds. (While on battery has only the
    // cgroups' totals noted at unplugging: there, a box's apps stay in it.)
    struct Shared { QHash<QString, qint64> mem, swap; double usec = 0, usecSoFar = 0; };
    QHash<QString, Shared> shared;   // a box's cgroup → each row's part; its apps' processor time (µs)
    for (auto g = guestsIn.constBegin(); g != guestsIn.constEnd(); ++g) {
        const QString &path = g.key(), owner = pathOwner.value(path);
        const Sample::Cgroup c = s.cgroups.value(path);
        if (owner.isEmpty() || c.usage < 0) continue;   // (no counters of its own: each process by process)
        QStringList keys{owner};
        QList<qint64> mem{0}, swap{0};
        for (int pi : procsOf.value(owner))
            if (const Sample::Proc &p = s.procs.at(pi); p.place.path == path) { mem[0] += p.mem; swap[0] += p.swap; }
        Shared &sh = shared[path];
        for (int pi : g.value()) {
            const Sample::Proc &p = s.procs.at(pi);
            const QString key = rowOfPid.value(p.pid);
            qsizetype at = keys.indexOf(key);
            if (at < 0) { keys << key; mem << 0; swap << 0; at = keys.size() - 1; }
            mem[at] += p.mem;
            swap[at] += p.swap;
            sh.usecSoFar += double(p.ticks) * 1e6 / hz;
            const quint64 last = m_lastProcTicks.value(p.pid, 0);   // (one that started since: all of it)
            if (p.ticks >= last) sh.usec += double(p.ticks - last) * 1e6 / hz;
        }
        const QList<qint64> memParts = tmd::shareOut(c.mem, mem), swapParts = tmd::shareOut(c.swap, swap);
        for (qsizetype i = 0; i < keys.size(); ++i) {
            sh.mem.insert(keys.at(i), memParts.at(i));
            sh.swap.insert(keys.at(i), swapParts.at(i));
        }
    }
    // ---- each row's numbers: its cgroups' own counters, or its processes' --------------
    for (auto it = rows.begin(); it != rows.end(); ++it) {
        Live &r = *it;
        QStringList whole;   // cgroups that are this row's alone
        for (const QString &path : std::as_const(r.paths))
            if (pathOwner.value(path) == r.key && s.cgroups.value(path).usage >= 0) whole << path;
        double usec = 0;
        bool memWhole = true, swapWhole = true;
        for (const QString &path : std::as_const(whole)) {
            const Sample::Cgroup c = s.cgroups.value(path);
            const auto apps = shared.constFind(path);   // (a box with its apps' programs in it)
            const bool withApps = apps != shared.constEnd();
            r.usageNow.insert(path, c.usage);
            r.cpuSeconds += qMax(0.0, double(c.usage) - (withApps ? apps->usecSoFar : 0)) / 1e6;
            const qint64 was = m_lastUsage.value(path, -1);
            if (dt > 0 && was >= 0 && c.usage >= was) usec += qMax(0.0, double(c.usage - was) - (withApps ? apps->usec : 0));
            if (c.mem >= 0) r.mem += withApps ? apps->mem.value(r.key) : c.mem; else memWhole = false;
            if (c.swap >= 0) r.swap += withApps ? apps->swap.value(r.key) : c.swap; else swapWhole = false;
        }
        if (dt > 0) r.cpu += 100.0 * usec / (dt * 1e6 * m_cores);
        r.paths = whole;
        // what isn't in a cgroup of its own: process by process
        const QList<int> mine = procsOf.value(r.key);
        for (int pi : mine) {
            const Sample::Proc &p = s.procs.at(pi);
            if (whole.contains(p.place.path)) continue;
            const bool inBox = guests.contains(pi) && shared.contains(p.place.path);   // (its part: below)
            if (!inBox) {
                r.mem += p.mem;
                r.swap += p.swap;
            }
            if (dTotal && m_lastProcTicks.contains(p.pid) && p.ticks >= m_lastProcTicks.value(p.pid))
                r.cpu += 100.0 * (p.ticks - m_lastProcTicks.value(p.pid)) / dTotal;
            r.cpuSeconds += double(p.ticks) / hz;
            if (inBox) continue;
            r.perProcessUsec += qint64(p.ticks * 1000000 / hz);
            if (m_unplugged.out.valid() && s.bootTime + qint64(p.startTicks / hz) < m_unplugged.out.at) r.allAfter = false;
        }
        // an app opened from a box: its part of what the box holds
        for (auto sh = shared.constBegin(); sh != shared.constEnd(); ++sh)
            if (pathOwner.value(sh.key()) != r.key) {
                r.mem += sh->mem.value(r.key);
                r.swap += sh->swap.value(r.key);
            }
        if (!memWhole || !swapWhole)   // (a cgroup without its memory files: its processes' sum)
            for (int pi : mine)
                if (const Sample::Proc &p = s.procs.at(pi); whole.contains(p.place.path)) {
                    if (!memWhole) r.mem += p.mem;
                    if (!swapWhole) r.swap += p.swap;
                }
        r.cpu = qBound(0.0, r.cpu, 100.0);
        if (r.box) r.busiestInside = boxBusiestName.value(r.key);
        // the desktop is its window manager, not the sign-in's helper that started it
        if (r.desktop && r.comms.contains(QStringLiteral("wayfire"))) r.command = QStringLiteral("wayfire");
        if (!r.appId.isEmpty()) r.windows = s.windowCount.value(r.appId);
    }
    // apps are what shows a window
    for (Live &r : rows) {
        if (r.group == QLatin1String("bg") && r.window && !r.box && !r.user && !r.others) r.group = QStringLiteral("app");
        if (r.key.startsWith(QLatin1String("pid:")) && r.window) { r.group = QStringLiteral("app"); r.name = zirah::appName(r.appId); }
        if (r.key.startsWith(QLatin1String("app:")) && !r.window && r.windows > 0) r.group = QStringLiteral("app");
    }

    // ---- network: the security service's counts, matched to the rows ------------------
    m_systemNetRate = 0;
    m_systemNetToday = 0;
    QHash<QString, QString> byExe, byComm;
    for (const Live &r : std::as_const(rows)) {
        for (const QString &e : r.exes) if (!byExe.contains(e) || r.group == QLatin1String("app")) byExe.insert(e, r.key);
        if (!r.anyMine) for (const QString &c : r.comms) byComm.insert(c, r.key);
    }
    QSet<QString> netHit;
    if (m_netOk) {
        for (const tmd::NetApp &a : std::as_const(m_net)) {
            for (const QString &t : tmd::netTargets(a.key)) {
                QString target;
                if (t == QLatin1String("system")) {
                    m_systemNetRate += a.rate();
                    m_systemNetToday += a.bytes;
                    break;
                }
                if (t.startsWith(QLatin1String("app:"))) {
                    const QString id = t.mid(4);
                    target = rows.contains(t) ? t : rows.contains("autostart:" + id) ? "autostart:" + id : QString();
                } else if (t.startsWith(QLatin1String("windows:")) || t.startsWith(QLatin1String("box:"))) {
                    target = rows.contains(t) ? t : QString();
                } else if (t.startsWith(QLatin1String("exe:"))) {
                    target = byExe.value(t.mid(4));
                } else if (t.startsWith(QLatin1String("interp:"))) {
                    // an app's (a Terminal's) before a service's, as byExe has them
                    const QString interp = t.mid(7);
                    for (auto e = byExe.constBegin(); e != byExe.constEnd(); ++e)
                        if (tmd::sameInterpreter(e.key(), interp)) {
                            const auto row = rows.constFind(e.value());
                            if (target.isEmpty() || (row != rows.constEnd() && row->group == QLatin1String("app"))) target = e.value();
                        }
                } else if (t.startsWith(QLatin1String("comm:"))) {
                    target = byComm.value(t.mid(5));
                }
                if (target.isEmpty()) continue;
                Live &r = rows[target];
                if (!netHit.contains(target)) { r.net = 0; r.netToday = 0; netHit.insert(target); }
                r.net += a.rate();
                r.netToday += a.bytes;
                break;
            }
        }
    }
    for (Live &r : rows) {
        if (netHit.contains(r.key)) continue;
        if (r.others) { r.netWhy = QStringLiteral("others"); continue; }
        if (!m_netOk) { r.netWhy = QStringLiteral("unknown"); continue; }
        const QVariantMap info = r.unit.isEmpty() ? QVariantMap() : m_unitInfo.value((r.user ? "user:" : "") + r.unit);
        if (info.value("walled").toBool()) { r.net = 0; r.netToday = 0; r.netWhy = QStringLiteral("walled"); continue; }
        if (r.anyMine) { r.net = 0; r.netToday = 0; continue; }   // the service sees all of the person's
        r.netWhy = QStringLiteral("together");                    // the system's are counted as one
    }

    // ---- graphics: the person's own programs, from their DRM clients -----------------
    const bool gpuReadable = !s.drm.isEmpty();
    for (Live &r : rows) r.gpu = gpuReadable && r.anyMine ? 0.0 : -1.0;
    for (auto it = s.drm.constBegin(); it != s.drm.constEnd(); ++it) {
        const QString key = rowOfPid.value(s.drmPid.value(it.key()));
        if (key.isEmpty() || !rows.contains(key)) continue;
        Live &r = rows[key];
        r.gpuSeconds += tmd::drmSeconds(*it);
        if (dt > 0 && m_lastDrm.contains(it.key())) r.gpu += 100.0 * tmd::drmBusy(m_lastDrm.value(it.key()), *it, qint64(dt * 1e9));
    }
    double gpuTotal = s.gpuBusy;
    if (gpuTotal < 0 && gpuReadable) {
        gpuTotal = 0;
        for (const Live &r : std::as_const(rows)) if (r.gpu > 0) gpuTotal += r.gpu;
        gpuTotal = qMin(100.0, gpuTotal);
    }

    // ---- power, how busy, words ----------------------------------------------------
    QList<Live> list = rows.values();
    for (Live &r : list) {
        r.gpu = r.gpu >= 0 ? qMin(100.0, r.gpu) : r.gpu;
        r.points = tmd::powerPoints(r.cpu, r.gpu, r.net);
        r.busy = tmd::busyness(r.cpu, m_cores, qMax(0.0, r.net), r.gpu);
        // the line under its name
        QStringList sub;
        const int programs = r.count;
        if (r.desktop) {
            sub << tr("Windows, top bar and dock") << QStringLiteral("wayfire");
            r.what = tr("Draws your windows, the top bar and the dock. Part of Zirah.");
            r.glyph = QStringLiteral("desktop");
        } else if (r.box) {
            sub << tr("Lockers box");
            if (!r.busiestInside.isEmpty()) sub << tr("busiest inside: %1").arg(r.busiestInside);
            r.what = tr("Your Linux box from Lockers. Software you put in it runs here, walled off from Zirah.");
            r.appId = QStringLiteral("org.zirah.Lockers");
        } else if (r.others) {
            r.what = tr("Apps and services of another person signed in to this computer. Only they can end them.");
            r.glyph = QStringLiteral("lock");
        } else if (r.key.startsWith(QLatin1String("windows:"))) {
            sub << tr("Windows app");
            if (!r.command.isEmpty()) sub << r.command;
            r.what = tr("A Windows app, run by Zirah’s Windows runtime.");
        } else if (!r.unit.isEmpty()) {
            sub << r.unit.section('.', 0, -2);
            if (programs > 1) sub << (programs == 1 ? tr("1 program") : tr("%n programs", nullptr, programs));
            r.what = tmwords::unitWhat(r.unit, r.user);
            if (r.what.isEmpty()) r.what = m_unitInfo.value((r.user ? "user:" : "") + r.unit).value("description").toString();
            r.glyph = tmwords::unitGlyph(r.unit);
        } else if (!r.appId.isEmpty() || r.autostart) {
            if (r.windows > 0) sub << (r.windows == 1 ? tr("1 window") : tr("%n windows", nullptr, r.windows));
            if (programs > 1) sub << tr("%n programs", nullptr, programs);
            if (sub.isEmpty()) sub << r.command;
            const AppWords w = appWords(r.appId);
            r.what = r.autostart ? tr("Starts when you sign in.") : w.comment;
            r.words = w.keywords;
            r.icon = w.icon;
        } else {
            sub << r.command;
            r.what = tr("A program: %1.").arg(r.command);
        }
        r.sub = sub.join(QStringLiteral(" · "));
        r.canEnd = r.mine && !r.desktop && !r.box && !r.user && !r.others && r.unit.isEmpty() && r.group != QLatin1String("sys");
        // its last five minutes
        QList<double> &hc = m_rowCpu[r.key];
        QList<double> &hm = m_rowMem[r.key];
        hc.append(r.cpu);
        hm.append(double(r.mem));
        while (hc.size() > kKeep) hc.removeFirst();
        while (hm.size() > kKeep) hm.removeFirst();
    }
    // forget the rows that went
    QSet<QString> keys;
    for (const Live &r : std::as_const(list)) keys.insert(r.key);
    for (auto it = m_rowCpu.begin(); it != m_rowCpu.end();) it = keys.contains(it.key()) ? std::next(it) : m_rowCpu.erase(it);
    for (auto it = m_rowMem.begin(); it != m_rowMem.end();) it = keys.contains(it.key()) ? std::next(it) : m_rowMem.erase(it);
    *m_live = list;
    m_liveIndex.clear();
    for (int i = 0; i < m_live->size(); ++i) m_liveIndex.insert(m_live->at(i).key, i);
    m_processCount = s.procs.size();

    m_lastProcTicks = ticksNow;
    m_lastUsage.clear();
    for (auto it = s.cgroups.constBegin(); it != s.cgroups.constEnd(); ++it) if (it->usage >= 0) m_lastUsage.insert(it.key(), it->usage);
    m_lastDrm = s.drm;

    // ---- totals, history, the cards ---------------------------------------------------
    const zirah::Memory mem = s.mem;
    const double memPct = mem.percent();
    const double netIn = dt > 0 && m_lastNetIn && s.netIn >= m_lastNetIn ? (s.netIn - m_lastNetIn) / dt : 0;
    const double netOut = dt > 0 && m_lastNetOut && s.netOut >= m_lastNetOut ? (s.netOut - m_lastNetOut) / dt : 0;
    m_lastTotalTicks = s.totalTicks;
    m_lastIdleTicks = s.idleTicks;
    m_lastNetIn = s.netIn;
    m_lastNetOut = s.netOut;
    m_lastAt = s.at;
    double powerTotal = tmd::powerPoints(cpu, qMax(0.0, gpuTotal), netIn + netOut);
    const bool onBattery = m_bat.present && m_bat.discharging() && !m_plugged;
    const bool watts = onBattery && m_bat.watts > 0;

    auto push = [this](const QString &id, double v) {
        QList<double> &h = m_history[id];
        h.append(v);
        while (h.size() > kKeep) h.removeFirst();
    };
    push("cpu", cpu);
    push("memory", memPct);
    push("network", netIn + netOut);
    if (gpuTotal >= 0) push("gpu", gpuTotal);
    push("power", watts ? m_bat.watts : powerTotal);
    push("powerWatts", watts ? 1 : 0);
    auto hist = [this](const QString &id, int n = kKeep) {
        QVariantList l;
        const QList<double> &h = m_history.value(id);
        for (int i = qMax(0, int(h.size()) - n); i < h.size(); ++i) l << h.at(i);
        return l;
    };
    double netMax = 125000;   // at least 1 Mbps on the scale
    for (double v : m_history.value("network")) netMax = qMax(netMax, v * 1.2);
    double powerMax = watts ? 20 : 25;
    for (double v : m_history.value("power")) powerMax = qMax(powerMax, v * 1.2);

    // the busiest of each, named
    const Live *topCpu = nullptr, *topMem = nullptr, *topNet = nullptr, *topGpu = nullptr, *topPower = nullptr;
    for (const Live &r : std::as_const(*m_live)) {
        if (!topCpu || r.cpu > topCpu->cpu) topCpu = &r;
        if (!topMem || r.mem > topMem->mem) topMem = &r;
        if (r.net >= 0 && (!topNet || r.net > topNet->net)) topNet = &r;
        if (r.gpu >= 0 && (!topGpu || r.gpu > topGpu->gpu)) topGpu = &r;
        if (!topPower || r.points > topPower->points) topPower = &r;
    }
    // (a time server's few bytes aren't "busiest": the card would say so with a 0)
    QString netName = topNet && topNet->net >= tmd::kNetSome ? topNet->name : QString();
    double netBest = netName.isEmpty() ? 0 : topNet->net;
    if (m_systemNetRate >= tmd::kNetSome && m_systemNetRate > netBest) { netName = tr("Zirah’s services together"); netBest = m_systemNetRate; }
    const qint64 swapUsed = mem.swapUsed, swapTotal = mem.swapTotal;
    auto gbOne = [](qint64 b) { return QLocale().toString(b / double(1024LL * 1024 * 1024), 'f', 1); };
    m_cards = {
        QVariantMap{{"id", "cpu"}, {"label", tr("Processor")}, {"value", tmd::percent(cpu).replace(QLatin1String(".0%"), QLatin1String("%"))},
                    {"history", hist("cpu", 60)}, {"max", 100.0}, {"busiestLabel", tr("Busiest now")},
                    {"busiestValue", topCpu ? tmd::percent(topCpu->cpu) : QString()}, {"busiestName", topCpu ? topCpu->name : QString()},
                    {"note", QString()}, {"tip", tr("Of the whole processor: 100% is all %n cores busy.", nullptr, m_cores)}},
        QVariantMap{{"id", "mem"}, {"label", tr("Memory")}, {"value", memorySize(mem.used)}, {"history", hist("memory", 60)}, {"max", 100.0},
                    {"busiestLabel", tr("Uses the most")}, {"busiestValue", topMem ? memorySize(topMem->mem) : QString()},
                    {"busiestName", topMem ? topMem->name : QString()},
                    {"note", swapTotal > 0 ? tr("Swap %1 of %2 GB").arg(gbOne(swapUsed), gbOne(swapTotal)) : QString()},
                    {"tip", tr("%1 of %2 in use").arg(memorySize(mem.used), memorySize(mem.installed))}},
        QVariantMap{{"id", "net"}, {"label", tr("Network")}, {"value", tmd::rate(netIn + netOut) == QLatin1String("0") ? QStringLiteral("0 kB/s") : tmd::rate(netIn + netOut)},
                    {"history", hist("network", 60)}, {"max", netMax}, {"busiestLabel", tr("Busiest now")},
                    {"busiestValue", netName.isEmpty() ? QString() : tmd::rate(netBest)},
                    {"busiestName", netName.isEmpty() ? (m_netOk ? tr("Nothing much") : tr("Can’t tell which app")) : netName},
                    {"note", QString()}, {"tip", tr("Both ways: %1 in, %2 out").arg(tmd::rate(netIn), tmd::rate(netOut))}},
        QVariantMap{{"id", "gpu"}, {"label", tr("Graphics")}, {"value", gpuTotal >= 0 ? tmd::gpuPercent(gpuTotal) : QStringLiteral("—")},
                    {"history", hist("gpu", 60)}, {"max", 100.0}, {"busiestLabel", tr("Busiest now")},
                    {"busiestValue", topGpu && topGpu->gpu > 0 ? tmd::gpuPercent(topGpu->gpu) : QString()},
                    {"busiestName", topGpu && topGpu->gpu > 0 ? topGpu->name : (gpuTotal >= 0 ? tr("Nothing much") : tr("Can’t be read here"))},
                    {"note", QString()},
                    {"tip", s.gpuBusy >= 0 ? tr("How busy the graphics chip is")
                            : gpuReadable ? tr("Your own apps together: the system’s use of the graphics chip can’t be read.")
                                          : tr("This graphics chip’s driver doesn’t say how busy it is.")}},
        QVariantMap{{"id", "power"}, {"label", tr("Power", "power use")},
                    {"value", watts ? QLocale().toString(m_bat.watts, 'f', 1) + QStringLiteral(" W") : tmd::powerWord(tmd::powerLevel(powerTotal))},
                    {"history", hist("power", 60)}, {"max", powerMax}, {"busiestLabel", tr("Most power, estimated")},
                    {"busiestValue", topPower ? tmd::powerWord(tmd::powerLevel(topPower->points)) : QString()},
                    {"busiestName", topPower ? topPower->name : QString()}, {"note", QString()},
                    {"tip", watts ? tr("What the battery gives now")
                            : m_bat.present ? tr("On the charger the battery can’t say what the computer uses: this is an estimate, from processor, graphics and network.")
                                            : tr("An estimate, from processor, graphics and network: this computer can’t measure its power.")}}};

    // ---- the battery --------------------------------------------------------------
    {
        QString left;
        const double h = m_bat.hoursLeft();
        if (onBattery && h > 0) left = h < 1 ? tr("about %1 min left").arg(qMax(1, qRound(h * 60 / 5) * 5)) : tr("about %1 h left").arg(QLocale().toString(qRound(h * 2) / 2.0));
        else if (m_bat.status == QLatin1String("Charging")) left = tr("charging");
        else if (m_bat.present) left = tr("on the charger");
        m_battery = {{"present", m_bat.present}, {"onBattery", onBattery}, {"percent", m_bat.percent}, {"watts", m_bat.watts},
                     {"left", left}, {"low", m_bat.percent >= 0 && m_bat.percent <= 15 && onBattery}};
    }

    // ---- Performance ----------------------------------------------------------------
    auto stat = [](const QString &l, const QString &v) { return QVariantMap{{"label", l}, {"value", v}}; };
    QVariantList res;
    res << QVariantMap{{"id", "cpu"}, {"label", tr("Processor")}, {"color", "#2563EB"}, {"history", hist("cpu")}, {"max", 100.0},
                       {"short", QLocale().toString(cpu, 'f', 0) + "%" + (s.mhz > 0 ? " · " + QLocale().toString(s.mhz / 1000, 'f', 1) + " GHz" : QString())},
                       {"big", QLocale().toString(cpu, 'f', 0) + "%"}, {"scale", "100%"},
                       {"model", (m_cpuModel.isEmpty() ? tr("Processor") : m_cpuModel) + " · " + (m_cores == 1 ? tr("1 core") : tr("%n cores", nullptr, m_cores))},
                       {"stats", QVariantList{stat(tr("Speed"), s.mhz > 0 ? QLocale().toString(s.mhz / 1000, 'f', 2) + " GHz" : tr("Not reported")),
                                              stat(tr("Processes"), QLocale().toString(s.procs.size())), stat(tr("Threads"), QLocale().toString(threads)),
                                              stat(tr("Up for"), duration(s.uptime)),
                                              stat(tr("Temperature"), s.tempC > 0 ? QLocale().toString(s.tempC, 'f', 0) + " °C" : tr("Not reported")),
                                              stat(tr("Cores"), QLocale().toString(m_cores))}}};
    // swap: the swap file, and compressed memory (zram)
    qint64 fileSize = 0, fileUsed = 0, zramSize = 0, zramUsed = 0;
    for (const tmd::SwapArea &a : std::as_const(s.swaps)) {
        if (a.zram()) { zramSize += a.size; zramUsed += a.used; }
        else { fileSize += a.size; fileUsed += a.used; }
    }
    qint64 zramStored = 0, zramMem = 0, zramDisk = 0;
    for (const auto &z : std::as_const(s.zrams)) { zramStored += z.second.stored; zramMem += z.second.used; zramDisk += z.second.size; }
    QVariantList memStats{stat(tr("In use"), memorySize(mem.used)), stat(tr("Available"), memorySize(mem.available)), stat(tr("Cached"), memorySize(mem.cached)),
                          stat(tr("Swap used"), swapTotal ? tr("%1 of %2").arg(memorySize(swapUsed), memorySize(swapTotal)) : tr("No swap"))};
    if (fileSize > 0) memStats << stat(tr("Swap file"), tr("%1 of %2").arg(memorySize(fileUsed), memorySize(fileSize)));
    if (zramDisk > 0)
        memStats << stat(tr("Compressed memory"), zramStored > 0 ? tr("%1 kept in %2").arg(memorySize(zramStored), memorySize(zramMem))
                                                                 : tr("Ready, %1").arg(memorySize(zramDisk)));
    memStats << stat(tr("Committed"), memorySize(mem.committed))
             // For the firmware, the graphics chip and the kernel, before anything starts
             << stat(tr("Set aside at start-up"), memorySize(mem.setAside())) << stat(tr("Total"), memorySize(mem.installed));
    res << QVariantMap{{"id", "memory"}, {"label", tr("Memory")}, {"color", "#7C3AED"}, {"history", hist("memory")}, {"max", 100.0},
                       {"short", tr("%1 of %2 (%3%)").arg(memorySize(mem.used), memorySize(mem.installed), QLocale().toString(memPct, 'f', 0))},
                       {"big", memorySize(mem.used)}, {"scale", memorySize(mem.total)}, {"model", tr("%1 of memory").arg(memorySize(mem.installed))},
                       {"stats", memStats}};
    res << QVariantMap{{"id", "network"}, {"label", tr("Network")}, {"color", "#C2410C"}, {"history", hist("network")}, {"max", netMax},
                       {"short", tr("In %1 · Out %2").arg(bits(netIn), bits(netOut))}, {"big", bits(netIn + netOut)}, {"scale", bits(netMax)},
                       {"model", s.netNames.isEmpty() ? tr("Not connected") : s.netNames.join(", ")},
                       {"stats", QVariantList{stat(tr("Received"), bits(netIn)), stat(tr("Sent"), bits(netOut)),
                                              stat(tr("Address"), s.addresses.isEmpty() ? tr("None") : s.addresses.join(", ")),
                                              stat(tr("Received in all"), zirah::humanSize(s.netIn)), stat(tr("Sent in all"), zirah::humanSize(s.netOut))}}};
    if (gpuTotal >= 0)
        res << QVariantMap{{"id", "gpu"}, {"label", tr("Graphics")}, {"color", "#DB2777"}, {"history", hist("gpu")}, {"max", 100.0},
                           {"short", tmd::gpuPercent(gpuTotal)}, {"big", tmd::gpuPercent(gpuTotal)}, {"scale", "100%"},
                           {"model", s.gpuBusy >= 0 ? tr("The whole graphics chip") : tr("Your own apps on the graphics chip")},
                           {"stats", QVariantList{stat(tr("Busy"), tmd::gpuPercent(gpuTotal)),
                                                  stat(tr("Busiest now"), topGpu && topGpu->gpu > 0 ? topGpu->name : tr("Nothing much"))}}};
    m_resources = res;

    auto share = [&mem](qint64 bytes) { return mem.total > 0 ? double(bytes) / double(mem.total) : 0.0; };
    m_memoryParts = {QVariantMap{{"label", tr("In use")}, {"bytes", mem.used}, {"text", memorySize(mem.used)}, {"share", share(mem.used)}, {"opacity", 1.0}},
                     QVariantMap{{"label", tr("Cached (given back when needed)")}, {"bytes", mem.cached}, {"text", memorySize(mem.cached)},
                                 {"share", share(mem.cached)}, {"opacity", 0.35}},
                     QVariantMap{{"label", tr("Free")}, {"bytes", mem.free}, {"text", memorySize(mem.free)}, {"share", share(mem.free)}, {"opacity", 0.0}}};
    // swap: what's in the swap file and in compressed memory, of all there is
    m_swapParts.clear();
    if (swapTotal > 0) {
        const double all = double(swapTotal);
        if (fileSize > 0)
            m_swapParts << QVariantMap{{"label", tr("In the swap file")}, {"text", memorySize(fileUsed)}, {"share", fileUsed / all}, {"opacity", 1.0}};
        if (zramSize > 0)
            m_swapParts << QVariantMap{{"label", tr("In compressed memory")}, {"text", memorySize(zramUsed)}, {"share", zramUsed / all}, {"opacity", 0.55}};
        m_swapParts << QVariantMap{{"label", tr("Free")}, {"text", memorySize(qMax<qint64>(0, swapTotal - swapUsed))},
                                   {"share", qMax<qint64>(0, swapTotal - swapUsed) / all}, {"opacity", 0.0}};
    }
    QList<const Live *> byMem;
    for (const Live &r : std::as_const(*m_live)) byMem << &r;
    std::sort(byMem.begin(), byMem.end(), [](const Live *a, const Live *b) { return a->mem > b->mem; });
    m_topMemory.clear();
    const double top = byMem.isEmpty() ? 1 : qMax<qint64>(1, byMem.first()->mem);
    for (int i = 0; i < qMin(5, int(byMem.size())); ++i)
        m_topMemory << QVariantMap{{"name", byMem.at(i)->name}, {"text", memorySize(byMem.at(i)->mem)},
                                   {"swap", byMem.at(i)->swap >= 1 << 20 ? tr("+ %1 in swap").arg(memorySize(byMem.at(i)->swap)) : QString()},
                                   {"share", byMem.at(i)->mem / top}};
    rebuildView();
    rebuildServices();
    rebuildSince();
    emit updated();
}

// ---- Running now's list: sorted, grouped, quiet ones folded, searched ---------------------

namespace
{
// Each row's words for the list; every role there, so no delegate meets an undefined one
QVariantMap blankRow(const QString &key, const QString &kind)
{
    return {{"key", key}, {"kind", kind}, {"group", QString()}, {"kindWord", QString()}, {"name", QString()}, {"sub", QString()}, {"appId", QString()},
            {"icon", QString()}, {"picture", QString()},
            {"glyph", QString()}, {"label", QString()}, {"names", QString()}, {"count", 0}, {"open", false}, {"cpuText", QString()}, {"cpuHeat", 0},
            {"memText", QString()}, {"memHeat", 0}, {"swapText", QString()}, {"netText", QString()}, {"netSub", QString()}, {"netHeat", 0},
            {"netTip", QString()}, {"gpuText", QString()}, {"gpuHeat", 0}, {"gpuTip", QString()}, {"powerText", QString()}, {"powerHeat", 0},
            {"powerBars", 0}, {"hit", QString()}, {"hitStart", -1}, {"hitLength", 0}, {"quote", QString()}, {"status", QString()},
            {"stateKind", QString()}, {"canEnd", false}, {"unit", QString()}};
}
int groupRank(const QString &g) { return g == QLatin1String("app") ? 0 : g == QLatin1String("bg") ? 1 : 2; }
}

void SystemMonitor::rebuildView()
{
    const QString f = m_filter.trimmed();
    const qint64 total = zirah::memoryNow().total;
    struct Shown { const Live *r; QString hit; int start = -1; };
    QList<Shown> shown;
    QSet<QString> hits;
    for (const Live &r : std::as_const(*m_live)) {
        Shown x{&r, QString(), -1};
        if (!f.isEmpty()) {
            const int at = int(r.name.indexOf(f, 0, Qt::CaseInsensitive));
            if (at >= 0) x.start = at;
            else if (r.what.contains(f, Qt::CaseInsensitive) || r.words.contains(f, Qt::CaseInsensitive)) x.hit = QStringLiteral("what");
            else {
                bool prog = r.sub.contains(f, Qt::CaseInsensitive) || r.unit.contains(f, Qt::CaseInsensitive) || r.command.contains(f, Qt::CaseInsensitive);
                for (auto it = r.programs.constBegin(); !prog && it != r.programs.constEnd(); ++it) prog = it.key().contains(f, Qt::CaseInsensitive);
                if (!prog) continue;
                x.hit = QStringLiteral("programs");
            }
            hits.insert(x.start >= 0 ? QStringLiteral("name") : x.hit);
        }
        shown << x;
    }
    // the order asked for ("down" is the natural one: largest first, A to Z, apps first)
    const QString k = m_sortBy;
    auto value = [&k](const Live &r) -> double {
        if (k == QLatin1String("cpu")) return r.cpu;
        if (k == QLatin1String("mem")) return double(r.mem);
        if (k == QLatin1String("swap")) return double(r.swap);
        if (k == QLatin1String("net")) return r.net;
        if (k == QLatin1String("gpu")) return r.gpu;
        if (k == QLatin1String("power")) return r.points;
        return r.busy;
    };
    const bool up = m_sortUp;
    const QCollator order = tmd::nameOrder();
    std::stable_sort(shown.begin(), shown.end(), [&](const Shown &a, const Shown &b) {
        if (k == QLatin1String("name")) return order.compare(a.r->name, b.r->name) < 0;
        if (k == QLatin1String("kind") && groupRank(a.r->group) != groupRank(b.r->group))
            return up ? groupRank(a.r->group) > groupRank(b.r->group) : groupRank(a.r->group) < groupRank(b.r->group);
        const double x = k == QLatin1String("kind") ? a.r->busy : value(*a.r), y = k == QLatin1String("kind") ? b.r->busy : value(*b.r);
        if (x != y) return x > y;
        return order.compare(a.r->name, b.r->name) < 0;
    });
    if (up && k != QLatin1String("kind")) std::reverse(shown.begin(), shown.end());

    QVariantList out;
    auto rowOf = [&](const Shown &x) {
        const Live &r = *x.r;
        QVariantMap m = blankRow(r.key, QStringLiteral("row"));
        m["group"] = r.group;
        m["name"] = r.name;
        m["sub"] = r.sub;
        m["appId"] = r.appId;
        m["icon"] = r.icon;
        m["kindWord"] = r.group == QLatin1String("app") ? tr("App") : r.group == QLatin1String("bg") ? tr("In the background") : tr("Zirah’s service");
        m["picture"] = r.picture;
        m["glyph"] = r.glyph;
        m["unit"] = r.unit;
        m["count"] = r.count;
        m["canEnd"] = r.canEnd;
        m["cpuText"] = tmd::percent(r.cpu);
        m["cpuHeat"] = tmd::cpuHeat(r.cpu, m_cores);
        m["memText"] = memorySize(r.mem);
        m["memHeat"] = tmd::memHeat(r.mem, total);
        m["swapText"] = r.swap >= 1 << 20 ? tr("+ %1 in swap").arg(memorySize(r.swap)) : QString();
        if (r.net >= 0) {
            m["netText"] = r.netWhy == QLatin1String("walled") ? tr("None") : tmd::rate(r.net);
            m["netSub"] = r.netWhy == QLatin1String("walled") ? tr("walled off") : r.netToday >= 1000000 ? tr("%1 today").arg(tmd::amount(r.netToday)) : QString();
            m["netHeat"] = tmd::netHeat(r.net);
            m["netTip"] = r.netWhy == QLatin1String("walled") ? tr("It’s walled off from the network: it can’t go online.") : QString();
        } else {
            m["netText"] = QStringLiteral("—");
            m["netTip"] = r.netWhy == QLatin1String("together")
                              ? tr("Zirah’s services are counted together: %1 now, %2 today.").arg(tmd::rate(m_systemNetRate), tmd::amount(m_systemNetToday))
                          : r.netWhy == QLatin1String("others") ? tr("Another person’s apps: only they can see what those send.")
                                                                : tr("The security service isn’t answering, so network use per app can’t be read.");
        }
        m["gpuText"] = tmd::gpuPercent(r.gpu);
        m["gpuHeat"] = r.gpu >= 0 ? tmd::gpuHeat(r.gpu) : 0;
        m["gpuTip"] = r.gpu >= 0 ? QString() : r.anyMine ? tr("This graphics chip’s driver doesn’t say how busy each app keeps it.")
                                                        : tr("Can’t tell: only your own apps can be measured.");
        m["powerText"] = tmd::powerWord(tmd::powerLevel(r.points));
        m["powerHeat"] = tmd::powerHeat(r.points);
        m["powerBars"] = tmd::powerBars(r.points);
        m["hit"] = x.hit;
        m["hitStart"] = x.start;
        m["hitLength"] = x.start >= 0 ? int(f.size()) : 0;
        return m;
    };
    // quiet: hardly busy and little memory (Busiest first only)
    auto quiet = [&](const Live &r) {
        return r.busy < 0.1 && tmd::memHeat(r.mem, total) == 0 && r.key != m_selected;
    };
    static const QHash<QString, const char *> headers{{"app", QT_TRANSLATE_NOOP("Monitor", "Apps")},
                                                      {"bg", QT_TRANSLATE_NOOP("Monitor", "In the background")},
                                                      {"sys", QT_TRANSLATE_NOOP("Monitor", "Zirah’s services")}};
    auto part = [&](const QString &group, const QList<Shown> &items) {
        if (items.isEmpty()) return;
        if (!group.isEmpty()) {
            QVariantMap h = blankRow("header:" + group, QStringLiteral("header"));
            h["group"] = group;
            h["label"] = QCoreApplication::translate("Monitor", headers.value(group));
            h["count"] = int(items.size());
            out << h;
        }
        const bool folding = f.isEmpty() && m_sortBy == QLatin1String("busy") && !m_sortUp;
        QList<const Shown *> folded;
        for (const Shown &x : items) {
            if (folding && quiet(*x.r)) { folded << &x; continue; }
            out << rowOf(x);
        }
        if (folded.size() == 1) { out << rowOf(*folded.first()); folded.clear(); }
        if (folded.isEmpty()) return;
        const QString fk = group.isEmpty() ? QStringLiteral("all") : group;
        const bool open = m_unfolded.contains(fk);
        QStringList names;
        for (const Shown *x : std::as_const(folded)) if (names.size() < 8) names << x->r->name;
        QVariantMap fold = blankRow("fold:" + fk, QStringLiteral("fold"));
        fold["group"] = group;
        const int n = int(folded.size());
        fold["label"] = group == QLatin1String("app") ? tr("+ %n quiet apps", nullptr, n)
                        : group == QLatin1String("bg") ? tr("+ %n quiet ones in the background", nullptr, n)
                        : group == QLatin1String("sys") ? tr("+ %n quiet services", nullptr, n)
                                                         : tr("+ %n quiet ones", nullptr, n);
        fold["names"] = names.join(QStringLiteral(", "));
        fold["count"] = n;
        fold["open"] = open;
        if (open) for (const Shown *x : std::as_const(folded)) out << rowOf(*x);
        out << fold;
    };
    if (m_grouped) {
        QStringList order{"app", "bg", "sys"};
        if (m_sortBy == QLatin1String("kind") && m_sortUp) std::reverse(order.begin(), order.end());
        for (const QString &g : std::as_const(order)) {
            QList<Shown> items;
            for (const Shown &x : std::as_const(shown)) if (x.r->group == g) items << x;
            part(g, items);
        }
    } else {
        part(QString(), shown);
    }
    // Searching: the services that don't run now, which it found too
    int found = int(shown.size());
    if (!f.isEmpty()) {
        QVariantList services;
        for (const QVariantMap &u : std::as_const(m_unitList)) {
            if (u.value("running").toBool()) continue;
            const QString unit = u.value("unit").toString();
            const QString name = u.value("name").toString(), what = u.value("what").toString();
            QVariantMap m = blankRow((u.value("user").toBool() ? "usvc:" : "svc:") + unit, QStringLiteral("service"));
            const int at = int(name.indexOf(f, 0, Qt::CaseInsensitive));
            if (at >= 0) { m["hitStart"] = at; m["hitLength"] = int(f.size()); hits.insert(QStringLiteral("name")); }
            else if (what.contains(f, Qt::CaseInsensitive)) { m["hit"] = QStringLiteral("what"); hits.insert(QStringLiteral("what")); }
            else if (unit.contains(f, Qt::CaseInsensitive)) { m["hit"] = QStringLiteral("programs"); hits.insert(QStringLiteral("programs")); }
            else continue;
            m["name"] = name;
            m["unit"] = unit;
            m["sub"] = unit;
            m["glyph"] = tmwords::unitGlyph(unit);
            m["quote"] = what;
            m["status"] = u.value("stateText");
            m["stateKind"] = u.value("stateKind");
            services << m;
            if (services.size() >= 20) break;
        }
        if (!services.isEmpty()) {
            QVariantMap h = blankRow(QStringLiteral("header:services"), QStringLiteral("header"));
            h["group"] = QStringLiteral("services");
            h["label"] = tr("Not running now, in Services");
            h["count"] = int(services.size());
            out << h << services;
            found += int(services.size());
        }
    }
    m_rowsModel->setRows(out);
    // the footer: how many, or what the search found and how
    if (!f.isEmpty()) {
        QStringList how;
        if (hits.contains(QStringLiteral("name"))) how << tr("by name");
        if (hits.contains(QStringLiteral("what"))) how << tr("by what it does");
        if (hits.contains(QStringLiteral("programs"))) how << tr("by its programs");
        const QString ways = how.size() <= 1 ? how.value(0) : how.size() == 2 ? tr("%1 and %2").arg(how.at(0), how.at(1))
                                                                               : tr("%1, %2 and %3").arg(how.at(0), how.at(1), how.at(2));
        m_footer = found == 0 ? tr("Nothing found for “%1”").arg(f)
                              : ways.isEmpty() ? tr("%n found for “%1”", nullptr, found).arg(f)
                                               : tr("%n found for “%1”: %2", nullptr, found).arg(f, ways);
    } else {
        const int n = int(m_live->size());
        m_footer = (m_held ? tr("%n running · paused", nullptr, n) : tr("%n running · new readings every 2 s", nullptr, n));
    }
}

void SystemMonitor::setFilter(const QString &f)
{
    if (f == m_filter) return;
    m_filter = f;
    emit viewChanged();
    rebuildView();
    emit updated();
}
void SystemMonitor::setSortBy(const QString &s)
{
    if (s == m_sortBy) return;
    m_sortBy = s;
    m_sortUp = false;
    save();
    emit viewChanged();
    rebuildView();
}
void SystemMonitor::setSortUp(bool up)
{
    if (up == m_sortUp) return;
    m_sortUp = up;
    save();
    emit viewChanged();
    rebuildView();
}
void SystemMonitor::setGrouped(bool g)
{
    if (g == m_grouped) return;
    m_grouped = g;
    save();
    emit viewChanged();
    rebuildView();
}
void SystemMonitor::setSelected(const QString &k)
{
    if (k == m_selected) return;
    m_selected = k;
    emit selectedChanged();
    rebuildView();
}
void SystemMonitor::toggleFold(const QString &group)
{
    if (m_unfolded.contains(group)) m_unfolded.remove(group);
    else m_unfolded.insert(group);
    rebuildView();
    rebuildServices();
}

void SystemMonitor::sortColumn(const QString &what, const QString &key)
{
    if (what == QLatin1String("services")) {
        if (key == m_serviceSort) setServiceSortUp(!m_serviceSortUp);
        else setServiceSort(key);
    } else if (what == QLatin1String("since")) {
        if (key == m_sinceSort) setSinceSortUp(!m_sinceSortUp);
        else setSinceSort(key);
    } else {
        if (key == m_sortBy) setSortUp(!m_sortUp);
        else setSortBy(key);
    }
}

QString SystemMonitor::directionWords(const QString &key, bool up) const
{
    if (key == QLatin1String("name") || key == QLatin1String("starts")) return up ? tr("Z to A") : tr("A to Z");
    if (key == QLatin1String("kind")) return up ? tr("Zirah’s services first") : tr("Apps first");
    if (key == QLatin1String("look") || key == QLatin1String("status")) return up ? tr("Needs a look last") : tr("Needs a look first");
    return up ? tr("Smallest first") : tr("Largest first");
}

QVariantMap SystemMonitor::row(const QString &key) const
{
    const int i = m_liveIndex.value(key, -1);
    if (i < 0) return {};
    const Live &r = m_live->at(i);
    return {{"key", r.key}, {"name", r.name}, {"canEnd", r.canEnd}, {"count", r.count}, {"command", r.command}, {"unit", r.unit}, {"group", r.group}};
}

QString SystemMonitor::endTask(const QString &key, bool force)
{
    const int i = m_liveIndex.value(key, -1);
    if (i < 0) return tr("It has finished already.");
    const Live &r = m_live->at(i);
    if (!r.canEnd) return tr("This is part of Zirah or belongs to the system, so it can't be ended from here.");
    int sent = 0;
    for (int pid : r.pids)
        if (pid > 1 && ::kill(pid, force ? SIGKILL : SIGTERM) == 0) ++sent;
    return sent ? QString() : tr("Couldn't end it.");
}

void SystemMonitor::openApp(const QString &id)
{
    zirah::launchApp(id);
}
