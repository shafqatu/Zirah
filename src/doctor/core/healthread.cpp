// SPDX-License-Identifier: GPL-3.0-or-later
#include "healthread.h"
#include "findings.h"
#include "healthwords.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QLocale>
#include <QMap>

#include <algorithm>

namespace doctor::health
{
namespace
{
struct Words
{
    Q_DECLARE_TR_FUNCTIONS(DoctorHealth)
};

QString readText(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QString::fromUtf8(f.read(4096)).trimmed();
}

int rankOf(const QString &tone)
{
    return tone == QLatin1String("bad") ? 0 : tone == QLatin1String("warn") ? 1 : tone == QLatin1String("ok") ? 2 : 3;
}

QString number(double n) { return QLocale().toString(qint64(n)); }

// A disk's own name: its model as it reports it ("Kestrel NVMe 512GB"), else Zirah's words for it
QString labelOf(const QVariantMap &d)
{
    QString model = d.value(QStringLiteral("model")).toString().simplified();
    const QString vendor = d.value(QStringLiteral("vendor")).toString().simplified();
    if (!vendor.isEmpty() && !model.startsWith(vendor, Qt::CaseInsensitive) && vendor.size() < 20) model = vendor + u' ' + model;
    if (model.isEmpty() || model.size() > 40) return d.value(QStringLiteral("name")).toString();
    return model;
}
}

// ---- disks ------------------------------------------------------------------------------

QVariantList disks(const QJsonObject &report)
{
    QList<QVariantMap> all;
    for (const QJsonValue &v : report.value(QLatin1String("drives")).toArray()) {
        const QJsonObject o = v.toObject();
        QVariantMap d = diskhealth::describe(o);
        d.insert(QStringLiteral("label"), labelOf(d));
        const bool system = o.value(QLatin1String("system")).toBool();
        const bool usb = o.value(QLatin1String("kind")).toString() == QLatin1String("usb") || o.value(QLatin1String("removable")).toBool();
        d.insert(QStringLiteral("where"), system ? Words::tr("This computer’s own disk") : usb ? Words::tr("Plugged in") : Words::tr("Inside", "a disk inside the computer"));
        // What its own report says, in the order worth reading
        QVariantList stats;
        auto stat = [&stats](const QString &name, const QString &value) { stats << QVariantMap{{QStringLiteral("name"), name}, {QStringLiteral("value"), value}}; };
        if (o.contains(QLatin1String("spare"))) stat(Words::tr("Spare blocks"), QStringLiteral("%1%").arg(o.value(QLatin1String("spare")).toInt()));
        if (o.contains(QLatin1String("bad"))) stat(Words::tr("Bad blocks"), number(o.value(QLatin1String("bad")).toDouble()));
        if (o.contains(QLatin1String("media"))) stat(Words::tr("Read errors"), number(o.value(QLatin1String("media")).toDouble()));
        if (o.contains(QLatin1String("hours"))) stat(Words::tr("Hours on"), number(o.value(QLatin1String("hours")).toDouble()));
        if (o.value(QLatin1String("written")).toDouble() > 0) stat(Words::tr("Written"), doctor::size(qint64(o.value(QLatin1String("written")).toDouble())));
        d.insert(QStringLiteral("stats"), stats.mid(0, 3));
        d.insert(QStringLiteral("rank"), rankOf(d.value(QStringLiteral("tone")).toString()) * 2 + (system ? 0 : 1));
        all << d;
    }
    std::stable_sort(all.begin(), all.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a.value(QStringLiteral("rank")).toInt() < b.value(QStringLiteral("rank")).toInt();
    });
    QVariantList out;
    for (const QVariantMap &d : std::as_const(all)) out << d;
    return out;
}

QVariantList warmth(const QJsonObject &history)
{
    QVariantList out;
    for (const QJsonValue &v : history.value(QLatin1String("temps")).toArray()) {
        const QJsonArray p = v.toArray();
        if (p.size() >= 2 && p.at(1).toDouble() > 0) out << p.at(1).toDouble();
    }
    return out;
}

QVariantList growth(const QJsonObject &history, const QString &field, int weeks, const QDate &today)
{
    QVariantList out;
    const QJsonArray days = history.value(QLatin1String("days")).toArray();
    // The value at the end of each week: the last sample on or before that day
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
    for (int w = weeks - 1; w >= 0; --w) {
        const double end = at(today.addDays(-7 * w)), start = at(today.addDays(-7 * (w + 1)));
        out << (end < 0 ? 0.0 : qMax(0.0, end - (start < 0 ? end : start)));
    }
    return out;
}

QDate historySince(const QJsonObject &history)
{
    QDate d = QDate::fromString(history.value(QLatin1String("since")).toString().left(10), Qt::ISODate);
    if (!d.isValid()) {
        const QJsonArray days = history.value(QLatin1String("days")).toArray();
        if (!days.isEmpty()) d = QDate::fromString(days.first().toObject().value(QLatin1String("d")).toString(), Qt::ISODate);
    }
    return d;
}

// ---- battery ----------------------------------------------------------------------------

Battery readBattery(const QString &root)
{
    Battery b;
    const QDir ps(root + QStringLiteral("/sys/class/power_supply"));
    for (const QString &name : ps.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::System, QDir::Name)) {
        const QString d = ps.filePath(name) + u'/';
        // The computer's own battery, not a mouse's or headphones'
        if (readText(d + QStringLiteral("type")) != QLatin1String("Battery") || readText(d + QStringLiteral("scope")) == QLatin1String("Device")) continue;
        if (readText(d + QStringLiteral("present")) == QLatin1String("0")) continue;
        b.here = true;
        b.name = name;
        b.now = readText(d + QStringLiteral("energy_now")).toDouble();
        b.full = readText(d + QStringLiteral("energy_full")).toDouble();
        b.design = readText(d + QStringLiteral("energy_full_design")).toDouble();
        if (b.full <= 0) {
            b.energy = false;
            b.now = readText(d + QStringLiteral("charge_now")).toDouble();
            b.full = readText(d + QStringLiteral("charge_full")).toDouble();
            b.design = readText(d + QStringLiteral("charge_full_design")).toDouble();
        }
        bool ok = false;
        const int cap = readText(d + QStringLiteral("capacity")).toInt(&ok);
        b.capacity = ok ? cap : -1;
        const int cycles = readText(d + QStringLiteral("cycle_count")).toInt(&ok);
        b.cycles = ok && cycles >= 0 ? cycles : -1;
        const QString status = readText(d + QStringLiteral("status"));
        b.status = status == QLatin1String("Charging") ? QStringLiteral("charging") : status == QLatin1String("Full") ? QStringLiteral("full")
                 : status == QLatin1String("Not charging") ? QStringLiteral("not-charging") : QStringLiteral("discharging");
        const QString threshold = readText(d + QStringLiteral("charge_control_end_threshold"));
        b.limitSupported = !threshold.isEmpty();
        b.limit = b.limitSupported ? threshold.toInt() : -1;
        b.model = readText(d + QStringLiteral("model_name"));
        b.maker = readText(d + QStringLiteral("manufacturer"));
        return b;
    }
    return b;
}

QString capacityWords(const Battery &b)
{
    if (b.full <= 0) return {};
    const QLocale here;
    const QString unit = b.energy ? Words::tr("Wh") : Words::tr("Ah");
    const QString full = here.toString(b.full / 1e6, 'f', 1);
    if (b.design <= 0) return Words::tr("%1 %2 when full").arg(full, unit);
    return Words::tr("%1 of %2 %3").arg(full, here.toString(b.design / 1e6, 'f', 1), unit);
}

QJsonArray remember(QJsonArray days, const Battery &b, const QDate &today)
{
    if (!b.here || b.health() < 0) return days;
    QJsonObject s{{QStringLiteral("d"), today.toString(Qt::ISODate)}, {QStringLiteral("health"), b.health()}, {QStringLiteral("full"), b.full}};
    if (b.cycles >= 0) s.insert(QStringLiteral("cycles"), b.cycles);
    if (!days.isEmpty() && days.last().toObject().value(QLatin1String("d")).toString() == s.value(QLatin1String("d")).toString())
        days.replace(days.size() - 1, s);
    else
        days.append(s);
    while (days.size() > 1100) days.removeFirst();
    return days;
}

QVariantList perMonth(const QJsonArray &days, int months)
{
    QMap<QString, int> last;   // "yyyy-MM" → its last sample
    for (const QJsonValue &v : days) {
        const QJsonObject o = v.toObject();
        last.insert(o.value(QLatin1String("d")).toString().left(7), o.value(QLatin1String("health")).toInt());
    }
    QVariantList out;
    for (auto it = last.cbegin(); it != last.cend(); ++it)
        out << QVariantMap{{QStringLiteral("month"), it.key()}, {QStringLiteral("health"), it.value()}};
    return out.mid(qMax<qsizetype>(0, out.size() - months));
}

double wearPerMonth(const QJsonArray &days)
{
    if (days.size() < 2) return -1;
    const QJsonObject a = days.first().toObject(), z = days.last().toObject();
    const QDate from = QDate::fromString(a.value(QLatin1String("d")).toString(), Qt::ISODate);
    const QDate to = QDate::fromString(z.value(QLatin1String("d")).toString(), Qt::ISODate);
    const qint64 span = from.isValid() && to.isValid() ? from.daysTo(to) : 0;
    if (span < 60) return -1;
    return qMax(0.0, (a.value(QLatin1String("health")).toDouble() - z.value(QLatin1String("health")).toDouble()) / (span / 30.44));
}

int healthOn(const QJsonArray &days, const QDate &day)
{
    int h = -1;
    const QString want = day.toString(Qt::ISODate);
    for (const QJsonValue &v : days) {
        const QJsonObject o = v.toObject();
        if (o.value(QLatin1String("d")).toString() > want) break;
        h = o.value(QLatin1String("health")).toInt(-1);
    }
    return h;
}

// ---- what the check-up says ----------------------------------------------------------------

QVariantList findings(const Look &l)
{
    QVariantList out;
    for (const QVariant &v : l.disks) {
        const QVariantMap d = v.toMap();
        const QString tone = d.value(QStringLiteral("tone")).toString(), key = d.value(QStringLiteral("key")).toString();
        if (tone != QLatin1String("bad") && tone != QLatin1String("warn")) continue;
        const QString label = d.value(QStringLiteral("label")).toString();
        const QStringList reasons = d.value(QStringLiteral("reasons")).toStringList();
        const bool hot = tone == QLatin1String("warn") && reasons.contains(QStringLiteral("hot"));
        const QVariant details = action(QStringLiteral("cp:hardware/storage/") + key, Words::tr("Details"));
        if (hot) {
            QVariantMap f = finding(QStringLiteral("disk.hot.") + key, QStringLiteral("disk"), QStringLiteral("warn"), Words::tr("%1 is running hot").arg(label),
                                    d.value(QStringLiteral("text")).toString(), 45, {details});
            f.insert(QStringLiteral("short"), Words::tr("A disk runs hot"));
            out << f;
            continue;
        }
        // An early warning or worse: a copy comes first, so the first button is Backup's
        const QVariant backup = l.backupSetUp ? action(QStringLiteral("do:health:backup"), Words::tr("Back up now"), true)
                                              : action(QStringLiteral("cp:backup"), Words::tr("Set up Backup"), true);
        QString text = d.value(QStringLiteral("text")).toString();
        int weeksGrew = 0;
        for (const QJsonValue &g : l.growthOf.value(key).toArray()) weeksGrew += g.toDouble() > 0 ? 1 : 0;
        if (weeksGrew > 1) text += QLatin1Char(' ') + Words::tr("It has grown in %n of the last 8 weeks.", nullptr, weeksGrew);
        if (tone == QLatin1String("warn"))
            text += QLatin1Char(' ') + (l.backupSetUp ? Words::tr("Keep your backup current, and plan a new drive.")
                                                      : Words::tr("Keep a second copy of what’s on it, and plan a new drive."));
        QVariantMap f = finding(QStringLiteral("disk.") + key, QStringLiteral("disk"), tone,
                                tone == QLatin1String("bad") ? Words::tr("%1 may fail soon").arg(label) : Words::tr("Early warning from %1").arg(label), text,
                                tone == QLatin1String("bad") ? 100 : 70, {backup, details});
        f.insert(QStringLiteral("short"), tone == QLatin1String("bad") ? Words::tr("A disk may fail soon") : Words::tr("Early warning from a disk"));
        out << f;
    }

    const Battery &b = l.battery;
    const int h = b.health();
    if (b.here && h >= 0 && h < 80) {
        const bool worn = h < 50;
        QString text = worn ? Words::tr("A full charge lasts about half as long as when it was new, or less. A new battery brings that back.")
                            : Words::tr("A full charge lasts less than when it was new; that’s how batteries age.");
        if (b.limitSupported && b.limit > 80) text += QLatin1Char(' ') + Words::tr("Stopping the charge at 80% makes it last longer.");
        QVariantMap f = finding(QStringLiteral("battery.worn"), QStringLiteral("battery"), worn ? QStringLiteral("warn") : QStringLiteral("info"),
                                Words::tr("The battery holds %1% of what it did new").arg(h), text, worn ? 40 : 15,
                                {action(QStringLiteral("cp:power"), Words::tr("Open Power"), true)});
        f.insert(QStringLiteral("short"), Words::tr("Battery at %1% of new").arg(h));
        out << f;
    }
    return out;
}

QVariantList fine(const Look &l)
{
    QVariantList out;
    for (const QVariant &v : l.disks) {
        const QVariantMap d = v.toMap();
        if (d.value(QStringLiteral("tone")).toString() != QLatin1String("ok")) continue;
        out << doctor::fine(QStringLiteral("disk"), Words::tr("%1: %2").arg(d.value(QStringLiteral("label")).toString(), d.value(QStringLiteral("pill")).toString()));
    }
    const int h = l.battery.health();
    if (l.battery.here && h >= 80) out << doctor::fine(QStringLiteral("battery"), Words::tr("The battery holds %1% of what it did new").arg(qMin(h, 100)));
    return out;
}

QVariantMap glance(const Look &l)
{
    QVariantList rows;
    QString tone = QStringLiteral("none");
    auto worse = [&tone](const QString &t) {
        if (rankOf(t) < rankOf(tone)) tone = t;
    };
    // The disk to show: the worst, else the computer's own (disks() sorts them so)
    if (!l.disks.isEmpty()) {
        const QVariantMap d = l.disks.first().toMap();
        const int left = d.value(QStringLiteral("lifeLeft")).toInt();
        const QString t = d.value(QStringLiteral("tone")).toString();
        for (const QVariant &v : l.disks) worse(v.toMap().value(QStringLiteral("tone")).toString());
        rows << QVariantMap{{QStringLiteral("name"), left >= 0 ? Words::tr("Disk worn") : Words::tr("Disk")},
                            {QStringLiteral("value"), left >= 0 ? 100 - left : -1},
                            {QStringLiteral("text"), t == QLatin1String("ok") && left >= 0 ? Words::tr("%1% used").arg(100 - left) : d.value(QStringLiteral("pill")).toString()},
                            {QStringLiteral("tone"), t}};
    }
    const int h = l.battery.health();
    if (l.battery.here && h >= 0) {
        const QString t = h < 50 ? QStringLiteral("warn") : QStringLiteral("ok");
        worse(t);
        rows << QVariantMap{{QStringLiteral("name"), Words::tr("Battery holds")}, {QStringLiteral("value"), qMin(h, 100)},
                            {QStringLiteral("text"), QStringLiteral("%1%").arg(qMin(h, 100))}, {QStringLiteral("tone"), t}};
    }
    const QString toneText = tone == QLatin1String("bad") ? Words::tr("Do it today") : tone == QLatin1String("warn") ? Words::tr("Worth a look")
                           : tone == QLatin1String("ok") ? Words::tr("Fine", "result") : Words::tr("Not reported");
    // Only the disks that report count: a virtual disk is listed but says nothing
    int n = 0;
    for (const QVariant &v : l.disks) n += v.toMap().value(QStringLiteral("tone")).toString() != QLatin1String("none");
    const QString foot = !l.reportRead ? Words::tr("Disk health isn’t reported here")
                       : n == 0 ? Words::tr("No disk reports its health")
                       : n == 1 ? Words::tr("1 disk, from its own report") : Words::tr("%n disks, from their own reports", nullptr, n);
    return {{QStringLiteral("tone"), tone}, {QStringLiteral("toneText"), toneText}, {QStringLiteral("foot"), foot}, {QStringLiteral("rows"), rows}};
}
}
