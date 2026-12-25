// zirah-pim: calendars and their events (the full socket's calendar questions)
#include "service.h"

#include "accountsfile.h"
#include "holidays.h"
#include "vcard.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <QSet>
#include <QTimeZone>

namespace
{
QString dateText(const QDate &d) { return d.toString(Qt::ISODate); }

// "Personal" from Google, "Work" from Microsoft 365: the account's words beside a calendar
QString accountWords(const QJsonObject &a)
{
    const QString email = a.value("email").toString();
    const QString label = pim::accountLabel(a);
    return email.isEmpty() ? label : email + QStringLiteral(" · ") + label;
}
}

QJsonArray PimService::calendarsInfo() const
{
    QJsonArray out;
    QList<pim::Collection> list = m_store.collections("calendar");
    std::stable_sort(list.begin(), list.end(), [this](const pim::Collection &a, const pim::Collection &b) {
        if (a.sort != b.sort) return a.sort < b.sort;
        if (a.account != b.account) return a.account < b.account;
        return a.name.localeAwareCompare(b.name) < 0;
    });
    for (const pim::Collection &c : list) {
        const QJsonObject a = account(c.account);
        QString group, groupWords;
        if (c.source == "local" || c.source == "holidays" || c.source == "birthdays") {
            group = QStringLiteral("local");
            groupWords = tr("On this computer");
        } else {
            group = c.account;
            groupWords = accountWords(a);
        }
        int count = 0;
        if (c.source == "holidays") count = c.url.isEmpty() ? 0 : 1;
        else if (c.source != "birthdays") count = m_store.countEvents(c.id);
        out << QJsonObject{{"id", c.id}, {"account", c.account}, {"group", group}, {"groupWords", groupWords},
                           {"accountKind", a.value("kind").toString(c.source == "local" ? QStringLiteral("local") : QString())},
                           {"email", a.value("email").toString()}, {"name", c.name}, {"color", c.color},
                           {"description", c.description}, {"readOnly", c.readOnly || c.source == "webcal"},
                           {"enabled", c.enabled}, {"source", c.source}, {"count", count}, {"synced", double(c.synced)}};
    }
    return out;
}

QJsonObject PimService::occurrenceJson(const pim::ical::Occurrence &o, const pim::Collection &c) const
{
    QJsonObject j{{"key", c.id + '|' + o.uid + '|' + QString::number(o.recurrenceId)},
                  {"uid", o.uid}, {"calendar", c.id}, {"color", c.color}, {"calendarName", c.name},
                  {"recurrenceId", double(o.recurrenceId)}, {"start", double(o.start)}, {"end", double(o.end)},
                  {"allDay", o.allDay}, {"recurring", o.recurring}, {"moved", o.moved}, {"summary", o.summary},
                  {"location", o.location}, {"status", o.status}, {"link", o.link},
                  {"readOnly", c.readOnly || c.source == "webcal"}, {"kind", QStringLiteral("event")},
                  {"people", int(o.attendees.size())}, {"organizer", o.organizer}};
    if (o.allDay) {
        j["startDate"] = dateText(o.startDate);
        j["endDate"] = dateText(o.endDate);
    }
    QJsonArray alarms;
    for (int m : o.alarms) alarms << m;
    j["alarms"] = alarms;
    // The first few people, for the apps' monograms (Calendar's agenda): names from Contacts when known
    if (!o.attendees.isEmpty()) {
        QJsonArray who;
        for (const QString &e : o.attendees.mid(0, 4)) {
            QJsonObject p{{"email", e}};
            const auto cards = m_store.cardsWithEmail(e.toLower());
            if (!cards.isEmpty()) { p["name"] = cards.first().name; p["card"] = cards.first().uid; p["hasPhoto"] = cards.first().hasPhoto; }
            const QString st = o.partstat.value(e.toLower());
            if (!st.isEmpty()) p["status"] = st;
            who << p;
        }
        j["who"] = who;
    }
    // My answer, when I'm invited (not the organizer)
    const QStringList mine = myEmails();
    for (const QString &e : mine) {
        const QString st = o.partstat.value(e.toLower());
        if (!st.isEmpty() && o.organizer.compare(e, Qt::CaseInsensitive) != 0) {
            j["myStatus"] = st;
            break;
        }
    }
    return j;
}

QJsonArray PimService::occurrences(qint64 from, qint64 to, const QStringList &only, bool includeHidden) const
{
    QJsonArray out;
    if (to <= from || to - from > 400LL * 86400) return out;   // a year and a bit at most per question
    QHash<QString, pim::Collection> cols;
    for (const pim::Collection &c : m_store.collections("calendar")) {
        if (!only.isEmpty() && !only.contains(c.id)) continue;
        if (!includeHidden && only.isEmpty() && !c.enabled) continue;
        cols.insert(c.id, c);
    }
    // Stored events
    QStringList ids;
    for (const auto &c : cols)
        if (c.source != "holidays" && c.source != "birthdays") ids << c.id;
    if (!ids.isEmpty())
        for (const pim::EventRow &e : m_store.eventsBetween(from, to, ids)) {
            const pim::Collection &c = cols[e.collection];
            for (const auto &o : pim::ical::expand(e.ics, from, to)) {
                if (o.status == "CANCELLED") continue;
                out << occurrenceJson(o, c);
            }
        }
    // Holidays, worked out here
    if (cols.contains("holidays") && !cols["holidays"].url.isEmpty()) {
        const pim::Collection &c = cols["holidays"];
        const QDate a = QDateTime::fromSecsSinceEpoch(from).date().addDays(-1);
        const QDate b = QDateTime::fromSecsSinceEpoch(to).date().addDays(1);
        for (const auto &d : pim::holidays::between(c.url, a, b)) {
            const qint64 s = d.date.startOfDay().toSecsSinceEpoch(), en = d.date.addDays(1).startOfDay().toSecsSinceEpoch();
            if (en <= from || s >= to) continue;
            out << QJsonObject{{"key", "holidays|" + dateText(d.date) + '|' + d.name}, {"uid", "holiday-" + dateText(d.date)},
                               {"calendar", c.id}, {"color", c.color}, {"calendarName", c.name}, {"start", double(s)},
                               {"end", double(en)}, {"allDay", true}, {"startDate", dateText(d.date)},
                               {"endDate", dateText(d.date.addDays(1))}, {"summary", d.name}, {"readOnly", true},
                               {"kind", "holiday"}, {"expected", d.expected}, {"substitute", d.substitute},
                               {"alarms", QJsonArray()}, {"recurrenceId", 0}};
        }
    }
    // Birthdays from Contacts
    if (cols.contains("birthdays")) {
        const pim::Collection &c = cols["birthdays"];
        const QDate a = QDateTime::fromSecsSinceEpoch(from).date(), b = QDateTime::fromSecsSinceEpoch(to).date();
        QSet<QString> seen;
        for (const pim::CardRow &r : m_store.cards({})) {
            if (r.birthday.isEmpty() || r.dirty == 2) continue;
            const QString bd = r.birthday;
            int month = 0, day = 0, year = 0;
            if (bd.startsWith("--")) { month = bd.mid(2, 2).toInt(); day = bd.mid(5, 2).toInt(); }
            else { year = bd.left(4).toInt(); month = bd.mid(5, 2).toInt(); day = bd.mid(8, 2).toInt(); }
            if (month < 1 || month > 12 || day < 1 || day > 31) continue;
            // The same person in two accounts: once
            const QString who = r.name.toLower() + '|' + QString::number(month) + '-' + QString::number(day);
            if (seen.contains(who)) continue;
            seen.insert(who);
            for (int y = a.year(); y <= b.year(); ++y) {
                QDate d(y, month, day);
                if (!d.isValid()) d = QDate(y, month, 28);   // 29 February in other years
                if (d < a || d > b) continue;
                const qint64 s = d.startOfDay().toSecsSinceEpoch(), en = d.addDays(1).startOfDay().toSecsSinceEpoch();
                if (en <= from || s >= to) continue;
                QJsonObject o{{"key", "birthdays|" + r.uid + '|' + QString::number(y)}, {"uid", "birthday-" + r.uid},
                              {"calendar", c.id}, {"color", c.color}, {"calendarName", c.name}, {"start", double(s)},
                              {"end", double(en)}, {"allDay", true}, {"startDate", dateText(d)},
                              {"endDate", dateText(d.addDays(1))}, {"summary", tr("%1’s birthday").arg(r.name)},
                              {"readOnly", true}, {"kind", "birthday"}, {"person", r.uid}, {"alarms", QJsonArray()},
                              {"recurrenceId", 0}};
                if (year > 1800) o["turns"] = y - year;
                out << o;
            }
        }
    }
    return out;
}

QJsonObject PimService::eventDetails(const QString &calendar, const QString &uid, qint64 recurrenceId) const
{
    auto c = m_store.collection(calendar);
    if (!c) return {};
    auto e = m_store.event(calendar, uid);
    if (!e || e->dirty == 2) return {};
    QJsonObject d = pim::ical::details(e->ics, recurrenceId);
    if (d.isEmpty()) return {};
    const QJsonObject a = account(c->account);
    d["calendar"] = c->id;
    d["calendarName"] = c->name;
    d["color"] = c->color;
    d["readOnly"] = c->readOnly || c->source == "webcal";
    d["accountKind"] = a.value("kind").toString(c->source);
    d["accountEmail"] = a.value("email").toString();
    d["accountWords"] = c->source == "local" ? tr("this computer") : accountWords(a);
    d["myEmail"] = emailForCalendar(c->id);
    // Who sends the invitations when people are added
    const QString kind = a.value("kind").toString();
    d["invitesBy"] = c->source == "local" ? QStringLiteral("mail")
                   : kind == "microsoft" ? QStringLiteral("microsoft")
                   : kind == "google" ? QStringLiteral("google")
                   : a.value("dav").toObject().value("scheduling").toBool() ? QStringLiteral("server") : QStringLiteral("mail");
    // Each attendee: in Contacts?
    QJsonArray people;
    for (const QJsonValue &v : d.value("attendees").toArray()) {
        QJsonObject p = v.toObject();
        const auto cards = m_store.cardsWithEmail(p.value("email").toString().toLower());
        if (!cards.isEmpty()) {
            p["card"] = cards.first().uid;
            if (p.value("name").toString().isEmpty()) p["name"] = cards.first().name;
            p["hasPhoto"] = cards.first().hasPhoto;
        }
        people << p;
    }
    d["attendees"] = people;
    return d;
}

QStringList PimService::myEmails() const
{
    QStringList out;
    for (const QJsonValue &v : m_accounts) {
        const QJsonObject a = v.toObject();
        const QString e = a.value("email").toString().trimmed().toLower();
        if (!e.isEmpty() && !out.contains(e)) out << e;
        const QString p = a.value("dav").toObject().value("principalEmail").toString().trimmed().toLower();
        if (!p.isEmpty() && !out.contains(p)) out << p;
    }
    return out;
}

QString PimService::emailForCalendar(const QString &calendar) const
{
    auto c = m_store.collection(calendar);
    if (!c) return {};
    const QJsonObject a = account(c->account);
    const QString p = a.value("dav").toObject().value("principalEmail").toString();
    return p.isEmpty() ? a.value("email").toString() : p;
}

void PimService::eventChanged(const pim::Collection &c)
{
    changed("events");
    scheduleReminders();
    if (c.source == "dav" || c.source == "graph") {
        // Send it soon (a burst of changes goes in one sync)
        const QString id = c.account;
        if (!m_pushSoon.contains(id)) {
            m_pushSoon.insert(id);
            QTimer::singleShot(1500, this, [this, id] {
                m_pushSoon.remove(id);
                syncAccount(id, false);
            });
        }
    }
}

void PimService::saveEvent(const QJsonObject &req, Reply reply)
{
    const QString calendar = req.value("calendar").toString();
    auto c = m_store.collection(calendar);
    if (!c || c->kind != "calendar") { reply({{"error", tr("Choose a calendar first.")}}); return; }
    if (c->readOnly || c->source == "webcal" || c->source == "holidays" || c->source == "birthdays") {
        reply({{"error", tr("“%1” can’t be changed here.").arg(c->name)}});
        return;
    }
    QJsonObject fields = req.value("fields").toObject();
    const QString uid = req.value("uid").toString();
    const QString scope = req.value("scope").toString("all");
    const qint64 rid = pim::ical::seconds(req.value("recurrenceId"));
    // Organizer for new events with people: the calendar's own address
    if (fields.contains("attendees") && !fields.value("attendees").toArray().isEmpty() && !fields.contains("organizer")) {
        const QString me = emailForCalendar(calendar);
        if (!me.isEmpty()) fields["organizer"] = QJsonObject{{"email", me}, {"name", account(c->account).value("name").toString()}};
    }
    if (uid.isEmpty()) {
        QString newUid;
        pim::EventRow e;
        e.collection = c->id;
        e.ics = pim::ical::newEvent(fields, &newUid);
        if (e.ics.isEmpty()) { reply({{"error", tr("The event couldn’t be written.")}}); return; }
        e.uid = newUid;
        e.dirty = c->source == "local" ? 0 : 1;
        m_store.putEvent(e);
        eventChanged(*c);
        reply({{"ok", true}, {"uid", newUid}, {"calendar", c->id}});
        return;
    }
    auto e = m_store.event(c->id, uid);
    if (!e) { reply({{"error", tr("This event isn’t there any more.")}}); return; }
    QString error;
    QByteArray split;
    const QByteArray text = pim::ical::applyEdit(e->ics, fields, scope, rid, &split, &error);
    if (text.isEmpty()) { reply({{"error", error.isEmpty() ? tr("The change couldn’t be made.") : error}}); return; }
    e->ics = text;
    if (c->source != "local") e->dirty = 1;
    m_store.putEvent(*e);
    QString splitUid;
    if (!split.isEmpty()) {
        pim::EventRow s;
        s.collection = c->id;
        s.ics = split;
        s.dirty = c->source == "local" ? 0 : 1;
        m_store.putEvent(s);
        splitUid = s.uid;
    }
    eventChanged(*c);
    reply({{"ok", true}, {"uid", uid}, {"calendar", c->id}, {"split", splitUid}});
}

void PimService::deleteEvent(const QJsonObject &req, Reply reply)
{
    auto c = m_store.collection(req.value("calendar").toString());
    if (!c) { reply({{"error", tr("No such calendar.")}}); return; }
    if (c->readOnly || c->source == "webcal" || c->source == "holidays" || c->source == "birthdays") {
        reply({{"error", tr("“%1” can’t be changed here.").arg(c->name)}});
        return;
    }
    const QString uid = req.value("uid").toString();
    auto e = m_store.event(c->id, uid);
    if (!e) { reply({{"ok", true}}); return; }
    const QString scope = req.value("scope").toString("all");
    bool gone = scope == "all";
    QByteArray text;
    if (!gone) text = pim::ical::removeTimes(e->ics, scope, pim::ical::seconds(req.value("recurrenceId")), &gone);
    if (gone) {
        if (c->source == "local" || e->href.isEmpty()) m_store.removeEvent(c->id, uid);
        else {
            e->dirty = 2;
            m_store.putEvent(*e);
        }
    } else {
        e->ics = text;
        if (c->source != "local") e->dirty = 1;
        m_store.putEvent(*e);
    }
    eventChanged(*c);
    reply({{"ok", true}});
}

void PimService::moveEvent(const QJsonObject &req, Reply reply)
{
    auto from = m_store.collection(req.value("calendar").toString());
    auto to = m_store.collection(req.value("to").toString());
    if (!from || !to || to->kind != "calendar" || to->readOnly || to->source == "webcal" || to->source == "holidays"
        || to->source == "birthdays") {
        reply({{"error", tr("It can’t go to that calendar.")}});
        return;
    }
    const QString uid = req.value("uid").toString();
    auto e = m_store.event(from->id, uid);
    if (!e) { reply({{"error", tr("This event isn’t there any more.")}}); return; }
    if (from->id == to->id) { reply({{"ok", true}}); return; }
    pim::EventRow copy;
    copy.collection = to->id;
    copy.ics = e->ics;
    copy.dirty = to->source == "local" ? 0 : 1;
    m_store.putEvent(copy);
    if (from->source == "local" || e->href.isEmpty()) m_store.removeEvent(from->id, uid);
    else if (!from->readOnly) {
        e->dirty = 2;
        m_store.putEvent(*e);
    }
    eventChanged(*from);
    eventChanged(*to);
    reply({{"ok", true}, {"calendar", to->id}});
}

QJsonObject PimService::importPreview(const QByteArray &ics, const QString &calendar) const
{
    if (ics.size() > 8 * 1024 * 1024) return {{"error", tr("The file is too big to be a calendar (8 MB at most).")}};
    if (!pim::ical::looksLikeCalendar(ics)) return {{"error", tr("This file isn’t a calendar (.ics).")}};
    QString name;
    const QList<QByteArray> objects = pim::ical::split(ics, &name);
    QJsonArray items;
    int fresh = 0, same = 0, changedCount = 0;
    for (const QByteArray &o : objects) {
        const auto summaries = pim::ical::summarize(o);
        if (summaries.isEmpty()) continue;
        const auto &s = summaries.first();
        QString state = "new", where;
        for (const pim::EventRow &e : m_store.eventsWithUid(s.uid)) {
            if (e.dirty == 2) continue;
            auto c = m_store.collection(e.collection);
            where = c ? c->name : QString();
            state = (e.ics == o || pim::ical::sequenceOf(e.ics) >= s.sequence) ? QStringLiteral("same") : QStringLiteral("changed");
            if (!calendar.isEmpty() && e.collection == calendar) break;
        }
        // The holidays calendar has it already (a school's "Bank holiday")
        if (state == "new" && s.allDay) {
            auto h = m_store.collection("holidays");
            if (h && !h->url.isEmpty()) {
                const QDate d = QDateTime::fromSecsSinceEpoch(s.start).date();
                for (const auto &day : pim::holidays::between(h->url, d, d.addDays(1)))
                    if (day.name.compare(s.summary, Qt::CaseInsensitive) == 0 || s.summary.contains(day.name, Qt::CaseInsensitive)) {
                        state = "holiday";
                        where = h->name;
                    }
            }
        }
        if (state == "new") ++fresh;
        else if (state == "changed") ++changedCount;
        else ++same;
        if (items.size() < 500)
            items << QJsonObject{{"uid", s.uid}, {"summary", s.summary}, {"location", s.location}, {"start", double(s.start)},
                                 {"allDay", s.allDay}, {"recurring", s.recurring}, {"state", state}, {"where", where},
                                 {"until", double(s.recurring ? 0 : s.until)}};
    }
    // A link to subscribe to instead, when the file says where it came from
    QString source;
    static const QRegularExpression re(QStringLiteral("(?m)^(?:X-ORIGINAL-URL|SOURCE|X-WR-SOURCE)[^:]*:(https?://\\S+)"));
    const auto m = re.match(QString::fromUtf8(ics.left(64 * 1024)));
    if (m.hasMatch()) source = m.captured(1).trimmed();
    return {{"name", name}, {"count", int(objects.size())}, {"fresh", fresh}, {"same", same}, {"changed", changedCount},
            {"items", items}, {"source", source}};
}

QJsonObject PimService::importEvents(const QByteArray &ics, const QString &calendar)
{
    auto c = m_store.collection(calendar);
    if (!c || c->readOnly || c->source == "webcal" || c->source == "holidays" || c->source == "birthdays")
        return {{"error", tr("Choose a calendar you can add to.")}};
    if (ics.size() > 8 * 1024 * 1024 || !pim::ical::looksLikeCalendar(ics)) return {{"error", tr("This file isn’t a calendar (.ics).")}};
    int added = 0, updated = 0;
    m_store.begin();
    for (const QByteArray &o : pim::ical::split(ics)) {
        const auto summaries = pim::ical::summarize(o);
        if (summaries.isEmpty()) continue;
        const auto &s = summaries.first();
        auto old = m_store.event(c->id, s.uid);
        if (old && old->dirty != 2) {
            if (old->ics == o || pim::ical::sequenceOf(old->ics) >= s.sequence) continue;
            old->ics = o;
            if (c->source != "local") old->dirty = 1;
            m_store.putEvent(*old);
            ++updated;
            continue;
        }
        // Already in another calendar of mine, the same or newer: left alone
        bool elsewhere = false;
        for (const pim::EventRow &e : m_store.eventsWithUid(s.uid))
            if (e.dirty != 2 && pim::ical::sequenceOf(e.ics) >= s.sequence) elsewhere = true;
        if (elsewhere) continue;
        pim::EventRow e;
        e.collection = c->id;
        e.ics = o;
        e.dirty = c->source == "local" ? 0 : 1;
        if (old) { e.href = old->href; e.etag = old->etag; }
        m_store.putEvent(e);
        ++added;
    }
    m_store.commit();
    eventChanged(*c);
    return {{"ok", true}, {"added", added}, {"updated", updated}, {"calendar", c->id}, {"calendarName", c->name}};
}

QJsonObject PimService::today() const
{
    const QDateTime now = QDateTime::currentDateTime();
    const QDate d = now.date();
    const qint64 a = d.startOfDay().toSecsSinceEpoch(), b = d.addDays(1).startOfDay().toSecsSinceEpoch();
    auto byStart = [](QJsonArray list) {
        QList<QJsonObject> v;
        for (const QJsonValue &x : list) v << x.toObject();
        std::stable_sort(v.begin(), v.end(), [](const QJsonObject &l, const QJsonObject &r) {
            if (l.value("allDay").toBool() != r.value("allDay").toBool()) return l.value("allDay").toBool();
            return l.value("start").toDouble() < r.value("start").toDouble();
        });
        QJsonArray out;
        for (const auto &o : v) out << o;
        return out;
    };
    const QJsonArray todays = byStart(occurrences(a, b, {}));
    // The next timed event that hasn't started yet, or is on now (within the next day)
    QJsonObject next;
    const qint64 t = now.toSecsSinceEpoch();
    for (const QJsonValue &v : byStart(occurrences(t - 12 * 3600, t + 36 * 3600, {}))) {
        const QJsonObject o = v.toObject();
        if (o.value("allDay").toBool() || o.value("myStatus").toString() == "DECLINED") continue;
        if (o.value("end").toDouble() <= t) continue;
        if (next.isEmpty() || o.value("start").toDouble() < next.value("start").toDouble()) next = o;
    }
    // Tomorrow's first, for the panel's last line
    QJsonObject tomorrow;
    for (const QJsonValue &v : byStart(occurrences(b, d.addDays(2).startOfDay().toSecsSinceEpoch(), {}))) {
        const QJsonObject o = v.toObject();
        if (o.value("allDay").toBool()) continue;
        tomorrow = o;
        break;
    }
    // Days of this month and the next with something on them (the panel's dots)
    QJsonArray busy;
    const QDate first(d.year(), d.month(), 1);
    QSet<QString> days;
    for (const QJsonValue &v : occurrences(first.startOfDay().toSecsSinceEpoch(), first.addMonths(2).startOfDay().toSecsSinceEpoch(), {})) {
        const QJsonObject o = v.toObject();
        if (o.value("kind").toString() == "holiday") continue;
        days.insert(QDateTime::fromSecsSinceEpoch(pim::ical::seconds(o.value("start"))).date().toString(Qt::ISODate));
    }
    for (const QString &s : days) busy << s;
    return {{"date", d.toString(Qt::ISODate)}, {"events", todays}, {"next", next}, {"tomorrow", tomorrow}, {"busy", busy},
            {"pill", m_store.setting("pill.minutes", "15").toInt()}};
}

QJsonArray PimService::holidayClashes(const QByteArray &ics, qint64 from) const
{
    QJsonArray out;
    auto h = m_store.collection("holidays");
    if (!h || h->url.isEmpty()) return out;
    for (qint64 s : pim::ical::nextStarts(ics, from, 30)) {
        const QDate d = QDateTime::fromSecsSinceEpoch(s).date();
        for (const auto &day : pim::holidays::between(h->url, d, d.addDays(1)))
            out << QJsonObject{{"date", d.toString(Qt::ISODate)}, {"name", day.name}, {"start", double(s)}};
        if (out.size() >= 5) break;
    }
    return out;
}
