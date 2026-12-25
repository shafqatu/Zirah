#pragma once
// iCalendar (RFC 5545) for Zirah Calendar, on libical: reading events,
// working out the times a repeating one happens, changing an event while
// keeping every line Zirah doesn't show, and invitations (iMIP, RFC 6047).
//
// An event is kept as the text the server sent (one VCALENDAR per UID, with
// its exceptions and time zones); everything here reads or rewrites that
// text. Times cross this interface as seconds since the epoch; all-day
// events as dates (their start is the local midnight of the first day, their
// end the local midnight after the last). Floating times (no zone) are the
// computer's own wall-clock time.
//
// The text comes from servers and from anyone who sends an invitation, so:
// 2 MB at most, 400 components at most, and a repeating rule is followed for
// 20 000 steps at most (FREQ=SECONDLY can't keep the service busy). libical
// is not thread-safe: call this from one thread (the service's).
#include <QByteArray>
#include <QDate>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QString>
#include <QStringList>

#include <cmath>

namespace pim::ical
{
/** A time in seconds (or a recurrence id) from a request's JSON number:
 *  a number past any date, or none, is 0, never a whole number the
 *  conversion can't hold (undefined; seen by fuzz-pim-wire, 0.9.8). */
inline qint64 seconds(const QJsonValue &v)
{
    const double d = v.toDouble();
    return std::isfinite(d) && std::fabs(d) < 1e15 ? qint64(d) : 0;
}

/** Once, before anything else (libical's errors are fatal otherwise). */
void init();

/** One time an event happens. */
struct Occurrence
{
    QString uid;
    qint64 recurrenceId = 0;   // the original start of this time, for repeating events; 0 otherwise
    qint64 start = 0, end = 0; // seconds since the epoch
    bool allDay = false;
    QDate startDate, endDate;  // all-day: first day, and the day after the last
    bool recurring = false;
    bool moved = false;        // an exception with its own time or words
    QString summary, location, status, link;
    QList<int> alarms;         // minutes before the start
    QString organizer;         // e-mail address
    QStringList attendees;     // e-mail addresses
    QHash<QString, QString> partstat; // attendee e-mail (lower case) → ACCEPTED, DECLINED…
};

/** What the store keeps beside the text, to find events by time without reading them all. */
struct Summary
{
    QString uid, summary, location;
    qint64 start = 0;          // the first time
    qint64 until = 0;          // when the last time ends (far future when it repeats forever)
    bool recurring = false, allDay = false;
    int sequence = 0;
    QString organizer;
};

bool looksLikeCalendar(const QByteArray &text);
/** Every event in the text, one Summary per UID. */
QList<Summary> summarize(const QByteArray &ics);
/** The times the event(s) in `ics` happen between from and to (overlapping). */
QList<Occurrence> expand(const QByteArray &ics, qint64 from, qint64 to);

/**
 * Everything the app shows about one event (the occurrence at `recurrenceId`,
 * or the event itself with 0): summary, location, description, url, link,
 * allDay, start, end, startDate, endDate, tz, repeat {rule, words, until,
 * count}, alarms [minutes], organizer {email, name}, attendees [{email, name,
 * status, role}], status, sequence, recurring, method.
 */
QJsonObject details(const QByteArray &ics, qint64 recurrenceId);

/**
 * A new or changed event. `fields` as details() gives them (what's missing
 * stays as it was). scope: "all" (the event, or the whole series), "one"
 * (only the time at `recurrenceId`) or "future" (that time and later: the
 * series ends before it, and `split` gets a new series from it on, with a
 * new UID). Returns the new text, or empty with *error.
 */
QByteArray applyEdit(const QByteArray &ics, const QJsonObject &fields, const QString &scope, qint64 recurrenceId,
                     QByteArray *split, QString *error);
/** A new event's text from `fields` (a new UID unless fields.uid). */
QByteArray newEvent(const QJsonObject &fields, QString *uid);
/**
 * Remove one time ("one": an EXDATE), that time and the later ones
 * ("future": UNTIL), or say the whole event goes ("all": returns empty and
 * sets *gone).
 */
QByteArray removeTimes(const QByteArray &ics, const QString &scope, qint64 recurrenceId, bool *gone);
/** A repeat in words: "Every 2 weeks on Friday, until 19 February 2027". */
QString ruleWords(const QString &rrule, qint64 start, bool allDay);
/** The rule's next `count` starts from the event's first (for the holiday check). */
QList<qint64> nextStarts(const QByteArray &ics, qint64 from, int count);

// ---- files -----------------------------------------------------------------------------------
/** One VCALENDAR per UID (with the time zones it uses), from a file that may hold many. */
QList<QByteArray> split(const QByteArray &ics, QString *calendarName = nullptr);
/** Many as one file, for export. */
QByteArray join(const QList<QByteArray> &objects, const QString &calendarName);
/** The UID of the (first) event in the text. */
QString uidOf(const QByteArray &ics);

// ---- invitations (iMIP) -------------------------------------------------------------------------
/**
 * An invitation, update, cancellation or reply as Mail hands it over:
 * {method, uid, sequence, summary, location, link, description, start, end,
 * allDay, startDate, endDate, organizer {email, name}, attendees [...],
 * me {email, status}, repeatWords, recurrenceId}.
 */
QJsonObject invitation(const QByteArray &ics, const QStringList &myEmails);
/** The event to keep in a calendar: METHOD gone, my answer set on my ATTENDEE line. */
QByteArray asCalendarCopy(const QByteArray &ics, const QString &myEmail, const QString &partstat);
/** A METHOD:REPLY for the organizer, with only my line and my answer (and a note). */
QByteArray reply(const QByteArray &ics, const QString &myEmail, const QString &partstat, const QString &comment);
/** The sequence number of the first event (0 when none). */
int sequenceOf(const QByteArray &ics);
/** A cancelled time (or the whole event) as a METHOD:CANCEL says. */
QByteArray applyCancel(const QByteArray &stored, const QByteArray &cancel, bool *gone);

/** Find a meeting link in the event's words (Meet, Teams, Zoom, Jitsi, Webex, any https link in LOCATION). */
QString findLink(const QString &location, const QString &description, const QString &url);

/** A VEVENT made by hand for a holiday or birthday (all day, transparent). */
QByteArray allDayEvent(const QString &uid, const QString &summary, const QDate &date, const QString &rrule,
                       const QString &categories);
}
