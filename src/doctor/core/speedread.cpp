// SPDX-License-Identifier: GPL-3.0-or-later
#include "speedread.h"
#include "findings.h"
#include "powerstate.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>
#include <unistd.h>

namespace doctor::speed
{
namespace
{
// The words are SpeedCheck's (app/speed.h), so they translate as one
QString T(const char *s) { return QCoreApplication::translate("SpeedCheck", s); }

QByteArray readSmall(const QString &path, qint64 max = 16384)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return f.read(max);   // /proc and /sys files say their size is 0: read up to max
}
QString line(const QString &path) { return QString::fromLatin1(readSmall(path, 256)).trimmed(); }

qint64 kbField(const QByteArray &l)
{
    return l.mid(l.indexOf(':') + 1).simplified().split(' ').value(0).toLongLong() * 1024;
}

QString pct(double v) { return QLocale().toString(qRound(qBound(0.0, v, 100.0))) + u'%'; }

constexpr qint64 kMB = 1024 * 1024;
}

// ---- the kernel's texts ----

CpuTimes parseStat(const QByteArray &procStat)
{
    CpuTimes t;
    const QList<QByteArray> f = procStat.left(procStat.indexOf('\n')).simplified().split(' ');
    if (f.value(0) != "cpu") return t;
    for (int i = 1; i < f.size() && i <= 8; ++i) t.total += f.at(i).toULongLong();   // user … steal (guest is in user already)
    t.idle = f.value(4).toULongLong() + f.value(5).toULongLong();                      // idle + iowait
    return t;
}

double busyPercent(const CpuTimes &before, const CpuTimes &after)
{
    if (after.total <= before.total) return 0;
    const quint64 dt = after.total - before.total;
    const quint64 di = after.idle >= before.idle ? qMin(after.idle - before.idle, dt) : 0;
    return qBound(0.0, 100.0 * double(dt - di) / double(dt), 100.0);
}

Pressure parsePressure(const QByteArray &text)
{
    Pressure p;
    for (const QByteArray &l : text.split('\n')) {
        const QList<QByteArray> f = l.simplified().split(' ');
        if (f.size() < 5 || (f.at(0) != "some" && f.at(0) != "full")) continue;
        const bool some = f.at(0) == "some";
        for (int i = 1; i < f.size(); ++i) {
            const int eq = f.at(i).indexOf('=');
            if (eq < 0) continue;
            const QByteArray k = f.at(i).left(eq), v = f.at(i).mid(eq + 1);
            if (some) {
                if (k == "avg10") p.some10 = v.toDouble();
                else if (k == "avg60") p.some60 = v.toDouble();
                else if (k == "avg300") p.some300 = v.toDouble();
                else if (k == "total") p.someTotal = v.toULongLong();
            } else {
                if (k == "avg10") p.full10 = v.toDouble();
                else if (k == "avg60") p.full60 = v.toDouble();
                else if (k == "total") p.fullTotal = v.toULongLong();
            }
        }
        if (some) p.known = true;
    }
    return p;
}

double stallPercent(quint64 totalBefore, quint64 totalAfter, qint64 usecs)
{
    if (usecs <= 0 || totalAfter < totalBefore) return 0;
    return qBound(0.0, 100.0 * double(totalAfter - totalBefore) / double(usecs), 100.0);
}

bool parseProcStat(const QByteArray &stat, Proc *p)
{
    const int open = stat.indexOf('('), close = stat.lastIndexOf(')');
    if (open < 0 || close < open) return false;
    const QList<QByteArray> f = stat.mid(close + 2).split(' ');
    if (f.size() < 20) return false;
    if (f.at(6).toULongLong() & 0x00200000) return false;   // PF_KTHREAD: a kernel thread
    p->pid = stat.left(open).trimmed().toInt();
    p->comm = QString::fromUtf8(stat.mid(open + 1, close - open - 1));
    p->state = f.at(0).isEmpty() ? 'S' : f.at(0).at(0);
    p->ticks = f.at(11).toULongLong() + f.at(12).toULongLong();
    return true;
}

qint64 memOfStatus(const QByteArray &status, uint *uid)
{
    qint64 mem = 0;
    for (const QByteArray &l : status.split('\n')) {
        if (l.startsWith("Uid:") && uid) *uid = l.mid(4).simplified().split(' ').value(0).toUInt();
        else if (l.startsWith("RssAnon:") || l.startsWith("RssShmem:")) mem += kbField(l);
    }
    return mem;
}

qint64 pssOfSmapsRollup(const QByteArray &text)
{
    qint64 parts = 0, whole = 0;
    bool hasParts = false;
    for (const QByteArray &l : text.split('\n')) {
        if (l.startsWith("Pss_Anon:") || l.startsWith("Pss_Shmem:")) { parts += kbField(l); hasParts = true; }
        else if (l.startsWith("Pss:")) whole = kbField(l);
    }
    return hasParts ? parts : whole;
}

qint64 ioOf(const QByteArray &text)
{
    if (text.isEmpty()) return -1;
    qint64 io = 0;
    for (const QByteArray &l : text.split('\n'))
        if (l.startsWith("read_bytes:") || l.startsWith("write_bytes:")) io += l.mid(l.indexOf(':') + 1).trimmed().toLongLong();
    return io;
}

QString cgroupOf(const QByteArray &text)
{
    for (const QByteArray &l : text.split('\n'))
        if (l.startsWith("0::")) return QString::fromUtf8(l.mid(3)).trimmed();
    return {};
}

// systemd writes a '-' inside a name as \x2d (and other bytes the same way)
static QString unescapeUnit(QString s)
{
    static const QRegularExpression esc(QStringLiteral("\\\\x([0-9a-fA-F]{2})"));
    QRegularExpressionMatch m;
    qsizetype from = 0;
    while ((m = esc.match(s, from)).hasMatch()) {
        s.replace(m.capturedStart(), m.capturedLength(), QChar(m.captured(1).toInt(nullptr, 16)));
        from = m.capturedStart() + 1;
    }
    return s;
}

QString appIdOfUnit(const QString &unit)
{
    QString u = unit;
    if (!u.startsWith(QLatin1String("app-"))) return {};
    if (u.endsWith(QLatin1String(".service"))) u.chop(8);
    else if (u.endsWith(QLatin1String(".scope"))) u.chop(6);
    else return {};
    static const QRegularExpression trailingNumber(QStringLiteral("-\\d+$"));
    // Zirah's own launcher (src/shell/apps.cpp): app-zirah-<id>-<number>
    if (u.startsWith(QLatin1String("app-zirah-"))) return u.mid(10).remove(trailingNumber);
    u = u.mid(4);
    // The freedesktop way: app[-<launcher>]-<id>@<random>.service, app[-<launcher>]-<id>-<random>.scope
    const qsizetype at = u.indexOf(u'@');
    if (at >= 0) u = u.left(at);
    else {
        static const QRegularExpression trailingRandom(QStringLiteral("-[0-9a-fA-F]+$"));
        u.remove(trailingRandom);
    }
    // A launcher's name has no dots; an app's id has them ("gnome-org.gnome.Maps")
    const qsizetype dash = u.indexOf(u'-');
    if (dash > 0 && !u.left(dash).contains(u'.') && u.mid(dash + 1).contains(u'.')) u = u.mid(dash + 1);
    return unescapeUnit(u);
}

Group groupOf(const QString &cgroup, const QString &comm)
{
    static const QRegularExpression box(QStringLiteral("^libpod-([0-9a-f]{64})\\.scope$"));
    static const QRegularExpression windows(QStringLiteral("^app-zirah-zirah-windows-([a-z0-9-]{1,40})-\\d+-\\d+\\.(service|scope)$"));
    static const QRegularExpression trailingNumber(QStringLiteral("-\\d+$"));
    const QStringList parts = cgroup.split(u'/', Qt::SkipEmptyParts);
    // Inside a Lockers box, whatever runs there (…/libpod-ID.scope/container)
    for (const QString &p : parts)
        if (const auto m = box.match(p); m.hasMatch()) return {QStringLiteral("box"), m.captured(1)};
    const QString unit = parts.value(parts.size() - 1);
    if (const auto m = windows.match(unit); m.hasMatch()) return {QStringLiteral("windows"), m.captured(1)};
    if (unit.startsWith(QLatin1String("app-zirah-autostart-"))) {
        QString id = unit.mid(20);
        id.chop(id.endsWith(QLatin1String(".service")) ? 8 : id.endsWith(QLatin1String(".scope")) ? 6 : 0);
        return {QStringLiteral("autostart"), id.remove(trailingNumber)};
    }
    if (const QString app = appIdOfUnit(unit); !app.isEmpty()) return {QStringLiteral("app"), app};
    if (unit.startsWith(QLatin1String("session-")) && unit.endsWith(QLatin1String(".scope"))) return {QStringLiteral("process"), comm};
    if (cgroup.contains(QLatin1String("/user@"))) return {QStringLiteral("user"), unit};
    if (cgroup.startsWith(QLatin1String("/system.slice/")) || unit == QLatin1String("init.scope")) return {QStringLiteral("service"), unit};
    return {QStringLiteral("process"), comm};
}

QHash<QString, QString> boxNames(const QByteArray &containersJson)
{
    QHash<QString, QString> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(containersJson).array()) {
        const QJsonObject o = v.toObject();
        const QString name = o.value(QLatin1String("names")).toArray().first().toString();
        if (!name.isEmpty()) out.insert(o.value(QLatin1String("id")).toString(), name);
    }
    return out;
}

Heat readHeat(const QString &root)
{
    Heat h;
    const QString thermal = root + QStringLiteral("/sys/class/thermal");
    const QDir::Filters dirs = QDir::Dirs | QDir::NoDotAndDotDot | QDir::System;
    // The processor's zones, by their type (as Task Manager reads them)
    for (const QString &zone : QDir(thermal).entryList({QStringLiteral("thermal_zone*")}, dirs)) {
        const QString d = thermal + u'/' + zone + u'/';
        const QString type = line(d + QStringLiteral("type")).toLower();
        if (!(type.contains(QLatin1String("cpu")) || type.contains(QLatin1String("pkg")) || type.contains(QLatin1String("soc"))
              || type.contains(QLatin1String("k10temp")) || type.contains(QLatin1String("acpitz")) || type.contains(QLatin1String("coretemp"))))
            continue;
        const double t = line(d + QStringLiteral("temp")).toDouble() / 1000.0;
        if (t <= 0 || t >= 150) continue;
        h.celsius = qMax(h.celsius, t);
        // Where it starts holding back: its passive (or hot) trip point
        for (const QString &trip : QDir(d).entryList({QStringLiteral("trip_point_*_type")}, QDir::Files | QDir::System)) {
            const QString kind = line(d + trip);
            if (kind != QLatin1String("passive") && kind != QLatin1String("hot")) continue;
            QString tempFile = trip;
            tempFile.replace(QLatin1String("_type"), QLatin1String("_temp"));
            const double at = line(d + tempFile).toDouble() / 1000.0;
            if (at >= 40 && at < 150 && (h.hotAt < 0 || at < h.hotAt)) h.hotAt = at;
        }
    }
    // Cooling devices that slow the processor (ACPI "Processor", cpufreq ones, idle injection)
    for (const QString &dev : QDir(thermal).entryList({QStringLiteral("cooling_device*")}, dirs)) {
        const QString d = thermal + u'/' + dev + u'/';
        const QString type = line(d + QStringLiteral("type"));
        const QString low = type.toLower();
        if (!(type == QLatin1String("Processor") || low.contains(QLatin1String("cpufreq")) || low == QLatin1String("intel_powerclamp")
              || low.startsWith(QLatin1String("cpu"))))
            continue;
        if (h.cooling < 0) h.cooling = 0;
        if (line(d + QStringLiteral("cur_state")).toLongLong() > 0) ++h.cooling;
    }
    // x86: the processor's own count of the times it held back
    const QString cpus = root + QStringLiteral("/sys/devices/system/cpu");
    double share = 0;
    int shares = 0;
    for (const QString &cpu : QDir(cpus).entryList({QStringLiteral("cpu[0-9]*")}, dirs)) {
        const QString d = cpus + u'/' + cpu + u'/';
        for (const char *n : {"thermal_throttle/core_throttle_count", "thermal_throttle/package_throttle_count"}) {
            const QString v = line(d + QLatin1String(n));
            if (v.isEmpty()) continue;
            h.throttleKnown = true;
            h.throttleCount += v.toULongLong();
        }
        const double cur = line(d + QStringLiteral("cpufreq/scaling_cur_freq")).toDouble();
        const double top = line(d + QStringLiteral("cpufreq/scaling_max_freq")).toDouble();
        if (cur > 0 && top > 0) { share += qMin(1.0, cur / top); ++shares; }
    }
    if (shares) h.speedShare = share / shares;
    return h;
}

bool throttling(const Heat &before, const Heat &after, double busy)
{
    if (after.cooling > 0) return true;
    // Where the processor counts it, only its count says so
    if (after.throttleKnown) return before.throttleKnown && after.throttleCount > before.throttleCount;
    if (after.celsius < 0 || after.speedShare < 0) return false;
    const double hot = after.hotAt > 0 ? after.hotAt - 5 : 90;
    return after.celsius >= hot && busy >= 60 && after.speedShare < 0.7;
}

QHash<QString, quint64> diskBusyMs(const QByteArray &diskstats)
{
    static const QRegularExpression whole(QStringLiteral("^(sd[a-z]+|vd[a-z]+|xvd[a-z]+|hd[a-z]+|nvme\\d+n\\d+|mmcblk\\d+)$"));
    QHash<QString, quint64> out;
    for (const QByteArray &l : diskstats.split('\n')) {
        const QList<QByteArray> f = l.simplified().split(' ');
        if (f.size() < 14) continue;
        const QString name = QString::fromLatin1(f.at(2));
        if (whole.match(name).hasMatch()) out.insert(name, f.at(12).toULongLong());
    }
    return out;
}

Power parsePower(const QByteArray &runZirahPower)
{
    Power p;
    for (const QByteArray &l : runZirahPower.split('\n')) {
        const int eq = l.indexOf('=');
        if (eq < 0) continue;
        const QByteArray k = l.left(eq).trimmed(), v = l.mid(eq + 1).trimmed();
        if (k == "mode") p.mode = QString::fromLatin1(v);
        else if (k == "why") p.why = QString::fromLatin1(v);
        else if (k == "saver-at") p.saverAt = v.toInt();
    }
    return p;
}

// ---- a reading ----

Sample collect(const QString &root, bool procs)
{
    Sample s;
    s.at = QDateTime::currentMSecsSinceEpoch();
    s.cpu = parseStat(readSmall(root + QStringLiteral("/proc/stat"), 4096));
    s.mem = zirah::readMemory(readSmall(root + QStringLiteral("/proc/meminfo"), 16384), 0);
    s.cpuP = parsePressure(readSmall(root + QStringLiteral("/proc/pressure/cpu"), 512));
    s.memP = parsePressure(readSmall(root + QStringLiteral("/proc/pressure/memory"), 512));
    s.ioP = parsePressure(readSmall(root + QStringLiteral("/proc/pressure/io"), 512));
    if (!s.ioP.known) s.disks = diskBusyMs(readSmall(root + QStringLiteral("/proc/diskstats"), 65536));
    s.heat = readHeat(root);
    // The battery as the top bar reads it (ZIRAH_POWER_TEST_ROOT for a made-up one)
    const zirah::power::Now now = zirah::power::read();
    s.power = parsePower(readSmall(root + QStringLiteral("/run/zirah/power"), 1024));
    s.power.battery = now.hasBattery;
    s.power.onBattery = now.onBattery;
    s.power.percent = now.percent;
    if (!procs) return s;
    const QString proc = root + QStringLiteral("/proc");
    for (const QString &name : QDir(proc).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System)) {
        bool ok = false;
        name.toInt(&ok);
        if (!ok) continue;
        const QString base = proc + u'/' + name + u'/';
        Proc p;
        if (!parseProcStat(readSmall(base + QStringLiteral("stat"), 2048), &p)) continue;
        p.mem = memOfStatus(readSmall(base + QStringLiteral("status"), 4096), &p.uid);
        p.cgroup = cgroupOf(readSmall(base + QStringLiteral("cgroup"), 4096));
        p.io = ioOf(readSmall(base + QStringLiteral("io"), 1024));
        if (p.comm.size() == 15) {   // the kernel cuts names at 15 characters; the command line has all of it
            const QByteArray cmd = readSmall(base + QStringLiteral("cmdline"), 512);
            const QString arg0 = QFileInfo(QString::fromUtf8(cmd.left(cmd.indexOf('\0')))).fileName();
            if (arg0.startsWith(p.comm)) p.comm = arg0;
        }
        s.procs << p;
    }
    return s;
}

Point pointBetween(const Sample &a, const Sample &b)
{
    Point pt;
    pt.at = b.at;
    const qint64 us = qMax<qint64>(1, b.at - a.at) * 1000;
    pt.cpu = busyPercent(a.cpu, b.cpu);
    pt.mem = b.mem.percent();
    pt.swapping = b.mem.swapUsed > 64 * kMB;
    pt.memWait = a.memP.known && b.memP.known ? stallPercent(a.memP.someTotal, b.memP.someTotal, us) : 0;
    if (a.ioP.known && b.ioP.known) {
        pt.disk = stallPercent(a.ioP.someTotal, b.ioP.someTotal, us);
    } else {
        // No pressure numbers: how busy the busiest disk was
        pt.diskIsWait = false;
        for (auto it = b.disks.constBegin(); it != b.disks.constEnd(); ++it) {
            const quint64 was = a.disks.value(it.key(), it.value());
            if (it.value() >= was) pt.disk = qMax(pt.disk, qMin(100.0, double(it.value() - was) * 1000.0 / double(us) * 100.0));
        }
    }
    pt.heat = b.heat.celsius;
    return pt;
}

QList<AppUse> appsBetween(const Sample &a, const Sample &b)
{
    QHash<int, const Proc *> before;
    for (const Proc &p : a.procs) before.insert(p.pid, &p);
    const double ticks = b.cpu.total > a.cpu.total ? double(b.cpu.total - a.cpu.total) : 0;
    const double seconds = qMax<qint64>(1, b.at - a.at) / 1000.0;
    const uint me = getuid();
    QHash<QString, AppUse> groups;
    for (const Proc &p : b.procs) {
        const Group g = groupOf(p.cgroup, p.comm);
        AppUse &u = groups[g.key()];
        if (u.count == 0) { u.group = g; u.comm = p.comm; u.mine = true; }
        ++u.count;
        u.mem += p.mem;
        u.mine = u.mine && p.uid == me;
        if (const Proc *was = before.value(p.pid); was && was->comm == p.comm) {
            if (ticks > 0 && p.ticks >= was->ticks) u.cpu += 100.0 * double(p.ticks - was->ticks) / ticks;
            if (p.io >= 0 && was->io >= 0 && p.io >= was->io) u.io += double(p.io - was->io) / seconds;
        }
    }
    QList<AppUse> out = groups.values();
    for (AppUse &u : out) u.cpu = qMin(100.0, u.cpu);
    std::sort(out.begin(), out.end(), [](const AppUse &x, const AppUse &y) { return x.mem != y.mem ? x.mem > y.mem : x.group.key() < y.group.key(); });
    return out;
}

// ---- what it means ----

QString cpuWords(double busy) { return T(QT_TRANSLATE_NOOP("SpeedCheck", "%1 busy")).arg(pct(busy)); }
QString memWords(double percent, bool swapping)
{
    return swapping ? T(QT_TRANSLATE_NOOP("SpeedCheck", "%1 · swap in use")).arg(pct(percent))
                    : T(QT_TRANSLATE_NOOP("SpeedCheck", "%1 used")).arg(pct(percent));
}
QString diskWords(double value, bool isWait)
{
    if (!isWait) return T(QT_TRANSLATE_NOOP("SpeedCheck", "%1 busy")).arg(pct(value));
    if (value < 2) return T(QT_TRANSLATE_NOOP("SpeedCheck", "no waiting"));
    if (value < 15) return T(QT_TRANSLATE_NOOP("SpeedCheck", "short waits"));
    return T(QT_TRANSLATE_NOOP("SpeedCheck", "apps wait for it"));
}
QString heatWords(double celsius)
{
    return celsius < 0 ? QString() : QLocale().toString(qRound(celsius)) + QStringLiteral(" °C");
}

static QString mem(qint64 bytes) { return zirah::memorySize(bytes); }

// The groups worth naming: a box, an app, a sign-in app, a service; never the desktop's own parts
static bool nameable(const AppUse &u) { return !u.group.id.isEmpty(); }

QList<Cause> causes(const Sample &a, const Sample &b, const QList<AppUse> &apps, const NameOf &nameOf)
{
    QList<Cause> out;
    const Point pt = pointBetween(a, b);
    const zirah::Memory &m = b.mem;
    const bool memTight = m.total > 0 && (m.available < m.total / 10 || pt.memWait >= 10 || b.memP.some60 >= 10);
    const bool swapHard = pt.swapping && m.swapUsed > 256 * kMB && (pt.memWait >= 2 || b.memP.some10 >= 2);
    const auto taskManager = [](bool primary) {
        return doctor::action(QStringLiteral("app:org.zirah.TaskManager"), T(QT_TRANSLATE_NOOP("SpeedCheck", "Show it in Task Manager")), primary);
    };

    // Memory: the most of it first, named
    if (memTight) {
        QStringList named;
        bool box = false;
        for (const AppUse &u : apps) {
            if (named.size() == 2) break;
            if (u.mem < 200 * kMB || !nameable(u)) continue;
            named << T(QT_TRANSLATE_NOOP("SpeedCheck", "%1 uses %2")).arg(nameOf(u), mem(u.mem));
            box = box || (u.group.kind == QLatin1String("box") && u.mem >= 300 * kMB);
        }
        Cause c;
        c.id = QStringLiteral("speed.memory");
        c.tone = QStringLiteral("warn");
        c.title = swapHard ? T(QT_TRANSLATE_NOOP("SpeedCheck", "Memory is full, so Zirah is using the disk as memory"))
                           : T(QT_TRANSLATE_NOOP("SpeedCheck", "Memory is nearly full"));
        c.text = named.size() == 2 ? T(QT_TRANSLATE_NOOP("SpeedCheck", "%1, and %2.")).arg(named.at(0), named.at(1))
               : named.size() == 1 ? named.at(0) + u'.'
               : T(QT_TRANSLATE_NOOP("SpeedCheck", "Many small programs share it; none stands out."));
        if (swapHard) c.text += u' ' + T(QT_TRANSLATE_NOOP("SpeedCheck", "Apps wait while their memory comes back from the disk."));
        c.share = qMax(10.0, qMax(pt.memWait, b.memP.some10));
        c.actions << taskManager(true);
        if (box) c.actions << doctor::action(QStringLiteral("app:org.zirah.Lockers"), T(QT_TRANSLATE_NOOP("SpeedCheck", "Open Lockers")));
        out << c;
    }

    // The disk: programs wait for it (and it isn't only memory going to and from it)
    const double diskWait = pt.diskIsWait ? qMax(pt.disk, b.ioP.some10) : pt.disk;
    if ((pt.diskIsWait && diskWait >= 15) || (!pt.diskIsWait && diskWait >= 80)) {
        if (!(memTight && swapHard)) {
            const AppUse *top = nullptr;
            for (const AppUse &u : apps)
                if (u.mine && u.io >= 5e6 && nameable(u) && (!top || u.io > top->io)) top = &u;
            const bool backup = top && (top->group.id.contains(QLatin1String("backup"), Qt::CaseInsensitive) || top->comm.contains(QLatin1String("backup")));
            Cause c;
            c.id = QStringLiteral("speed.disk");
            c.tone = QStringLiteral("info");
            c.title = backup ? T(QT_TRANSLATE_NOOP("SpeedCheck", "A backup is reading the disk"))
                    : pt.diskIsWait ? T(QT_TRANSLATE_NOOP("SpeedCheck", "Apps wait for the disk"))
                                    : T(QT_TRANSLATE_NOOP("SpeedCheck", "The disk is busy"));
            const QString rate = QLocale().toString(top ? top->io / 1e6 : 0, 'f', 0) + QStringLiteral(" MB/s");
            c.text = backup ? T(QT_TRANSLATE_NOOP("SpeedCheck", "Apps that open files wait for the disk meanwhile."))
                   : top ? T(QT_TRANSLATE_NOOP("SpeedCheck", "%1 reads and writes the most (%2). Apps that open files wait meanwhile.")).arg(nameOf(*top), rate)
                         : T(QT_TRANSLATE_NOOP("SpeedCheck", "Apps that open files wait meanwhile. It’s often a big copy or an update."));
            c.share = diskWait * (pt.diskIsWait ? 1.0 : 0.25);
            c.actions << (backup ? doctor::action(QStringLiteral("cp:backup"), T(QT_TRANSLATE_NOOP("SpeedCheck", "Open Backup"))) : taskManager(false));
            out << c;
        }
    }

    // The processor: one app, or everyone at once
    const double busy = pt.cpu;
    const AppUse *hog = nullptr;
    for (const AppUse &u : apps)
        if (nameable(u) && (!hog || u.cpu > hog->cpu)) hog = &u;
    if (busy >= 85 || (hog && hog->cpu >= 50)) {
        Cause c;
        c.id = QStringLiteral("speed.cpu");
        c.tone = QStringLiteral("info");
        if (hog && hog->cpu >= 25) {
            c.title = T(QT_TRANSLATE_NOOP("SpeedCheck", "%1 keeps the processor busy")).arg(nameOf(*hog));
            c.text = T(QT_TRANSLATE_NOOP("SpeedCheck", "It used %1 of the processor while Doctor looked.")).arg(pct(hog->cpu));
        } else {
            c.title = T(QT_TRANSLATE_NOOP("SpeedCheck", "The processor is busy"));
            c.text = T(QT_TRANSLATE_NOOP("SpeedCheck", "Many programs share it; none stands out."));
        }
        c.share = b.cpuP.known ? qMax(5.0, b.cpuP.some10) : busy / 4;
        c.actions << taskManager(false);
        out << c;
    }

    // Heat: only when holding back can be read honestly
    if (throttling(a.heat, b.heat, busy)) {
        Cause c;
        c.id = QStringLiteral("speed.heat");
        c.tone = QStringLiteral("info");
        c.title = T(QT_TRANSLATE_NOOP("SpeedCheck", "The processor is hot and slows itself"));
        c.text = (b.heat.celsius > 0 ? heatWords(b.heat.celsius) + QStringLiteral(". ") : QString())
                 + T(QT_TRANSLATE_NOOP("SpeedCheck", "It is safe, but slower. A table or a stand lets the air through."));
        c.share = b.heat.speedShare >= 0 ? qMax(5.0, (1 - b.heat.speedShare) * 100) : 20;
        c.actions << doctor::action(QStringLiteral("do:speed:cool-tips"), T(QT_TRANSLATE_NOOP("SpeedCheck", "How to help it cool")));
        out << c;
    }

    // Battery saver that came on by itself (the person's own choice stays theirs)
    if (b.power.onBattery && b.power.mode == QLatin1String("power-saver") && b.power.why == QLatin1String("low")) {
        Cause c;
        c.id = QStringLiteral("speed.saver");
        c.tone = QStringLiteral("none");
        c.title = T(QT_TRANSLATE_NOOP("SpeedCheck", "Battery saver holds the processor back"));
        c.text = T(QT_TRANSLATE_NOOP("SpeedCheck", "It came on by itself at %1; the battery is at %2 now."))
                     .arg(pct(b.power.saverAt), pct(b.power.percent));
        c.share = 4;
        c.actions << doctor::action(QStringLiteral("do:speed:saver-off"), T(QT_TRANSLATE_NOOP("SpeedCheck", "Turn it off until charging")));
        out << c;
    }

    std::stable_sort(out.begin(), out.end(), [](const Cause &x, const Cause &y) { return x.share > y.share; });
    return out;
}

QString howMuch(const Cause &c, const QList<Cause> &all)
{
    double sum = 0;
    for (const Cause &o : all) sum += o.share;
    const double part = sum > 0 ? c.share / sum : 0;
    if (part >= 0.5 && c.share >= 10) return T(QT_TRANSLATE_NOOP("SpeedCheck", "Most of it"));
    if (c.share >= 5) return T(QT_TRANSLATE_NOOP("SpeedCheck", "Some of it"));
    return T(QT_TRANSLATE_NOOP("SpeedCheck", "A little"));
}

QVariantList findings(const Sample &a, const Sample &b, const QList<AppUse> &apps, const NameOf &nameOf, QVariantList *fine)
{
    static const QHash<QString, int> weights{{QStringLiteral("speed.memory"), 70}, {QStringLiteral("speed.cpu"), 45},
                                             {QStringLiteral("speed.disk"), 40}, {QStringLiteral("speed.heat"), 35},
                                             {QStringLiteral("speed.saver"), 15}};
    const QList<Cause> found = causes(a, b, apps, nameOf);
    QVariantList out;
    QSet<QString> ids;
    for (const Cause &c : found) {
        // The Results page knows warn and info; a cause that only explains a little is worth knowing
        const QString tone = c.tone == QLatin1String("warn") ? c.tone : QStringLiteral("info");
        QVariantList actions = c.actions;
        if (c.id == QLatin1String("speed.heat")) actions = {doctor::action(QStringLiteral("go:speed"), T(QT_TRANSLATE_NOOP("SpeedCheck", "How to help it cool")))};
        out << doctor::finding(c.id, c.id == QLatin1String("speed.heat") ? QStringLiteral("heat") : QStringLiteral("speed"), tone,
                               c.title, c.text, weights.value(c.id, 30), actions);
        ids << c.id;
    }
    // One app holding much of the memory, while memory is still fine: good to know
    const zirah::Memory &m = b.mem;
    const AppUse *top = nullptr;
    for (const AppUse &u : apps)
        if (nameable(u) && u.group.kind != QLatin1String("service") && u.group.kind != QLatin1String("process")) { top = &u; break; }
    if (!ids.contains(QStringLiteral("speed.memory")) && top && m.total > 0 && top->mem >= qMax<qint64>(1536 * kMB, m.total / 5)) {
        out << doctor::finding(QStringLiteral("speed.bigapp"), QStringLiteral("speed"), QStringLiteral("info"),
                               T(QT_TRANSLATE_NOOP("SpeedCheck", "%1 uses %2 of memory")).arg(nameOf(*top), mem(top->mem)),
                               T(QT_TRANSLATE_NOOP("SpeedCheck", "That’s the most of any app. Closing what you don’t use is your choice.")), 30,
                               {doctor::action(QStringLiteral("app:org.zirah.TaskManager"), T(QT_TRANSLATE_NOOP("SpeedCheck", "Show it in Task Manager")))});
    }
    if (fine) {
        const Point pt = pointBetween(a, b);
        if (!ids.contains(QStringLiteral("speed.memory")) && m.total > 0)
            *fine << doctor::fine(QStringLiteral("speed"), T(QT_TRANSLATE_NOOP("SpeedCheck", "Memory %1 used")).arg(pct(m.percent())));
        if (!ids.contains(QStringLiteral("speed.memory")) && m.swapTotal > 0)
            *fine << doctor::fine(QStringLiteral("speed"), T(QT_TRANSLATE_NOOP("SpeedCheck", "Swap is fine")));
        if (!ids.contains(QStringLiteral("speed.cpu")))
            *fine << doctor::fine(QStringLiteral("speed"), T(QT_TRANSLATE_NOOP("SpeedCheck", "The processor isn’t busy")));
        if (!ids.contains(QStringLiteral("speed.disk")) && pt.diskIsWait)
            *fine << doctor::fine(QStringLiteral("speed"), T(QT_TRANSLATE_NOOP("SpeedCheck", "No waiting for the disk")));
        if (!ids.contains(QStringLiteral("speed.heat")) && b.heat.celsius > 0)
            *fine << doctor::fine(QStringLiteral("heat"), T(QT_TRANSLATE_NOOP("SpeedCheck", "Not too hot (%1)")).arg(heatWords(b.heat.celsius)));
    }
    return out;
}
}
