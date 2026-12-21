#include "copyplan.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>
#include <algorithm>

namespace lockers::copies
{
namespace
{
QDateTime parseTime(const QString &text)
{
    // restic writes nanoseconds and an offset; Qt reads milliseconds
    static const QRegularExpression fraction(QStringLiteral("(\\.\\d{3})\\d+"));
    QString t = text;
    t.replace(fraction, QStringLiteral("\\1"));
    QDateTime d = QDateTime::fromString(t, Qt::ISODateWithMs);
    if (!d.isValid()) d = QDateTime::fromString(t, Qt::ISODate);
    return d;
}

constexpr int kDays = 30, kWeeks = 520;
constexpr qint64 kUnfinishedSecs = 24 * 3600;
}

bool Copy::complete() const { return part(QStringLiteral("settings")) != nullptr; }

const Part *Copy::part(const QString &name) const
{
    for (const Part &p : parts)
        if (p.part == name) return &p;
    return nullptr;
}

qint64 Copy::added() const
{
    qint64 n = 0;
    for (const Part &p : parts) n += p.added;
    return n;
}

qint64 Copy::bytes() const
{
    qint64 n = 0;
    for (const Part &p : parts) n += p.bytes;
    return n;
}

QString idFor(const QDateTime &utc) { return utc.toUTC().toString(QStringLiteral("yyyyMMdd'T'HHmmss'Z'")); }

QDateTime timeOf(const QString &id)
{
    QDateTime t = QDateTime::fromString(id, QStringLiteral("yyyyMMdd'T'HHmmss'Z'"));
    t.setTimeZone(QTimeZone::UTC);
    return t;
}

QList<Part> parseSnapshots(const QByteArray &json)
{
    QList<Part> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(json).array()) {
        const QJsonObject o = v.toObject();
        Part p;
        bool ours = false;
        for (const QJsonValue &t : o.value(QLatin1String("tags")).toArray()) {
            const QString tag = t.toString();
            if (tag == QLatin1String("zirah-locker")) ours = true;
            else if (tag.startsWith(QLatin1String("locker="))) p.locker = tag.mid(7);
            else if (tag.startsWith(QLatin1String("part="))) p.part = tag.mid(5);
            else if (tag.startsWith(QLatin1String("copy="))) p.copy = tag.mid(5);
            else if (tag.startsWith(QLatin1String("kind="))) p.kind = tag.mid(5);
        }
        if (!ours || p.locker.isEmpty() || p.part.isEmpty() || !timeOf(p.copy).isValid()) continue;
        p.snapshot = o.value(QLatin1String("id")).toString();
        p.time = parseTime(o.value(QLatin1String("time")).toString());
        for (const QJsonValue &x : o.value(QLatin1String("paths")).toArray()) p.paths << x.toString();
        const QJsonObject s = o.value(QLatin1String("summary")).toObject();
        p.added = s.value(QLatin1String("data_added_packed")).toInteger(s.value(QLatin1String("data_added")).toInteger());
        p.bytes = s.value(QLatin1String("total_bytes_processed")).toInteger();
        out << p;
    }
    return out;
}

QList<Copy> group(const QList<Part> &parts)
{
    QMap<QPair<QString, QString>, Copy> byId;
    for (const Part &p : parts) {
        Copy &c = byId[qMakePair(p.locker, p.copy)];
        c.locker = p.locker;
        c.id = p.copy;
        c.time = timeOf(p.copy);
        if (c.kind.isEmpty()) c.kind = p.kind;
        // The same part twice (a retry that wrote one after all): the newest counts
        bool replaced = false;
        for (Part &q : c.parts)
            if (q.part == p.part && (p.part != QLatin1String("data") || q.paths == p.paths)) {
                if (p.time > q.time) q = p;
                replaced = true;
            }
        if (!replaced) c.parts << p;
    }
    QList<Copy> out = byId.values();
    std::sort(out.begin(), out.end(), [](const Copy &a, const Copy &b) {
        return a.locker != b.locker ? a.locker < b.locker : a.time < b.time;
    });
    return out;
}

Thinning thin(const QList<Copy> &copies, const QDateTime &now, const QStringList &lockers)
{
    Thinning out;
    QMap<QString, QList<const Copy *>> byLocker;
    for (const Copy &c : copies)
        if (lockers.isEmpty() || lockers.contains(c.locker)) byLocker[c.locker] << &c;
    QSet<QString> keepSnaps;
    for (auto it = byLocker.begin(); it != byLocker.end(); ++it) {
        QList<const Copy *> list = it.value();
        std::sort(list.begin(), list.end(), [](const Copy *a, const Copy *b) { return a->time > b->time; });   // newest first
        QSet<const Copy *> keep;
        QSet<QDate> days;
        QSet<QPair<int, int>> weeks;
        bool newest = true;
        for (const Copy *c : list) {
            if (!c->complete()) continue;
            const QDate day = c->time.toLocalTime().date();
            int year = 0;
            const int week = day.weekNumber(&year);
            bool k = newest;
            newest = false;
            if (!days.contains(day) && days.size() < kDays) { days.insert(day); k = true; }
            if (!weeks.contains(qMakePair(year, week)) && weeks.size() < kWeeks) { weeks.insert(qMakePair(year, week)); k = true; }
            if (k) keep.insert(c);
        }
        for (const Copy *c : list) {
            // A copy still being made is newer than a day: it stays
            if (keep.contains(c) || (!c->complete() && c->time.secsTo(now) < kUnfinishedSecs)) {
                for (const Part &p : c->parts) keepSnaps.insert(p.snapshot);
                continue;
            }
            out.dropped << c->locker + u' ' + c->id;
            for (const Part &p : c->parts) out.forget << p.snapshot;
        }
    }
    // A snapshot that a kept copy also uses never goes
    out.forget.erase(std::remove_if(out.forget.begin(), out.forget.end(), [&](const QString &s) { return keepSnaps.contains(s); }), out.forget.end());
    out.forget.removeDuplicates();
    return out;
}

QJsonObject toJson(const QList<Copy> &copies)
{
    QMap<QString, QJsonArray> byLocker;
    QMap<QString, QString> kinds;
    for (auto it = copies.crbegin(); it != copies.crend(); ++it) {
        const Copy &c = *it;
        QJsonArray parts;
        for (const Part &p : c.parts)
            parts << QJsonObject{{"part", p.part}, {"snapshot", p.snapshot}, {"added", p.added}, {"bytes", p.bytes},
                                 {"paths", QJsonArray::fromStringList(p.paths)}};
        byLocker[c.locker] << QJsonObject{{"id", c.id}, {"time", c.time.toUTC().toString(Qt::ISODate)}, {"complete", c.complete()},
                                          {"added", c.added()}, {"bytes", c.bytes()}, {"parts", parts}};
        if (!c.kind.isEmpty()) kinds[c.locker] = c.kind;
    }
    QJsonArray lockers;
    for (auto it = byLocker.begin(); it != byLocker.end(); ++it)
        lockers << QJsonObject{{"name", it.key()}, {"kind", kinds.value(it.key())}, {"copies", it.value()}};
    return QJsonObject{{"lockers", lockers}};
}
}
