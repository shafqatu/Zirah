#pragma once
// The disk watcher's findings (/run/zirah/disk-health.json, written by
// zirah-disk-health every 10 minutes) in words, the same wherever a disk is
// shown: the shell's notice, Control Panel › Hardware › Storage, Disk Usage
// and Files. Header only (Qt Core).
//
// describe(drive) adds to the watcher's object:
//   name      "NVMe SSD · 512 GB", "Hard disk · 2 TB", "USB drive · 1 TB"
//   pill      "Healthy · 97% life left", "Bad blocks found", "Back up now", "Health not reported"
//   title     "This computer’s disk is healthy", "This disk may fail soon"…
//   text      a sentence or two: what it found and what to do
//   tone      ok | warn | bad | none   (the colours)
//   lifeLeft  % of rated life left (NVMe), or -1
//
// And what the apps do with it: weekly() (how a reading grew, week by week,
// from the disk's history), openDetails() (Control Panel › Hardware ›
// Storage) and backUpNow() (Zirah Backup at once, the most important
// folders first).
#include <QCoreApplication>
#include <QDate>
#include <QProcess>
#include <QStandardPaths>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace diskhealth
{
inline QString runFile()
{
    const QString f = qEnvironmentVariable("ZIRAH_DISK_HEALTH_RUN");
    return f.isEmpty() ? QStringLiteral("/run/zirah/disk-health.json") : f;
}

inline QJsonObject read()
{
    QFile f(runFile());
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

inline QString tr(const char *s, const char *c = nullptr, int n = -1) { return QCoreApplication::translate("DiskHealth", s, c, n); }
// One and many in English words, with %n replaced (the plural forms a translation would give)
inline QString plural(qint64 n, const char *one, const char *many)
{
    return tr(n == 1 ? one : many).replace(QStringLiteral("%n"), QLocale().toString(n));
}

// 512 GB, 2 TB (decimal, as disks are sold)
inline QString sizeWords(double bytes)
{
    const QLocale here;
    if (bytes >= 1e12) {
        const double tb = bytes / 1e12;
        return tr("%1 TB").arg(tb >= 10 || qAbs(tb - qRound(tb)) < 0.05 ? QString::number(qRound(tb)) : here.toString(tb, 'f', 1));
    }
    return tr("%1 GB").arg(qRound(bytes / 1e9));
}

inline QVariantMap describe(const QJsonObject &d)
{
    QVariantMap m = d.toVariantMap();
    const QLocale here;
    const QString kind = d.value(QLatin1String("kind")).toString();
    const bool system = d.value(QLatin1String("system")).toBool();
    const QString level = d.value(QLatin1String("level")).toString();
    const QStringList reasons = [&d] {
        QStringList l;
        for (const QJsonValue &v : d.value(QLatin1String("reasons")).toArray()) l << v.toString();
        return l;
    }();
    const QString size = sizeWords(d.value(QLatin1String("size")).toDouble());
    QString name;
    if (kind == QLatin1String("nvme")) name = tr("NVMe SSD · %1").arg(size);
    else if (kind == QLatin1String("usb")) name = tr("USB drive · %1").arg(size);
    else if (d.value(QLatin1String("rotating")).toBool()) name = tr("Hard disk · %1").arg(size);
    else if (kind == QLatin1String("sata")) name = tr("SATA SSD · %1").arg(size);
    else name = tr("Disk · %1").arg(size);
    m.insert(QStringLiteral("name"), name);

    const int used = d.contains(QLatin1String("used")) ? d.value(QLatin1String("used")).toInt() : -1;
    const int lifeLeft = used >= 0 ? qMax(0, 100 - used) : -1;
    m.insert(QStringLiteral("lifeLeft"), lifeLeft);
    const qint64 bad = d.contains(QLatin1String("bad")) ? qint64(d.value(QLatin1String("bad")).toDouble()) : -1;
    const qint64 media = d.contains(QLatin1String("media")) ? qint64(d.value(QLatin1String("media")).toDouble()) : -1;
    const qint64 mediaWeek = qint64(d.value(QLatin1String("mediaWeek")).toDouble());
    const qint64 badWeek = qint64(d.value(QLatin1String("badWeek")).toDouble());
    const int spare = d.contains(QLatin1String("spare")) ? d.value(QLatin1String("spare")).toInt() : -1;

    QString tone, pill, title, text;
    if (level == QLatin1String("ok")) {
        tone = QStringLiteral("ok");
        pill = lifeLeft >= 0 ? tr("Healthy · %1% life left").arg(lifeLeft) : bad == 0 ? tr("Healthy · no bad blocks") : tr("Healthy");
        title = system ? tr("This computer’s disk is healthy") : tr("This disk is healthy");
        QStringList parts;
        parts << tr("It reports no warnings.");
        if (used >= 0) parts << tr("%1% of its rated life is used").arg(used) + (spare >= 100 ? tr(", and all its spare blocks are there.") : QStringLiteral("."));
        else if (bad > 0) parts << plural(bad, "It has %n bad block, the same as before.", "It has %n bad blocks, the same as before.");
        else if (bad == 0) parts << tr("It has no bad blocks.");
        text = parts.join(QLatin1Char(' '));
    } else if (level == QLatin1String("warn")) {
        tone = QStringLiteral("warn");
        title = tr("Keep an eye on this disk");
        if (reasons.contains(QLatin1String("hot"))) {
            pill = tr("Running hot");
            text = tr("It’s over the temperature it warns at. Let air reach it; if it stays hot, it wears faster.");
        } else if (reasons.contains(QLatin1String("worn"))) {
            pill = tr("Worn: %1% used").arg(used);
            text = tr("%1% of its rated life is used. It still works; plan to replace it, and keep backups current.").arg(used);
        } else if (reasons.contains(QLatin1String("errors-growing"))) {
            pill = bad > 0 ? tr("Bad blocks found") : tr("Read errors found");
            text = bad > 0 ? plural(bad, "It has %n bad block, new this week. Copy off what you need; it still reads.", "It has %n bad blocks, a few more this week. Copy off what you need; it still reads.")
                           : plural(qMax<qint64>(mediaWeek, 1), "It couldn’t read back %n piece of data this week. Copy off what you need; it still reads.", "It couldn’t read back %n pieces of data this week. Copy off what you need; it still reads.");
        } else {
            pill = tr("Bad blocks found");
            text = plural(qMax<qint64>(bad, 1), "It has %n bad block. Copy off what you need; it still reads.", "It has %n bad blocks. Copy off what you need; it still reads.");
        }
    } else if (level == QLatin1String("bad")) {
        tone = QStringLiteral("bad");
        pill = tr("Back up now");
        title = tr("This disk may fail soon");
        QStringList what;
        if (reasons.contains(QLatin1String("spare-low")) || reasons.contains(QLatin1String("warning-spare")))
            what << tr("it’s running out of the spare blocks it swaps in for worn ones");
        if (reasons.contains(QLatin1String("warning-degraded"))) what << tr("it says its own reliability has dropped");
        if (reasons.contains(QLatin1String("warning-readonly"))) what << tr("it has made itself read-only to protect your files");
        if (reasons.contains(QLatin1String("failing")) || reasons.contains(QLatin1String("attributes-failing"))) what << tr("its own check says it’s failing");
        if (reasons.contains(QLatin1String("errors-fast"))) {
            if (mediaWeek > 0) what << plural(mediaWeek, "it couldn’t read back %n piece of data this week", "it couldn’t read back %n pieces of data this week");
            else what << plural(qMax<qint64>(badWeek, 1), "it found %n new bad block this week", "it found %n new bad blocks this week");
        }
        if (what.isEmpty()) what << tr("it warns that it may fail");
        QString joined = what.size() > 1 ? tr("%1, and %2").arg(QStringList(what.mid(0, what.size() - 1)).join(QStringLiteral(", ")), what.last()) : what.first();
        joined[0] = joined[0].toUpper();
        text = tr("%1. Back up now, then replace it.").arg(joined);
    } else {
        tone = QStringLiteral("none");
        pill = tr("Health not reported");
        title = tr("This disk doesn’t report its health");
        text = kind == QLatin1String("usb") ? tr("Its USB case doesn’t pass the disk’s readings through.")
                                            : tr("It gives no health readings Zirah can read.");
    }
    if (d.value(QLatin1String("sleeping")).toBool() && level != QLatin1String("bad")) text += QLatin1Char(' ') + tr("Asleep now, so not woken to check.");
    Q_UNUSED(media)
    m.insert(QStringLiteral("tone"), tone);
    m.insert(QStringLiteral("pill"), pill);
    m.insert(QStringLiteral("title"), title);
    m.insert(QStringLiteral("text"), text);
    return m;
}

// How a reading grew each week (bad blocks, read errors), the last `weeks` weeks, oldest first,
// from the disk's history (/var/lib/zirah/disk-health/<key>.json, one sample a day)
inline QVariantList weekly(const QString &key, const QString &field, int weeks = 8)
{
    QVariantList out;
    if (key.isEmpty() || key.contains(QLatin1Char('/'))) return out;
    const QString dir = qEnvironmentVariable("ZIRAH_DISK_HEALTH_DIR").isEmpty() ? QStringLiteral("/var/lib/zirah/disk-health")
                                                                                  : qEnvironmentVariable("ZIRAH_DISK_HEALTH_DIR");
    QFile f(dir + QLatin1Char('/') + key + QStringLiteral(".json"));
    if (!f.open(QIODevice::ReadOnly)) return out;
    const QJsonArray days = QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("days")).toArray();
    // The value at the end of each week (the last sample on or before that day)
    auto at = [&days, &field](const QDate &d) -> double {
        double v = -1;
        const QString want = d.toString(Qt::ISODate);
        for (const QJsonValue &x : days) {
            const QJsonObject o = x.toObject();
            if (o.value(QLatin1String("d")).toString() > want) break;
            if (o.contains(field)) v = o.value(field).toDouble();
        }
        return v;
    };
    const QDate today = QDate::currentDate();
    for (int w = weeks - 1; w >= 0; --w) {
        const double end = at(today.addDays(-7 * w)), start = at(today.addDays(-7 * (w + 1)));
        out << (end < 0 ? 0.0 : qMax(0.0, end - (start < 0 ? end : start)));
    }
    return out;
}

// Control Panel › Hardware › Storage, at one disk's readings or all of them
inline void openDetails(const QString &key = {})
{
    QProcess::startDetached(QStringLiteral("zirah-control-panel"),
                            {QStringLiteral("--page"), key.isEmpty() ? QStringLiteral("hardware/storage") : QStringLiteral("hardware/storage/") + key});
}

// A backup is set up (Control Panel › Backup has a drive or a server)
inline bool backupSetUp()
{
    QFile f(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/backup.json"));
    if (!f.open(QIODevice::ReadOnly)) return false;
    return !QJsonDocument::fromJson(f.readAll()).object().value(QLatin1String("where")).toObject().value(QLatin1String("kind")).toString().isEmpty();
}

// Back up now: Zirah Backup at once, the most important folders first, in a unit of its own (as
// Control Panel › Backup starts it); then Backup's page shows how far it is. With nothing set up
// yet, the page asks where to back up to.
inline void backUpNow()
{
    if (backupSetUp()) {
        const QString found = QStandardPaths::findExecutable(QStringLiteral("zirah-backup"));
        QProcess::startDetached(QStringLiteral("systemd-run"),
                                {QStringLiteral("--user"), QStringLiteral("--quiet"), QStringLiteral("--collect"), QStringLiteral("--unit=zirah-backup-now"),
                                 QStringLiteral("--slice=background.slice"), QStringLiteral("--property=KillMode=mixed"),
                                 QStringLiteral("--property=KillSignal=SIGINT"), QStringLiteral("--property=TimeoutStopSec=90"),
                                 QStringLiteral("--property=UMask=0077"), QStringLiteral("--"),
                                 found.isEmpty() ? QStringLiteral("/usr/bin/zirah-backup") : found, QStringLiteral("run"), QStringLiteral("--now"),
                                 QStringLiteral("--first")});
    }
    QProcess::startDetached(QStringLiteral("zirah-control-panel"), {QStringLiteral("--page"), QStringLiteral("backup")});
}

// Every disk, described
inline QVariantList drives()
{
    QVariantList out;
    for (const QJsonValue &v : read().value(QLatin1String("drives")).toArray()) out << describe(v.toObject());
    return out;
}
}   // namespace diskhealth
