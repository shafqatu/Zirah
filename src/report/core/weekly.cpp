// SPDX-License-Identifier: GPL-3.0-or-later
#include "weekly.h"

#include <QHash>
#include <QMap>

#include <algorithm>

namespace weekly
{
namespace
{
QString iso(const QDate &d) { return d.toString(Qt::ISODate); }

qint64 num(const QJsonObject &o, const char *k, qint64 otherwise = 0)
{
    const QJsonValue v = o.value(QLatin1String(k));
    return v.isDouble() ? v.toInteger(qint64(v.toDouble())) : otherwise;
}
QString str(const QJsonObject &o, const char *k) { return o.value(QLatin1String(k)).toString(); }

// The lists that come with Zirah ("list:trackers", "list:malware")
bool onList(const QString &why) { return why.startsWith(QLatin1String("list:")); }

// A number without a name changes from day to day (a call, a game, a shared
// download): the country stands for it
QString placeKey(const QJsonObject &p)
{
    return p.value(QLatin1String("address")).toBool() ? u'@' + str(p, "country") : str(p, "host");
}

constexpr int kPlacesADay = 400;    // an app that goes to more in a day is counted, not listed
constexpr int kPlacesAWeek = 60;
constexpr int kMissedBackups = 4;   // days the computer was on without one, before a gap is worth a word
}

// ---- weeks ----------------------------------------------------------------------

QString Week::key() const { return QStringLiteral("%1-W%2").arg(year).arg(number, 2, 10, QLatin1Char('0')); }

QDate Week::monday() const
{
    if (!valid()) return {};
    // 4 January is always in week 1
    const QDate jan4(year, 1, 4);
    return jan4.addDays(1 - jan4.dayOfWeek() + (number - 1) * 7);
}

Week Week::of(const QDate &day)
{
    Week w;
    if (day.isValid()) w.number = day.weekNumber(&w.year);
    return w;
}

Week Week::fromKey(const QString &key)
{
    Week w;
    if (key.size() != 8 || key.mid(4, 2) != QLatin1String("-W")) return w;
    bool a = false, b = false;
    w.year = key.left(4).toInt(&a);
    w.number = key.mid(6).toInt(&b);
    if (!a || !b || w.year < 2000 || w.number < 1 || w.number > 53 || of(w.monday()).key() != key) return {};
    return w;
}

Week lastWeek(const QDate &today) { return Week::of(today.addDays(-7)); }

// ---- a day ------------------------------------------------------------------------

QList<Use> usesOn(const QDate &day, const QJsonArray &log, const QDateTime &now)
{
    QList<Use> out;
    // (the first moment of the next day, which isn't always 24 hours on)
    const QDateTime begins = day.startOfDay(), ends = day.addDays(1).startOfDay();
    for (const QJsonValue &v : log) {
        const QJsonObject o = v.toObject();
        const QString what = str(o, "what");
        if (what != QLatin1String("camera") && what != QLatin1String("mic") && what != QLatin1String("screen")) continue;
        QDateTime from = QDateTime::fromString(str(o, "from"), Qt::ISODate);
        QDateTime to = str(o, "to").isEmpty() ? now : QDateTime::fromString(str(o, "to"), Qt::ISODate);
        if (!from.isValid() || !to.isValid() || from > now) continue;
        // The clock went back an hour while it was on: 02:50 to 02:10 is 20 minutes
        if (to < from) to = from.secsTo(to) > -3600 ? to.addSecs(3600) : from;
        from = std::max(from, begins);
        to = std::min(to, ends);
        if (from > to || (from == to && from == ends)) continue;
        if (from == to && from.date() != day) continue;
        out.append({what, str(o, "app"), from.time().toString(QStringLiteral("HH:mm")), int(std::clamp<qint64>(from.secsTo(to), 0, 25 * 3600))});
    }
    return out;
}

static QJsonObject netSum(const DaySources &s)
{
    const bool went = s.parts.contains(QLatin1String("went")), stopped = s.parts.contains(QLatin1String("stopped"));
    QJsonArray apps;
    QSet<QString> companies;
    for (const QJsonValue &v : s.net.value(QLatin1String("apps")).toArray()) {
        const QJsonObject a = v.toObject();
        const QString key = str(a, "key"), name = str(a, "name"), kind = str(a, "kind");
        if (key.isEmpty()) continue;
        const QString cls = classOf(key, kind, name, s.categories ? s.categories(key) : QStringList());
        QJsonObject app{{"key", key}, {"name", name}, {"icon", a.value(QLatin1String("icon"))}, {"kind", kind}, {"cls", cls}};
        struct Sum { QString host, who, country, why; qint64 bytes = 0, up = 0; int n = 0, stopped = 0; bool address = false; };
        QHash<QString, Sum> places;
        QHash<QString, qint64> countries;
        qint64 bytes = 0, up = 0;
        int denied = 0;
        bool reached = false;
        for (const QJsonValue &sv : a.value(QLatin1String("sites")).toArray()) {
            const QJsonObject site = sv.toObject();
            const QString host = str(site, "host").toLower(), ip = str(site, "ip"), why = str(site, "why");
            const int n = int(num(site, "count")), no = int(std::min(num(site, "denied"), num(site, "count")));
            const Whose w = s.lookup ? s.lookup(host, ip) : Whose{};
            // This network's own printers, drives and computers aren't "online"
            if (w.country == QLatin1String("LAN")) continue;
            bytes += num(site, "bytes");
            up += num(site, "up");
            denied += no;
            if (n > no || num(site, "bytes") > 0) {
                reached = true;
                if (!w.country.isEmpty()) countries[w.country] += num(site, "bytes");
            }
            if (no > 0 && onList(why)) companies.insert(siteOf(host.isEmpty() ? ip : host));
            // What the person chose to open is never written down, not even its count of places
            if (!namesKept(cls)) continue;
            // A number without a name isn't kept: its country stands for it (placeKey)
            const bool address = host.isEmpty() || host == ip;
            Sum &p = places[address ? u'@' + w.country : host];
            p.host = address ? QString() : host;
            p.address = address;
            p.who = w.who;
            if (p.country.isEmpty() || num(site, "bytes") > p.bytes) p.country = w.country;
            p.bytes += num(site, "bytes");
            p.up += num(site, "up");
            p.n += n;
            p.stopped += no;
            if (no > 0 && (p.why.isEmpty() || onList(why))) p.why = why;
        }
        if (went) {
            app.insert(QStringLiteral("bytes"), bytes);
            app.insert(QStringLiteral("up"), up);
            app.insert(QStringLiteral("online"), reached);
            QJsonObject c;
            for (auto it = countries.constBegin(); it != countries.constEnd(); ++it) c.insert(it.key(), it.value());
            app.insert(QStringLiteral("countries"), c);
            if (s.changedOn && watched(cls) && s.changedOn(key) == s.day) app.insert(QStringLiteral("updated"), true);
        }
        if (stopped) app.insert(QStringLiteral("stopped"), denied);
        if (went && namesKept(cls)) {
            QList<Sum> list = places.values();
            std::sort(list.begin(), list.end(), [](const Sum &x, const Sum &y) { return x.bytes != y.bytes ? x.bytes > y.bytes : x.host < y.host; });
            QJsonArray out;
            int more = 0;
            for (const Sum &p : std::as_const(list)) {
                // With "What was stopped" off, places that were only tried aren't counted either
                if (!stopped && p.stopped >= p.n && p.bytes == 0) continue;
                if (out.size() >= kPlacesADay) { ++more; continue; }
                QJsonObject o{{"host", p.host}, {"country", p.country}, {"bytes", p.bytes}, {"up", p.up}, {"n", p.n}};
                if (!p.who.isEmpty()) o.insert(QStringLiteral("who"), p.who);
                if (p.address) o.insert(QStringLiteral("address"), true);
                if (stopped && p.stopped > 0) { o.insert(QStringLiteral("stopped"), p.stopped); o.insert(QStringLiteral("why"), p.why); }
                out.append(o);
            }
            app.insert(QStringLiteral("places"), out);
            if (more) app.insert(QStringLiteral("more"), more);
        }
        if (!reached && bytes == 0 && (denied == 0 || !stopped)) continue;
        apps.append(app);
    }
    QJsonObject net{{"apps", apps}};
    if (stopped) net.insert(QStringLiteral("companies"), int(companies.size()));
    return net;
}

QJsonObject sumDay(const DaySources &s, const QJsonObject &before)
{
    QJsonObject day{{"v", 1}, {"date", iso(s.day)}};
    auto on = [&](const char *p) { return s.parts.contains(QLatin1String(p)); };
    const bool today = s.now.date() == s.day;
    bool whole = s.over;

    if (on("went") || on("stopped")) {
        if (!s.net.isEmpty()) {
            day.insert(QStringLiteral("net"), netSum(s));
        } else {
            // The security service didn't answer: the sum from before, and once more next time
            if (before.contains(QLatin1String("net"))) day.insert(QStringLiteral("net"), before.value(QLatin1String("net")));
            if (s.day.daysTo(s.now.date()) <= 3) whole = false;
        }
    }
    if (on("used")) {
        // The shell's log keeps 8 days: one counted late keeps what was counted
        // before, and one from before the counting began says nothing
        const bool inLog = s.day.daysTo(s.now.date()) <= 7, had = before.contains(QLatin1String("used"));
        QJsonArray list;
        for (const Use &u : usesOn(s.day, s.uses, s.usesUntil.isValid() ? s.usesUntil : s.now))
            list.append(QJsonObject{{"what", u.what}, {"app", u.app}, {"from", u.from}, {"secs", u.secs}});
        if (inLog) day.insert(QStringLiteral("used"), list);
        else if (had) day.insert(QStringLiteral("used"), before.value(QLatin1String("used")));
    }
    if (on("updates")) {
        QJsonArray list;
        for (const QJsonValue &v : s.history) {
            const QJsonObject h = v.toObject();
            const qint64 at = num(h, "time");
            const QDateTime when = at > 0 ? QDateTime::fromSecsSinceEpoch(at) : QDateTime::fromString(str(h, "time"), Qt::ISODate).toLocalTime();
            if (when.date() != s.day) continue;
            list.append(QJsonObject{{"event", str(h, "event")}, {"version", str(h, "version")}});
        }
        QJsonObject u{{"events", list}};
        const int had = int(num(before.value(QLatin1String("updates")).toObject(), "apps", -1));
        const int apps = std::max(s.appsUpdated, had);
        if (apps >= 0) u.insert(QStringLiteral("apps"), apps);
        day.insert(QStringLiteral("updates"), u);
    }
    if (on("files")) {
        QJsonObject f;
        const QJsonObject was = before.value(QLatin1String("files")).toObject();
        const bool backups = s.backup.value(QLatin1String("on")).toBool();
        const qint64 a = s.day.startOfDay().toSecsSinceEpoch(), b = s.day.addDays(1).startOfDay().toSecsSinceEpoch();
        QString state = backups ? QStringLiteral("none") : QStringLiteral("off");
        qint64 last = 0;
        for (const QJsonValue &v : s.backup.value(QLatin1String("times")).toArray()) {
            const qint64 t = v.toInteger();
            if (t >= a && t < b) state = QStringLiteral("ok");
            if (t < b) last = std::max(last, t);
        }
        if (state == QLatin1String("none")) {
            const QString why = s.backup.value(QLatin1String("missed")).toObject().value(iso(s.day)).toString();
            if (!why.isEmpty()) state = why;
        }
        // A backup made and thinned away since was still made
        if (str(was, "backup") == QLatin1String("ok")) state = QStringLiteral("ok");
        f.insert(QStringLiteral("backup"), state);
        if (last > 0) f.insert(QStringLiteral("last"), iso(QDateTime::fromSecsSinceEpoch(last).date()));
        const qint64 versions = today && s.versions >= 0 ? s.versions : num(was, "versions", -1);
        if (versions >= 0) f.insert(QStringLiteral("versions"), versions);
        day.insert(QStringLiteral("files"), f);
    }
    if (on("computer")) {
        QJsonObject c;
        const QJsonObject was = before.value(QLatin1String("computer")).toObject();
        // How full the disk is and how it does are only known while it's today
        const qint64 used = today && s.diskTotal > 0 ? s.diskUsed : num(was, "used", -1), total = today && s.diskTotal > 0 ? s.diskTotal : num(was, "total", -1);
        if (total > 0) { c.insert(QStringLiteral("used"), used); c.insert(QStringLiteral("total"), total); }
        const QString health = today && !s.health.isEmpty() ? s.health : str(was, "health");
        if (!health.isEmpty()) c.insert(QStringLiteral("health"), health);
        // A crash file made and tidied away since still counts. What the diary says
        // is all it says: an app that was left out of it or cleared since is gone
        QJsonObject crashes = was.value(QLatin1String("crashes")).toObject();
        if (s.diary) for (const QString &k : crashes.keys()) if (crashes.value(k).isObject()) crashes.remove(k);
        for (auto it = s.crashes.constBegin(); it != s.crashes.constEnd(); ++it)
            crashes.insert(it.key(), it->name.isEmpty() ? QJsonValue(std::max<qint64>(it->n, crashes.value(it.key()).toInteger()))
                                                        : QJsonValue(QJsonObject{{"n", it->n}, {"name", it->name}, {"icon", it->icon}}));
        c.insert(QStringLiteral("crashes"), crashes);
        if (s.diaryLate && s.day.daysTo(s.now.date()) <= 3) whole = false;
        const qint64 starts = std::max<qint64>(s.starts, num(was, "starts", -1));
        if (starts >= 0) c.insert(QStringLiteral("starts"), starts);
        // The monthly check-up: as it is now (a fix since takes its finding away), else as it was
        const QJsonObject doctor = !s.doctor.isEmpty() ? s.doctor : was.value(QLatin1String("doctor")).toObject();
        if (!doctor.isEmpty()) c.insert(QStringLiteral("doctor"), doctor);
        day.insert(QStringLiteral("computer"), c);
    }
    QJsonArray parts;
    for (const QString &p : kParts) if (s.parts.contains(p)) parts.append(p);
    day.insert(QStringLiteral("parts"), parts);
    day.insert(QStringLiteral("whole"), whole);
    return day;
}

void markNew(QJsonObject &day, const QHash<QDate, QJsonObject> &days)
{
    const QDate date = QDate::fromString(str(day, "date"), Qt::ISODate);
    QJsonObject net = day.value(QLatin1String("net")).toObject();
    QJsonArray apps = net.value(QLatin1String("apps")).toArray();
    if (!date.isValid() || apps.isEmpty()) return;
    struct Before { QSet<QString> hosts; int days = 0; QDate first; bool forgotten = false; };
    QHash<QString, Before> before;
    for (int i = 1; i <= kCompareDays; ++i) {
        const QDate d = date.addDays(-i);
        for (const QJsonValue &v : days.value(d).value(QLatin1String("net")).toObject().value(QLatin1String("apps")).toArray()) {
            const QJsonObject a = v.toObject();
            if (!watched(str(a, "cls")) || !a.contains(QLatin1String("places"))) continue;
            Before &b = before[str(a, "key")];
            ++b.days;
            b.first = d;
            for (const QJsonValue &p : a.value(QLatin1String("places")).toArray()) {
                b.forgotten |= p.toObject().value(QLatin1String("gone")).toBool();
                b.hosts.insert(placeKey(p.toObject()));
            }
        }
    }
    for (qsizetype i = 0; i < apps.size(); ++i) {
        QJsonObject a = apps.at(i).toObject();
        const auto b = before.constFind(str(a, "key"));
        // An app that only just came goes to new places, naturally: it's known
        // after three days online, the first a week ago. (And where its earlier
        // places were forgotten already, nobody can say what's new.)
        if (b == before.constEnd() || b->forgotten || b->days < 3 || b->first.daysTo(date) < 7) continue;
        QJsonArray places = a.value(QLatin1String("places")).toArray();
        bool any = false;
        for (qsizetype j = 0; j < places.size(); ++j) {
            QJsonObject p = places.at(j).toObject();
            const bool fresh = !b->hosts.contains(placeKey(p));
            if (fresh == p.value(QLatin1String("new")).toBool()) continue;
            if (fresh) p.insert(QStringLiteral("new"), true);
            else p.remove(QStringLiteral("new"));
            places.replace(j, p);
            any = true;
        }
        if (!any) continue;
        a.insert(QStringLiteral("places"), places);
        apps.replace(i, a);
    }
    net.insert(QStringLiteral("apps"), apps);
    day.insert(QStringLiteral("net"), net);
}

// ---- a week -----------------------------------------------------------------------

namespace
{
struct PlaceSum
{
    QString host, who, country, why;
    qint64 bytes = 0, up = 0;
    int n = 0, stopped = 0;
    bool address = false, fresh = false, gone = false;
    QDate first, last;
    QSet<QDate> on;
};
struct AppSum
{
    QString key, name, icon, kind, cls;
    qint64 bytes = 0, up = 0;
    int stopped = 0, more = 0;
    bool online = false;
    qint64 days[7] = {};
    QList<QDate> updated;
    QHash<QString, PlaceSum> places;
    QHash<QString, qint64> countries;
};

// What one app did before the week, from its days' sums
struct Past
{
    QMap<QDate, int> counts;            // the days it went online → to how many places
    QSet<QString> sites;                // and whose (names not yet forgotten)
};

QJsonObject rowOf(const PlaceSum &p, const QDate &monday)
{
    QJsonObject o{{"host", p.address ? QString() : p.host}, {"country", p.country}, {"bytes", p.bytes}, {"up", p.up}, {"n", p.n},
                  {"first", int(monday.daysTo(p.first))}, {"last", iso(p.last)}};
    if (!p.who.isEmpty()) o.insert(QStringLiteral("who"), p.who);
    if (p.address) o.insert(QStringLiteral("address"), true);
    if (p.gone) o.insert(QStringLiteral("gone"), true);
    if (p.stopped > 0) { o.insert(QStringLiteral("stopped"), p.stopped); o.insert(QStringLiteral("why"), p.why); }
    if (p.fresh) o.insert(QStringLiteral("fresh"), true);
    return o;
}
bool letThrough(const PlaceSum &p) { return p.bytes > 0 || p.n > p.stopped; }

// "Tiny Tasks goes to 11 new places": only when one of the new places isn't one
// the app belongs to anyway
QJsonObject placesLook(const AppSum &a, const Past &past, const Week &w)
{
    const QDate monday = w.monday();
    if (!watched(a.cls)) return {};
    QList<const PlaceSum *> fresh;
    for (const PlaceSum &p : a.places) if (p.fresh && !p.gone) fresh << &p;
    if (fresh.isEmpty()) return {};
    const QSet<QString> &oldSites = past.sites;
    int strangers = 0, stopped = 0, unknown = 0;
    qint64 unknownUp = 0, unknownBytes = 0;
    QDate first;
    for (const PlaceSum *p : std::as_const(fresh)) {
        const bool own = isMaker(p->host, a.key, a.name) || (!p->address && oldSites.contains(siteOf(p->host)));
        if (!own) ++strangers;
        if (!letThrough(*p)) ++stopped;
        else if (!own && p->who.isEmpty()) { ++unknown; unknownUp += p->up; unknownBytes += p->bytes; }
        if (!own && (!first.isValid() || p->first < first)) first = p->first;
    }
    // One more well-known service isn't news; three are, and one nobody knows is
    if (strangers == 0 || (unknown == 0 && strangers < 3)) return {};
    std::sort(fresh.begin(), fresh.end(), [](const PlaceSum *x, const PlaceSum *y) {
        const bool lx = letThrough(*x), ly = letThrough(*y);
        if (lx != ly) return lx;
        if (x->who.isEmpty() != y->who.isEmpty()) return x->who.isEmpty();
        return x->bytes != y->bytes ? x->bytes > y->bytes : x->host < y->host;
    });
    QJsonArray rows;
    int companies = 0, tries = 0;
    for (const PlaceSum *p : std::as_const(fresh)) {
        // The ones on Zirah's lists share a row: how many, and how often they were tried
        if (!letThrough(*p) && onList(p->why)) { ++companies; tries += p->stopped; continue; }
        if (rows.size() >= 12) continue;
        QJsonObject r = rowOf(*p, monday);
        if (isMaker(p->host, a.key, a.name)) r.insert(QStringLiteral("maker"), true);
        if (!p->address && oldSites.contains(siteOf(p->host))) r.insert(QStringLiteral("usual"), true);
        rows.append(r);
    }
    // Ten days of places: three before the week, and the week
    QJsonArray chart;
    for (int i = -3; i < 7; ++i) {
        const QDate d = monday.addDays(i);
        int same = 0, open = 0, no = 0;
        if (i < 0) {
            same = past.counts.value(d);
        } else {
            for (const PlaceSum &p : a.places) {
                if (!p.on.contains(d)) continue;
                if (!p.fresh) ++same;
                else if (letThrough(p)) ++open;
                else ++no;
            }
        }
        chart.append(QJsonObject{{"date", iso(d)}, {"same", same}, {"open", open}, {"stopped", no}});
    }
    // "It went to 2, every day": the middle of its days before
    QList<int> counts = past.counts.values();
    std::sort(counts.begin(), counts.end());
    QDate updated;
    for (const QDate &d : a.updated) if (d <= first && (!updated.isValid() || d > updated)) updated = d;
    QJsonObject look{{"id", QStringLiteral("places|") + a.key}, {"kind", "places"}, {"app", QJsonObject{{"key", a.key}, {"name", a.name}, {"icon", a.icon}, {"kind", a.kind}}},
                     {"fresh", int(fresh.size())}, {"stopped", stopped}, {"unknown", unknown}, {"unknownUp", unknownUp}, {"unknownBytes", unknownBytes},
                     {"usual", counts.isEmpty() ? 0 : counts.at(counts.size() / 2)}, {"since", iso(first)}, {"rows", rows}, {"chart", chart}};
    if (companies) { look.insert(QStringLiteral("companies"), companies); look.insert(QStringLiteral("tries"), tries); }
    if (updated.isValid()) look.insert(QStringLiteral("updated"), iso(updated));
    // What got data out to a place nobody knows comes first
    look.insert(QStringLiteral("weight"), unknown > 0 && unknownUp >= 1000000 ? 90 : unknown > 0 ? 60 : 40);
    return look;
}
}

QJsonObject sumWeek(const Week &w, const QHash<QDate, QJsonObject> &days, int sites, const QSet<QString> &known)
{
    const QDate monday = w.monday();
    QJsonObject week{{"v", 1}, {"week", w.key()}, {"from", iso(monday)}, {"to", iso(w.sunday())}};
    QJsonArray dayList, looks;
    QSet<QString> parts;
    for (int i = 0; i < 7; ++i) {
        const QJsonObject d = days.value(monday.addDays(i));
        for (const QJsonValue &p : d.value(QLatin1String("parts")).toArray()) parts.insert(p.toString());
        dayList.append(!d.isEmpty() && (num(d.value(QLatin1String("computer")).toObject(), "starts", 0) > 0
                                        || !d.value(QLatin1String("net")).toObject().value(QLatin1String("apps")).toArray().isEmpty()));
    }
    week.insert(QStringLiteral("days"), dayList);

    // ---- where the apps went, and what was stopped ----
    QHash<QString, Past> past;
    qint64 usualStopped = 0;
    int usualDays = 0;
    for (int i = 1; i <= kCompareDays; ++i) {
        const QDate d = monday.addDays(-i);
        const QJsonObject day = days.value(d);
        const QJsonObject net = day.value(QLatin1String("net")).toObject();
        if (!day.contains(QLatin1String("net"))) continue;
        const QJsonArray apps = net.value(QLatin1String("apps")).toArray();
        const bool counted = net.contains(QLatin1String("companies"));
        // (since the first of them with anything in it: before that Zirah wasn't here)
        if (!apps.isEmpty()) usualDays = i;
        for (const QJsonValue &v : apps) {
            const QJsonObject a = v.toObject();
            if (counted) usualStopped += num(a, "stopped");
            if (!a.contains(QLatin1String("places"))) continue;
            Past &p = past[str(a, "key")];
            const QJsonArray places = a.value(QLatin1String("places")).toArray();
            p.counts[d] = int(places.size());
            for (const QJsonValue &pv : places) if (const QString h = str(pv.toObject(), "host"); !h.isEmpty()) p.sites.insert(siteOf(h));
        }
    }
    QHash<QString, AppSum> apps;
    int companies = 0;
    for (int i = 0; i < 7; ++i) {
        const QDate d = monday.addDays(i);
        const QJsonObject net = days.value(d).value(QLatin1String("net")).toObject();
        companies = std::max(companies, int(num(net, "companies")));
        for (const QJsonValue &v : net.value(QLatin1String("apps")).toArray()) {
            const QJsonObject o = v.toObject();
            AppSum &a = apps[str(o, "key")];
            a.key = str(o, "key");
            a.name = str(o, "name");
            if (!str(o, "icon").isEmpty()) a.icon = str(o, "icon");
            a.kind = str(o, "kind");
            a.cls = str(o, "cls");
            a.bytes += num(o, "bytes");
            a.up += num(o, "up");
            a.stopped += int(num(o, "stopped"));
            a.online |= o.value(QLatin1String("online")).toBool();
            a.more = std::max(a.more, int(num(o, "more")));
            a.days[i] += num(o, "bytes");
            if (o.value(QLatin1String("updated")).toBool()) a.updated << d;
            const QJsonObject c = o.value(QLatin1String("countries")).toObject();
            for (auto it = c.constBegin(); it != c.constEnd(); ++it) a.countries[it.key()] += it.value().toInteger();
            for (const QJsonValue &pv : o.value(QLatin1String("places")).toArray()) {
                const QJsonObject po = pv.toObject();
                PlaceSum &p = a.places[placeKey(po) + (po.value(QLatin1String("gone")).toBool() ? u'#' + QString::number(a.places.size()) : QString())];
                p.host = str(po, "host");
                p.address = po.value(QLatin1String("address")).toBool();
                p.gone = po.value(QLatin1String("gone")).toBool();
                if (!str(po, "who").isEmpty()) p.who = str(po, "who");
                if (p.country.isEmpty() || num(po, "bytes") > p.bytes) p.country = str(po, "country");
                p.bytes += num(po, "bytes");
                p.up += num(po, "up");
                p.n += int(num(po, "n"));
                p.stopped += int(num(po, "stopped"));
                if (!str(po, "why").isEmpty()) p.why = str(po, "why");
                if (!p.first.isValid()) {
                    p.first = d;
                    p.fresh = po.value(QLatin1String("new")).toBool();   // (markNew)
                }
                p.last = d;
                p.on.insert(d);
            }
        }
    }
    const bool went = parts.contains(QStringLiteral("went")), stopped = parts.contains(QStringLiteral("stopped"));
    if (went || stopped) {
        QSet<QString> countries;
        qint64 bytes = 0;
        int online = 0, no = 0, roaming = 0, byYou = 0;
        QList<AppSum> list = apps.values();
        for (const AppSum &a : std::as_const(list)) {
            bytes += a.bytes;
            no += a.stopped;
            online += a.online ? 1 : 0;
            for (auto it = a.countries.constBegin(); it != a.countries.constEnd(); ++it) countries.insert(it.key());
            for (const PlaceSum &x : std::as_const(a.places)) if (x.why == QLatin1String("you")) byYou += x.stopped;
            if (went) {
                const QJsonObject look = placesLook(a, past.value(a.key), w);
                if (!look.isEmpty()) { looks.append(look); ++roaming; }
            }
        }
        std::sort(list.begin(), list.end(), [](const AppSum &x, const AppSum &y) {
            return x.bytes != y.bytes ? x.bytes > y.bytes : x.stopped != y.stopped ? x.stopped > y.stopped : x.key < y.key;
        });
        QJsonArray out;
        for (const AppSum &a : std::as_const(list)) {
            QJsonObject o{{"key", a.key}, {"name", a.name}, {"icon", a.icon}, {"kind", a.kind}, {"cls", a.cls}};
            if (went) {
                o.insert(QStringLiteral("bytes"), a.bytes);
                o.insert(QStringLiteral("up"), a.up);
                o.insert(QStringLiteral("online"), a.online);
                o.insert(QStringLiteral("days"), QJsonArray{a.days[0], a.days[1], a.days[2], a.days[3], a.days[4], a.days[5], a.days[6]});
                QList<QPair<qint64, QString>> cs;
                for (auto it = a.countries.constBegin(); it != a.countries.constEnd(); ++it) cs.append({it.value(), it.key()});
                std::sort(cs.begin(), cs.end(), [](const auto &x, const auto &y) { return x.first != y.first ? x.first > y.first : x.second < y.second; });
                QJsonArray codes;
                for (const auto &c : std::as_const(cs)) codes.append(c.second);
                o.insert(QStringLiteral("countries"), codes);
                if (namesKept(a.cls)) {
                    QList<PlaceSum> ps = a.places.values();
                    std::sort(ps.begin(), ps.end(), [](const PlaceSum &x, const PlaceSum &y) {
                        return x.bytes != y.bytes ? x.bytes > y.bytes : x.n != y.n ? x.n > y.n : x.host < y.host;
                    });
                    QJsonArray places;
                    int more = a.more;
                    for (const PlaceSum &p : std::as_const(ps)) {
                        if (places.size() >= kPlacesAWeek) { ++more; continue; }
                        QJsonObject r = rowOf(p, monday);
                        if (isMaker(p.host, a.key, a.name)) r.insert(QStringLiteral("maker"), true);
                        places.append(r);
                    }
                    o.insert(QStringLiteral("places"), places);
                    if (more) o.insert(QStringLiteral("more"), more);
                }
            }
            if (stopped) o.insert(QStringLiteral("stopped"), a.stopped);
            out.append(o);
        }
        QJsonObject net{{"apps", out}};
        if (went) {
            net.insert(QStringLiteral("bytes"), bytes);
            net.insert(QStringLiteral("online"), online);
            net.insert(QStringLiteral("roaming"), roaming);
            QStringList cs(countries.constBegin(), countries.constEnd());
            cs.sort();
            net.insert(QStringLiteral("countries"), QJsonArray::fromStringList(cs));
        }
        if (stopped) {
            net.insert(QStringLiteral("stopped"), no);
            net.insert(QStringLiteral("byYou"), byYou);
            net.insert(QStringLiteral("companies"), sites >= 0 ? std::max(sites, companies) : companies);
            // A week's worth, from the days there are
            if (usualDays >= 7) net.insert(QStringLiteral("usualStopped"), qRound64(double(usualStopped) / usualDays * 7));
        }
        net.insert(QStringLiteral("compared"), usualDays);
        week.insert(QStringLiteral("net"), net);
    }

    // ---- the camera, the microphone, the screen ----
    if (parts.contains(QStringLiteral("used"))) {
        QJsonObject used;
        QJsonArray list;
        QSet<QString> before = known;
        int usedDays = 0;
        for (int i = 1; i <= kCompareDays; ++i) {
            const QJsonObject day = days.value(monday.addDays(-i));
            if (day.contains(QLatin1String("used"))) ++usedDays;
            for (const QJsonValue &v : day.value(QLatin1String("used")).toArray()) before.insert(str(v.toObject(), "what") + u'|' + str(v.toObject(), "app"));
        }
        for (const QString &what : {QStringLiteral("camera"), QStringLiteral("mic"), QStringLiteral("screen")}) {
            QJsonArray secs;
            for (int i = 0; i < 7; ++i) {
                qint64 sum = 0;
                for (const QJsonValue &v : days.value(monday.addDays(i)).value(QLatin1String("used")).toArray())
                    if (str(v.toObject(), "what") == what) sum += num(v.toObject(), "secs");
                secs.append(sum);
            }
            used.insert(what, secs);
        }
        // Each app's use of each, a day at a time; the camera and the microphone
        // together in one app are a call
        struct One { QString what, app, from; int day = 0, secs = 0, times = 0; bool call = false; };
        QList<One> all;
        for (int i = 0; i < 7; ++i) {
            QMap<QString, One> m;
            for (const QJsonValue &v : days.value(monday.addDays(i)).value(QLatin1String("used")).toArray()) {
                const QJsonObject o = v.toObject();
                One &x = m[str(o, "what") + u'|' + str(o, "app")];
                if (x.times == 0) { x.what = str(o, "what"); x.app = str(o, "app"); x.from = str(o, "from"); x.day = i; }
                x.secs += int(num(o, "secs"));
                ++x.times;
            }
            for (auto it = m.begin(); it != m.end(); ++it)
                if (it->what != QLatin1String("screen")) it->call = m.contains((it->what == QLatin1String("camera") ? QStringLiteral("mic|") : QStringLiteral("camera|")) + it->app);
            all += m.values();
        }
        std::stable_sort(all.begin(), all.end(), [](const One &x, const One &y) { return x.secs > y.secs; });
        QSet<QString> said;
        for (const One &x : std::as_const(all)) {
            const QString k = x.what + u'|' + x.app;
            QJsonObject o{{"what", x.what}, {"app", x.app}, {"day", x.day}, {"from", x.from}, {"secs", x.secs}, {"times", x.times}};
            if (x.call) o.insert(QStringLiteral("call"), true);
            // The first time, once there are three weeks of days to say so from
            if (usedDays >= 21 && !before.contains(k) && x.what != QLatin1String("screen") && !said.contains(x.app)) {
                said.insert(x.app);
                o.insert(QStringLiteral("firstTime"), true);
                looks.append(QJsonObject{{"id", QStringLiteral("used|") + x.app}, {"kind", "used"}, {"what", x.what}, {"used", x.app}, {"day", x.day},
                                         {"secs", x.secs}, {"call", x.call}, {"weight", 50}});
            }
            list.append(o);
        }
        used.insert(QStringLiteral("list"), list);
        week.insert(QStringLiteral("used"), used);
    }

    // ---- updates ----
    if (parts.contains(QStringLiteral("updates"))) {
        QJsonArray events;
        int appsUpdated = 0;
        bool knownApps = false;
        for (int i = 0; i < 7; ++i) {
            const QJsonObject u = days.value(monday.addDays(i)).value(QLatin1String("updates")).toObject();
            if (u.contains(QLatin1String("apps"))) { knownApps = true; appsUpdated += int(num(u, "apps")); }
            for (const QJsonValue &v : u.value(QLatin1String("events")).toArray()) {
                QJsonObject e = v.toObject();
                e.insert(QStringLiteral("day"), i);
                events.append(e);
                const QString what = str(e, "event");
                if (what == QLatin1String("went-back"))
                    looks.append(QJsonObject{{"id", QStringLiteral("back|") + str(e, "version")}, {"kind", "back"}, {"version", str(e, "version")}, {"day", i}, {"weight", 70}});
            }
        }
        QJsonObject u{{"events", events}};
        if (knownApps) u.insert(QStringLiteral("apps"), appsUpdated);
        week.insert(QStringLiteral("updates"), u);
    }

    // ---- backups and older versions ----
    if (parts.contains(QStringLiteral("files"))) {
        QJsonArray states;
        int ok = 0, on = 0, could = 0;
        qint64 versions = -1;
        QDate last, firstOn;
        for (int i = -kCompareDays; i < 7; ++i) {
            const QJsonObject f = days.value(monday.addDays(i)).value(QLatin1String("files")).toObject();
            const QString state = str(f, "backup");
            if (state == QLatin1String("ok")) last = monday.addDays(i);
            if (const QDate l = QDate::fromString(str(f, "last"), Qt::ISODate); l.isValid() && (!last.isValid() || l > last)) last = l;
            if (!state.isEmpty() && state != QLatin1String("off") && !firstOn.isValid()) firstOn = monday.addDays(i);
            if (i < 0) continue;
            const bool awake = dayList.at(i).toBool();
            states.append(state.isEmpty() || (state == QLatin1String("none") && !awake) ? QStringLiteral("asleep") : state);
            if (state == QLatin1String("ok")) ++ok;
            if (!state.isEmpty() && state != QLatin1String("off")) { ++on; if (awake || state == QLatin1String("ok")) ++could; }
            if (f.contains(QLatin1String("versions"))) versions = num(f, "versions");
        }
        QJsonObject f{{"on", on > 0}, {"days", states}, {"ok", ok}, {"could", could}};
        if (versions >= 0) f.insert(QStringLiteral("versions"), versions);
        if (last.isValid()) f.insert(QStringLiteral("last"), iso(last));
        // Switched on, and a week or more between two, not counting the days the computer
        // was off: the gap that reaches into this week
        if (on > 0) {
            auto awakeOn = [&days](const QDate &d) {
                const QJsonObject o = days.value(d);
                return num(o.value(QLatin1String("computer")).toObject(), "starts") > 0
                       || !o.value(QLatin1String("net")).toObject().value(QLatin1String("apps")).toArray().isEmpty();
            };
            QDate from;
            for (int i = -kCompareDays; i < 0; ++i) {
                const QJsonObject o = days.value(monday.addDays(i)).value(QLatin1String("files")).toObject();
                if (str(o, "backup") == QLatin1String("ok")) from = monday.addDays(i);
                if (const QDate l = QDate::fromString(str(o, "last"), Qt::ISODate); l.isValid() && (!from.isValid() || l > from)) from = l;
            }
            if (!from.isValid()) from = firstOn;
            int gap = 0;
            QDate until;
            auto missed = [&](const QDate &to) {
                int n = 0;
                for (QDate d = from.addDays(1); d <= to && n < kMissedBackups; d = d.addDays(1))
                    // (travelling, the backup's password waits at home: nothing was missed)
                    n += awakeOn(d) && str(days.value(d).value(QLatin1String("files")).toObject(), "backup") != QLatin1String("travelling") ? 1 : 0;
                return n >= kMissedBackups;
            };
            for (int i = 0; i < 7; ++i) {
                const QDate d = monday.addDays(i);
                const bool made = states.at(i).toString() == QLatin1String("ok");
                if (!made && i < 6) continue;
                const int span = int(from.daysTo(d));
                if (span >= 7 && span > gap && missed(made ? d.addDays(-1) : d)) {
                    gap = span;
                    until = made ? d : QDate();
                }
                if (made) from = d;
            }
            if (gap >= 7) {
                f.insert(QStringLiteral("gap"), gap);
                f.insert(QStringLiteral("until"), iso(until));
                looks.append(QJsonObject{{"id", QStringLiteral("backup|") + w.key()}, {"kind", "backup"}, {"gap", gap}, {"until", iso(until)}, {"weight", 80}});
            }
        }
        week.insert(QStringLiteral("files"), f);
    }

    // ---- the computer ----
    if (parts.contains(QStringLiteral("computer"))) {
        QJsonObject c;
        struct Fell { Crash crash; int day = 0; };          // the last day of it
        QMap<QString, Fell> crashes;
        qint64 starts = 0, used = -1, total = -1, was = -1;
        QString health, healthWas;
        bool counted = false;
        QJsonObject doctor;                                  // the week's monthly check-up, if it found something
        int doctorDay = 0;
        for (int i = -kCompareDays; i < 7; ++i) {
            const QJsonObject d = days.value(monday.addDays(i)).value(QLatin1String("computer")).toObject();
            if (i < 0) {
                // The last reading from a week before Sunday, or the nearest after it
                if (num(d, "total", -1) > 0 && (i <= -1 || was < 0)) was = num(d, "used");
                if (!str(d, "health").isEmpty()) healthWas = str(d, "health");
                continue;
            }
            if (num(d, "total", -1) > 0) { used = num(d, "used"); total = num(d, "total"); }
            if (!str(d, "health").isEmpty()) health = str(d, "health");
            if (d.contains(QLatin1String("starts"))) { counted = true; starts += num(d, "starts"); }
            if (d.contains(QLatin1String("doctor"))) { doctor = d.value(QLatin1String("doctor")).toObject(); doctorDay = i; }
            const QJsonObject cr = d.value(QLatin1String("crashes")).toObject();
            for (auto it = cr.constBegin(); it != cr.constEnd(); ++it) {
                Fell &f = crashes[it.key()];
                const QJsonObject o = it.value().toObject();
                f.crash.n += o.isEmpty() ? it.value().toInt() : int(num(o, "n"));
                f.day = i;
                if (!str(o, "name").isEmpty()) { f.crash.name = str(o, "name"); f.crash.icon = str(o, "icon"); }
            }
        }
        if (counted) c.insert(QStringLiteral("starts"), starts);
        if (total > 0) {
            c.insert(QStringLiteral("used"), used);
            c.insert(QStringLiteral("total"), total);
            if (was >= 0) c.insert(QStringLiteral("more"), used - was);
            if (used >= total * 9 / 10) looks.append(QJsonObject{{"id", QStringLiteral("full|") + w.key()}, {"kind", "full"}, {"used", used}, {"total", total}, {"weight", 55}});
        }
        if (!health.isEmpty()) {
            c.insert(QStringLiteral("health"), health);
            if (health == QLatin1String("warn") || health == QLatin1String("bad"))
                looks.append(QJsonObject{{"id", QStringLiteral("disk|") + health}, {"kind", "disk"}, {"health", health}, {"new", health != healthWas},
                                         {"weight", health == QLatin1String("bad") ? 100 : 65}});
        }
        // Zirah Doctor only adds to "Worth a look" (pick P2): nothing when all is fine
        if (num(doctor, "n") > 0)
            looks.append(QJsonObject{{"id", QStringLiteral("doctor|") + w.key()}, {"kind", "doctor"}, {"n", num(doctor, "n")},
                                     {"titles", doctor.value(QLatin1String("titles"))}, {"day", doctorDay}, {"weight", 50}});
        QJsonArray cr;
        for (auto it = crashes.constBegin(); it != crashes.constEnd(); ++it) {
            const int n = it->crash.n;
            QJsonObject one{{"app", it.key()}, {"n", n}};
            QJsonObject look{{"id", QStringLiteral("crash|") + it.key()}, {"kind", "crash"}, {"program", it.key()}, {"n", n}, {"day", it->day}, {"weight", 45}};
            if (!it->crash.name.isEmpty())
                for (QJsonObject *o : {&one, &look}) { o->insert(QStringLiteral("name"), it->crash.name); o->insert(QStringLiteral("icon"), it->crash.icon); }
            cr.append(one);
            if (n >= 3) looks.append(look);
        }
        c.insert(QStringLiteral("crashes"), cr);
        week.insert(QStringLiteral("computer"), c);
    }

    // The one that matters most first
    QList<QJsonObject> sorted;
    for (const QJsonValue &v : std::as_const(looks)) sorted << v.toObject();
    std::stable_sort(sorted.begin(), sorted.end(), [](const QJsonObject &a, const QJsonObject &b) { return num(a, "weight") > num(b, "weight"); });
    QJsonArray ordered;
    for (QJsonObject o : std::as_const(sorted)) { o.remove(QStringLiteral("weight")); ordered.append(o); }
    week.insert(QStringLiteral("looks"), ordered);
    QJsonArray ps;
    for (const QString &p : kParts) if (parts.contains(p)) ps.append(p);
    week.insert(QStringLiteral("parts"), ps);
    return week;
}

QJsonArray looks(const QJsonObject &week, const QJsonObject &fine)
{
    QJsonArray out;
    for (const QJsonValue &v : week.value(QLatin1String("looks")).toArray())
        if (!fine.contains(str(v.toObject(), "id"))) out.append(v);
    return out;
}

bool quiet(const QJsonObject &week, const QJsonObject &fine) { return looks(week, fine).isEmpty(); }

// ---- forgetting -------------------------------------------------------------------

bool dropCrashes(QJsonObject &day, const std::function<bool(const QString &)> &gone)
{
    QJsonObject c = day.value(QLatin1String("computer")).toObject(), crashes = c.value(QLatin1String("crashes")).toObject();
    bool any = false;
    for (const QString &k : crashes.keys())
        if (crashes.value(k).isObject() && gone(k)) { crashes.remove(k); any = true; }
    if (!any) return false;
    c.insert(QStringLiteral("crashes"), crashes);
    day.insert(QStringLiteral("computer"), c);
    return true;
}

namespace
{
// A list of places (a day's, a week's or a finding's): names out, counts stay
bool dropIn(QJsonArray &places, const QDate &day, const QDate &today, bool all)
{
    bool any = false;
    for (qsizetype i = 0; i < places.size(); ++i) {
        QJsonObject p = places.at(i).toObject();
        if (p.value(QLatin1String("gone")).toBool()) continue;
        const QDate last = day.isValid() ? day : QDate::fromString(str(p, "last"), Qt::ISODate);
        if (!all && last.isValid() && last.daysTo(today) <= kNameDays) continue;
        p.remove(QStringLiteral("host"));
        p.remove(QStringLiteral("who"));
        p.insert(QStringLiteral("gone"), true);
        places.replace(i, p);
        any = true;
    }
    return any;
}
}

bool dropNames(QJsonObject &sum, const QDate &today, bool all)
{
    bool any = false;
    const QDate day = QDate::fromString(str(sum, "date"), Qt::ISODate);   // a day's; a week's places say their own
    QJsonObject net = sum.value(QLatin1String("net")).toObject();
    QJsonArray apps = net.value(QLatin1String("apps")).toArray();
    for (qsizetype i = 0; i < apps.size(); ++i) {
        QJsonObject a = apps.at(i).toObject();
        QJsonArray places = a.value(QLatin1String("places")).toArray();
        if (!dropIn(places, day, today, all)) continue;
        a.insert(QStringLiteral("places"), places);
        apps.replace(i, a);
        any = true;
    }
    if (any) {
        net.insert(QStringLiteral("apps"), apps);
        sum.insert(QStringLiteral("net"), net);
    }
    QJsonArray looks = sum.value(QLatin1String("looks")).toArray();
    bool looked = false;
    for (qsizetype i = 0; i < looks.size(); ++i) {
        QJsonObject l = looks.at(i).toObject();
        QJsonArray rows = l.value(QLatin1String("rows")).toArray();
        if (!dropIn(rows, {}, today, all)) continue;
        l.insert(QStringLiteral("rows"), rows);
        looks.replace(i, l);
        looked = true;
    }
    if (looked) sum.insert(QStringLiteral("looks"), looks);
    return any || looked;
}

bool weekTooOld(const Week &w, const QDate &today) { return w.sunday().daysTo(today) > kWeeksKept * 7; }
bool dayTooOld(const QDate &day, const QDate &today) { return day.daysTo(today) > kDayFiles; }
}
