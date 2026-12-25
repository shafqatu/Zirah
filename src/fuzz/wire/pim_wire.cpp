// fuzz-pim-wire: what any local app can send to zirah-pim's sockets
// (src/pim/core/wire.h), the full one and Mail's narrow one. The bytes go into
// the real pim::takeFrames, whole and in pieces, behind the service's own
// guard (service.cpp, accept(): a buffer over kMaxFrame + 4 closes). Each
// request then goes where PimService::handle() / handleMail() send its
// fields, wherever that is a pure function (pim/core: ical.cpp on libical,
// vcard.cpp, holidays.cpp):
//   ruleWords                        ical::ruleWords(rule, start, allDay)
//   saveEvent (new) / holidayCheck   ical::newEvent(fields), then nextStarts,
//                                    details, summarize, holidays::between
//   saveEvent (a change)             ical::applyEdit(stored, fields, scope, recurrenceId)
//   deleteEvent                      ical::removeTimes(stored, scope, recurrenceId)
//   occurrences / event              ical::expand(stored, from, to) / details(stored, recurrenceId)
//   importPreview / import           ical::split, summarize, sequenceOf of "text"
//   invitation / answer (Mail's)     ical::invitation, applyCancel, asCalendarCopy, reply of "ics"
//   saveCard                         vcard::make / vcard::edit(stored, fields), read, matchKeys
//   cardsImportPreview / cardsImport vcard::split + read / fromCsv of "text"
//   cardsExport                      vcard::convert(stored, version)
//   setHolidays / countries          holidays::countryName, forYear
// "stored" is a made-up event (a weekly series with an exception and its
// time zone) and a made-up card, standing for what the store would hold. The
// store (SQLite), the network and the keyring aren't run. Each reply goes
// through pim::frame and back through the client's takeFrames.
#include "holidays.h"
#include "ical.h"
#include "vcard.h"
#include "wire.h"
#include "wirefeed.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QJsonArray>

namespace
{
bool take(QByteArray &buffer, auto onFrame) { return pim::takeFrames(buffer, onFrame); }

const QByteArray kStoredEvent = QByteArrayLiteral(
    "BEGIN:VCALENDAR\r\n"
    "VERSION:2.0\r\n"
    "PRODID:-//Example//Made up//EN\r\n"
    "BEGIN:VTIMEZONE\r\n"
    "TZID:Europe/Berlin\r\n"
    "BEGIN:DAYLIGHT\r\n"
    "TZOFFSETFROM:+0100\r\nTZOFFSETTO:+0200\r\nTZNAME:CEST\r\nDTSTART:19700329T020000\r\n"
    "RRULE:FREQ=YEARLY;BYMONTH=3;BYDAY=-1SU\r\n"
    "END:DAYLIGHT\r\n"
    "BEGIN:STANDARD\r\n"
    "TZOFFSETFROM:+0200\r\nTZOFFSETTO:+0100\r\nTZNAME:CET\r\nDTSTART:19701025T030000\r\n"
    "RRULE:FREQ=YEARLY;BYMONTH=10;BYDAY=-1SU\r\n"
    "END:STANDARD\r\n"
    "END:VTIMEZONE\r\n"
    "BEGIN:VEVENT\r\n"
    "UID:weekly-standup-0001@example.test\r\n"
    "DTSTAMP:20261201T090000Z\r\n"
    "DTSTART;TZID=Europe/Berlin:20261202T093000\r\n"
    "DTEND;TZID=Europe/Berlin:20261202T100000\r\n"
    "RRULE:FREQ=WEEKLY;BYDAY=WE;COUNT=20\r\n"
    "EXDATE;TZID=Europe/Berlin:20261223T093000\r\n"
    "SUMMARY:Stand-up\r\n"
    "LOCATION:Room 4\r\n"
    "ORGANIZER;CN=Robin Example:mailto:robin@example.test\r\n"
    "ATTENDEE;CN=Sam Example;PARTSTAT=ACCEPTED:mailto:sam@example.test\r\n"
    "ATTENDEE;PARTSTAT=NEEDS-ACTION;RSVP=TRUE:mailto:me@example.test\r\n"
    "SEQUENCE:2\r\n"
    "BEGIN:VALARM\r\nACTION:DISPLAY\r\nTRIGGER:-PT15M\r\nDESCRIPTION:Stand-up\r\nEND:VALARM\r\n"
    "END:VEVENT\r\n"
    "BEGIN:VEVENT\r\n"
    "UID:weekly-standup-0001@example.test\r\n"
    "DTSTAMP:20261201T090000Z\r\n"
    "RECURRENCE-ID;TZID=Europe/Berlin:20261209T093000\r\n"
    "DTSTART;TZID=Europe/Berlin:20261209T110000\r\n"
    "DTEND;TZID=Europe/Berlin:20261209T113000\r\n"
    "SUMMARY:Stand-up (moved)\r\n"
    "SEQUENCE:3\r\n"
    "END:VEVENT\r\n"
    "END:VCALENDAR\r\n");
constexpr qint64 kStoredSecondTime = 1796805000;   // 2026-12-09 09:30 in Berlin: the moved one

const QByteArray kStoredCard = QByteArrayLiteral(
    "BEGIN:VCARD\r\n"
    "VERSION:3.0\r\n"
    "UID:card-0001@example.test\r\n"
    "FN:Sam Example\r\n"
    "N:Example;Sam;;;\r\n"
    "ORG:Example Works;Design\r\n"
    "TITLE:Designer\r\n"
    "EMAIL;TYPE=WORK,PREF:sam@example.test\r\n"
    "TEL;TYPE=CELL:+44 7700 900123\r\n"
    "ADR;TYPE=HOME:;;1 Made-up Street;Exampleton;;EX1 2MP;United Kingdom\r\n"
    "BDAY:1990-04-01\r\n"
    "NOTE:Likes tea\\, not coffee.\r\n"
    "X-OTHER-APP:kept as it is\r\n"
    "END:VCARD\r\n");

QString str(const QJsonObject &req, const char *k) { return req.value(QLatin1String(k)).toString(); }
qint64 num(const QJsonObject &req, const char *k) { return fuzzwire::number(req.value(QLatin1String(k))); }

QJsonArray asJson(const QList<qint64> &list)
{
    QJsonArray a;
    for (qint64 x : list) a << double(x);
    return a;
}

void lookAtEvent(const QByteArray &ics, qint64 recurrenceId)
{
    if (ics.isEmpty()) return;
    (void)pim::ical::details(ics, recurrenceId);
    for (const auto &s : pim::ical::summarize(ics)) (void)s.uid;
    (void)pim::ical::uidOf(ics);
    (void)pim::ical::sequenceOf(ics);
}

QJsonObject event(const QString &op, const QJsonObject &req)
{
    const QJsonObject fields = req.value("fields").toObject();
    const QString scope = req.value("scope").toString("all");
    const qint64 rid = num(req, "recurrenceId");
    if (op == QLatin1String("ruleWords")) return {{"words", pim::ical::ruleWords(str(req, "rule"), num(req, "start"), req.value("allDay").toBool())}};
    if (op == QLatin1String("saveEvent") && !str(req, "uid").isEmpty()) {
        QByteArray split;
        QString error;
        const QByteArray text = pim::ical::applyEdit(kStoredEvent, fields, scope, rid, &split, &error);
        lookAtEvent(text, rid);
        lookAtEvent(split, 0);
        // (Calendar's next look: the months around that time; kept to 1970…2100 here, the harness's own sums)
        const qint64 around = std::clamp<qint64>(rid, 0, 4102444800);
        if (!text.isEmpty()) (void)pim::ical::expand(text, around - 86400 * 30, around + 86400 * 400);
        return {{"ok", !text.isEmpty()}, {"error", error}};
    }
    if (op == QLatin1String("saveEvent") || op == QLatin1String("holidayCheck")) {
        QByteArray ics = op == QLatin1String("holidayCheck") ? str(req, "ics").toUtf8() : QByteArray();
        QString uid;
        if (ics.isEmpty()) ics = pim::ical::newEvent(fields, &uid);
        lookAtEvent(ics, 0);
        const QString country = req.value("country").toString(QStringLiteral("GB")).left(8);
        QJsonArray clashes;
        for (qint64 s : pim::ical::nextStarts(ics, num(req, "from"), 30)) {
            const QDate d = QDateTime::fromSecsSinceEpoch(s).date();
            for (const auto &day : pim::holidays::between(country, d, d.addDays(1))) clashes << day.name;
            if (clashes.size() >= 5) break;
        }
        return {{"uid", uid}, {"clashes", clashes}};
    }
    if (op == QLatin1String("deleteEvent")) {
        bool gone = false;
        const QByteArray left = pim::ical::removeTimes(kStoredEvent, scope, rid, &gone);
        lookAtEvent(left, 0);
        return {{"gone", gone}};
    }
    if (op == QLatin1String("occurrences")) {
        QJsonArray out;
        for (const auto &o : pim::ical::expand(kStoredEvent, num(req, "from"), num(req, "to"))) out << double(o.start);
        return {{"occurrences", out}};
    }
    if (op == QLatin1String("event")) return {{"event", pim::ical::details(kStoredEvent, rid ? rid : kStoredSecondTime)}};
    if (op == QLatin1String("importPreview") || op == QLatin1String("import")) {
        const QByteArray ics = str(req, "text").toUtf8();
        if (ics.size() > 8 * 1024 * 1024 || !pim::ical::looksLikeCalendar(ics)) return {{"error", "not a calendar"}};
        QString name;
        int n = 0;
        for (const QByteArray &o : pim::ical::split(ics, &name)) {
            const auto summaries = pim::ical::summarize(o);
            if (!summaries.isEmpty()) ++n;
            (void)pim::ical::sequenceOf(o);
        }
        return {{"count", n}, {"name", name}};
    }
    return {};
}

QJsonObject invitation(const QString &op, const QJsonObject &req)
{
    const QByteArray ics = str(req, "ics").toUtf8();
    if (ics.isEmpty() || ics.size() > 2 * 1024 * 1024 || !pim::ical::looksLikeCalendar(ics)) return {{"error", "can't be read"}};
    QStringList mine{QStringLiteral("me@example.test")};
    const QString to = str(req, "to").trimmed().toLower();
    if (!to.isEmpty() && !mine.contains(to)) mine.prepend(to);
    const QJsonObject inv = pim::ical::invitation(ics, mine);
    if (inv.isEmpty()) return {{"error", "can't be read"}};
    QString me = inv.value("me").toObject().value("email").toString().toLower();
    if (me.isEmpty()) me = to;
    if (op == QLatin1String("invitation")) {
        bool gone = false;
        if (inv.value("method").toString() == QLatin1String("CANCEL")) lookAtEvent(pim::ical::applyCancel(kStoredEvent, ics, &gone), 0);
        lookAtEvent(pim::ical::asCalendarCopy(ics, me, QStringLiteral("NEEDS-ACTION")), 0);
        return {{"invitation", inv}, {"gone", gone}};
    }
    const QString how = str(req, "how");
    if (!(how == "ACCEPTED" || how == "TENTATIVE" || how == "DECLINED") || me.isEmpty()) return {{"error", "no answer"}};
    lookAtEvent(pim::ical::asCalendarCopy(ics, me, how), 0);
    const QByteArray answer = pim::ical::reply(ics, me, how, str(req, "comment").left(2000));
    lookAtEvent(answer, 0);
    return {{"reply", QString::fromUtf8(answer)}};
}

void lookAtCard(const QByteArray &vcf)
{
    if (vcf.isEmpty()) return;
    const QJsonObject card = pim::vcard::read(vcf);
    (void)pim::vcard::photoOf(vcf);
    (void)pim::vcard::matchKeys(card);
    (void)pim::vcard::initials(card);
    (void)pim::vcard::sortKey(card);
    (void)pim::vcard::uidOf(vcf);
}

QJsonObject card(const QString &op, const QJsonObject &req)
{
    if (op == QLatin1String("saveCard")) {
        QJsonObject fields = req.value("fields").toObject();
        // (the photo is decoded and checked as a picture by the service first: safePhoto, not here)
        if (!str(req, "uid").isEmpty()) {
            const QByteArray vcf = pim::vcard::edit(kStoredCard, fields, QByteArray(), false);
            lookAtCard(vcf);
            return {{"ok", !vcf.isEmpty()}};
        }
        QString uid;
        const QByteArray vcf = pim::vcard::make(fields, QByteArray(), req.value("local").toBool() ? QStringLiteral("4.0") : QStringLiteral("3.0"), &uid);
        lookAtCard(vcf);
        return {{"uid", uid}};
    }
    if (op == QLatin1String("cardsImportPreview") || op == QLatin1String("cardsImport")) {
        const QByteArray data = str(req, "text").toUtf8();
        if (data.size() > 32 * 1024 * 1024) return {{"error", "too big"}};
        int n = 0;
        if (str(req, "format") == QLatin1String("csv")) {
            QString error;
            for (const QJsonObject &f : pim::vcard::fromCsv(data, &error)) {
                QString uid;
                lookAtCard(pim::vcard::make(f, QByteArray(), QStringLiteral("4.0"), &uid));
                (void)pim::vcard::matchKeys(f);
                ++n;
            }
        } else {
            for (const QByteArray &one : pim::vcard::split(data)) {
                lookAtCard(one);
                // cardsImport: what's new from the file goes onto the card already here
                const QJsonObject o = pim::vcard::read(one);
                if (!o.isEmpty()) lookAtCard(pim::vcard::edit(kStoredCard, o, pim::vcard::photoOf(one), false));
                ++n;
            }
        }
        return {{"count", n}};
    }
    if (op == QLatin1String("cardsExport")) {
        const QString version = str(req, "version");
        const QByteArray out = pim::vcard::convert(kStoredCard, version.isEmpty() ? QStringLiteral("3.0") : version, req.value("photos").toBool(true));
        lookAtCard(out);
        return {{"count", 1}};
    }
    return {};
}

void onFrame(const QJsonObject &req, bool mail)
{
    const QString op = req.value("op").toString();
    QJsonObject answer;
    if (mail) {
        // Mail's narrow door: complete, wroteTo, invitation, answer, restore (the store's), nothing else
        if (op == QLatin1String("invitation") || op == QLatin1String("answer")) answer = invitation(op, req);
        else answer = {{"error", "Mail may not ask that."}};
    } else if (op == QLatin1String("invitation") || op == QLatin1String("answer")) {
        answer = invitation(op, req);
    } else if (op == QLatin1String("setHolidays") || op == QLatin1String("countries")) {
        const QString country = str(req, "country");
        int days = 0;
        for (int year : {2026, 2027}) days += int(pim::holidays::forYear(country, year).size());
        answer = {{"name", pim::holidays::countryName(country)}, {"days", days}};
    } else if (op.contains(QLatin1String("Card")) || op.startsWith(QLatin1String("cards"))) {
        answer = card(op, req);
    } else {
        answer = event(op, req);
    }
    answer.insert("id", req.value("id"));
    fuzzwire::replyComesBack(answer, [](const QJsonObject &o) { return pim::frame(o); },
                             [](QByteArray &b, auto fn) { return take(b, fn); });
}
}   // namespace

extern "C" int LLVMFuzzerInitialize(int *argc, char ***argv)
{
    static QCoreApplication app(*argc, *argv);
    ::setenv("TZ", "Europe/London", 1);
    ::tzset();
    pim::ical::init();
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    const qsizetype guard = pim::kMaxFrame + 4;
    const auto t = [](QByteArray &b, auto fn) { return take(b, fn); };
    const fuzzwire::Outcome whole = fuzzwire::stream(data, size, false, guard, t);
    const fuzzwire::Outcome pieces = fuzzwire::stream(data, size, true, guard, t);
    fuzzwire::sameEitherWay(whole, pieces);
    // Which socket it came in on: by the input, so both doors get every request
    const bool mail = size > 0 && (data[size - 1] & 1);
    for (const QJsonObject &req : pieces.frames) onFrame(req, mail);
    return 0;
}
