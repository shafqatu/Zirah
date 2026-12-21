#include "ical.h"

#include <libical/ical.h>

#include <QDateTime>
#include <QHash>
#include <QLocale>
#include <QObject>
#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>
#include <QUrl>
#include <QUuid>

#include <cstdlib>
#include <limits>
#include <vector>

namespace pim::ical
{
namespace
{
constexpr qsizetype kMaxText = 2 * 1024 * 1024;
constexpr int kMaxComponents = 400;
constexpr int kMaxSteps = 20000;
constexpr qint64 kForever = qint64(4102444800);   // 2100-01-01, "repeats for ever"

// ---- owning wrappers ----------------------------------------------------------------------------
struct Comp
{
    icalcomponent *c = nullptr;
    Comp() = default;
    explicit Comp(icalcomponent *x) : c(x) {}
    Comp(const Comp &) = delete;
    Comp &operator=(const Comp &) = delete;
    ~Comp() { if (c) icalcomponent_free(c); }
    icalcomponent *take() { icalcomponent *x = c; c = nullptr; return x; }
    explicit operator bool() const { return c != nullptr; }
};

QByteArray text(icalcomponent *c)
{
    char *s = icalcomponent_as_ical_string_r(c);
    if (!s) return {};
    QByteArray out(s);
    icalmemory_free_buffer(s);
    return out;
}

QString str(const char *s) { return s ? QString::fromUtf8(s) : QString(); }

std::vector<icalcomponent *> children(icalcomponent *c, icalcomponent_kind kind)
{
    std::vector<icalcomponent *> out;
    for (icalcomponent *x = icalcomponent_get_first_component(c, kind); x; x = icalcomponent_get_next_component(c, kind))
        out.push_back(x);
    return out;
}

std::vector<icalproperty *> props(icalcomponent *c, icalproperty_kind kind)
{
    std::vector<icalproperty *> out;
    for (icalproperty *p = icalcomponent_get_first_property(c, kind); p; p = icalcomponent_get_next_property(c, kind))
        out.push_back(p);
    return out;
}

void removeAll(icalcomponent *c, icalproperty_kind kind)
{
    for (icalproperty *p : props(c, kind)) {
        icalcomponent_remove_property(c, p);
        icalproperty_free(p);
    }
}

int countAll(icalcomponent *c, int depth = 0)
{
    if (depth > 6) return kMaxComponents + 1;
    int n = 1;
    for (icalcomponent *x = icalcomponent_get_first_component(c, ICAL_ANY_COMPONENT); x;
         x = icalcomponent_get_next_component(c, ICAL_ANY_COMPONENT)) {
        n += countAll(x, depth + 1);
        if (n > kMaxComponents) break;
    }
    return n;
}

// Calendars nest a few levels (VCALENDAR › VEVENT › VALARM). libical reads
// any depth but frees what it read by recursion, so a feed or invitation of
// a million BEGIN:s in a row would crash the service as it lets go: counted
// on the raw text first (unfolded, as libical reads it), and refused.
bool tooDeep(const QByteArray &ics, int most = 16)
{
    QByteArray text = ics;
    text.replace("\r\n ", "").replace("\r\n\t", "").replace("\n ", "").replace("\n\t", "");
    int depth = 0;
    qsizetype at = 0;
    while (at < text.size()) {
        qsizetype eol = text.indexOf('\n', at);
        if (eol < 0) eol = text.size();
        const QByteArray line = text.mid(at, std::min<qsizetype>(eol - at, 6)).toUpper();
        if (line.startsWith("BEGIN:")) { if (++depth > most) return true; }
        else if (line.startsWith("END:")) --depth;
        at = eol + 1;
    }
    return false;
}

// The text as a VCALENDAR (a bare VEVENT is wrapped; a file of several takes the first)
icalcomponent *parse(const QByteArray &ics)
{
    if (ics.isEmpty() || ics.size() > kMaxText || tooDeep(ics)) return nullptr;
    icalcomponent *c = icalparser_parse_string(ics.constData());
    if (!c) return nullptr;
    if (countAll(c) > kMaxComponents) {
        icalcomponent_free(c);
        return nullptr;
    }
    const icalcomponent_kind k = icalcomponent_isa(c);
    if (k == ICAL_VCALENDAR_COMPONENT) return c;
    if (k == ICAL_VEVENT_COMPONENT) {
        icalcomponent *cal = icalcomponent_new_vcalendar();
        icalcomponent_add_component(cal, c);
        return cal;
    }
    if (k == ICAL_XROOT_COMPONENT) {
        icalcomponent *first = icalcomponent_get_first_component(c, ICAL_VCALENDAR_COMPONENT);
        if (first) {
            icalcomponent *copy = icalcomponent_new_clone(first);
            icalcomponent_free(c);
            return copy;
        }
    }
    icalcomponent_free(c);
    return nullptr;
}

// ---- time zones ---------------------------------------------------------------------------------
bool utcName(const QString &n)
{
    static const QSet<QString> names{"UTC", "Etc/UTC", "GMT", "Etc/GMT", "Z", "Universal", "Zulu", "Coordinated Universal Time"};
    return names.contains(n);
}

// A zone libical knows, by Olson name ("Europe/London"), a prefixed TZID, or a Windows name
icaltimezone *builtinZone(const QString &name)
{
    if (name.isEmpty()) return nullptr;
    if (utcName(name)) return icaltimezone_get_utc_timezone();
    QByteArray n = name.toUtf8();
    if (icaltimezone *z = icaltimezone_get_builtin_timezone(n.constData())) return z;
    if (icaltimezone *z = icaltimezone_get_builtin_timezone_from_tzid(n.constData())) return z;
    // "/mozilla.org/20050126_1/Europe/London", "/freeassociation.sourceforge.net/Tzfile/Europe/London"
    static const QRegularExpression olson(R"(([A-Z][A-Za-z_+-]+(?:/[A-Za-z0-9_+-]+){1,2})$)");
    const auto m = olson.match(name);
    if (m.hasMatch() && m.captured(1) != name) {
        if (icaltimezone *z = icaltimezone_get_builtin_timezone(m.captured(1).toUtf8().constData())) return z;
    }
    // Outlook's names ("GMT Standard Time")
    const QByteArray iana = QTimeZone::windowsIdToDefaultIanaId(n);
    if (!iana.isEmpty()) return icaltimezone_get_builtin_timezone(iana.constData());
    return nullptr;
}

// The zone a TZID names inside this calendar (its own VTIMEZONE first)
icaltimezone *zoneFor(icalcomponent *cal, const char *tzid)
{
    if (!tzid || !*tzid) return nullptr;
    if (cal) {
        icalcomponent *root = cal;
        while (icalcomponent_get_parent(root)) root = icalcomponent_get_parent(root);
        // A known Olson name is better than whatever rules the file carries
        if (icaltimezone *z = builtinZone(QString::fromUtf8(tzid))) return z;
        if (icaltimezone *z = icalcomponent_get_timezone(root, tzid)) return z;
        return nullptr;
    }
    return builtinZone(QString::fromUtf8(tzid));
}

QString localZoneName()
{
    const QByteArray id = QTimeZone::systemTimeZoneId();
    return id.isEmpty() ? QStringLiteral("UTC") : QString::fromUtf8(id);
}

// A time as read: the fields, and the zone they're in (null: floating, unless UTC or a date)
struct Time
{
    icaltimetype t = icaltime_null_time();
    icaltimezone *zone = nullptr;
    bool valid() const { return !icaltime_is_null_time(t); }
    bool date() const { return t.is_date; }
    bool utc() const { return icaltime_is_utc(t); }
};

icaltimetype rawValue(icalproperty *p)
{
    switch (icalproperty_isa(p)) {
    case ICAL_DTSTART_PROPERTY: return icalproperty_get_dtstart(p);
    case ICAL_DTEND_PROPERTY: return icalproperty_get_dtend(p);
    case ICAL_RECURRENCEID_PROPERTY: return icalproperty_get_recurrenceid(p);
    case ICAL_EXDATE_PROPERTY: return icalproperty_get_exdate(p);
    case ICAL_RDATE_PROPERTY: return icalproperty_get_rdate(p).time;
    case ICAL_DUE_PROPERTY: return icalproperty_get_due(p);
    default: return icaltime_null_time();
    }
}

Time readTime(icalproperty *p, icalcomponent *owner)
{
    Time r;
    if (!p) return r;
    r.t = rawValue(p);
    if (icaltime_is_null_time(r.t)) return r;
    if (r.t.is_date || icaltime_is_utc(r.t)) return r;
    if (icalparameter *tz = icalproperty_get_first_parameter(p, ICAL_TZID_PARAMETER))
        r.zone = zoneFor(owner, icalparameter_get_tzid(tz));
    return r;
}

// Seconds since the epoch: dates at local midnight, floating times as local wall-clock time
qint64 epochOf(const icaltimetype &t, icaltimezone *zone)
{
    if (icaltime_is_null_time(t)) return 0;
    if (t.is_date) return QDate(t.year, t.month, t.day).startOfDay().toSecsSinceEpoch();
    if (icaltime_is_utc(t)) return qint64(icaltime_as_timet_with_zone(t, icaltimezone_get_utc_timezone()));
    if (zone) {
        icaltimetype z = t;
        z.zone = zone;
        return qint64(icaltime_as_timet_with_zone(z, zone));
    }
    return QDateTime(QDate(t.year, t.month, t.day), QTime(t.hour, t.minute, t.second)).toSecsSinceEpoch();
}
qint64 epochOf(const Time &t) { return epochOf(t.t, t.zone); }

QDate dateOf(const icaltimetype &t) { return QDate(t.year, t.month, t.day); }

icaltimetype dateValue(const QDate &d)
{
    icaltimetype t = icaltime_null_date();
    t.year = d.year();
    t.month = d.month();
    t.day = d.day();
    t.is_date = 1;
    return t;
}

// A time for `epoch` in the zone named (written with that TZID), UTC, or floating local
struct Written
{
    icaltimetype t;
    QString tzid;   // "" for UTC, dates and floating
};

Written writtenTime(qint64 epoch, const QString &zoneName)
{
    Written w;
    icaltimezone *zone = builtinZone(zoneName);
    if (!zone || zone == icaltimezone_get_utc_timezone()) {
        w.t = icaltime_from_timet_with_zone(time_t(epoch), 0, icaltimezone_get_utc_timezone());
        return w;
    }
    w.t = icaltime_from_timet_with_zone(time_t(epoch), 0, zone);
    w.t.zone = nullptr;   // written as wall-clock time with our own TZID beside it
    w.tzid = zoneName;
    return w;
}

// The VTIMEZONE for `name`, unless the calendar has one already
void ensureZone(icalcomponent *cal, const QString &name)
{
    if (name.isEmpty()) return;
    for (icalcomponent *vt : children(cal, ICAL_VTIMEZONE_COMPONENT)) {
        icalproperty *p = icalcomponent_get_first_property(vt, ICAL_TZID_PROPERTY);
        if (p && str(icalproperty_get_tzid(p)) == name) return;
    }
    icaltimezone *zone = builtinZone(name);
    if (!zone) return;
    icalcomponent *vt = icaltimezone_get_component(zone);
    if (!vt) return;
    icalcomponent *copy = icalcomponent_new_clone(vt);
    if (icalproperty *p = icalcomponent_get_first_property(copy, ICAL_TZID_PROPERTY)) icalproperty_set_tzid(p, name.toUtf8().constData());
    // Before the events, as clients expect
    icalcomponent *first = icalcomponent_get_first_component(cal, ICAL_ANY_COMPONENT);
    (void)first;
    icalcomponent_add_component(cal, copy);
}

icalproperty *timeProperty(icalproperty_kind kind, const icaltimetype &t)
{
    switch (kind) {
    case ICAL_DTSTART_PROPERTY: return icalproperty_new_dtstart(t);
    case ICAL_DTEND_PROPERTY: return icalproperty_new_dtend(t);
    case ICAL_RECURRENCEID_PROPERTY: return icalproperty_new_recurrenceid(t);
    case ICAL_EXDATE_PROPERTY: return icalproperty_new_exdate(t);
    default: return nullptr;
    }
}

void addTime(icalcomponent *cal, icalcomponent *ev, icalproperty_kind kind, const icaltimetype &t, const QString &tzid)
{
    icalproperty *p = timeProperty(kind, t);
    if (!p) return;
    if (!tzid.isEmpty() && !t.is_date) {
        icalproperty_add_parameter(p, icalparameter_new_tzid(tzid.toUtf8().constData()));
        ensureZone(cal, tzid);
    }
    icalcomponent_add_property(ev, p);
}

// The same kind of value as `like` (a date, UTC, or that zone's wall-clock time) for `epoch`
void addTimeLike(icalcomponent *cal, icalcomponent *ev, icalproperty_kind kind, qint64 epoch, const Time &like,
                 icalproperty *likeProp)
{
    if (like.date()) {
        addTime(cal, ev, kind, dateValue(QDateTime::fromSecsSinceEpoch(epoch).date()), {});
        return;
    }
    if (like.utc()) {
        addTime(cal, ev, kind, icaltime_from_timet_with_zone(time_t(epoch), 0, icaltimezone_get_utc_timezone()), {});
        return;
    }
    if (like.zone) {
        icaltimetype t = icaltime_from_timet_with_zone(time_t(epoch), 0, like.zone);
        t.zone = nullptr;
        QString tzid;
        if (icalparameter *tz = likeProp ? icalproperty_get_first_parameter(likeProp, ICAL_TZID_PARAMETER) : nullptr)
            tzid = str(icalparameter_get_tzid(tz));
        icalproperty *p = timeProperty(kind, t);
        if (!p) return;
        if (!tzid.isEmpty()) icalproperty_add_parameter(p, icalparameter_new_tzid(tzid.toUtf8().constData()));
        icalcomponent_add_property(ev, p);
        return;
    }
    // Floating: the local wall-clock time
    const QDateTime l = QDateTime::fromSecsSinceEpoch(epoch);
    icaltimetype t = icaltime_null_time();
    t.year = l.date().year(); t.month = l.date().month(); t.day = l.date().day();
    t.hour = l.time().hour(); t.minute = l.time().minute(); t.second = l.time().second();
    addTime(cal, ev, kind, t, {});
}

// ---- reading an event ---------------------------------------------------------------------------
struct Span
{
    qint64 start = 0, end = 0;
    bool allDay = false;
    Time dtstart;
    icalproperty *dtstartProp = nullptr;
    qint64 duration = 0;   // seconds (timed)
    int days = 1;          // all-day
};

Span spanOf(icalcomponent *ev)
{
    Span s;
    s.dtstartProp = icalcomponent_get_first_property(ev, ICAL_DTSTART_PROPERTY);
    s.dtstart = readTime(s.dtstartProp, ev);
    if (!s.dtstart.valid()) return s;
    s.allDay = s.dtstart.date();
    s.start = epochOf(s.dtstart);
    const Time end = readTime(icalcomponent_get_first_property(ev, ICAL_DTEND_PROPERTY), ev);
    if (s.allDay) {
        int days = 1;
        if (end.valid()) days = int(dateOf(s.dtstart.t).daysTo(end.date() ? dateOf(end.t) : QDateTime::fromSecsSinceEpoch(epochOf(end)).date()));
        else if (icalproperty *d = icalcomponent_get_first_property(ev, ICAL_DURATION_PROPERTY))
            days = icaldurationtype_as_int(icalproperty_get_duration(d)) / 86400;
        s.days = qBound(1, days, 3660);
        s.end = dateOf(s.dtstart.t).addDays(s.days).startOfDay().toSecsSinceEpoch();
        return s;
    }
    if (end.valid()) s.duration = qMax<qint64>(0, epochOf(end) - s.start);
    else if (icalproperty *d = icalcomponent_get_first_property(ev, ICAL_DURATION_PROPERTY))
        s.duration = qMax(0, icaldurationtype_as_int(icalproperty_get_duration(d)));
    s.end = s.start + s.duration;
    return s;
}

QString mailtoless(const char *v)
{
    QString s = str(v).trimmed();
    if (s.startsWith("mailto:", Qt::CaseInsensitive)) s = s.mid(7);
    return s.trimmed();
}

QString partstatText(icalparameter_partstat p)
{
    switch (p) {
    case ICAL_PARTSTAT_ACCEPTED: return QStringLiteral("ACCEPTED");
    case ICAL_PARTSTAT_DECLINED: return QStringLiteral("DECLINED");
    case ICAL_PARTSTAT_TENTATIVE: return QStringLiteral("TENTATIVE");
    case ICAL_PARTSTAT_DELEGATED: return QStringLiteral("DELEGATED");
    default: return QStringLiteral("NEEDS-ACTION");
    }
}

icalparameter_partstat partstatOf(const QString &s)
{
    if (s == "ACCEPTED") return ICAL_PARTSTAT_ACCEPTED;
    if (s == "DECLINED") return ICAL_PARTSTAT_DECLINED;
    if (s == "TENTATIVE") return ICAL_PARTSTAT_TENTATIVE;
    return ICAL_PARTSTAT_NEEDSACTION;
}

QString statusText(icalproperty_status s)
{
    switch (s) {
    case ICAL_STATUS_TENTATIVE: return QStringLiteral("TENTATIVE");
    case ICAL_STATUS_CANCELLED: return QStringLiteral("CANCELLED");
    case ICAL_STATUS_CONFIRMED: return QStringLiteral("CONFIRMED");
    default: return {};
    }
}

QString methodText(icalproperty_method m)
{
    switch (m) {
    case ICAL_METHOD_PUBLISH: return QStringLiteral("PUBLISH");
    case ICAL_METHOD_REQUEST: return QStringLiteral("REQUEST");
    case ICAL_METHOD_REPLY: return QStringLiteral("REPLY");
    case ICAL_METHOD_ADD: return QStringLiteral("ADD");
    case ICAL_METHOD_CANCEL: return QStringLiteral("CANCEL");
    case ICAL_METHOD_REFRESH: return QStringLiteral("REFRESH");
    case ICAL_METHOD_COUNTER: return QStringLiteral("COUNTER");
    case ICAL_METHOD_DECLINECOUNTER: return QStringLiteral("DECLINECOUNTER");
    default: return {};
    }
}

QList<int> alarmsOf(icalcomponent *ev, qint64 start)
{
    QList<int> out;
    for (icalcomponent *a : children(ev, ICAL_VALARM_COMPONENT)) {
        icalproperty *t = icalcomponent_get_first_property(a, ICAL_TRIGGER_PROPERTY);
        if (!t) continue;
        const icaltriggertype trig = icalproperty_get_trigger(t);
        int minutes;
        if (!icaltime_is_null_time(trig.time)) minutes = int((start - epochOf(trig.time, nullptr)) / 60);
        else minutes = -icaldurationtype_as_int(trig.duration) / 60;
        if (minutes >= -1440 && minutes <= 60 * 24 * 28 && !out.contains(minutes)) out << minutes;
    }
    std::sort(out.begin(), out.end());
    return out;
}

struct People
{
    QString organizer, organizerName;
    QStringList attendees;
    QHash<QString, QString> partstat;
    QJsonArray list;
};

People peopleOf(icalcomponent *ev)
{
    People p;
    if (icalproperty *o = icalcomponent_get_first_property(ev, ICAL_ORGANIZER_PROPERTY)) {
        p.organizer = mailtoless(icalproperty_get_organizer(o));
        if (icalparameter *cn = icalproperty_get_first_parameter(o, ICAL_CN_PARAMETER)) p.organizerName = str(icalparameter_get_cn(cn));
    }
    for (icalproperty *a : props(ev, ICAL_ATTENDEE_PROPERTY)) {
        const QString email = mailtoless(icalproperty_get_attendee(a));
        if (email.isEmpty()) continue;
        QString name, status = QStringLiteral("NEEDS-ACTION"), role = QStringLiteral("REQ-PARTICIPANT");
        if (icalparameter *cn = icalproperty_get_first_parameter(a, ICAL_CN_PARAMETER)) name = str(icalparameter_get_cn(cn));
        if (icalparameter *ps = icalproperty_get_first_parameter(a, ICAL_PARTSTAT_PARAMETER)) status = partstatText(icalparameter_get_partstat(ps));
        if (icalparameter *r = icalproperty_get_first_parameter(a, ICAL_ROLE_PARAMETER)) {
            const icalparameter_role rr = icalparameter_get_role(r);
            role = rr == ICAL_ROLE_CHAIR ? "CHAIR" : rr == ICAL_ROLE_OPTPARTICIPANT ? "OPT-PARTICIPANT" : rr == ICAL_ROLE_NONPARTICIPANT ? "NON-PARTICIPANT" : "REQ-PARTICIPANT";
        }
        p.attendees << email;
        p.partstat.insert(email.toLower(), status);
        p.list << QJsonObject{{"email", email}, {"name", name}, {"status", status}, {"role", role}};
    }
    return p;
}

QString urlOf(icalcomponent *ev)
{
    icalproperty *u = icalcomponent_get_first_property(ev, ICAL_URL_PROPERTY);
    return u ? str(icalproperty_get_url(u)) : QString();
}

// The events of a calendar by UID: the event itself and its moved times (by original start)
struct Group
{
    QString uid;
    icalcomponent *master = nullptr;
    QList<QPair<qint64, icalcomponent *>> overrides;
};

QList<Group> groupsOf(icalcomponent *cal)
{
    QList<Group> out;
    QHash<QString, int> at;
    for (icalcomponent *ev : children(cal, ICAL_VEVENT_COMPONENT)) {
        const QString uid = str(icalcomponent_get_uid(ev));
        int i = at.value(uid, -1);
        if (i < 0) {
            i = out.size();
            at.insert(uid, i);
            out << Group{uid, nullptr, {}};
        }
        if (icalproperty *rid = icalcomponent_get_first_property(ev, ICAL_RECURRENCEID_PROPERTY))
            out[i].overrides << qMakePair(epochOf(readTime(rid, ev)), ev);
        else if (!out[i].master)
            out[i].master = ev;
    }
    return out;
}

bool repeats(icalcomponent *ev)
{
    return icalcomponent_get_first_property(ev, ICAL_RRULE_PROPERTY) || icalcomponent_get_first_property(ev, ICAL_RDATE_PROPERTY);
}

// Every start of the series between `from` and `to` (by the start, less the length), in order
QList<qint64> starts(icalcomponent *ev, const Span &s, qint64 from, qint64 to, int limit = kMaxSteps)
{
    QList<qint64> out;
    if (!s.dtstart.valid()) return out;
    const qint64 length = s.end - s.start;
    QSet<qint64> excluded;
    QSet<QDate> excludedDates;
    for (icalproperty *x : props(ev, ICAL_EXDATE_PROPERTY)) {
        const Time t = readTime(x, ev);
        if (t.date()) excludedDates.insert(dateOf(t.t));
        else excluded.insert(epochOf(t));
    }
    auto keep = [&](qint64 e) {
        if (e + qMax<qint64>(length, 1) <= from || e >= to) return false;
        if (excluded.contains(e)) return false;
        if (!excludedDates.isEmpty() && excludedDates.contains(QDateTime::fromSecsSinceEpoch(e).date())) return false;
        return true;
    };
    QSet<qint64> seen;
    const std::vector<icalproperty *> rules = props(ev, ICAL_RRULE_PROPERTY);
    if (rules.empty() && !icalcomponent_get_first_property(ev, ICAL_RDATE_PROPERTY)) {
        if (keep(s.start)) out << s.start;
        return out;
    }
    if (keep(s.start)) { out << s.start; seen.insert(s.start); }
    // One budget of steps for all the rules together: an event can carry any
    // number of RRULE lines, and a fresh kMaxSteps for each let one invitation
    // of 100 000 of them keep the service busy for hours
    int budget = kMaxSteps;
    for (icalproperty *rp : rules) {
        if (budget <= 0 || out.size() >= limit) break;
        --budget;   // (each rule costs a step, even one that ends at once)
        struct icalrecurrencetype r = icalproperty_get_rrule(rp);
        if (r.freq == ICAL_NO_RECURRENCE) continue;
        qint64 untilEpoch = std::numeric_limits<qint64>::max();
        if (!icaltime_is_null_time(r.until)) {
            untilEpoch = r.until.is_date ? QDate(r.until.year, r.until.month, r.until.day).addDays(1).startOfDay().toSecsSinceEpoch() - 1
                                         : epochOf(r.until, icaltime_is_utc(r.until) ? nullptr : s.dtstart.zone);
        }
        icaltimetype dt = s.dtstart.t;
        if (!dt.is_date && !icaltime_is_utc(dt) && s.dtstart.zone) dt.zone = s.dtstart.zone;
        icalrecur_iterator *it = icalrecur_iterator_new(r, dt);
        if (!it) continue;
        // Far behind the window (an old daily stand-up): jump ahead, where libical allows it
        const qint64 jumpTo = from - length - 3 * 86400;
        if (r.count == 0 && jumpTo - s.start > 2LL * 366 * 86400) {
            icaltimetype j = icaltime_from_timet_with_zone(time_t(jumpTo), dt.is_date, s.dtstart.zone ? s.dtstart.zone : icaltimezone_get_utc_timezone());
            if (dt.is_date) j.is_date = 1;
            if (!dt.is_date && s.dtstart.zone) j.zone = s.dtstart.zone;
            icalrecur_iterator_set_start(it, j);
        }
        for (; budget > 0; --budget) {
            const icaltimetype t = icalrecur_iterator_next(it);
            if (icaltime_is_null_time(t)) break;
            const qint64 e = epochOf(t, dt.is_date || icaltime_is_utc(dt) ? nullptr : s.dtstart.zone);
            if (e > untilEpoch || e >= to) break;
            if (!seen.contains(e) && keep(e)) {
                out << e;
                seen.insert(e);
                if (out.size() >= limit) break;
            }
        }
        icalrecur_iterator_free(it);
    }
    for (icalproperty *rd : props(ev, ICAL_RDATE_PROPERTY)) {
        const Time t = readTime(rd, ev);
        if (!t.valid()) continue;
        const qint64 e = epochOf(t);
        if (!seen.contains(e) && keep(e)) { out << e; seen.insert(e); }
    }
    std::sort(out.begin(), out.end());
    return out;
}

Occurrence occurrence(icalcomponent *ev, const Span &s, qint64 start, bool recurring, qint64 recurrenceId)
{
    Occurrence o;
    o.uid = str(icalcomponent_get_uid(ev));
    o.recurring = recurring;
    o.recurrenceId = recurring ? recurrenceId : 0;
    o.allDay = s.allDay;
    if (s.allDay) {
        o.startDate = QDateTime::fromSecsSinceEpoch(start).date();
        o.endDate = o.startDate.addDays(s.days);
        o.start = o.startDate.startOfDay().toSecsSinceEpoch();
        o.end = o.endDate.startOfDay().toSecsSinceEpoch();
    } else {
        o.start = start;
        o.end = start + s.duration;
    }
    o.summary = str(icalcomponent_get_summary(ev));
    o.location = str(icalcomponent_get_location(ev));
    o.status = statusText(icalcomponent_get_status(ev));
    o.link = findLink(o.location, str(icalcomponent_get_description(ev)), urlOf(ev));
    o.alarms = alarmsOf(ev, o.start);
    const People p = peopleOf(ev);
    o.organizer = p.organizer;
    o.attendees = p.attendees;
    o.partstat = p.partstat;
    return o;
}

// ---- changing an event ----------------------------------------------------------------------------
void setText(icalcomponent *ev, icalproperty_kind kind, const QString &value)
{
    removeAll(ev, kind);
    if (value.trimmed().isEmpty()) return;
    const QByteArray v = value.toUtf8();
    icalproperty *p = nullptr;
    switch (kind) {
    case ICAL_SUMMARY_PROPERTY: p = icalproperty_new_summary(v.constData()); break;
    case ICAL_LOCATION_PROPERTY: p = icalproperty_new_location(v.constData()); break;
    case ICAL_DESCRIPTION_PROPERTY: p = icalproperty_new_description(v.constData()); break;
    case ICAL_URL_PROPERTY: p = icalproperty_new_url(v.constData()); break;
    case ICAL_COMMENT_PROPERTY: p = icalproperty_new_comment(v.constData()); break;
    case ICAL_CATEGORIES_PROPERTY: p = icalproperty_new_categories(v.constData()); break;
    default: break;
    }
    if (p) icalcomponent_add_property(ev, p);
}

void stamp(icalcomponent *ev)
{
    removeAll(ev, ICAL_DTSTAMP_PROPERTY);
    removeAll(ev, ICAL_LASTMODIFIED_PROPERTY);
    const icaltimetype now = icaltime_current_time_with_zone(icaltimezone_get_utc_timezone());
    icalcomponent_add_property(ev, icalproperty_new_dtstamp(now));
    icalcomponent_add_property(ev, icalproperty_new_lastmodified(now));
}

void setAlarms(icalcomponent *ev, const QJsonArray &minutes, const QString &summary)
{
    for (icalcomponent *a : children(ev, ICAL_VALARM_COMPONENT)) {
        icalcomponent_remove_component(ev, a);
        icalcomponent_free(a);
    }
    QSet<int> done;
    for (const QJsonValue &v : minutes) {
        const int m = v.toInt(-100000);
        if (m < -1440 || m > 60 * 24 * 28 || done.contains(m)) continue;
        done.insert(m);
        icalcomponent *a = icalcomponent_new_valarm();
        icalcomponent_add_property(a, icalproperty_new_action(ICAL_ACTION_DISPLAY));
        struct icaltriggertype trig;
        trig.time = icaltime_null_time();
        trig.duration = icaldurationtype_from_int(-m * 60);
        icalcomponent_add_property(a, icalproperty_new_trigger(trig));
        icalcomponent_add_property(a, icalproperty_new_description(summary.isEmpty() ? "Reminder" : summary.toUtf8().constData()));
        icalcomponent_add_component(ev, a);
    }
}

void setPeople(icalcomponent *ev, const QJsonArray &attendees, const QJsonObject &organizer)
{
    const People before = peopleOf(ev);
    removeAll(ev, ICAL_ATTENDEE_PROPERTY);
    for (const QJsonValue &v : attendees) {
        const QJsonObject a = v.toObject();
        const QString email = a.value("email").toString().trimmed();
        if (email.isEmpty() || !email.contains('@')) continue;
        icalproperty *p = icalproperty_new_attendee(("mailto:" + email).toUtf8().constData());
        const QString name = a.value("name").toString().trimmed();
        if (!name.isEmpty()) icalproperty_add_parameter(p, icalparameter_new_cn(name.toUtf8().constData()));
        const QString status = a.value("status").toString(before.partstat.value(email.toLower(), "NEEDS-ACTION"));
        icalproperty_add_parameter(p, icalparameter_new_partstat(partstatOf(status)));
        icalproperty_add_parameter(p, icalparameter_new_role(a.value("role").toString() == "OPT-PARTICIPANT" ? ICAL_ROLE_OPTPARTICIPANT
                                                              : a.value("role").toString() == "CHAIR" ? ICAL_ROLE_CHAIR
                                                                                                       : ICAL_ROLE_REQPARTICIPANT));
        if (status == "NEEDS-ACTION") icalproperty_add_parameter(p, icalparameter_new_rsvp(ICAL_RSVP_TRUE));
        icalcomponent_add_property(ev, p);
    }
    const QString orgEmail = organizer.value("email").toString().trimmed();
    if (!attendees.isEmpty() && !orgEmail.isEmpty() && !icalcomponent_get_first_property(ev, ICAL_ORGANIZER_PROPERTY)) {
        icalproperty *o = icalproperty_new_organizer(("mailto:" + orgEmail).toUtf8().constData());
        const QString name = organizer.value("name").toString().trimmed();
        if (!name.isEmpty()) icalproperty_add_parameter(o, icalparameter_new_cn(name.toUtf8().constData()));
        icalcomponent_add_property(ev, o);
    }
}

// RRULE text from {rule, until ("yyyy-MM-dd"), count}
QString ruleText(const QJsonObject &repeat, bool allDay, const QString &zone)
{
    QString rule = repeat.value("rule").toString().trimmed();
    if (rule.startsWith("RRULE:", Qt::CaseInsensitive)) rule = rule.mid(6);
    if (rule.isEmpty()) return {};
    QStringList parts;
    for (const QString &p : rule.split(';', Qt::SkipEmptyParts)) {
        const QString key = p.section('=', 0, 0).toUpper();
        if (key == "UNTIL" || key == "COUNT") continue;
        parts << p.toUpper();
    }
    const QDate until = QDate::fromString(repeat.value("until").toString(), Qt::ISODate);
    const int count = repeat.value("count").toInt();
    if (until.isValid()) {
        if (allDay) parts << "UNTIL=" + until.toString("yyyyMMdd");
        else {
            // The end of that day where the event is, in UTC (RFC 5545 asks for UTC with a zone)
            const QTimeZone tz(zone.toUtf8());
            const QDateTime end = QDateTime(until, QTime(23, 59, 59), tz.isValid() ? tz : QTimeZone::systemTimeZone());
            parts << "UNTIL=" + end.toUTC().toString("yyyyMMdd'T'HHmmss'Z'");
        }
    } else if (count > 0) {
        parts << "COUNT=" + QString::number(qMin(count, 5000));
    }
    return parts.join(';');
}

bool setRule(icalcomponent *ev, const QString &rule)
{
    removeAll(ev, ICAL_RRULE_PROPERTY);
    if (rule.isEmpty()) return true;
    const QByteArray r = rule.toUtf8();
    struct icalrecurrencetype t = icalrecurrencetype_from_string(r.constData());
    if (t.freq == ICAL_NO_RECURRENCE) return false;
    icalcomponent_add_property(ev, icalproperty_new_rrule(t));
    return true;
}

// Start and end from the fields (dates for all-day, seconds and a zone otherwise)
void setTimes(icalcomponent *cal, icalcomponent *ev, const QJsonObject &f)
{
    removeAll(ev, ICAL_DTSTART_PROPERTY);
    removeAll(ev, ICAL_DTEND_PROPERTY);
    removeAll(ev, ICAL_DURATION_PROPERTY);
    if (f.value("allDay").toBool()) {
        QDate a = QDate::fromString(f.value("startDate").toString(), Qt::ISODate);
        QDate b = QDate::fromString(f.value("endDate").toString(), Qt::ISODate);
        if (!a.isValid()) a = QDateTime::fromSecsSinceEpoch(qint64(f.value("start").toDouble())).date();
        if (!b.isValid() || b <= a) b = a.addDays(1);
        addTime(cal, ev, ICAL_DTSTART_PROPERTY, dateValue(a), {});
        addTime(cal, ev, ICAL_DTEND_PROPERTY, dateValue(b), {});
        return;
    }
    const qint64 start = qint64(f.value("start").toDouble());
    qint64 end = qint64(f.value("end").toDouble());
    if (end < start) end = start;
    QString zone = f.value("tz").toString();
    if (zone.isEmpty()) zone = localZoneName();
    const Written ws = writtenTime(start, zone), we = writtenTime(end, zone);
    addTime(cal, ev, ICAL_DTSTART_PROPERTY, ws.t, ws.tzid);
    addTime(cal, ev, ICAL_DTEND_PROPERTY, we.t, we.tzid);
}

bool timeFields(const QJsonObject &f)
{
    return f.contains("start") || f.contains("startDate") || f.contains("allDay");
}

// The fields onto one VEVENT (only those present)
void setFields(icalcomponent *cal, icalcomponent *ev, const QJsonObject &f, bool withRule)
{
    if (f.contains("summary")) setText(ev, ICAL_SUMMARY_PROPERTY, f.value("summary").toString());
    if (f.contains("location")) setText(ev, ICAL_LOCATION_PROPERTY, f.value("location").toString());
    if (f.contains("description")) setText(ev, ICAL_DESCRIPTION_PROPERTY, f.value("description").toString());
    if (f.contains("url")) setText(ev, ICAL_URL_PROPERTY, f.value("url").toString());
    if (f.contains("status")) {
        const QString s = f.value("status").toString();
        removeAll(ev, ICAL_STATUS_PROPERTY);
        if (s == "TENTATIVE") icalcomponent_set_status(ev, ICAL_STATUS_TENTATIVE);
        else if (s == "CANCELLED") icalcomponent_set_status(ev, ICAL_STATUS_CANCELLED);
        else if (s == "CONFIRMED") icalcomponent_set_status(ev, ICAL_STATUS_CONFIRMED);
    }
    if (timeFields(f)) setTimes(cal, ev, f);
    if (withRule && f.contains("repeat")) {
        const QJsonObject r = f.value("repeat").toObject();
        QString zone = f.value("tz").toString();
        if (zone.isEmpty()) zone = localZoneName();
        setRule(ev, ruleText(r, f.value("allDay").toBool(spanOf(ev).allDay), zone));
        if (r.value("rule").toString().isEmpty()) {
            removeAll(ev, ICAL_EXDATE_PROPERTY);
            removeAll(ev, ICAL_RDATE_PROPERTY);
        }
    }
    if (withRule && f.contains("skip")) {
        // Times left out of the series (the holiday check's "Skip that one")
        const Span s = spanOf(ev);
        for (const QJsonValue &v : f.value("skip").toArray()) {
            const qint64 e = qint64(v.toDouble());
            if (e > 0) addTimeLike(cal, ev, ICAL_EXDATE_PROPERTY, e, s.dtstart, s.dtstartProp);
        }
    }
    if (f.contains("alarms")) setAlarms(ev, f.value("alarms").toArray(), f.value("summary").toString(str(icalcomponent_get_summary(ev))));
    if (f.contains("attendees")) setPeople(ev, f.value("attendees").toArray(), f.value("organizer").toObject());
    stamp(ev);
}

icalcomponent *newCalendar()
{
    icalcomponent *cal = icalcomponent_new_vcalendar();
    icalcomponent_add_property(cal, icalproperty_new_prodid("-//Zirah//Zirah Calendar 1.0//EN"));
    icalcomponent_add_property(cal, icalproperty_new_version("2.0"));
    return cal;
}

void bumpSequence(icalcomponent *ev)
{
    icalcomponent_set_sequence(ev, icalcomponent_get_sequence(ev) + 1);
}

// The UNTIL that ends a series just before `before` (seconds), in the rule's own kind
void endRuleBefore(icalcomponent *ev, qint64 before)
{
    const Span s = spanOf(ev);
    for (icalproperty *rp : props(ev, ICAL_RRULE_PROPERTY)) {
        struct icalrecurrencetype r = icalproperty_get_rrule(rp);
        r.count = 0;
        if (s.allDay) r.until = dateValue(QDateTime::fromSecsSinceEpoch(before).date().addDays(-1));
        else r.until = icaltime_from_timet_with_zone(time_t(before - 1), 0, icaltimezone_get_utc_timezone());
        icalproperty_set_rrule(rp, r);
    }
    for (icalproperty *rd : props(ev, ICAL_RDATE_PROPERTY)) {
        if (epochOf(readTime(rd, ev)) >= before) {
            icalcomponent_remove_property(ev, rd);
            icalproperty_free(rd);
        }
    }
}

QString newUid()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces) + QStringLiteral("@zirah");
}

// Day and month names in the person's language (the app's translations)
QString dayName(int d)
{
    switch (d) {
    case 1: return QObject::tr("Monday");
    case 2: return QObject::tr("Tuesday");
    case 3: return QObject::tr("Wednesday");
    case 4: return QObject::tr("Thursday");
    case 5: return QObject::tr("Friday");
    case 6: return QObject::tr("Saturday");
    case 7: return QObject::tr("Sunday");
    default: return QString();
    }
}

QString monthName(int m)
{
    switch (m) {
    case 1: return QObject::tr("January");
    case 2: return QObject::tr("February");
    case 3: return QObject::tr("March");
    case 4: return QObject::tr("April");
    case 5: return QObject::tr("May");
    case 6: return QObject::tr("June");
    case 7: return QObject::tr("July");
    case 8: return QObject::tr("August");
    case 9: return QObject::tr("September");
    case 10: return QObject::tr("October");
    case 11: return QObject::tr("November");
    case 12: return QObject::tr("December");
    default: return QString();
    }
}

QString weekdayName(const QString &code)
{
    static const QHash<QString, int> days{{"MO", 1}, {"TU", 2}, {"WE", 3}, {"TH", 4}, {"FR", 5}, {"SA", 6}, {"SU", 7}};
    const int d = days.value(code, 0);
    return d ? dayName(d) : code;
}

QString ordinal(int n)
{
    switch (n) {
    case 1: return QObject::tr("first");
    case 2: return QObject::tr("second");
    case 3: return QObject::tr("third");
    case 4: return QObject::tr("fourth");
    case 5: return QObject::tr("fifth");
    case -1: return QObject::tr("last");
    case -2: return QObject::tr("second to last");
    default: return QString::number(n) + ".";
    }
}

QString nth(int n)
{
    const int t = n % 100;
    if (t >= 11 && t <= 13) return QObject::tr("%1th").arg(n);
    switch (n % 10) {
    case 1: return QObject::tr("%1st").arg(n);
    case 2: return QObject::tr("%1nd").arg(n);
    case 3: return QObject::tr("%1rd").arg(n);
    default: return QObject::tr("%1th").arg(n);
    }
}
}

// =================================================================================================

void init()
{
    icalerror_set_errors_are_fatal(0);
#if defined(ICAL_ERRORS_ARE_FATAL)
#endif
}

bool looksLikeCalendar(const QByteArray &t)
{
    return t.left(4096).toUpper().contains("BEGIN:VCALENDAR") || t.left(4096).toUpper().contains("BEGIN:VEVENT");
}

QList<Summary> summarize(const QByteArray &ics)
{
    QList<Summary> out;
    Comp cal(parse(ics));
    if (!cal) return out;
    for (const Group &g : groupsOf(cal.c)) {
        Summary s;
        s.uid = g.uid;
        icalcomponent *ev = g.master ? g.master : (g.overrides.isEmpty() ? nullptr : g.overrides.first().second);
        if (!ev) continue;
        const Span span = spanOf(ev);
        if (!span.dtstart.valid()) continue;
        s.summary = str(icalcomponent_get_summary(ev));
        s.location = str(icalcomponent_get_location(ev));
        s.allDay = span.allDay;
        s.start = span.start;
        s.sequence = icalcomponent_get_sequence(ev);
        s.organizer = peopleOf(ev).organizer;
        s.recurring = g.master && repeats(g.master);
        s.until = span.end;
        if (s.recurring) {
            s.until = kForever;
            // A rule that ends: the end of its last time
            bool bounded = true;
            qint64 last = span.end;
            for (icalproperty *rp : props(g.master, ICAL_RRULE_PROPERTY)) {
                const struct icalrecurrencetype r = icalproperty_get_rrule(rp);
                if (r.count == 0 && icaltime_is_null_time(r.until)) { bounded = false; break; }
            }
            if (bounded) {
                const QList<qint64> all = starts(g.master, span, span.start, kForever);
                if (!all.isEmpty()) last = qMax(last, all.last() + (span.end - span.start));
                s.until = all.size() >= kMaxSteps ? kForever : last;
            }
        }
        // Moved times can land outside the series
        for (const auto &o : g.overrides) {
            const Span os = spanOf(o.second);
            s.start = qMin(s.start, os.start);
            s.until = qMax(s.until, os.end);
        }
        out << s;
    }
    return out;
}

QList<Occurrence> expand(const QByteArray &ics, qint64 from, qint64 to)
{
    QList<Occurrence> out;
    Comp cal(parse(ics));
    if (!cal) return out;
    for (const Group &g : groupsOf(cal.c)) {
        QHash<qint64, icalcomponent *> moved;
        for (const auto &o : g.overrides) moved.insert(o.first, o.second);
        QSet<qint64> used;
        if (g.master) {
            const Span s = spanOf(g.master);
            if (!s.dtstart.valid()) continue;
            const bool recurring = repeats(g.master);
            // Moved times are looked for a day wider, in case they moved into the window
            for (qint64 st : starts(g.master, s, from, to)) {
                if (icalcomponent *ov = moved.value(st, nullptr)) {
                    used.insert(st);
                    const Span os = spanOf(ov);
                    if (icalcomponent_get_status(ov) == ICAL_STATUS_CANCELLED) continue;
                    if (os.end > from && os.start < to) {
                        Occurrence o = occurrence(ov, os, os.start, true, st);
                        o.moved = true;
                        out << o;
                    }
                    continue;
                }
                out << occurrence(g.master, s, st, recurring, st);
            }
        }
        for (const auto &o : g.overrides) {
            if (used.contains(o.first)) continue;
            const Span os = spanOf(o.second);
            if (!os.dtstart.valid() || icalcomponent_get_status(o.second) == ICAL_STATUS_CANCELLED) continue;
            if (os.end > from && os.start < to) {
                // Only moved here if its own series time isn't in the window (handled above)
                Occurrence x = occurrence(o.second, os, os.start, true, o.first);
                x.moved = true;
                out << x;
            }
        }
    }
    return out;
}

QJsonObject details(const QByteArray &ics, qint64 recurrenceId)
{
    Comp cal(parse(ics));
    if (!cal) return {};
    const QList<Group> groups = groupsOf(cal.c);
    if (groups.isEmpty()) return {};
    const Group &g = groups.first();
    icalcomponent *ev = g.master;
    bool isOverride = false;
    for (const auto &o : g.overrides)
        if (recurrenceId && o.first == recurrenceId) { ev = o.second; isOverride = true; }
    if (!ev && !g.overrides.isEmpty()) { ev = g.overrides.first().second; isOverride = true; }
    if (!ev) return {};
    const Span s = spanOf(ev);
    QJsonObject d;
    d["uid"] = g.uid;
    d["summary"] = str(icalcomponent_get_summary(ev));
    d["location"] = str(icalcomponent_get_location(ev));
    d["description"] = str(icalcomponent_get_description(ev));
    d["url"] = urlOf(ev);
    d["link"] = findLink(d["location"].toString(), d["description"].toString(), d["url"].toString());
    d["status"] = statusText(icalcomponent_get_status(ev));
    d["sequence"] = icalcomponent_get_sequence(ev);
    d["allDay"] = s.allDay;
    qint64 start = s.start, end = s.end;
    if (recurrenceId && !isOverride && g.master && repeats(g.master)) {
        start = recurrenceId;
        end = s.allDay ? QDateTime::fromSecsSinceEpoch(start).date().addDays(s.days).startOfDay().toSecsSinceEpoch()
                       : start + s.duration;
    }
    d["start"] = double(start);
    d["end"] = double(end);
    if (s.allDay) {
        const QDate a = QDateTime::fromSecsSinceEpoch(start).date();
        d["startDate"] = a.toString(Qt::ISODate);
        d["endDate"] = a.addDays(s.days).toString(Qt::ISODate);
    }
    QString tz;
    if (s.dtstartProp)
        if (icalparameter *p = icalproperty_get_first_parameter(s.dtstartProp, ICAL_TZID_PARAMETER)) {
            tz = str(icalparameter_get_tzid(p));
            if (icaltimezone *z = s.dtstart.zone) {
                const char *loc = icaltimezone_get_location(z);
                if (loc && *loc) tz = QString::fromUtf8(loc);
            }
        }
    if (s.dtstart.utc()) tz = QStringLiteral("UTC");
    d["tz"] = tz;
    d["floating"] = !s.allDay && !s.dtstart.utc() && !s.dtstart.zone;
    d["recurring"] = g.master && repeats(g.master);
    d["isException"] = isOverride;
    if (g.master && repeats(g.master)) {
        QString rule;
        if (icalproperty *rp = icalcomponent_get_first_property(g.master, ICAL_RRULE_PROPERTY)) {
            struct icalrecurrencetype r = icalproperty_get_rrule(rp);
            char *t = icalrecurrencetype_as_string_r(&r);
            rule = str(t);
            icalmemory_free_buffer(t);
        }
        QJsonObject rep{{"rule", rule}, {"words", ruleWords(rule, spanOf(g.master).start, s.allDay)}};
        static const QRegularExpression untilRe("UNTIL=(\\d{8})");
        const auto m = untilRe.match(rule);
        if (m.hasMatch()) rep["until"] = QDate::fromString(m.captured(1), "yyyyMMdd").toString(Qt::ISODate);
        static const QRegularExpression countRe("COUNT=(\\d+)");
        const auto c = countRe.match(rule);
        if (c.hasMatch()) rep["count"] = c.captured(1).toInt();
        rep["seriesStart"] = double(spanOf(g.master).start);
        d["repeat"] = rep;
    }
    QJsonArray alarms;
    for (int m : alarmsOf(ev, start)) alarms << m;
    d["alarms"] = alarms;
    const People p = peopleOf(ev);
    d["organizer"] = QJsonObject{{"email", p.organizer}, {"name", p.organizerName}};
    d["attendees"] = p.list;
    if (icalcomponent_get_first_property(cal.c, ICAL_METHOD_PROPERTY))
        d["method"] = methodText(icalcomponent_get_method(cal.c));
    QStringList categories;
    for (icalproperty *c : props(ev, ICAL_CATEGORIES_PROPERTY)) categories << str(icalproperty_get_categories(c));
    d["categories"] = categories.join(", ");
    return d;
}

QByteArray newEvent(const QJsonObject &fields, QString *uid)
{
    Comp cal(newCalendar());
    icalcomponent *ev = icalcomponent_new_vevent();
    const QString id = fields.value("uid").toString().isEmpty() ? newUid() : fields.value("uid").toString();
    icalcomponent_set_uid(ev, id.toUtf8().constData());
    const icaltimetype now = icaltime_current_time_with_zone(icaltimezone_get_utc_timezone());
    icalcomponent_add_property(ev, icalproperty_new_created(now));
    icalcomponent_add_component(cal.c, ev);
    setFields(cal.c, ev, fields, true);
    if (uid) *uid = id;
    return text(cal.c);
}

QByteArray applyEdit(const QByteArray &ics, const QJsonObject &fields, const QString &scope, qint64 recurrenceId, QByteArray *split,
                     QString *error)
{
    if (split) split->clear();
    Comp cal(parse(ics));
    if (!cal) {
        if (error) *error = QObject::tr("This event can't be read.");
        return {};
    }
    QList<Group> groups = groupsOf(cal.c);
    if (groups.isEmpty()) {
        if (error) *error = QObject::tr("This event can't be read.");
        return {};
    }
    Group g = groups.first();
    const bool series = g.master && repeats(g.master);
    const bool timeChanged = timeFields(fields) || fields.contains("repeat");

    // Only this time: its own copy (RECURRENCE-ID), made from the series if it has none yet
    if (series && scope == "one" && recurrenceId) {
        icalcomponent *ov = nullptr;
        for (const auto &o : g.overrides)
            if (o.first == recurrenceId) ov = o.second;
        if (!ov) {
            const Span ms = spanOf(g.master);
            ov = icalcomponent_new_clone(g.master);
            removeAll(ov, ICAL_RRULE_PROPERTY);
            removeAll(ov, ICAL_RDATE_PROPERTY);
            removeAll(ov, ICAL_EXDATE_PROPERTY);
            removeAll(ov, ICAL_EXRULE_PROPERTY);
            removeAll(ov, ICAL_DTSTART_PROPERTY);
            removeAll(ov, ICAL_DTEND_PROPERTY);
            removeAll(ov, ICAL_DURATION_PROPERTY);
            addTimeLike(cal.c, ov, ICAL_RECURRENCEID_PROPERTY, recurrenceId, ms.dtstart, ms.dtstartProp);
            addTimeLike(cal.c, ov, ICAL_DTSTART_PROPERTY, recurrenceId, ms.dtstart, ms.dtstartProp);
            const qint64 end = ms.allDay ? QDateTime::fromSecsSinceEpoch(recurrenceId).date().addDays(ms.days).startOfDay().toSecsSinceEpoch()
                                         : recurrenceId + ms.duration;
            addTimeLike(cal.c, ov, ICAL_DTEND_PROPERTY, end, ms.dtstart, ms.dtstartProp);
            icalcomponent_add_component(cal.c, ov);
        }
        setFields(cal.c, ov, fields, false);
        if (timeChanged) bumpSequence(ov);
        return text(cal.c);
    }

    // This time and the later ones: the series ends before it, a new one starts there
    if (series && scope == "future" && recurrenceId && recurrenceId > spanOf(g.master).start) {
        const Span ms = spanOf(g.master);
        Comp next(newCalendar());
        icalcomponent *ev = icalcomponent_new_clone(g.master);
        removeAll(ev, ICAL_RECURRENCEID_PROPERTY);
        removeAll(ev, ICAL_UID_PROPERTY);
        const QString uid = newUid();
        icalcomponent_set_uid(ev, uid.toUtf8().constData());
        // The new series starts at this time; COUNT goes on from where the old one stopped
        removeAll(ev, ICAL_DTSTART_PROPERTY);
        removeAll(ev, ICAL_DTEND_PROPERTY);
        removeAll(ev, ICAL_DURATION_PROPERTY);
        addTimeLike(next.c, ev, ICAL_DTSTART_PROPERTY, recurrenceId, ms.dtstart, ms.dtstartProp);
        const qint64 end = ms.allDay ? QDateTime::fromSecsSinceEpoch(recurrenceId).date().addDays(ms.days).startOfDay().toSecsSinceEpoch()
                                     : recurrenceId + ms.duration;
        addTimeLike(next.c, ev, ICAL_DTEND_PROPERTY, end, ms.dtstart, ms.dtstartProp);
        // Its time zone, copied from the old file
        if (ms.dtstartProp)
            if (icalparameter *tzp = icalproperty_get_first_parameter(ms.dtstartProp, ICAL_TZID_PARAMETER)) {
                const QString tzid = str(icalparameter_get_tzid(tzp));
                bool have = false;
                for (icalcomponent *vt : children(next.c, ICAL_VTIMEZONE_COMPONENT)) {
                    icalproperty *p = icalcomponent_get_first_property(vt, ICAL_TZID_PROPERTY);
                    if (p && str(icalproperty_get_tzid(p)) == tzid) have = true;
                }
                if (!have)
                    for (icalcomponent *vt : children(cal.c, ICAL_VTIMEZONE_COMPONENT)) {
                        icalproperty *p = icalcomponent_get_first_property(vt, ICAL_TZID_PROPERTY);
                        if (p && str(icalproperty_get_tzid(p)) == tzid) icalcomponent_add_component(next.c, icalcomponent_new_clone(vt));
                    }
            }
        int before = -1;   // the old series' times before this one: counted once, not again for every rule
        for (icalproperty *rp : props(ev, ICAL_RRULE_PROPERTY)) {
            struct icalrecurrencetype r = icalproperty_get_rrule(rp);
            if (r.count > 0) {
                if (before < 0) before = int(starts(g.master, ms, ms.start, recurrenceId).size());
                r.count = qMax(1, r.count - before);
                icalproperty_set_rrule(rp, r);
            }
        }
        for (icalproperty *x : props(ev, ICAL_EXDATE_PROPERTY))
            if (epochOf(readTime(x, ev)) < recurrenceId) { icalcomponent_remove_property(ev, x); icalproperty_free(x); }
        icalcomponent_set_sequence(ev, 0);
        icalcomponent_add_component(next.c, ev);
        setFields(next.c, ev, fields, true);
        // The old series stops before; its moved times from here on go
        endRuleBefore(g.master, recurrenceId);
        for (const auto &o : g.overrides)
            if (o.first >= recurrenceId) { icalcomponent_remove_component(cal.c, o.second); icalcomponent_free(o.second); }
        stamp(g.master);
        bumpSequence(g.master);
        if (split) *split = text(next.c);
        return text(cal.c);
    }

    // The event itself, or the whole series
    icalcomponent *ev = g.master ? g.master : g.overrides.first().second;
    QJsonObject f = fields;
    if (series && recurrenceId && timeFields(f) && !f.value("allDay").toBool() && !spanOf(ev).allDay) {
        // Moving one time of the series with "all": the whole series moves by as much
        const Span ms = spanOf(ev);
        const qint64 delta = qint64(f.value("start").toDouble()) - recurrenceId;
        const qint64 length = qint64(f.value("end").toDouble()) - qint64(f.value("start").toDouble());
        f["start"] = double(ms.start + delta);
        f["end"] = double(ms.start + delta + length);
        if (delta != 0) {
            // Left-out times move along; moved ones no longer match and go
            QList<qint64> skipped;
            for (icalproperty *x : props(ev, ICAL_EXDATE_PROPERTY)) skipped << epochOf(readTime(x, ev)) + delta;
            removeAll(ev, ICAL_EXDATE_PROPERTY);
            for (qint64 e : skipped) addTimeLike(cal.c, ev, ICAL_EXDATE_PROPERTY, e, ms.dtstart, ms.dtstartProp);
            for (const auto &o : g.overrides) { icalcomponent_remove_component(cal.c, o.second); icalcomponent_free(o.second); }
        }
    } else if (series && recurrenceId && timeFields(f) && f.value("allDay").toBool() && spanOf(ev).allDay) {
        const Span ms = spanOf(ev);
        const QDate occ = QDateTime::fromSecsSinceEpoch(recurrenceId).date();
        const QDate want = QDate::fromString(f.value("startDate").toString(), Qt::ISODate);
        const QDate wantEnd = QDate::fromString(f.value("endDate").toString(), Qt::ISODate);
        if (want.isValid()) {
            const qint64 shift = occ.daysTo(want);
            const QDate first = dateOf(ms.dtstart.t).addDays(shift);
            f["startDate"] = first.toString(Qt::ISODate);
            f["endDate"] = first.addDays(wantEnd.isValid() ? qMax<qint64>(1, want.daysTo(wantEnd)) : ms.days).toString(Qt::ISODate);
        }
    }
    setFields(cal.c, ev, f, true);
    if (timeChanged) bumpSequence(ev);
    return text(cal.c);
}

QByteArray removeTimes(const QByteArray &ics, const QString &scope, qint64 recurrenceId, bool *gone)
{
    if (gone) *gone = false;
    Comp cal(parse(ics));
    if (!cal) { if (gone) *gone = true; return {}; }
    QList<Group> groups = groupsOf(cal.c);
    if (groups.isEmpty() || scope == "all" || !recurrenceId) { if (gone) *gone = true; return {}; }
    Group g = groups.first();
    if (!g.master || !repeats(g.master)) {
        // Only one moved time of a series we don't have: that copy goes
        if (gone) *gone = true;
        return {};
    }
    const Span ms = spanOf(g.master);
    if (scope == "future") {
        if (recurrenceId <= ms.start) { if (gone) *gone = true; return {}; }
        endRuleBefore(g.master, recurrenceId);
        for (const auto &o : g.overrides)
            if (o.first >= recurrenceId) { icalcomponent_remove_component(cal.c, o.second); icalcomponent_free(o.second); }
    } else {
        addTimeLike(cal.c, g.master, ICAL_EXDATE_PROPERTY, recurrenceId, ms.dtstart, ms.dtstartProp);
        for (const auto &o : g.overrides)
            if (o.first == recurrenceId) { icalcomponent_remove_component(cal.c, o.second); icalcomponent_free(o.second); }
    }
    stamp(g.master);
    bumpSequence(g.master);
    return text(cal.c);
}

QString ruleWords(const QString &rrule, qint64 start, bool allDay)
{
    Q_UNUSED(allDay);
    QHash<QString, QString> r;
    for (const QString &p : rrule.split(';', Qt::SkipEmptyParts)) r.insert(p.section('=', 0, 0).toUpper(), p.section('=', 1).toUpper());
    const QString freq = r.value("FREQ");
    if (freq.isEmpty()) return {};
    const int interval = qMax(1, r.value("INTERVAL", "1").toInt());
    const QDateTime first = QDateTime::fromSecsSinceEpoch(start);
    QStringList days;
    QStringList byday = r.value("BYDAY").split(',', Qt::SkipEmptyParts);
    static const QRegularExpression dayRe("^([+-]?\\d+)?(MO|TU|WE|TH|FR|SA|SU)$");
    bool ordinals = false;
    for (const QString &d : byday) {
        const auto m = dayRe.match(d);
        if (!m.hasMatch()) continue;
        if (!m.captured(1).isEmpty()) {
            ordinals = true;
            days << QObject::tr("the %1 %2").arg(ordinal(m.captured(1).toInt()), weekdayName(m.captured(2)));
        } else {
            days << weekdayName(m.captured(2));
        }
    }
    const QStringList weekdays{"MO", "TU", "WE", "TH", "FR"};
    QStringList plainDays;
    for (const QString &d : byday) plainDays << d.right(2);
    const bool everyWeekday = !ordinals && plainDays.size() == 5 && QSet<QString>(plainDays.begin(), plainDays.end()) == QSet<QString>(weekdays.begin(), weekdays.end());
    auto listed = [](const QStringList &l) {
        if (l.size() <= 1) return l.join(QString());
        return l.mid(0, l.size() - 1).join(", ") + QObject::tr(" and ") + l.last();
    };
    QString w;
    if (everyWeekday && (freq == "WEEKLY" || freq == "DAILY") && interval == 1) {
        w = QObject::tr("Every weekday");
    } else if (freq == "DAILY") {
        w = interval == 1 ? QObject::tr("Every day") : QObject::tr("Every %1 days").arg(interval);
    } else if (freq == "WEEKLY") {
        const QString on = days.isEmpty() ? dayName(first.date().dayOfWeek()) : listed(days);
        w = interval == 1 ? QObject::tr("Every week on %1").arg(on) : QObject::tr("Every %1 weeks on %2").arg(interval).arg(on);
    } else if (freq == "MONTHLY") {
        QString on;
        if (!days.isEmpty()) on = listed(days);
        else if (r.contains("BYMONTHDAY")) {
            QStringList n;
            for (const QString &d : r.value("BYMONTHDAY").split(',')) n << (d.toInt() == -1 ? QObject::tr("last day") : nth(d.toInt()));
            on = QObject::tr("the %1").arg(listed(n));
        } else on = QObject::tr("the %1").arg(nth(first.date().day()));
        w = interval == 1 ? QObject::tr("Every month on %1").arg(on) : QObject::tr("Every %1 months on %2").arg(interval).arg(on);
    } else if (freq == "YEARLY") {
        w = interval == 1 ? QObject::tr("Every year on %1").arg(QString::number(first.date().day()) + " " + monthName(first.date().month()))
                          : QObject::tr("Every %1 years").arg(interval);
    } else {
        w = QObject::tr("Repeats (%1)").arg(freq.toLower());
    }
    if (r.contains("UNTIL")) {
        const QDate u = QDate::fromString(r.value("UNTIL").left(8), "yyyyMMdd");
        if (u.isValid()) w += QObject::tr(", until %1").arg(QStringLiteral("%1 %2 %3").arg(u.day()).arg(monthName(u.month())).arg(u.year()));
    } else if (r.contains("COUNT")) {
        const int c = r.value("COUNT").toInt();
        w += c == 1 ? QObject::tr(", once") : QObject::tr(", %1 times").arg(c);
    }
    return w;
}

QList<qint64> nextStarts(const QByteArray &ics, qint64 from, int count)
{
    Comp cal(parse(ics));
    if (!cal) return {};
    const QList<Group> groups = groupsOf(cal.c);
    if (groups.isEmpty() || !groups.first().master) return {};
    icalcomponent *m = groups.first().master;
    const Span s = spanOf(m);
    return starts(m, s, from, kForever, count);
}

// ---- files -------------------------------------------------------------------------------------------

QList<QByteArray> split(const QByteArray &ics, QString *calendarName)
{
    QList<QByteArray> out;
    if (ics.isEmpty() || ics.size() > 32 * 1024 * 1024) return out;
    // Big files come in pieces: one VCALENDAR at a time, each up to the usual limit
    QList<QByteArray> calendars;
    {
        int at = 0;
        const QByteArray begin = "BEGIN:VCALENDAR", end = "END:VCALENDAR";
        const QByteArray upper = ics.toUpper();
        while (true) {
            const int b = upper.indexOf(begin, at);
            if (b < 0) break;
            const int e = upper.indexOf(end, b);
            if (e < 0) break;
            calendars << ics.mid(b, e + end.size() - b);
            at = e + end.size();
        }
        if (calendars.isEmpty() && upper.contains("BEGIN:VEVENT")) calendars << ics;
    }
    for (const QByteArray &one : calendars) {
        // A large calendar: libical can read it (only the per-object limit applies below)
        if (one.size() > 24 * 1024 * 1024 || tooDeep(one)) continue;
        icalcomponent *raw = icalparser_parse_string(one.constData());
        if (!raw) continue;
        Comp cal(raw);
        if (icalcomponent_isa(cal.c) == ICAL_VEVENT_COMPONENT) {
            icalcomponent *wrap = icalcomponent_new_vcalendar();
            icalcomponent_add_component(wrap, cal.take());
            cal.c = wrap;
        }
        if (icalcomponent_isa(cal.c) != ICAL_VCALENDAR_COMPONENT) continue;
        if (calendarName && calendarName->isEmpty())
            for (icalproperty *p = icalcomponent_get_first_property(cal.c, ICAL_X_PROPERTY); p; p = icalcomponent_get_next_property(cal.c, ICAL_X_PROPERTY))
                if (str(icalproperty_get_x_name(p)).compare("X-WR-CALNAME", Qt::CaseInsensitive) == 0) *calendarName = str(icalproperty_get_x(p));
        QHash<QString, icalcomponent *> zones;
        for (icalcomponent *vt : children(cal.c, ICAL_VTIMEZONE_COMPONENT)) {
            icalproperty *p = icalcomponent_get_first_property(vt, ICAL_TZID_PROPERTY);
            if (p) zones.insert(str(icalproperty_get_tzid(p)), vt);
        }
        for (const Group &g : groupsOf(cal.c)) {
            if (g.uid.isEmpty()) continue;
            Comp obj(newCalendar());
            QList<icalcomponent *> events;
            if (g.master) events << g.master;
            for (const auto &o : g.overrides) events << o.second;
            QSet<QString> used;
            for (icalcomponent *ev : events) {
                for (icalproperty_kind k : {ICAL_DTSTART_PROPERTY, ICAL_DTEND_PROPERTY, ICAL_RECURRENCEID_PROPERTY, ICAL_EXDATE_PROPERTY, ICAL_RDATE_PROPERTY})
                    for (icalproperty *p : props(ev, k))
                        if (icalparameter *tz = icalproperty_get_first_parameter(p, ICAL_TZID_PARAMETER)) used.insert(str(icalparameter_get_tzid(tz)));
            }
            for (const QString &tz : used)
                if (icalcomponent *vt = zones.value(tz)) icalcomponent_add_component(obj.c, icalcomponent_new_clone(vt));
            for (icalcomponent *ev : events) icalcomponent_add_component(obj.c, icalcomponent_new_clone(ev));
            const QByteArray t = text(obj.c);
            if (t.size() <= kMaxText) out << t;
        }
    }
    return out;
}

QByteArray join(const QList<QByteArray> &objects, const QString &calendarName)
{
    Comp all(newCalendar());
    if (!calendarName.isEmpty()) {
        icalproperty *p = icalproperty_new_x(calendarName.toUtf8().constData());
        icalproperty_set_x_name(p, "X-WR-CALNAME");
        icalcomponent_add_property(all.c, p);
    }
    QSet<QString> zones;
    for (const QByteArray &o : objects) {
        Comp cal(parse(o));
        if (!cal) continue;
        for (icalcomponent *vt : children(cal.c, ICAL_VTIMEZONE_COMPONENT)) {
            icalproperty *p = icalcomponent_get_first_property(vt, ICAL_TZID_PROPERTY);
            const QString id = p ? str(icalproperty_get_tzid(p)) : QString();
            if (id.isEmpty() || zones.contains(id)) continue;
            zones.insert(id);
            icalcomponent_add_component(all.c, icalcomponent_new_clone(vt));
        }
        for (icalcomponent *ev : children(cal.c, ICAL_VEVENT_COMPONENT)) icalcomponent_add_component(all.c, icalcomponent_new_clone(ev));
    }
    return text(all.c);
}

QString uidOf(const QByteArray &ics)
{
    Comp cal(parse(ics));
    if (!cal) return {};
    icalcomponent *ev = icalcomponent_get_first_component(cal.c, ICAL_VEVENT_COMPONENT);
    return ev ? str(icalcomponent_get_uid(ev)) : QString();
}

// ---- invitations ----------------------------------------------------------------------------------

QJsonObject invitation(const QByteArray &ics, const QStringList &myEmails)
{
    Comp cal(parse(ics));
    if (!cal) return {};
    QJsonObject d = details(ics, 0);
    if (d.isEmpty()) return {};
    d["method"] = icalcomponent_get_first_property(cal.c, ICAL_METHOD_PROPERTY) ? methodText(icalcomponent_get_method(cal.c)) : QStringLiteral("PUBLISH");
    if (d.contains("repeat")) d["repeatWords"] = d.value("repeat").toObject().value("words");
    // An invitation for one time of a series names that time
    icalcomponent *ev = icalcomponent_get_first_component(cal.c, ICAL_VEVENT_COMPONENT);
    if (icalproperty *rid = ev ? icalcomponent_get_first_property(ev, ICAL_RECURRENCEID_PROPERTY) : nullptr)
        d["recurrenceId"] = double(epochOf(readTime(rid, ev)));
    QJsonObject me;
    QSet<QString> mine;
    for (const QString &e : myEmails) mine.insert(e.toLower());
    for (const QJsonValue &v : d.value("attendees").toArray()) {
        const QJsonObject a = v.toObject();
        if (mine.contains(a.value("email").toString().toLower())) {
            me = QJsonObject{{"email", a.value("email")}, {"status", a.value("status")}};
            break;
        }
    }
    d["me"] = me;
    return d;
}

QByteArray asCalendarCopy(const QByteArray &ics, const QString &myEmail, const QString &partstat)
{
    Comp cal(parse(ics));
    if (!cal) return {};
    removeAll(cal.c, ICAL_METHOD_PROPERTY);
    for (icalcomponent *ev : children(cal.c, ICAL_VEVENT_COMPONENT)) {
        for (icalproperty *a : props(ev, ICAL_ATTENDEE_PROPERTY)) {
            if (mailtoless(icalproperty_get_attendee(a)).compare(myEmail, Qt::CaseInsensitive) != 0) continue;
            icalproperty_remove_parameter_by_kind(a, ICAL_PARTSTAT_PARAMETER);
            icalproperty_remove_parameter_by_kind(a, ICAL_RSVP_PARAMETER);
            if (!partstat.isEmpty()) icalproperty_add_parameter(a, icalparameter_new_partstat(partstatOf(partstat)));
        }
    }
    return text(cal.c);
}

QByteArray reply(const QByteArray &ics, const QString &myEmail, const QString &partstat, const QString &comment)
{
    Comp cal(parse(ics));
    if (!cal) return {};
    icalcomponent *ev = icalcomponent_get_first_component(cal.c, ICAL_VEVENT_COMPONENT);
    if (!ev) return {};
    Comp out(newCalendar());
    icalcomponent_set_method(out.c, ICAL_METHOD_REPLY);
    icalcomponent *r = icalcomponent_new_vevent();
    icalcomponent_set_uid(r, icalcomponent_get_uid(ev));
    icalcomponent_set_sequence(r, icalcomponent_get_sequence(ev));
    for (icalproperty_kind k : {ICAL_ORGANIZER_PROPERTY, ICAL_SUMMARY_PROPERTY, ICAL_DTSTART_PROPERTY, ICAL_DTEND_PROPERTY,
                                ICAL_DURATION_PROPERTY, ICAL_RECURRENCEID_PROPERTY})
        if (icalproperty *p = icalcomponent_get_first_property(ev, k)) icalcomponent_add_property(r, icalproperty_new_clone(p));
    // The zones those times use
    for (icalcomponent *vt : children(cal.c, ICAL_VTIMEZONE_COMPONENT)) icalcomponent_add_component(out.c, icalcomponent_new_clone(vt));
    QString name;
    for (icalproperty *a : props(ev, ICAL_ATTENDEE_PROPERTY))
        if (mailtoless(icalproperty_get_attendee(a)).compare(myEmail, Qt::CaseInsensitive) == 0)
            if (icalparameter *cn = icalproperty_get_first_parameter(a, ICAL_CN_PARAMETER)) name = str(icalparameter_get_cn(cn));
    icalproperty *me = icalproperty_new_attendee(("mailto:" + myEmail).toUtf8().constData());
    if (!name.isEmpty()) icalproperty_add_parameter(me, icalparameter_new_cn(name.toUtf8().constData()));
    icalproperty_add_parameter(me, icalparameter_new_partstat(partstatOf(partstat)));
    icalcomponent_add_property(r, me);
    if (!comment.trimmed().isEmpty()) setText(r, ICAL_COMMENT_PROPERTY, comment.left(2000));
    icalcomponent_add_property(r, icalproperty_new_dtstamp(icaltime_current_time_with_zone(icaltimezone_get_utc_timezone())));
    icalcomponent_add_component(out.c, r);
    return text(out.c);
}

int sequenceOf(const QByteArray &ics)
{
    Comp cal(parse(ics));
    if (!cal) return 0;
    icalcomponent *ev = icalcomponent_get_first_component(cal.c, ICAL_VEVENT_COMPONENT);
    return ev ? icalcomponent_get_sequence(ev) : 0;
}

QByteArray applyCancel(const QByteArray &stored, const QByteArray &cancel, bool *gone)
{
    if (gone) *gone = false;
    Comp c(parse(cancel));
    if (!c) return stored;
    icalcomponent *ev = icalcomponent_get_first_component(c.c, ICAL_VEVENT_COMPONENT);
    icalproperty *rid = ev ? icalcomponent_get_first_property(ev, ICAL_RECURRENCEID_PROPERTY) : nullptr;
    if (!rid) {
        if (gone) *gone = true;
        return {};
    }
    return removeTimes(stored, "one", epochOf(readTime(rid, ev)), gone);
}

QString findLink(const QString &location, const QString &description, const QString &url)
{
    static const QRegularExpression links(R"((https://[^\s"'<>()\]]+))", QRegularExpression::CaseInsensitiveOption);
    static const QStringList meetingHosts{"meet.google.com", "teams.microsoft.com", "teams.live.com", "zoom.us", "meet.jit.si",
                                          "webex.com", "whereby.com", "gotomeeting.com", "chime.aws", "bluejeans.com"};
    auto meeting = [](const QString &u) {
        const QString h = QUrl(u).host().toLower();
        for (const QString &m : meetingHosts)
            if (h == m || h.endsWith("." + m)) return true;
        return false;
    };
    QString firstInLocation;
    const QString places[] = {location, url, description};
    for (int i = 0; i < 3; ++i) {
        for (auto it = links.globalMatch(places[i]); it.hasNext();) {
            QString u = it.next().captured(1);
            while (u.endsWith('.') || u.endsWith(',')) u.chop(1);
            if (meeting(u)) return u;
            if (firstInLocation.isEmpty() && i < 2) firstInLocation = u;
        }
    }
    return firstInLocation;
}

QByteArray allDayEvent(const QString &uid, const QString &summary, const QDate &date, const QString &rrule, const QString &categories)
{
    Comp cal(newCalendar());
    icalcomponent *ev = icalcomponent_new_vevent();
    icalcomponent_set_uid(ev, uid.toUtf8().constData());
    icalcomponent_add_property(ev, icalproperty_new_dtstamp(icaltime_current_time_with_zone(icaltimezone_get_utc_timezone())));
    icalcomponent_add_property(ev, icalproperty_new_dtstart(dateValue(date)));
    icalcomponent_add_property(ev, icalproperty_new_dtend(dateValue(date.addDays(1))));
    icalcomponent_set_summary(ev, summary.toUtf8().constData());
    icalcomponent_add_property(ev, icalproperty_new_transp(ICAL_TRANSP_TRANSPARENT));
    if (!categories.isEmpty()) setText(ev, ICAL_CATEGORIES_PROPERTY, categories);
    if (!rrule.isEmpty()) setRule(ev, rrule);
    icalcomponent_add_component(cal.c, ev);
    return text(cal.c);
}
}
