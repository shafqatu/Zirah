// zirah-pim-tests: the calendar and contacts engine without a server.
// Build with `ninja zirah-pim-tests` and run it; it prints each check and
// exits non-zero when one fails.
#include "ical.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonObject>
#include <QTimeZone>

#include <cstdio>

namespace
{
int failures = 0;
void check(bool ok, const char *what)
{
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) ++failures;
}
qint64 at(const char *iso) { return QDateTime::fromString(QString::fromLatin1(iso), Qt::ISODate).toSecsSinceEpoch(); }

const char *kWeekly =
    "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Test//EN\r\n"
    "BEGIN:VEVENT\r\nUID:standup@example.com\r\nDTSTAMP:20261101T090000Z\r\n"
    "DTSTART;TZID=Europe/London:20261102T090000\r\nDTEND;TZID=Europe/London:20261102T091500\r\n"
    "RRULE:FREQ=WEEKLY;BYDAY=MO,TU,WE,TH,FR\r\nEXDATE;TZID=Europe/London:20261204T090000\r\n"
    "SUMMARY:Standup\r\nBEGIN:VALARM\r\nACTION:DISPLAY\r\nDESCRIPTION:Standup\r\nTRIGGER:-PT15M\r\nEND:VALARM\r\n"
    "END:VEVENT\r\n"
    "BEGIN:VEVENT\r\nUID:standup@example.com\r\nDTSTAMP:20261101T090000Z\r\n"
    "RECURRENCE-ID;TZID=Europe/London:20261203T090000\r\n"
    "DTSTART;TZID=Europe/London:20261203T100000\r\nDTEND;TZID=Europe/London:20261203T101500\r\n"
    "SUMMARY:Standup (late)\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
}

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    qputenv("TZ", "Europe/London");
    pim::ical::init();

    // ---- hostile files: nesting deeper than any calendar (libical frees by recursion) ----
    {
        QByteArray deep = "BEGIN:VCALENDAR\r\nVERSION:2.0\r\n";
        for (int i = 0; i < 200000; ++i) deep += "BEGIN:X\r\n";
        deep += "END:VCALENDAR\r\n";
        check(pim::ical::summarize(deep).isEmpty(), "200,000 nested components: refused, not a crash");
        check(pim::ical::split(deep).isEmpty() || pim::ical::summarize(pim::ical::split(deep).value(0)).isEmpty(),
              "the same, split from a feed");
        QByteArray folded = "BEGIN:VCALENDAR\r\n";
        for (int i = 0; i < 40; ++i) folded += "BEGIN:\r\n X\r\n";   // BEGIN folded over two lines still counts
        folded += "END:VCALENDAR\r\n";
        check(pim::ical::summarize(folded).isEmpty(), "folded BEGIN lines count too");
    }

    // ---- repeating events, exceptions and moved times ----
    {
        const auto occ = pim::ical::expand(kWeekly, at("2026-11-30T00:00:00Z"), at("2026-12-07T00:00:00Z"));
        check(occ.size() == 4, "weekday stand-up: 5 days less the left-out Friday = 4 times");
        bool moved = false, friday = false;
        for (const auto &o : occ) {
            if (o.moved && o.start == at("2026-12-03T10:00:00Z")) moved = true;
            if (o.start == at("2026-12-04T09:00:00Z")) friday = true;
        }
        check(moved, "the moved Thursday is at 10:00");
        check(!friday, "the left-out Friday isn't there");
        check(!occ.isEmpty() && occ.first().alarms == QList<int>{15}, "a reminder 15 minutes before");
        const auto s = pim::ical::summarize(kWeekly);
        check(s.size() == 1 && s.first().recurring && s.first().until > at("2090-01-01T00:00:00Z"), "summary: repeats for ever");
    }
    // ---- summer time: 09:00 London stays 09:00 after the clocks change ----
    {
        const auto occ = pim::ical::expand(kWeekly, at("2027-03-29T00:00:00Z"), at("2027-03-30T00:00:00Z"));
        check(occ.size() == 1 && occ.first().start == at("2027-03-29T08:00:00Z"), "after 28 March 2027 09:00 London is 08:00 UTC");
    }
    // ---- a new event, edited for one time and for later ones ----
    {
        QString uid;
        QJsonObject f{{"summary", "Zirah review"}, {"start", double(at("2026-12-11T10:00:00Z"))}, {"end", double(at("2026-12-11T11:00:00Z"))},
                      {"tz", "Europe/London"}, {"repeat", QJsonObject{{"rule", "FREQ=WEEKLY;INTERVAL=2;BYDAY=FR"}, {"until", "2027-02-19"}}},
                      {"alarms", QJsonArray{15, 1440}}};
        const QByteArray ics = pim::ical::newEvent(f, &uid);
        check(!uid.isEmpty() && ics.contains("TZID=Europe/London"), "new event written with its zone");
        check(ics.contains("BEGIN:VTIMEZONE"), "with the zone's VTIMEZONE");
        const auto occ = pim::ical::expand(ics, at("2026-12-01T00:00:00Z"), at("2027-03-01T00:00:00Z"));
        check(occ.size() == 6, "every 2 weeks on Friday until 19 Feb: 6 times");
        const QJsonObject d = pim::ical::details(ics, 0);
        check(d.value("repeat").toObject().value("words").toString() == "Every 2 weeks on Friday, until 19 February 2027",
              qPrintable("in words: " + d.value("repeat").toObject().value("words").toString()));
        QString err;
        QByteArray split;
        const qint64 third = occ.at(2).start;
        const QByteArray one = pim::ical::applyEdit(ics, QJsonObject{{"summary", "Zirah review (moved)"}, {"start", double(third + 3600)},
                                                                     {"end", double(third + 7200)}, {"tz", "Europe/London"}},
                                                    "one", third, &split, &err);
        const auto occ2 = pim::ical::expand(one, at("2026-12-01T00:00:00Z"), at("2027-03-01T00:00:00Z"));
        bool found = false;
        for (const auto &o : occ2) if (o.start == third + 3600 && o.summary.endsWith("(moved)")) found = true;
        check(occ2.size() == 6 && found, "only this one: moved an hour, the others stay");
        const QByteArray later = pim::ical::applyEdit(ics, QJsonObject{{"start", double(third + 900)}, {"end", double(third + 4500)}, {"tz", "Europe/London"}},
                                                      "future", third, &split, &err);
        const auto before = pim::ical::expand(later, at("2026-12-01T00:00:00Z"), at("2027-03-01T00:00:00Z"));
        const auto after = pim::ical::expand(split, at("2026-12-01T00:00:00Z"), at("2027-03-01T00:00:00Z"));
        check(before.size() == 2 && after.size() == 4 && !after.isEmpty() && after.first().start == third + 900,
              "this and later: 2 old times, then 4 at the new time");
        bool gone = false;
        const QByteArray less = pim::ical::removeTimes(ics, "one", third, &gone);
        check(!gone && pim::ical::expand(less, at("2026-12-01T00:00:00Z"), at("2027-03-01T00:00:00Z")).size() == 5, "delete only this one");
    }
    // ---- all-day events and invitations ----
    {
        const QByteArray b = pim::ical::allDayEvent("bday-sam", "Sam's birthday", QDate(1990, 2, 12), "FREQ=YEARLY", "Birthdays");
        const auto occ = pim::ical::expand(b, at("2027-01-01T00:00:00Z"), at("2028-01-01T00:00:00Z"));
        check(occ.size() == 1 && occ.first().allDay && occ.first().startDate == QDate(2027, 2, 12), "a yearly birthday on 12 February");
        const QByteArray invite =
            "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Test//EN\r\nMETHOD:REQUEST\r\nBEGIN:VEVENT\r\nUID:launch@example.com\r\n"
            "DTSTAMP:20261204T091200Z\r\nSEQUENCE:0\r\nDTSTART:20261208T140000Z\r\nDTEND:20261208T150000Z\r\nSUMMARY:Zirah launch planning\r\n"
            "LOCATION:Room 3\\, or https://meet.example.com/launch\r\nORGANIZER;CN=Sam Lee:mailto:sam@northwind.example\r\n"
            "ATTENDEE;CN=Alex Morgan;PARTSTAT=NEEDS-ACTION;RSVP=TRUE:mailto:alex@northwind.example\r\n"
            "ATTENDEE;CN=Jordan Kim;PARTSTAT=ACCEPTED:mailto:jordan@northwind.example\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
        const QJsonObject inv = pim::ical::invitation(invite, {"Alex@northwind.example"});
        check(inv.value("method").toString() == "REQUEST" && inv.value("me").toObject().value("status").toString() == "NEEDS-ACTION",
              "an invitation: REQUEST, and my answer is still to give");
        check(inv.value("link").toString() == "https://meet.example.com/launch", "its link found in the place");
        const QByteArray r = pim::ical::reply(invite, "alex@northwind.example", "ACCEPTED", "See you there");
        check(r.contains("METHOD:REPLY") && r.contains("PARTSTAT=ACCEPTED") && !r.contains("jordan@"), "the reply has only my line");
        const QByteArray copy = pim::ical::asCalendarCopy(invite, "alex@northwind.example", "TENTATIVE");
        check(!copy.contains("METHOD:") && copy.contains("PARTSTAT=TENTATIVE"), "the calendar's copy: my Maybe, no METHOD");
    }
    // ---- bad input stays harmless ----
    {
        check(pim::ical::expand("BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nDTSTART:garbage\r\n", 0, 4102444800LL).isEmpty(), "broken text: nothing");
        const QByteArray fast = "BEGIN:VCALENDAR\r\nBEGIN:VEVENT\r\nUID:x\r\nDTSTART:20260101T000000Z\r\nRRULE:FREQ=SECONDLY\r\nEND:VEVENT\r\nEND:VCALENDAR\r\n";
        QElapsedTimer t;
        t.start();
        const auto occ = pim::ical::expand(fast, at("2026-01-01T00:00:00Z"), at("2027-01-01T00:00:00Z"));
        check(occ.size() <= 20000 && t.elapsed() < 3000, "every second for a year: stopped at 20 000 steps");
    }
    std::printf("%s (%d failed)\n", failures ? "FAILED" : "all passed", failures);
    return failures ? 1 : 0;
}
