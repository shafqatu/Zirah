// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Task Manager's readings, worked out from the kernel's and the services' own
// words. Kept apart from monitor.cpp so the tests (tests/tst_taskmanager.cpp)
// run the same code on made-up files. Nothing here needs the administrator:
// every file read is one anyone may read.
//
//   processor and memory of a service or an app: its cgroup (v2) cpu.stat,
//     memory.stat and memory.swap.current, which systemd keeps for each unit
//   swap of one program: VmSwap in /proc/<pid>/status
//   graphics of the person's own programs: their DRM files' fdinfo
//     (drm-engine-<name>: busy nanoseconds, the kernel's "DRM client usage stats")
//   the battery: /sys/class/power_supply (power_now, or current_now × voltage_now)
//   swap and compressed memory: /proc/swaps and /sys/block/zram*/mm_stat
//   network per app: org.zirah.Security1's Monitor("today"), Network Monitor's
//   what systemd says about a service: systemctl show (Result, NRestarts…)
#include <QByteArray>
#include <QCollator>
#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QtGlobal>

namespace tmd
{
// (Words are QCoreApplication::translate("Monitor", …) written out: lupdate finds no other way)

// ---- cgroup v2 files ----------------------------------------------------------

/** cpu.stat's usage_usec: the processor time of everything in the group, ever (µs); -1 when absent. */
inline qint64 cpuUsageUsec(const QByteArray &cpuStat)
{
    for (const QByteArray &line : cpuStat.split('\n'))
        if (line.startsWith("usage_usec ")) {
            bool ok = false;
            const qint64 v = line.mid(11).trimmed().toLongLong(&ok);
            return ok && v >= 0 ? v : -1;
        }
    return -1;
}

/** memory.stat: anon + shmem, what the group's programs hold themselves (files kept ready
 *  don't count), the same as RssAnon + RssShmem of each of its processes; -1 when absent. */
inline qint64 cgroupPrivateMemory(const QByteArray &memoryStat)
{
    qint64 anon = -1, shmem = 0;
    for (const QByteArray &line : memoryStat.split('\n')) {
        const int sp = line.indexOf(' ');
        if (sp <= 0) continue;
        const QByteArray name = line.left(sp);
        if (name == "anon") anon = line.mid(sp + 1).trimmed().toLongLong();
        else if (name == "shmem") shmem = line.mid(sp + 1).trimmed().toLongLong();
    }
    return anon < 0 ? -1 : anon + qMax<qint64>(0, shmem);
}

/** A file with one number in it (memory.swap.current, disksize); -1 when it isn't one ("max", empty). */
inline qint64 numberFile(const QByteArray &text)
{
    bool ok = false;
    const qint64 v = text.trimmed().toLongLong(&ok);
    return ok && v >= 0 ? v : -1;
}

// ---- /proc/<pid>/status ---------------------------------------------------------

struct Status
{
    uint uid = 0;
    qint64 mem = 0;     // RssAnon + RssShmem, bytes
    qint64 swap = 0;    // VmSwap, bytes
};
inline qint64 kbField(const QByteArray &line)
{
    return line.mid(line.indexOf(':') + 1).simplified().split(' ').value(0).toLongLong() * 1024;
}
inline Status procStatus(const QByteArray &status)
{
    Status s;
    for (const QByteArray &l : status.split('\n')) {
        if (l.startsWith("Uid:")) s.uid = l.mid(4).simplified().split(' ').value(0).toUInt();
        else if (l.startsWith("RssAnon:") || l.startsWith("RssShmem:")) s.mem += kbField(l);
        else if (l.startsWith("VmSwap:")) s.swap = kbField(l);
    }
    return s;
}

// ---- graphics: a DRM file's fdinfo -----------------------------------------------

struct DrmClient
{
    QString driver, pdev;
    qint64 id = -1;                       // drm-client-id: one per open of the device (dup()ed files share it)
    QHash<QString, qint64> engineNs;      // drm-engine-render: 123 ns
    QHash<QString, int> capacity;         // drm-engine-capacity-render: 2 (engines of that kind)
    bool valid() const { return id >= 0 && !engineNs.isEmpty(); }
    QString key() const { return pdev + u'/' + QString::number(id); }
};
inline DrmClient drmClient(const QByteArray &fdinfo)
{
    DrmClient c;
    for (const QByteArray &raw : fdinfo.split('\n')) {
        const int colon = raw.indexOf(':');
        if (colon <= 0 || !raw.startsWith("drm-")) continue;
        const QByteArray name = raw.left(colon), value = raw.mid(colon + 1).trimmed();
        if (name == "drm-driver") c.driver = QString::fromLatin1(value);
        else if (name == "drm-pdev") c.pdev = QString::fromLatin1(value);
        else if (name == "drm-client-id") c.id = value.toLongLong();
        else if (name.startsWith("drm-engine-capacity-")) c.capacity.insert(QString::fromLatin1(name.mid(20)), qMax(1, value.toInt()));
        else if (name.startsWith("drm-engine-") && value.endsWith(" ns"))
            c.engineNs.insert(QString::fromLatin1(name.mid(11)), value.chopped(3).trimmed().toLongLong());
    }
    return c;
}
/** How busy a client kept the graphics chip between two readings: its busiest engine's
 *  share of the time (0…1), as intel_gpu_top and nvtop count it. */
inline double drmBusy(const DrmClient &before, const DrmClient &now, qint64 wallNs)
{
    if (wallNs <= 0) return 0;
    double most = 0;
    for (auto it = now.engineNs.constBegin(); it != now.engineNs.constEnd(); ++it) {
        const qint64 was = before.engineNs.value(it.key(), -1);
        if (was < 0 || it.value() < was) continue;
        const int n = now.capacity.value(it.key(), 1);
        most = qMax(most, double(it.value() - was) / double(wallNs) / n);
    }
    return qBound(0.0, most, 1.0);
}
/** The client's graphics time so far, its busiest engine's (seconds). */
inline double drmSeconds(const DrmClient &c)
{
    double most = 0;
    for (auto it = c.engineNs.constBegin(); it != c.engineNs.constEnd(); ++it)
        most = qMax(most, double(it.value()) / 1e9 / c.capacity.value(it.key(), 1));
    return most;
}

// ---- the battery -------------------------------------------------------------------

struct Battery
{
    bool present = false;
    QString status;         // Discharging, Charging, Full, Not charging
    int percent = -1;
    double watts = -1;      // what it gives (or takes) now; -1: it doesn't say
    double energyWh = -1, fullWh = -1;
    bool discharging() const { return status == QLatin1String("Discharging"); }
    /** Hours left at this rate, -1 when it can't be told. */
    double hoursLeft() const { return discharging() && watts > 0.5 && energyWh > 0 ? energyWh / watts : -1; }
};
/** One battery's folder in /sys/class/power_supply, given as its files' contents (name → text). */
inline Battery battery(const QHash<QString, QByteArray> &files)
{
    Battery b;
    const auto num = [&files](const char *name, bool *ok) {
        const QByteArray v = files.value(QString::fromLatin1(name)).trimmed();
        return v.toDouble(ok);
    };
    if (files.value(QStringLiteral("type")).trimmed() != "Battery") return b;
    if (files.value(QStringLiteral("present")).trimmed() == "0") return b;
    if (files.value(QStringLiteral("scope")).trimmed() == "Device") return b;   // a mouse's, the headphones'
    b.present = true;
    b.status = QString::fromLatin1(files.value(QStringLiteral("status")).trimmed());
    bool ok = false;
    const double cap = num("capacity", &ok);
    if (ok) b.percent = qBound(0, int(cap), 100);
    // µW, or µA × µV; µWh, or µAh × µV
    bool okP = false, okI = false, okV = false;
    const double pw = num("power_now", &okP), cur = num("current_now", &okI), volt = num("voltage_now", &okV);
    if (okP) b.watts = qAbs(pw) / 1e6;
    else if (okI && okV) b.watts = qAbs(cur) * volt / 1e12;
    bool okE = false, okF = false;
    const double e = num("energy_now", &okE), f = num("energy_full", &okF);
    if (okE) b.energyWh = e / 1e6;
    if (okF) b.fullWh = f / 1e6;
    if (!okE && okV) {
        bool okC = false, okCF = false;
        const double ch = num("charge_now", &okC), chf = num("charge_full", &okCF);
        if (okC) b.energyWh = ch * volt / 1e12;
        if (okCF) b.fullWh = chf * volt / 1e12;
    }
    if (b.percent < 0 && b.energyWh >= 0 && b.fullWh > 0) b.percent = qBound(0, qRound(100 * b.energyWh / b.fullWh), 100);
    if (b.watts > 500) b.watts = -1;   // not a laptop's: a misreading
    return b;
}
/** A folder's files as battery() reads them. */
inline QHash<QString, QByteArray> powerFiles(const QString &dir)
{
    QHash<QString, QByteArray> out;
    for (const char *n : {"type", "present", "scope", "status", "capacity", "power_now", "current_now", "voltage_now",
                          "energy_now", "energy_full", "charge_now", "charge_full", "online"}) {
        QFile f(dir + u'/' + QLatin1String(n));
        if (f.open(QIODevice::ReadOnly)) out.insert(QString::fromLatin1(n), f.read(64));
    }
    return out;
}

// ---- swap and compressed memory -----------------------------------------------------

struct SwapArea
{
    QString name, type;     // /var/swap/swapfile file, /dev/zram0 partition
    qint64 size = 0, used = 0;
    bool zram() const { return name.startsWith(QLatin1String("/dev/zram")); }
};
inline QList<SwapArea> swapAreas(const QByteArray &procSwaps)
{
    QList<SwapArea> out;
    const QList<QByteArray> lines = procSwaps.split('\n');
    for (int i = 1; i < lines.size(); ++i) {
        const QList<QByteArray> f = lines.at(i).simplified().split(' ');
        if (f.size() < 4) continue;
        SwapArea a;
        // (spaces in a name are written \040)
        a.name = QString::fromUtf8(f.at(0)).replace(QLatin1String("\\040"), QLatin1String(" "));
        a.type = QString::fromLatin1(f.at(1));
        a.size = f.at(2).toLongLong() * 1024;
        a.used = f.at(3).toLongLong() * 1024;
        out << a;
    }
    return out;
}

struct Zram
{
    qint64 size = 0;         // what it may hold (disksize)
    qint64 stored = 0;       // what's in it, as programs had it (orig_data_size)
    qint64 used = 0;         // the memory that takes, compressed (mem_used_total)
    bool valid() const { return size > 0; }
};
/** /sys/block/zramN/mm_stat: orig_data_size compr_data_size mem_used_total … */
inline Zram zram(const QByteArray &mmStat, const QByteArray &disksize)
{
    Zram z;
    const QList<QByteArray> f = mmStat.simplified().split(' ');
    z.size = qMax<qint64>(0, numberFile(disksize));
    if (f.size() >= 3) {
        z.stored = f.at(0).toLongLong();
        z.used = f.at(2).toLongLong();
    }
    return z;
}

// ---- network per app: the security service's view ----------------------------------

struct NetApp
{
    QString key, name, kind;
    double down = 0, up = 0;      // bytes a second, now
    qint64 bytes = 0;             // today
    double rate() const { return down + up; }
};
/** org.zirah.Security1.Monitor("today"): app key → what it moves. */
inline QHash<QString, NetApp> netApps(const QByteArray &json, bool *ok = nullptr)
{
    QHash<QString, NetApp> out;
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    if (ok) *ok = doc.isObject() && doc.object().value(QLatin1String("apps")).isArray();
    for (const QJsonValue &v : doc.object().value(QLatin1String("apps")).toArray()) {
        const QJsonObject a = v.toObject();
        NetApp n;
        n.key = a.value(QLatin1String("key")).toString();
        if (n.key.isEmpty()) continue;
        n.name = a.value(QLatin1String("name")).toString();
        n.kind = a.value(QLatin1String("kind")).toString();
        n.down = qMax(0.0, a.value(QLatin1String("down")).toDouble());
        n.up = qMax(0.0, a.value(QLatin1String("up")).toDouble());
        n.bytes = qMax<qint64>(0, qint64(a.value(QLatin1String("bytes")).toDouble()));
        // The same app of several people's (the system's is one): add them up
        NetApp &m = out[n.key];
        if (m.key.isEmpty()) m = n;
        else { m.down += n.down; m.up += n.up; m.bytes += n.bytes; }
    }
    return out;
}
/** Which of Task Manager's rows a security-service app may be, best first:
 *  "app:<desktop id>", "windows:<id>", "box:<name>", "exe:<path>" (the row with a
 *  program of that file), "interp:<path>" (the row with that interpreter running: a
 *  script, a module or typed commands, see sameInterpreter), "comm:<name>" (one of
 *  the system's, by its name), or "system": all of the system's services, counted
 *  together. Empty: none. */
inline QStringList netTargets(const QString &key)
{
    if (key == QLatin1String("system")) return {key};
    if (key == QLatin1String("system:tailscale")) return {QStringLiteral("comm:tailscaled")};
    if (key == QLatin1String("system:rosenpass")) return {QStringLiteral("comm:rosenpass")};
    if (key.startsWith(QLatin1String("app:")) || key.startsWith(QLatin1String("flatpak:")))
        return {QStringLiteral("app:") + key.section(u':', 1)};
    if (key.startsWith(QLatin1String("site:"))) return {QStringLiteral("app:org.zirah.Site.") + key.mid(5)};
    if (key.startsWith(QLatin1String("windows:"))) return {key};
    if (key.startsWith(QLatin1String("container:"))) return {QStringLiteral("box:") + key.mid(10)};
    if (key == QLatin1String("zirah:clouds"))
        return {QStringLiteral("exe:/usr/libexec/zirah-clouds"), QStringLiteral("exe:/usr/libexec/zirah/zirah-rclone")};
    if (key.startsWith(QLatin1String("exe:")) || key.startsWith(QLatin1String("tool:")))
        return {QStringLiteral("exe:") + key.section(u':', 1).section(u'|', 0, 0)};
    // script:<interpreter>|<script file>, |-m <module> or |typed (src/securityd/identity.cpp)
    if (key.startsWith(QLatin1String("script:")) && key.contains(u'|'))
        return {QStringLiteral("interp:") + key.section(u':', 1).section(u'|', 0, 0)};
    return {};
}
/** A program's file is the security service's interpreter: the system's are named by their
 *  family ("/usr/bin/python3" for /usr/bin/python3.13), the person's own by their file. */
inline bool sameInterpreter(const QString &exe, const QString &interp)
{
    if (interp.isEmpty() || !exe.startsWith(interp)) return false;
    if (exe.size() == interp.size()) return true;
    const QChar next = exe.at(interp.size());
    return next == u'.' || next.isDigit();
}

// ---- where a process belongs: its systemd unit -------------------------------------

/** What a process's cgroup says it belongs to. path: the unit's own cgroup (below
 *  /sys/fs/cgroup), whose counters hold all of the unit's programs; unit: its name.
 *    system   a system service (system.slice/…, or init.scope: systemd itself)
 *    app      an app the person opened (app-zirah-<desktop id>-<n>.scope or .service)
 *    user     one of the person's own services (user@<uid>.service/…/<unit>)
 *    session  the desktop's sign-in session (session-<n>.scope: compositor, shell)
 *    box      a Lockers box: podman's libpod-<container id>.scope (and its conmon-)
 *    boxnet   what Podman keeps running for a box on this side (pasta, its network):
 *             zirah-locker-<name>-<time>.scope, where zirah-locker-start started it
 *    other    anything else (path then empty) */
struct Place
{
    QString kind, path, unit;
    uint uid = 0;            // user@<uid>.service, user-<uid>.slice: whose it is
    QString box;             // a box's container id (boxnet: its name, or its id)
};
inline Place placeOf(const QString &cgroup)
{
    Place p;
    p.kind = QStringLiteral("other");
    const QStringList parts = cgroup.split(u'/', Qt::SkipEmptyParts);
    const auto isUnit = [](const QString &c) {
        return c.endsWith(QLatin1String(".service")) || c.endsWith(QLatin1String(".scope"));
    };
    int i = 0;
    for (; i < parts.size(); ++i) {
        const QString &c = parts.at(i);
        if (c.startsWith(QLatin1String("user-")) && c.endsWith(QLatin1String(".slice"))) p.uid = c.mid(5).chopped(6).toUInt();
        if (isUnit(c)) break;
    }
    if (i >= parts.size()) return p;
    bool inUser = false;
    if (parts.at(i).startsWith(QLatin1String("user@")) && parts.at(i).endsWith(QLatin1String(".service"))) {
        // the person's own service manager: what runs in it has a unit of its own
        p.uid = parts.at(i).mid(5).chopped(8).toUInt();
        int j = i + 1;
        while (j < parts.size() && !isUnit(parts.at(j))) ++j;
        if (j >= parts.size()) return p;
        i = j;
        inUser = true;
    }
    p.unit = parts.at(i);
    p.path = u'/' + parts.mid(0, i + 1).join(u'/');
    static const QRegularExpression box(QStringLiteral("^libpod-(?:conmon-)?([0-9a-f]{64})\\.scope$"));
    static const QRegularExpression boxNet(QStringLiteral("^zirah-locker-([A-Za-z0-9][A-Za-z0-9_.-]*)-\\d+\\.scope$"));
    if (const auto m = box.match(p.unit); m.hasMatch()) {
        p.kind = QStringLiteral("box");
        p.box = m.captured(1);
    } else if (const auto n = boxNet.match(p.unit); n.hasMatch() && inUser) {
        p.kind = QStringLiteral("boxnet");
        p.box = n.captured(1);
    } else if (p.unit.startsWith(QLatin1String("app-")) && inUser) {
        p.kind = QStringLiteral("app");
    } else if (inUser) {
        p.kind = QStringLiteral("user");
    } else if (p.unit.startsWith(QLatin1String("session-")) && p.unit.endsWith(QLatin1String(".scope"))) {
        p.kind = QStringLiteral("session");
    } else if (parts.first() == QLatin1String("system.slice") || (parts.size() == 1 && p.unit == QLatin1String("init.scope"))) {
        p.kind = QStringLiteral("system");
    } else {
        p.kind = QStringLiteral("other");
    }
    return p;
}

/** An app's desktop id from its unit, "" when none:
 *    app-zirah-<id>-<6 digits>.scope   Zirah's launcher (shell/apps.cpp, common/opener.cpp)
 *    app-zirah-autostart-<id>-<n>      started at sign-in from an autostart file (*autostart)
 *    app[-<launcher>]-<id>-<random>.scope, app[-<launcher>]-<id>@<random>.service  the freedesktop way */
inline QString appIdOf(const QString &unit, bool *autostart = nullptr)
{
    if (autostart) *autostart = false;
    if (!unit.startsWith(QLatin1String("app-"))) return {};
    QString u = unit;
    if (u.endsWith(QLatin1String(".service"))) u.chop(8);
    else if (u.endsWith(QLatin1String(".scope"))) u.chop(6);
    else return {};
    static const QRegularExpression trailingNumber(QStringLiteral("-\\d+$"));
    if (u.startsWith(QLatin1String("app-zirah-"))) {
        u = u.mid(10).remove(trailingNumber);
        if (u.startsWith(QLatin1String("autostart-"))) {
            if (autostart) *autostart = true;
            u.remove(0, 10);
        }
        return u;
    }
    u = u.mid(4);
    const qsizetype at = u.indexOf(u'@');
    if (at >= 0) u = u.left(at);
    else {
        static const QRegularExpression trailingRandom(QStringLiteral("-[0-9a-fA-F]+$"));
        u.remove(trailingRandom);
    }
    // A launcher's name has no dots; an app's id has them ("flatpak-org.gnome.Maps")
    const qsizetype dash = u.indexOf(u'-');
    if (dash > 0 && !u.left(dash).contains(u'.') && u.mid(dash + 1).contains(u'.')) u = u.mid(dash + 1);
    static const QRegularExpression esc(QStringLiteral("\\\\x([0-9a-fA-F]{2})"));
    QRegularExpressionMatch m;
    qsizetype from = 0;
    while ((m = esc.match(u, from)).hasMatch()) {
        u.replace(m.capturedStart(), m.capturedLength(), QChar(m.captured(1).toInt(nullptr, 16)));
        from = m.capturedStart() + 1;
    }
    return u;
}

/** podman's containers.json: container id → its name (a Lockers box is named after it). */
inline QHash<QString, QString> boxNames(const QByteArray &containersJson)
{
    QHash<QString, QString> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(containersJson).array()) {
        const QJsonObject o = v.toObject();
        const QString id = o.value(QLatin1String("id")).toString();
        const QString name = o.value(QLatin1String("names")).toArray().first().toString();
        if (id.size() == 64 && !name.isEmpty()) out.insert(id, name);
    }
    return out;
}

/** The app a program in a Lockers box was opened as. `zirah-box run` puts ZIRAH_BOX_APP in
 *  the environment of what it starts in the box: the name the desktop gave the app's
 *  service, which is its desktop id (autostart-<id> for one started at sign-in). Only an app
 *  of that same box counts, zirah-box-<box>-<app> as Lockers names them, so a program in one
 *  box can't pass for another app; "" for anything else. *autostart: started at sign-in. */
inline QString boxAppOf(const QString &told, const QString &box, bool *autostart = nullptr)
{
    if (autostart) *autostart = false;
    static const QRegularExpression valid(QStringLiteral("^[A-Za-z0-9_.-]{1,255}$"));
    if (box.isEmpty() || !valid.match(told).hasMatch()) return {};
    QString id = told;
    const bool atStart = id.startsWith(QLatin1String("autostart-"));
    if (atStart) id.remove(0, 10);
    // (the desktop's launcher writes every other character of a name as "-")
    static const QRegularExpression other(QStringLiteral("[^A-Za-z0-9_.-]"));
    QString prefix = QStringLiteral("zirah-box-") + box + u'-';
    prefix.replace(other, QStringLiteral("-"));
    if (!id.startsWith(prefix) || id.size() == prefix.size()) return {};
    if (autostart) *autostart = atStart;
    return id;
}

/** What one cgroup holds (memory.stat's anon + shmem, or memory.swap.current) shared out
 *  among the rows whose programs are in it: a Lockers box, first, and the apps opened from
 *  it. Each gets its part by what its own programs hold (RssAnon + RssShmem, or VmSwap), and
 *  the parts add up to the cgroup's count, as the computer's In use has it: pages that two
 *  programs map (Chromium's shared memory, what a zygote's children keep in common) count
 *  once, and what no program maps (files in the box's /dev/shm, graphics buffers) is shared
 *  out too. With nothing to go by, all of it is the first one's; without the cgroup's count
 *  (-1), each keeps what its programs hold. */
inline QList<qint64> shareOut(qint64 total, const QList<qint64> &held)
{
    if (total < 0) return held;
    QList<qint64> parts(held.size(), 0);
    if (held.isEmpty()) return parts;
    double sum = 0;
    for (qint64 h : held) sum += double(qMax<qint64>(0, h));
    if (sum <= 0) {
        parts[0] = total;
        return parts;
    }
    qint64 given = 0;
    for (int i = 1; i < held.size(); ++i) {
        parts[i] = qint64(double(total) * double(qMax<qint64>(0, held.at(i))) / sum);
        given += parts.at(i);
    }
    parts[0] = qMax<qint64>(0, total - given);   // (and what rounding left over)
    return parts;
}

// ---- what systemd says about a service ---------------------------------------------

/** `systemctl show -p … UNIT…`: one block of Name=value lines per unit, blank lines between. */
inline QList<QHash<QString, QString>> showBlocks(const QByteArray &out)
{
    QList<QHash<QString, QString>> blocks;
    QHash<QString, QString> cur;
    for (const QByteArray &line : out.split('\n')) {
        if (line.trimmed().isEmpty()) {
            if (!cur.isEmpty()) blocks << cur;
            cur.clear();
            continue;
        }
        const int eq = line.indexOf('=');
        if (eq > 0) cur.insert(QString::fromUtf8(line.left(eq)), QString::fromUtf8(line.mid(eq + 1)));
    }
    if (!cur.isEmpty()) blocks << cur;
    return blocks;
}

/** Started with the computer (user: with the person's session) by a target that is reached at
 *  every start: systemctl show's WantedBy/RequiredBy/UpheldBy. Sealed Zirah ships its services'
 *  .wants links in /usr, so systemd calls them "disabled" while they start every time. */
inline bool startsWithTarget(const QHash<QString, QString> &unit, bool user)
{
    static const QSet<QString> system{"sysinit.target", "basic.target", "multi-user.target", "graphical.target", "default.target",
                                      "network.target", "local-fs.target", "boot-complete.target"};
    static const QSet<QString> session{"default.target", "basic.target", "graphical-session.target", "graphical-session-pre.target"};
    for (const char *key : {"WantedBy", "RequiredBy", "UpheldBy"}) {
        const QStringList by = unit.value(QLatin1String(key)).split(u' ', Qt::SkipEmptyParts);
        for (const QString &b : by)
            if ((user ? session : system).contains(b)) return true;
    }
    return false;
}

/** Walled off from the network: its own empty network, or every address denied but this computer's own. */
inline bool walledOff(const QHash<QString, QString> &unit)
{
    if (unit.value(QStringLiteral("PrivateNetwork")) == QLatin1String("yes")) return true;
    const QStringList deny = unit.value(QStringLiteral("IPAddressDeny")).split(u' ', Qt::SkipEmptyParts);
    const bool all = deny.contains(QLatin1String("any"))
                     || (deny.contains(QLatin1String("0.0.0.0/0")) && deny.contains(QLatin1String("::/0")));
    if (!all) return false;
    for (const QString &a : unit.value(QStringLiteral("IPAddressAllow")).split(u' ', Qt::SkipEmptyParts))
        if (!a.startsWith(QLatin1String("127.")) && a != QLatin1String("::1/128") && a != QLatin1String("localhost")
            && a != QLatin1String("link-local") && !a.startsWith(QLatin1String("fe80:")) && !a.startsWith(QLatin1String("169.254.")))
            return false;
    return true;
}

/** A time systemctl shows: "@1767081123" (--timestamp=unix) or "Wed 2026-12-30 14:22:00 PKT";
 *  seconds since 1970, 0 when none. */
inline qint64 systemdTime(const QString &text)
{
    if (text.startsWith(u'@')) return text.mid(1).toLongLong();
    const QStringList f = text.split(u' ', Qt::SkipEmptyParts);
    if (f.size() < 3) return 0;
    const QDateTime t = QDateTime::fromString(f.at(1) + u' ' + f.at(2), QStringLiteral("yyyy-MM-dd HH:mm:ss"));
    return t.isValid() ? t.toSecsSinceEpoch() : 0;
}
/** A µs property ("5000000", "10s", "1min 30s", "infinity") as seconds; -1 when not a number. */
inline double systemdSpan(const QString &text)
{
    bool ok = false;
    const qint64 us = text.toLongLong(&ok);
    if (ok) return us / 1e6;
    static const QList<QPair<QString, double>> units{{QStringLiteral("min"), 60}, {QStringLiteral("ms"), 0.001}, {QStringLiteral("us"), 1e-6},
                                                     {QStringLiteral("s"), 1}, {QStringLiteral("h"), 3600}};
    double total = 0;
    bool any = false;
    for (const QString &part : text.split(u' ', Qt::SkipEmptyParts)) {
        for (const auto &u : units)
            if (part.endsWith(u.first)) {
                bool good = false;
                const double v = part.chopped(u.first.size()).toDouble(&good);
                if (good) { total += v * u.second; any = true; }
                break;
            }
    }
    return any ? total : -1;
}

/** The tries of a service that failed, from the journal (journalctl -o json, newest last):
 *  each time its program ended with an error, and when. */
struct Try
{
    qint64 atMs = 0;
    bool ok = false;
};
// The journal's message ids (systemd's sd-messages.h)
inline constexpr const char kUnitProcessExit[] = "98e322203f7a4ed290d09fe03c09fe15";      // its program ended
inline constexpr const char kUnitFailureResult[] = "d9b373ed55a64feb8242e02dbe79a49c";    // it failed, and why
inline constexpr const char kUnitRestartScheduled[] = "5eb03494b6584870a536b337290809b3"; // to be started again
inline constexpr const char kUnitFailed[] = "be02cf6855d2428ba40df7e9d022f03d";           // its start failed
/** The last run of tries: what ended within ten minutes of the one after it, at most 12. */
inline QList<Try> tries(const QByteArray &journalJson)
{
    QList<Try> all;
    qint64 lastExit = -1;
    for (const QByteArray &line : journalJson.split('\n')) {
        const QJsonObject o = QJsonDocument::fromJson(line).object();
        const QString id = o.value(QLatin1String("MESSAGE_ID")).toString();
        const qint64 at = o.value(QLatin1String("__REALTIME_TIMESTAMP")).toString().toLongLong() / 1000;
        if (at <= 0) continue;
        if (id == QLatin1String(kUnitProcessExit)) {
            Try t;
            t.atMs = at;
            t.ok = o.value(QLatin1String("EXIT_CODE")).toString() == QLatin1String("exited") && o.value(QLatin1String("EXIT_STATUS")).toString() == QLatin1String("0");
            all << t;
            lastExit = at;
        } else if (id == QLatin1String(kUnitFailureResult) && (lastExit < 0 || at - lastExit > 2000)) {
            // failed with no program of its own ending (a timeout, a missing file)
            Try t;
            t.atMs = at;
            all << t;
            lastExit = at;
        }
    }
    QList<Try> run;
    for (int i = all.size() - 1; i >= 0; --i) {
        if (!run.isEmpty() && run.first().atMs - all.at(i).atMs > 10 * 60 * 1000) break;
        run.prepend(all.at(i));
        if (run.size() >= 12) break;
    }
    return run;
}

/** Why a service failed, in plain words, from what systemd keeps about it: a line for
 *  the list and the side panel's longer words. n: how many times it was tried. */
struct Failure
{
    QString line, words;
};
inline Failure failure(const QHash<QString, QString> &unit, int n)
{
    const QString result = unit.value(QStringLiteral("Result"));
    const QString code = unit.value(QStringLiteral("ExecMainStatus"));
    Failure f;
    if (result == QLatin1String("start-limit-hit") && n > 1) {
        f.line = QCoreApplication::translate("Monitor", "Stopped with an error %n times in a row, so it isn’t started again.", nullptr, n);
        f.words = QCoreApplication::translate("Monitor", "It stopped with an error each time it started: %n times in a row. After that it isn’t started again, so it doesn’t keep the computer busy.", nullptr, n);
    } else if (result == QLatin1String("start-limit-hit")) {
        f.line = QCoreApplication::translate("Monitor", "Stopped with an error too often, so it isn’t started again.");
        f.words = QCoreApplication::translate("Monitor", "It stopped with an error each time it started. After that it isn’t started again, so it doesn’t keep the computer busy.");
    } else if (result == QLatin1String("exit-code") && !code.isEmpty() && code != QLatin1String("0")) {
        f.line = QCoreApplication::translate("Monitor", "Stopped with an error (code %1).").arg(code.left(8));
        f.words = QCoreApplication::translate("Monitor", "Its program stopped with an error (code %1), and it wasn’t started again.").arg(code.left(8));
    } else if (result == QLatin1String("exit-code")) {
        f.line = QCoreApplication::translate("Monitor", "Stopped with an error.");
        f.words = QCoreApplication::translate("Monitor", "Its program stopped with an error, and it wasn’t started again.");
    } else if (result == QLatin1String("signal") || result == QLatin1String("core-dump")) {
        f.line = QCoreApplication::translate("Monitor", "It crashed.");
        f.words = QCoreApplication::translate("Monitor", "Its program stopped suddenly: it crashed.");
    } else if (result == QLatin1String("timeout")) {
        f.line = QCoreApplication::translate("Monitor", "Took too long to start or stop.");
        f.words = QCoreApplication::translate("Monitor", "It took too long to start or to stop, so it was ended.");
    } else if (result == QLatin1String("oom-kill")) {
        f.line = QCoreApplication::translate("Monitor", "Ran out of memory.");
        f.words = QCoreApplication::translate("Monitor", "It used more memory than it may, so the system ended it to keep the computer going.");
    } else if (result == QLatin1String("watchdog")) {
        f.line = QCoreApplication::translate("Monitor", "Stopped answering.");
        f.words = QCoreApplication::translate("Monitor", "It stopped answering, so it was ended.");
    } else if (result == QLatin1String("resources")) {
        f.line = QCoreApplication::translate("Monitor", "Couldn’t start.");
        f.words = QCoreApplication::translate("Monitor", "It couldn’t start: something it needs isn’t there.");
    } else {
        f.line = QCoreApplication::translate("Monitor", "It stopped working.");
        f.words = f.line;
    }
    return f;
}

// ---- how busy, in words and heat ----------------------------------------------------

/** Power per moment, an estimate in no unit: processor % (of the whole processor),
 *  graphics % and network MB/s, as the design weighs them. */
inline double powerPoints(double cpuPercent, double gpuPercent, double netBytesPerSecond)
{
    return qMax(0.0, cpuPercent) + 0.6 * qMax(0.0, gpuPercent) + 1.5 * qMax(0.0, netBytesPerSecond) / 1e6;
}
/** 0 Very low … 4 Very high */
inline int powerLevel(double points)
{
    return points < 1 ? 0 : points < 3 ? 1 : points < 7 ? 2 : points < 14 ? 3 : 4;
}
/** The power cell's tint (0 clear … 3 red) and its bar's lit steps (1–4), as the design draws them */
inline int powerHeat(double points) { return points < 3 ? 0 : points < 7 ? 1 : points < 14 ? 2 : 3; }
inline int powerBars(double points) { return qMin(4, powerLevel(points) + 1); }
inline QString powerWord(int level)
{
    switch (level) {
    case 0: return QCoreApplication::translate("Monitor", "Very low", "power");
    case 1: return QCoreApplication::translate("Monitor", "Low", "power");
    case 2: return QCoreApplication::translate("Monitor", "Moderate", "power");
    case 3: return QCoreApplication::translate("Monitor", "High", "power");
    default: return QCoreApplication::translate("Monitor", "Very high", "power");
    }
}
/** How hot a cell is (0 clear, 1 and 2 amber, 3 red) against three steps. */
inline int heat(double v, double a, double b, double c)
{
    return v < a ? 0 : v < b ? 1 : v < c ? 2 : 3;
}
/** Names in the order people expect, whatever the locale's own collation (a session
    in C.UTF-8 put "Zirah Search" before "Zirah calendars"): case left aside, "Box 2"
    before "Box 10". */
inline QCollator nameOrder()
{
    // the C locale's order is Qt's own, character by character (no numbers): English's then
    QCollator c(QLocale().language() == QLocale::C ? QLocale(QLocale::English) : QLocale());
    c.setCaseSensitivity(Qt::CaseInsensitive);
    c.setNumericMode(true);
    return c;
}
/** Processor %, of the whole processor: red at one whole core of this computer's. */
inline int cpuHeat(double percent, int cores)
{
    const double core = 100.0 / qMax(1, cores);
    return heat(percent, 0.12 * core, 0.4 * core, core);
}
/** Memory: red at 15% of the computer's memory (2.4 GB of 16). */
inline int memHeat(qint64 bytes, qint64 total)
{
    if (total <= 0) return 0;
    const double share = double(bytes) / double(total);
    return heat(share, 0.02, 0.06, 0.15);
}
inline int netHeat(double bytesPerSecond) { return heat(bytesPerSecond, 20e3, 200e3, 2e6); }
inline int gpuHeat(double percent) { return heat(percent, 3, 10, 25); }
/** Busiest first: the largest of a row's processor, network and graphics, each against its red. */
inline double busyness(double cpuPercent, int cores, double netBytesPerSecond, double gpuPercent)
{
    const double core = 100.0 / qMax(1, cores);
    return qMax(qMax(cpuPercent / core, netBytesPerSecond / 2e6), qMax(0.0, gpuPercent) / 25.0);
}

// ---- numbers as people read them -------------------------------------------------------

inline QString percent(double v)
{
    if (v <= 0) return QStringLiteral("0%");
    if (v < 0.1) return QStringLiteral("<") + QLocale().toString(0.1, 'f', 1) + u'%';
    return QLocale().toString(v, 'f', v < 10 ? 1 : 0) + u'%';
}
inline QString gpuPercent(double v)
{
    if (v < 0) return QStringLiteral("—");
    if (v == 0) return QStringLiteral("0%");
    if (v < 1) return QStringLiteral("<1%");
    return QLocale().toString(qRound(v)) + u'%';
}
/** kB/s and MB/s, as Network Monitor writes them (1000s) */
constexpr double kNetSome = 500;   // bytes a second: below it, the network is "0" (and nobody is busiest)
inline QString rate(double bytesPerSecond)
{
    if (bytesPerSecond < kNetSome) return QStringLiteral("0");
    if (bytesPerSecond < 1e6) return QLocale().toString(qMax(1.0, bytesPerSecond / 1e3), 'f', 0) + QStringLiteral(" kB/s");
    return QLocale().toString(bytesPerSecond / 1e6, 'f', 1) + QStringLiteral(" MB/s");
}
/** A day's or a while's bytes: "9 MB", "1.9 GB" (1000s, as Network Monitor) */
inline QString amount(qint64 bytes)
{
    if (bytes < 1e6) return bytes < 1000 ? QStringLiteral("0 MB") : QStringLiteral("<1 MB");
    if (bytes < 1e9) return QLocale().toString(qRound64(bytes / 1e6)) + QStringLiteral(" MB");
    return QLocale().toString(bytes / 1e9, 'f', bytes < 1e10 ? 1 : 0) + QStringLiteral(" GB");
}
/** Processor time, or how long: "41 min", "1 h 12 min", "40 s", "2 d 3 h" */
inline QString cpuTime(double seconds)
{
    if (seconds < 60) return QCoreApplication::translate("Monitor", "%1 s").arg(qMax(0, qRound(seconds)));
    const int m = qRound(seconds / 60);
    if (m < 60) return QCoreApplication::translate("Monitor", "%1 min").arg(m);
    if (m < 48 * 60) return QCoreApplication::translate("Monitor", "%1 h %2 min").arg(m / 60).arg(m % 60);
    return QCoreApplication::translate("Monitor", "%1 d %2 h").arg(m / 1440).arg((m / 60) % 24);
}
/** A share in words: "about 30%", "under 1%" */
inline QString aboutShare(double share)
{
    if (share <= 0) return QCoreApplication::translate("Monitor", "none", "share");
    if (share < 0.01) return QCoreApplication::translate("Monitor", "under 1%");
    return QCoreApplication::translate("Monitor", "about %1%").arg(qRound(share * 100));
}

// ---- the totals noted when the cable came out (zirah-unplugged.service) -------------

/** /run/zirah-unplugged/state.json, written by zirah-unplugged when the charger goes or
 *  comes (unplugged.cpp): the processor time of every cgroup then, and the battery's. */
struct Snapshot
{
    qint64 at = 0;                 // seconds since 1970
    int percent = -1;
    double energyWh = -1;
    QHash<QString, qint64> usage;  // cgroup path (below /sys/fs/cgroup) → cpu.stat usage_usec
    bool valid() const { return at > 0; }
};
struct Unplugged
{
    bool known = false;            // the file was there, from this start
    bool onBattery = false;        // what it found the last time it ran
    Snapshot out, in;              // the cable came out; and came back (in.valid() only after)
};
inline Snapshot snapshot(const QJsonObject &o)
{
    Snapshot s;
    s.at = qint64(o.value(QLatin1String("at")).toDouble());
    s.percent = o.value(QLatin1String("percent")).toInt(-1);
    s.energyWh = o.value(QLatin1String("energyWh")).toDouble(-1);
    const QJsonObject usage = o.value(QLatin1String("usage")).toObject();
    for (auto it = usage.constBegin(); it != usage.constEnd(); ++it) s.usage.insert(it.key(), qint64(it.value().toDouble()));
    return s;
}
/** bootId: this start's (/proc/sys/kernel/random/boot_id); a file from an earlier start says nothing. */
inline Unplugged unplugged(const QByteArray &json, const QString &bootId)
{
    Unplugged u;
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    if (o.value(QLatin1String("v")).toInt() != 1 || o.value(QLatin1String("boot")).toString() != bootId) return u;
    u.out = snapshot(o.value(QLatin1String("unplugged")).toObject());
    if (!u.out.valid()) return u;
    u.known = true;
    u.onBattery = o.value(QLatin1String("onBattery")).toBool();
    if (!u.onBattery) u.in = snapshot(o.value(QLatin1String("pluggedIn")).toObject());
    return u;
}
/** A cgroup's processor time between two snapshots (µs); its whole time when it came after. */
inline qint64 usageBetween(const QString &path, qint64 now, const Snapshot &from)
{
    const qint64 then = from.usage.value(path, -1);
    if (then < 0 || now < then) return qMax<qint64>(0, now);   // made after, or started again since
    return now - then;
}
}
