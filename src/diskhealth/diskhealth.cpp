// zirah-disk-health: Zirah's disk watcher (zirah-disk-health.timer runs it
// every 10 minutes, as root). udisks2, already in Zirah, reads the disks'
// own health: SATA disks' SMART (libatasmart), NVMe disks' health log
// (libnvme). This asks udisks2 to read again without waking a sleeping disk,
// keeps the history the charts need, and picks a level for each disk:
//
//   ok       Healthy: no warnings from the disk, life used under 90%, no bad
//            blocks (or a few that aren't growing)
//   warn     Keep an eye on it: life used 90% or more, over its warning
//            temperature, bad blocks or read errors growing slowly, a USB
//            disk with bad blocks
//   bad      Back up now: the disk's own check says failing, an NVMe warning
//            (spare, reliability, read-only), spare blocks under the maker's
//            floor, or errors growing fast
//   unknown  Not reported: no readings (a USB case that doesn't pass them on)
//
// Files (no secrets, no serial numbers; readable by everyone):
//   /run/zirah/disk-health.json            every disk now (the shell's notice,
//                                           Control Panel, Disk Usage and Files)
//   /var/lib/zirah/disk-health/<key>.json  each disk's history: one sample a
//                                           day for a year, its temperature
//                                           every 10 minutes for a day
// <key> is a hash of udisks2's drive ID, which holds the serial number.
//
// Tests only: ZIRAH_DISK_HEALTH_DIR and ZIRAH_DISK_HEALTH_RUN move the files.
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>
#include <cstdio>
#include <sys/stat.h>
#include <sys/sysmacros.h>

using Interfaces = QMap<QString, QVariantMap>;
using Objects = QMap<QDBusObjectPath, Interfaces>;
Q_DECLARE_METATYPE(Interfaces)
Q_DECLARE_METATYPE(Objects)

namespace
{
const QString kUdisks = QStringLiteral("org.freedesktop.UDisks2");
const QString kDrive = QStringLiteral("org.freedesktop.UDisks2.Drive");
const QString kAta = QStringLiteral("org.freedesktop.UDisks2.Drive.Ata");
const QString kNvme = QStringLiteral("org.freedesktop.UDisks2.NVMe.Controller");
const QString kBlock = QStringLiteral("org.freedesktop.UDisks2.Block");
const QString kPartition = QStringLiteral("org.freedesktop.UDisks2.Partition");

QString stateDir()
{
    const QString d = qEnvironmentVariable("ZIRAH_DISK_HEALTH_DIR");
    return d.isEmpty() ? QStringLiteral("/var/lib/zirah/disk-health") : d;
}
QString runFile()
{
    const QString f = qEnvironmentVariable("ZIRAH_DISK_HEALTH_RUN");
    return f.isEmpty() ? QStringLiteral("/run/zirah/disk-health.json") : f;
}

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}
bool writeJson(const QString &path, const QJsonObject &o)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther);
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    return f.commit();
}

QDBusMessage call(const QString &path, const QString &iface, const QString &method, const QVariantList &args, int timeout = 30000)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kUdisks, path, iface, method);
    m.setArguments(args);
    return QDBusConnection::systemBus().call(m, QDBus::Block, timeout);
}

// The whole disk / is on ("nvme0n1"), through dm-crypt and partitions
QString systemDisk()
{
    struct stat st{};
    if (stat("/", &st) != 0) return {};
    QString node = QStringLiteral("%1:%2").arg(major(st.st_dev)).arg(minor(st.st_dev));
    // A mapping (dm-crypt, verity): what's under it
    for (int depth = 0; depth < 8; ++depth) {
        const QDir slaves(QStringLiteral("/sys/dev/block/%1/slaves").arg(node));
        const QStringList under = slaves.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        if (under.isEmpty()) break;
        QFile dev(QStringLiteral("/sys/class/block/%1/dev").arg(under.first()));
        if (!dev.open(QIODevice::ReadOnly)) break;
        node = QString::fromLatin1(dev.readAll()).trimmed();
    }
    // A partition: its disk
    const QString real = QFileInfo(QStringLiteral("/sys/dev/block/%1").arg(node)).canonicalFilePath();
    if (real.isEmpty()) return {};
    if (QFile::exists(real + QStringLiteral("/partition"))) return QFileInfo(QFileInfo(real).path()).fileName();
    return QFileInfo(real).fileName();
}

QString keyOf(const QString &driveId)
{
    return QString::fromLatin1(QCryptographicHash::hash(driveId.toUtf8(), QCryptographicHash::Sha256).toHex().left(16));
}

double kelvinToC(double k) { return k > 0 ? k - 273.15 : 0; }

// A day's sample and the one closest to `days` days before it
QJsonObject sampleDaysAgo(const QJsonArray &days, int ago)
{
    const QString want = QDate::currentDate().addDays(-ago).toString(Qt::ISODate);
    QJsonObject best;
    for (const QJsonValue &v : days) {
        const QJsonObject o = v.toObject();
        if (o.value(QLatin1String("d")).toString() <= want) best = o;
    }
    return best;
}

struct Reading
{
    QString kind;               // nvme | sata | usb | other
    bool reported = false;      // readings came
    bool failing = false;       // the disk's own verdict (SATA)
    QStringList warnings;       // NVMe critical warnings
    int temp = 0;               // °C, 0: unknown
    int warnTemp = 0;           // the disk's own warning temperature (NVMe wctemp)
    qint64 hours = -1;
    int used = -1;              // % of rated life (NVMe percent_used)
    int spare = -1, spareFloor = -1;
    qint64 media = -1;          // NVMe media_errors
    qint64 bad = -1;            // SATA bad sectors (reallocated and pending)
    qint64 written = -1;        // bytes
    qint64 unsafeShutdowns = -1, powerCycles = -1, errorLog = -1;
    int attrsFailing = 0, attrsFailedPast = 0;
    QString selftest;           // udisks2's self-test status
    int selftestLeft = -1;
    qint64 updated = 0;         // when the disk was last read (udisks2)
    bool sleeping = false;
};

Reading readAta(const QString &path, const QVariantMap &p, bool usb)
{
    Reading r;
    r.kind = usb ? QStringLiteral("usb") : QStringLiteral("sata");
    if (!p.value(QStringLiteral("SmartSupported")).toBool() || !p.value(QStringLiteral("SmartEnabled")).toBool()) return r;
    // Read again, unless the disk sleeps (it's never woken for this)
    const QDBusMessage u = call(path, kAta, QStringLiteral("SmartUpdate"), {QVariantMap{{QStringLiteral("nowakeup"), true}}});
    if (u.type() == QDBusMessage::ErrorMessage && u.errorMessage().contains(QLatin1String("sleep"), Qt::CaseInsensitive)) r.sleeping = true;
    QVariantMap q = p;
    const QDBusMessage all = call(path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"), {kAta});
    if (all.type() == QDBusMessage::ReplyMessage && !all.arguments().isEmpty()) q = qdbus_cast<QVariantMap>(all.arguments().at(0));
    r.updated = q.value(QStringLiteral("SmartUpdated")).toLongLong();
    if (r.updated <= 0) return r;
    r.reported = true;
    r.failing = q.value(QStringLiteral("SmartFailing")).toBool();
    r.temp = int(qRound(kelvinToC(q.value(QStringLiteral("SmartTemperature")).toDouble())));
    const qint64 secs = q.value(QStringLiteral("SmartPowerOnSeconds")).toLongLong();
    r.hours = secs > 0 ? secs / 3600 : -1;
    r.bad = q.value(QStringLiteral("SmartNumBadSectors")).toLongLong();
    r.attrsFailing = q.value(QStringLiteral("SmartNumAttributesFailing")).toInt();
    r.attrsFailedPast = q.value(QStringLiteral("SmartNumAttributesFailedInThePast")).toInt();
    r.selftest = q.value(QStringLiteral("SmartSelftestStatus")).toString();
    r.selftestLeft = q.value(QStringLiteral("SmartSelftestPercentRemaining")).toInt();
    // Total LBAs written (attribute 241), where the disk keeps it: 512-byte sectors
    const QDBusMessage a = call(path, kAta, QStringLiteral("SmartGetAttributes"), {QVariantMap{}});
    if (a.type() == QDBusMessage::ReplyMessage && !a.arguments().isEmpty()) {
        const QDBusArgument arg = a.arguments().at(0).value<QDBusArgument>();
        arg.beginArray();
        while (!arg.atEnd()) {
            uchar id = 0; QString name; quint16 flags = 0; int value = 0, worst = 0, threshold = 0; qint64 pretty = 0; int unit = 0; QVariantMap exp;
            arg.beginStructure();
            arg >> id >> name >> flags >> value >> worst >> threshold >> pretty >> unit >> exp;
            arg.endStructure();
            if (id == 241 && unit == 1 /* none */ && pretty > 0) r.written = pretty * 512;
            if (id == 12 && pretty > 0) r.powerCycles = pretty;
            if (id == 192 && pretty > 0) r.unsafeShutdowns = pretty;
        }
        arg.endArray();
    }
    return r;
}

Reading readNvme(const QString &path, const QVariantMap &p)
{
    Reading r;
    r.kind = QStringLiteral("nvme");
    call(path, kNvme, QStringLiteral("SmartUpdate"), {QVariantMap{}});
    QVariantMap q = p;
    const QDBusMessage all = call(path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("GetAll"), {kNvme});
    if (all.type() == QDBusMessage::ReplyMessage && !all.arguments().isEmpty()) q = qdbus_cast<QVariantMap>(all.arguments().at(0));
    r.updated = q.value(QStringLiteral("SmartUpdated")).toLongLong();
    if (r.updated <= 0) return r;
    r.reported = true;
    r.warnings = q.value(QStringLiteral("SmartCriticalWarning")).toStringList();
    r.hours = q.value(QStringLiteral("SmartPowerOnHours")).toLongLong();
    r.temp = int(qRound(kelvinToC(q.value(QStringLiteral("SmartTemperature")).toDouble())));
    r.selftest = q.value(QStringLiteral("SmartSelftestStatus")).toString();
    r.selftestLeft = q.value(QStringLiteral("SmartSelftestPercentRemaining")).toInt();
    const QDBusMessage a = call(path, kNvme, QStringLiteral("SmartGetAttributes"), {QVariantMap{}});
    if (a.type() == QDBusMessage::ReplyMessage && !a.arguments().isEmpty()) {
        const QVariantMap m = qdbus_cast<QVariantMap>(a.arguments().at(0));
        auto num = [&m](const char *k, qint64 none = -1) { return m.contains(QLatin1String(k)) ? m.value(QLatin1String(k)).toLongLong() : none; };
        r.spare = int(num("avail_spare"));
        r.spareFloor = int(num("spare_thresh"));
        r.used = int(num("percent_used"));
        r.media = num("media_errors");
        r.unsafeShutdowns = num("unsafe_shutdowns");
        r.powerCycles = num("power_cycles");
        r.errorLog = num("num_err_log_entries");
        const qint64 units = num("total_data_written");
        if (units >= 0) r.written = units * 512000;   // NVMe counts in 1000 × 512 bytes
        const qint64 wc = num("wctemp", 0);
        if (wc > 0) r.warnTemp = int(qRound(kelvinToC(double(wc))));
    }
    return r;
}

// The level and why, from the readings now and a week ago
QString levelOf(const Reading &r, const QJsonObject &weekAgo, QStringList *why)
{
    if (!r.reported) return QStringLiteral("unknown");
    QString level = QStringLiteral("ok");
    auto raise = [&level](const char *to) {
        if (qstrcmp(to, "bad") == 0 || (qstrcmp(to, "warn") == 0 && level == QLatin1String("ok"))) level = QString::fromLatin1(to);
    };
    if (r.failing) { raise("bad"); *why << QStringLiteral("failing"); }
    if (r.attrsFailing > 0) { raise("bad"); *why << QStringLiteral("attributes-failing"); }
    for (const QString &w : r.warnings) {
        if (w == QLatin1String("spare") || w == QLatin1String("degraded") || w == QLatin1String("readonly") || w == QLatin1String("volatile_mem")
            || w == QLatin1String("pmr_readonly")) {
            raise("bad");
            *why << QStringLiteral("warning-") + w;
        } else if (w == QLatin1String("temperature")) {
            raise("warn");
            *why << QStringLiteral("hot");
        }
    }
    if (r.spare >= 0 && r.spareFloor > 0 && r.spare < r.spareFloor) { raise("bad"); *why << QStringLiteral("spare-low"); }
    if (r.used >= 90) { raise("warn"); *why << QStringLiteral("worn"); }
    if (r.warnTemp > 0 && r.temp >= r.warnTemp) { raise("warn"); *why << QStringLiteral("hot"); }
    // Errors: growing fast (more than 10 in a week) or slowly
    auto growth = [&weekAgo](const char *key, qint64 now) -> qint64 {
        if (now < 0) return 0;
        const qint64 then = weekAgo.contains(QLatin1String(key)) ? qint64(weekAgo.value(QLatin1String(key)).toDouble()) : now;
        return now - then;
    };
    const qint64 badGrew = growth("bad", r.bad), mediaGrew = growth("media", r.media);
    if (badGrew > 10 || mediaGrew > 10) { raise("bad"); *why << QStringLiteral("errors-fast"); }
    else if (badGrew > 0 || mediaGrew > 0) { raise("warn"); *why << QStringLiteral("errors-growing"); }
    else if (r.bad > 0 && r.kind == QLatin1String("usb")) { raise("warn"); *why << QStringLiteral("bad-blocks"); }
    else if (r.bad > 0) *why << QStringLiteral("bad-blocks-steady");
    return level;
}

int check()
{
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Objects>();
    const QDBusMessage reply = call(QStringLiteral("/org/freedesktop/UDisks2"), QStringLiteral("org.freedesktop.DBus.ObjectManager"),
                                    QStringLiteral("GetManagedObjects"), {});
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        std::fprintf(stderr, "udisks2 didn't answer: %s\n", qPrintable(reply.errorMessage()));
        return 1;
    }
    const Objects objects = qdbus_cast<Objects>(reply.arguments().at(0));
    const QString sysDisk = systemDisk();
    const QDateTime now = QDateTime::currentDateTime();
    const QString today = now.date().toString(Qt::ISODate);
    QDir().mkpath(stateDir());
    chmod(qPrintable(stateDir()), 0755);

    // Each whole disk's device and where its filesystems are mounted
    QHash<QString, QString> deviceOf;
    QHash<QString, qint64> blockSizeOf;   // the whole disk's size (an NVMe drive's own Size is 0: its namespace has it)
    QHash<QString, QStringList> mountsOf;
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const Interfaces &ifs = it.value();
        if (!ifs.contains(kBlock)) continue;
        const QVariantMap b = ifs.value(kBlock);
        const QString drive = b.value(QStringLiteral("Drive")).value<QDBusObjectPath>().path();
        if (drive.isEmpty() || drive == QLatin1String("/")) continue;
        const QString dev = QString::fromUtf8(b.value(QStringLiteral("Device")).toByteArray()).remove(QChar(0));
        if (!ifs.contains(kPartition)) {
            deviceOf.insert(drive, dev);
            blockSizeOf.insert(drive, b.value(QStringLiteral("Size")).toLongLong());
        }
        const QVariantMap fs = ifs.value(QStringLiteral("org.freedesktop.UDisks2.Filesystem"));
        if (fs.contains(QStringLiteral("MountPoints"))) {
            QList<QByteArray> points;
            fs.value(QStringLiteral("MountPoints")).value<QDBusArgument>() >> points;
            for (QByteArray mp : points) mountsOf[drive] << QString::fromUtf8(mp.replace('\0', ""));
        }
    }

    QJsonArray drives;
    for (auto it = objects.cbegin(); it != objects.cend(); ++it) {
        const QString path = it.key().path();
        const Interfaces &ifs = it.value();
        if (!ifs.contains(kDrive)) continue;
        const QVariantMap d = ifs.value(kDrive);
        qint64 size = d.value(QStringLiteral("Size")).toLongLong();
        if (size <= 0) size = blockSizeOf.value(path);
        if (size <= 0) continue;   // a card reader with no card
        const bool usb = d.value(QStringLiteral("ConnectionBus")).toString() == QLatin1String("usb");
        const QString id = d.value(QStringLiteral("Id")).toString();
        Reading r;
        if (ifs.contains(kNvme)) r = readNvme(path, ifs.value(kNvme));
        else if (ifs.contains(kAta)) r = readAta(path, ifs.value(kAta), usb);
        else r.kind = usb ? QStringLiteral("usb") : QStringLiteral("other");

        const QString key = keyOf(id.isEmpty() ? path : id);
        const QString histPath = stateDir() + QLatin1Char('/') + key + QStringLiteral(".json");
        QJsonObject hist = readJson(histPath);
        QJsonArray days = hist.value(QLatin1String("days")).toArray();
        QJsonArray temps = hist.value(QLatin1String("temps")).toArray();
        const QJsonObject weekAgo = sampleDaysAgo(days, 7);
        QStringList why;
        const QString level = levelOf(r, weekAgo, &why);

        if (r.reported) {
            // Today's sample (replaced through the day: the last reading counts)
            QJsonObject s{{QStringLiteral("d"), today}};
            if (r.used >= 0) s.insert(QStringLiteral("used"), r.used);
            if (r.spare >= 0) s.insert(QStringLiteral("spare"), r.spare);
            if (r.media >= 0) s.insert(QStringLiteral("media"), double(r.media));
            if (r.bad >= 0) s.insert(QStringLiteral("bad"), double(r.bad));
            if (r.temp > 0) s.insert(QStringLiteral("temp"), r.temp);
            if (r.hours >= 0) s.insert(QStringLiteral("hours"), double(r.hours));
            if (!days.isEmpty() && days.last().toObject().value(QLatin1String("d")).toString() == today) days.removeLast();
            days.append(s);
            while (days.size() > 400) days.removeFirst();
            if (r.temp > 0) {
                temps.append(QJsonArray{double(now.toSecsSinceEpoch()), r.temp});
                const qint64 dayAgo = now.toSecsSinceEpoch() - 24 * 3600;
                while (!temps.isEmpty() && temps.first().toArray().at(0).toDouble() < dayAgo) temps.removeFirst();
            }
        }
        // When it first reached this level (for "since" words and the notices)
        QJsonObject levels = hist.value(QLatin1String("since")).toObject();
        if (!levels.contains(level)) levels.insert(level, double(now.toSecsSinceEpoch()));
        for (const QString &l : levels.keys())
            if (l != level) levels.remove(l);
        hist.insert(QStringLiteral("days"), days);
        hist.insert(QStringLiteral("temps"), temps);
        hist.insert(QStringLiteral("since"), levels);
        hist.insert(QStringLiteral("model"), d.value(QStringLiteral("Model")).toString());
        writeJson(histPath, hist);

        const QString dev = deviceOf.value(path);
        QJsonObject o{{QStringLiteral("key"), key},
                      {QStringLiteral("path"), path},
                      {QStringLiteral("device"), dev},
                      {QStringLiteral("model"), d.value(QStringLiteral("Model")).toString()},
                      {QStringLiteral("vendor"), d.value(QStringLiteral("Vendor")).toString()},
                      {QStringLiteral("size"), double(size)},
                      {QStringLiteral("kind"), r.kind},
                      {QStringLiteral("rotating"), d.value(QStringLiteral("RotationRate")).toInt() > 0},
                      {QStringLiteral("removable"), d.value(QStringLiteral("Removable")).toBool() || usb},
                      {QStringLiteral("system"), !sysDisk.isEmpty() && dev == QStringLiteral("/dev/") + sysDisk},
                      {QStringLiteral("mounts"), QJsonArray::fromStringList(mountsOf.value(path))},
                      {QStringLiteral("level"), level},
                      {QStringLiteral("reasons"), QJsonArray::fromStringList(why)},
                      {QStringLiteral("since"), levels.value(level)},
                      {QStringLiteral("reported"), r.reported},
                      {QStringLiteral("sleeping"), r.sleeping},
                      {QStringLiteral("updated"), double(r.updated)}};
        auto put = [&o](const char *k, qint64 v) { if (v >= 0) o.insert(QLatin1String(k), double(v)); };
        if (r.temp > 0) o.insert(QStringLiteral("temp"), r.temp);
        if (r.warnTemp > 0) o.insert(QStringLiteral("warnTemp"), r.warnTemp);
        put("hours", r.hours); put("used", r.used); put("spare", r.spare); put("spareFloor", r.spareFloor);
        put("media", r.media); put("bad", r.bad); put("written", r.written); put("unsafeShutdowns", r.unsafeShutdowns);
        put("powerCycles", r.powerCycles); put("errorLog", r.errorLog);
        if (r.failing) o.insert(QStringLiteral("failing"), true);
        if (!r.warnings.isEmpty()) o.insert(QStringLiteral("warnings"), QJsonArray::fromStringList(r.warnings));
        if (r.attrsFailing) o.insert(QStringLiteral("attributesFailing"), r.attrsFailing);
        if (!r.selftest.isEmpty()) o.insert(QStringLiteral("selftest"), r.selftest);
        if (r.selftestLeft >= 0) o.insert(QStringLiteral("selftestLeft"), r.selftestLeft);
        // This week's growth, for the words ("37 read errors this week")
        if (r.media >= 0 && weekAgo.contains(QLatin1String("media"))) o.insert(QStringLiteral("mediaWeek"), double(r.media - qint64(weekAgo.value(QLatin1String("media")).toDouble())));
        if (r.bad >= 0 && weekAgo.contains(QLatin1String("bad"))) o.insert(QStringLiteral("badWeek"), double(r.bad - qint64(weekAgo.value(QLatin1String("bad")).toDouble())));
        drives.append(o);
    }
    // The system disk first, then the inside ones, then the plugged-in ones
    QList<QJsonObject> sorted;
    for (const QJsonValue &v : drives) sorted << v.toObject();
    std::stable_sort(sorted.begin(), sorted.end(), [](const QJsonObject &a, const QJsonObject &b) {
        auto rank = [](const QJsonObject &o) { return o.value(QLatin1String("system")).toBool() ? 0 : o.value(QLatin1String("removable")).toBool() ? 2 : 1; };
        return rank(a) < rank(b);
    });
    QJsonArray out;
    for (const QJsonObject &o : sorted) out.append(o);
    QDir().mkpath(QFileInfo(runFile()).path());
    writeJson(runFile(), {{QStringLiteral("checked"), double(now.toSecsSinceEpoch())}, {QStringLiteral("drives"), out}});
    return 0;
}
}   // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList a = app.arguments().mid(1);
    if (a.isEmpty() || a.first() == QLatin1String("check")) return check();
    std::fprintf(stderr, "usage: zirah-disk-health [check]\n");
    return 2;
}
