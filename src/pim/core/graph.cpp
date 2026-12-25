#include "graph.h"

#include "ical.h"
#include "vcard.h"

#include <QDateTime>
#include <QHash>
#include <QTimeZone>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QUrl>

namespace pim
{
namespace
{
const QString kBase = QStringLiteral("https://graph.microsoft.com/v1.0");

QString dayCode(const QString &day)
{
    static const QHash<QString, QString> m{{"monday", "MO"}, {"tuesday", "TU"}, {"wednesday", "WE"}, {"thursday", "TH"},
                                           {"friday", "FR"}, {"saturday", "SA"}, {"sunday", "SU"}};
    return m.value(day.toLower());
}

QString dayName(const QString &code)
{
    static const QHash<QString, QString> m{{"MO", "monday"}, {"TU", "tuesday"}, {"WE", "wednesday"}, {"TH", "thursday"},
                                           {"FR", "friday"}, {"SA", "saturday"}, {"SU", "sunday"}};
    return m.value(code.right(2).toUpper());
}

int indexNumber(const QString &index)
{
    static const QHash<QString, int> m{{"first", 1}, {"second", 2}, {"third", 3}, {"fourth", 4}, {"last", -1}};
    return m.value(index, 1);
}

// Graph's recurrence as an RRULE
QString ruleOf(const QJsonObject &rec)
{
    if (rec.isEmpty()) return {};
    const QJsonObject p = rec.value("pattern").toObject(), r = rec.value("range").toObject();
    const QString type = p.value("type").toString();
    QStringList parts;
    QStringList days;
    for (const QJsonValue &d : p.value("daysOfWeek").toArray()) days << dayCode(d.toString());
    const int idx = indexNumber(p.value("index").toString());
    if (type == "daily") parts << "FREQ=DAILY";
    else if (type == "weekly") parts << "FREQ=WEEKLY" << "BYDAY=" + days.join(',');
    else if (type == "absoluteMonthly") parts << "FREQ=MONTHLY" << "BYMONTHDAY=" + QString::number(p.value("dayOfMonth").toInt());
    else if (type == "relativeMonthly") {
        QStringList d;
        for (const QString &x : days) d << QString::number(idx) + x;
        parts << "FREQ=MONTHLY" << "BYDAY=" + d.join(',');
    } else if (type == "absoluteYearly") parts << "FREQ=YEARLY" << "BYMONTH=" + QString::number(p.value("month").toInt())
                                                << "BYMONTHDAY=" + QString::number(p.value("dayOfMonth").toInt());
    else if (type == "relativeYearly") {
        QStringList d;
        for (const QString &x : days) d << QString::number(idx) + x;
        parts << "FREQ=YEARLY" << "BYMONTH=" + QString::number(p.value("month").toInt()) << "BYDAY=" + d.join(',');
    } else return {};
    const int interval = p.value("interval").toInt(1);
    if (interval > 1) parts << "INTERVAL=" + QString::number(interval);
    return parts.join(';');
}

QJsonObject recurrenceOf(const QJsonObject &repeat, qint64 start)
{
    const QString rule = repeat.value("rule").toString();
    if (rule.isEmpty()) return {};
    QHash<QString, QString> r;
    for (const QString &p : rule.split(';', Qt::SkipEmptyParts)) r.insert(p.section('=', 0, 0).toUpper(), p.section('=', 1).toUpper());
    QJsonObject pattern{{"interval", qMax(1, r.value("INTERVAL", "1").toInt())}};
    QJsonArray days;
    QString index;
    for (const QString &d : r.value("BYDAY").split(',', Qt::SkipEmptyParts)) {
        days << dayName(d);
        const int n = d.left(d.size() - 2).toInt();
        if (n != 0) index = n == -1 ? "last" : QStringList{"", "first", "second", "third", "fourth"}.value(qBound(1, n, 4));
    }
    const QString freq = r.value("FREQ");
    const QDate first = QDateTime::fromSecsSinceEpoch(start).date();
    if (freq == "DAILY") pattern["type"] = "daily";
    else if (freq == "WEEKLY") {
        pattern["type"] = "weekly";
        pattern["daysOfWeek"] = days.isEmpty() ? QJsonArray{dayName(QStringList{"", "MO", "TU", "WE", "TH", "FR", "SA", "SU"}.at(first.dayOfWeek()))} : days;
    } else if (freq == "MONTHLY" && !index.isEmpty()) {
        pattern["type"] = "relativeMonthly";
        pattern["daysOfWeek"] = days;
        pattern["index"] = index;
    } else if (freq == "MONTHLY") {
        pattern["type"] = "absoluteMonthly";
        pattern["dayOfMonth"] = r.contains("BYMONTHDAY") ? r.value("BYMONTHDAY").toInt() : first.day();
    } else if (freq == "YEARLY") {
        pattern["type"] = "absoluteYearly";
        pattern["month"] = r.contains("BYMONTH") ? r.value("BYMONTH").toInt() : first.month();
        pattern["dayOfMonth"] = r.contains("BYMONTHDAY") ? r.value("BYMONTHDAY").toInt() : first.day();
    } else return {};
    QJsonObject range{{"startDate", first.toString(Qt::ISODate)}};
    const QString until = repeat.value("until").toString();
    if (!until.isEmpty()) { range["type"] = "endDate"; range["endDate"] = until; }
    else if (repeat.value("count").toInt() > 0) { range["type"] = "numbered"; range["numberOfOccurrences"] = repeat.value("count").toInt(); }
    else range["type"] = "noEnd";
    return QJsonObject{{"pattern", pattern}, {"range", range}};
}

qint64 graphTime(const QJsonObject &t)
{
    // With Prefer: outlook.timezone="UTC" every time comes as UTC wall-clock time
    QString s = t.value("dateTime").toString();
    const int dot = s.indexOf('.');
    if (dot > 0) s = s.left(dot);
    QDateTime d = QDateTime::fromString(s, Qt::ISODate);
    d.setTimeZone(QTimeZone::UTC);
    return d.toSecsSinceEpoch();
}

QString utcText(qint64 secs)
{
    return QDateTime::fromSecsSinceEpoch(secs, QTimeZone::UTC).toString("yyyy-MM-dd'T'HH:mm:ss");
}

QString statusOf(const QString &response)
{
    if (response == "accepted" || response == "organizer") return QStringLiteral("ACCEPTED");
    if (response == "declined") return QStringLiteral("DECLINED");
    if (response == "tentativelyAccepted") return QStringLiteral("TENTATIVE");
    return QStringLiteral("NEEDS-ACTION");
}
}

Graph::Graph(QNetworkAccessManager *nam, const QString &account, QObject *parent)
    : QObject(parent), m_nam(nam), m_account(account), m_alive(std::make_shared<bool>(true))
{
}

Graph::~Graph() { *m_alive = false; }

void Graph::call(const QByteArray &verb, const QString &path, const QJsonObject &body,
                 std::function<void(int, const QJsonObject &, const QString &)> done)
{
    const QUrl url(path.startsWith("https://") ? path : kBase + path);
    if (url.host() != "graph.microsoft.com") {
        done(0, {}, tr("Microsoft sent Zirah somewhere else, so it stopped."));
        return;
    }
    QNetworkRequest req(url);
    req.setTransferTimeout(60 * 1000);
    req.setRawHeader("Authorization", "Bearer " + m_token.toUtf8());
    req.setRawHeader("Prefer", "outlook.timezone=\"UTC\", outlook.body-content-type=\"text\"");
    req.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
    const QByteArray data = body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact);
    QNetworkReply *reply = m_nam->sendCustomRequest(req, verb, data);
    std::weak_ptr<bool> alive = m_alive;
    connect(reply, &QNetworkReply::finished, this, [this, alive, reply, done, data] {
        reply->deleteLater();
        if (alive.expired()) return;
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QByteArray bytes = reply->readAll();
        emit traffic(m_account, bytes.size() + data.size() + 800);
        const QJsonObject o = QJsonDocument::fromJson(bytes).object();
        QString error;
        if (status == 401) error = tr("Microsoft asks you to sign in again.");
        else if (status >= 400 || status == 0) {
            error = o.value("error").toObject().value("message").toString();
            if (error.isEmpty()) error = reply->errorString();
        }
        done(status, o, error);
    });
}

void Graph::pages(const QString &path, QJsonArray *into, std::function<void(const QString &)> done)
{
    auto self = QPointer<Graph>(this);
    call("GET", path, {}, [self, into, done](int, const QJsonObject &o, const QString &error) {
        if (!self) return;
        if (!error.isEmpty()) { done(error); return; }
        for (const QJsonValue &v : o.value("value").toArray()) into->append(v);
        const QString next = o.value("@odata.nextLink").toString();
        if (!next.isEmpty() && into->size() < 20000) self->pages(next, into, done);
        else done({});
    });
}

void Graph::calendars(std::function<void(const QJsonArray &, const QString &)> done)
{
    auto list = std::make_shared<QJsonArray>();
    pages("/me/calendars?$top=100", list.get(), [list, done](const QString &error) {
        QJsonArray out;
        for (const QJsonValue &v : *list) {
            const QJsonObject c = v.toObject();
            out << QJsonObject{{"id", c.value("id")}, {"name", c.value("name")}, {"color", c.value("hexColor").toString()},
                               {"readOnly", !c.value("canEdit").toBool(true)}, {"isDefault", c.value("isDefaultCalendar").toBool()}};
        }
        done(out, error);
    });
}

void Graph::events(const QString &calendarId, std::function<void(const QList<GraphItem> &, const QString &)> done)
{
    auto list = std::make_shared<QJsonArray>();
    pages("/me/calendars/" + QUrl::toPercentEncoding(calendarId) + "/events?$top=200", list.get(), [list, done](const QString &error) {
        QList<GraphItem> out;
        for (const QJsonValue &v : *list) {
            const QJsonObject e = v.toObject();
            const QByteArray ics = eventToIcs(e);
            if (!ics.isEmpty()) out << GraphItem{e.value("id").toString(), e.value("changeKey").toString(), ics};
        }
        done(out, error);
    });
}

void Graph::contacts(std::function<void(const QList<GraphItem> &, const QString &)> done)
{
    auto list = std::make_shared<QJsonArray>();
    pages("/me/contacts?$top=200", list.get(), [list, done](const QString &error) {
        QList<GraphItem> out;
        for (const QJsonValue &v : *list) {
            const QJsonObject c = v.toObject();
            out << GraphItem{c.value("id").toString(), c.value("changeKey").toString(), contactToVcard(c)};
        }
        done(out, error);
    });
}

void Graph::saveEvent(const QString &calendarId, const QString &id, const QJsonObject &fields,
                      std::function<void(const QString &, const QString &)> done)
{
    const QJsonObject body = fieldsToEvent(fields);
    if (id.isEmpty())
        call("POST", "/me/calendars/" + QUrl::toPercentEncoding(calendarId) + "/events", body,
             [done](int, const QJsonObject &o, const QString &e) { done(o.value("id").toString(), e); });
    else
        call("PATCH", "/me/events/" + QUrl::toPercentEncoding(id), body, [done, id](int, const QJsonObject &, const QString &e) { done(id, e); });
}

void Graph::deleteEvent(const QString &id, Done done)
{
    call("DELETE", "/me/events/" + QUrl::toPercentEncoding(id), {}, [done](int status, const QJsonObject &, const QString &e) {
        done(status == 404 || e.isEmpty(), status == 404 ? QString() : e);
    });
}

void Graph::answer(const QString &id, const QString &how, const QString &comment, bool sendResponse, Done done)
{
    call("POST", "/me/events/" + QUrl::toPercentEncoding(id) + "/" + how, QJsonObject{{"comment", comment}, {"sendResponse", sendResponse}},
         [done](int, const QJsonObject &, const QString &e) { done(e.isEmpty(), e); });
}

void Graph::saveContact(const QString &id, const QJsonObject &card, std::function<void(const QString &, const QString &)> done)
{
    const QJsonObject body = cardToContact(card);
    if (id.isEmpty())
        call("POST", "/me/contacts", body, [done](int, const QJsonObject &o, const QString &e) { done(o.value("id").toString(), e); });
    else
        call("PATCH", "/me/contacts/" + QUrl::toPercentEncoding(id), body, [done, id](int, const QJsonObject &, const QString &e) { done(id, e); });
}

void Graph::deleteContact(const QString &id, Done done)
{
    call("DELETE", "/me/contacts/" + QUrl::toPercentEncoding(id), {}, [done](int status, const QJsonObject &, const QString &e) {
        done(status == 404 || e.isEmpty(), status == 404 ? QString() : e);
    });
}

QByteArray Graph::eventToIcs(const QJsonObject &e)
{
    if (e.value("type").toString() == "occurrence" || e.value("isCancelled").toBool()) return {};
    QJsonObject f;
    f["uid"] = e.value("iCalUId").toString(e.value("id").toString());
    f["summary"] = e.value("subject").toString();
    f["location"] = e.value("location").toObject().value("displayName").toString();
    f["description"] = e.value("body").toObject().value("content").toString(e.value("bodyPreview").toString()).left(20000);
    const QString join = e.value("onlineMeeting").toObject().value("joinUrl").toString();
    if (!join.isEmpty()) f["url"] = join;
    const qint64 start = graphTime(e.value("start").toObject()), end = graphTime(e.value("end").toObject());
    if (e.value("isAllDay").toBool()) {
        f["allDay"] = true;
        f["startDate"] = QDateTime::fromSecsSinceEpoch(start, QTimeZone::UTC).date().toString(Qt::ISODate);
        f["endDate"] = QDateTime::fromSecsSinceEpoch(end, QTimeZone::UTC).date().toString(Qt::ISODate);
    } else {
        f["start"] = double(start);
        f["end"] = double(end);
        f["tz"] = "UTC";
    }
    const QString rule = ruleOf(e.value("recurrence").toObject());
    if (!rule.isEmpty()) {
        QJsonObject rep{{"rule", rule}};
        const QJsonObject range = e.value("recurrence").toObject().value("range").toObject();
        if (range.value("type").toString() == "endDate") rep["until"] = range.value("endDate").toString();
        else if (range.value("type").toString() == "numbered") rep["count"] = range.value("numberOfOccurrences").toInt();
        f["repeat"] = rep;
    }
    QJsonArray alarms;
    if (e.value("isReminderOn").toBool()) alarms << e.value("reminderMinutesBeforeStart").toInt(15);
    f["alarms"] = alarms;
    QJsonArray people;
    for (const QJsonValue &v : e.value("attendees").toArray()) {
        const QJsonObject a = v.toObject();
        const QJsonObject ea = a.value("emailAddress").toObject();
        people << QJsonObject{{"email", ea.value("address")}, {"name", ea.value("name")},
                              {"status", statusOf(a.value("status").toObject().value("response").toString())},
                              {"role", a.value("type").toString() == "optional" ? "OPT-PARTICIPANT" : "REQ-PARTICIPANT"}};
    }
    if (!people.isEmpty()) {
        f["attendees"] = people;
        const QJsonObject org = e.value("organizer").toObject().value("emailAddress").toObject();
        f["organizer"] = QJsonObject{{"email", org.value("address")}, {"name", org.value("name")}};
    }
    if (e.value("showAs").toString() == "tentative") f["status"] = "TENTATIVE";
    QString uid;
    return ical::newEvent(f, &uid);
}

QJsonObject Graph::fieldsToEvent(const QJsonObject &f)
{
    QJsonObject e;
    if (f.contains("summary")) e["subject"] = f.value("summary");
    if (f.contains("description")) e["body"] = QJsonObject{{"contentType", "text"}, {"content", f.value("description")}};
    if (f.contains("location")) e["location"] = QJsonObject{{"displayName", f.value("location")}};
    if (f.value("allDay").toBool()) {
        e["isAllDay"] = true;
        e["start"] = QJsonObject{{"dateTime", f.value("startDate").toString() + "T00:00:00"}, {"timeZone", "UTC"}};
        e["end"] = QJsonObject{{"dateTime", f.value("endDate").toString() + "T00:00:00"}, {"timeZone", "UTC"}};
    } else if (f.contains("start")) {
        e["isAllDay"] = false;
        e["start"] = QJsonObject{{"dateTime", utcText(pim::ical::seconds(f.value("start")))}, {"timeZone", "UTC"}};
        e["end"] = QJsonObject{{"dateTime", utcText(pim::ical::seconds(f.value("end")))}, {"timeZone", "UTC"}};
    }
    if (f.contains("repeat")) {
        const QJsonObject r = recurrenceOf(f.value("repeat").toObject(), pim::ical::seconds(f.value("start")));
        e["recurrence"] = r.isEmpty() ? QJsonValue(QJsonValue::Null) : QJsonValue(r);
    }
    if (f.contains("alarms")) {
        const QJsonArray a = f.value("alarms").toArray();
        e["isReminderOn"] = !a.isEmpty();
        if (!a.isEmpty()) e["reminderMinutesBeforeStart"] = a.first().toInt();
    }
    if (f.contains("attendees")) {
        QJsonArray people;
        for (const QJsonValue &v : f.value("attendees").toArray()) {
            const QJsonObject a = v.toObject();
            people << QJsonObject{{"emailAddress", QJsonObject{{"address", a.value("email")}, {"name", a.value("name")}}},
                                  {"type", a.value("role").toString() == "OPT-PARTICIPANT" ? "optional" : "required"}};
        }
        e["attendees"] = people;
    }
    return e;
}

QByteArray Graph::contactToVcard(const QJsonObject &c)
{
    QJsonObject f;
    f["uid"] = c.value("id").toString();
    f["name"] = c.value("displayName").toString();
    f["given"] = c.value("givenName").toString();
    f["family"] = c.value("surname").toString();
    f["middle"] = c.value("middleName").toString();
    f["nickname"] = c.value("nickName").toString();
    f["org"] = c.value("companyName").toString();
    f["department"] = c.value("department").toString();
    f["title"] = c.value("jobTitle").toString();
    f["note"] = c.value("personalNotes").toString();
    QJsonArray emails, phones, addresses;
    for (const QJsonValue &v : c.value("emailAddresses").toArray()) emails << QJsonObject{{"label", "other"}, {"value", v.toObject().value("address")}};
    for (const QJsonValue &v : c.value("businessPhones").toArray()) phones << QJsonObject{{"label", "work"}, {"value", v.toString()}};
    for (const QJsonValue &v : c.value("homePhones").toArray()) phones << QJsonObject{{"label", "home"}, {"value", v.toString()}};
    if (!c.value("mobilePhone").toString().isEmpty()) phones << QJsonObject{{"label", "mobile"}, {"value", c.value("mobilePhone")}};
    for (const auto &[key, label] : {std::pair{"homeAddress", "home"}, std::pair{"businessAddress", "work"}}) {
        const QJsonObject a = c.value(key).toObject();
        QStringList parts;
        for (const char *k : {"street", "city", "state", "postalCode", "countryOrRegion"})
            if (!a.value(k).toString().isEmpty()) parts << a.value(k).toString();
        if (!parts.isEmpty()) addresses << QJsonObject{{"label", label}, {"value", parts.join(", ")}};
    }
    f["emails"] = emails;
    f["phones"] = phones;
    f["addresses"] = addresses;
    const QString b = c.value("birthday").toString();
    if (!b.isEmpty()) f["birthday"] = b.left(10);
    QString uid;
    return vcard::make(f, {}, "3.0", &uid);
}

QJsonObject Graph::cardToContact(const QJsonObject &card)
{
    QJsonObject c{{"givenName", card.value("given")}, {"surname", card.value("family")}, {"middleName", card.value("middle")},
                  {"nickName", card.value("nickname")}, {"companyName", card.value("org")}, {"department", card.value("department")},
                  {"jobTitle", card.value("title")}, {"personalNotes", card.value("note")}};
    if (!card.value("name").toString().isEmpty()) c["displayName"] = card.value("name");
    QJsonArray emails, business, home;
    QString mobile;
    for (const QJsonValue &v : card.value("emails").toArray()) emails << QJsonObject{{"address", v.toObject().value("value")}};
    for (const QJsonValue &v : card.value("phones").toArray()) {
        const QString l = v.toObject().value("label").toString(), n = v.toObject().value("value").toString();
        if (l == "mobile" && mobile.isEmpty()) mobile = n;
        else if (l == "work") business << n;
        else home << n;
    }
    c["emailAddresses"] = emails;
    c["businessPhones"] = business;
    c["homePhones"] = home;
    c["mobilePhone"] = mobile;
    const QString b = card.value("birthday").toString();
    if (QDate::fromString(b, Qt::ISODate).isValid()) c["birthday"] = b + "T11:59:00Z";
    return c;
}
}
