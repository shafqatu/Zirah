#pragma once
// When a Zirah job runs: one model that plain words, cron text and systemd's
// calendar text all turn into, and back.
//
// The model is cron's: sets of minutes, hours, days of the month, months and
// weekdays, where an empty set means "any". Like cron, when both days of the
// month and weekdays are set, a day matches if EITHER does (so the job gets
// two OnCalendar= lines); bothDays asks for both, which only cron text written
// as "*/2 … 1" can say.
#include <QDateTime>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace jobs
{

struct Schedule
{
    enum Kind { Calendar, Startup, Login };
    Kind kind = Calendar;
    QList<int> minutes;    // 0–59
    QList<int> hours;      // 0–23
    QList<int> days;       // 1–31
    QList<int> months;     // 1–12
    QList<int> weekdays;   // 1 = Monday … 7 = Sunday
    bool bothDays = false;
    // systemd calendar text kept as written, when the model can't hold it
    QStringList raw;

    bool operator==(const Schedule &o) const;
    bool isRaw() const { return kind == Calendar && !raw.isEmpty(); }
    // Both kinds of day are set and either one is enough (cron's rule)
    bool eitherDay() const { return !days.isEmpty() && !weekdays.isEmpty() && !bothDays; }
};

struct Parsed
{
    bool ok = false;
    Schedule schedule;
    QString error;   // what to type instead, in plain words
    QString note;    // something worth knowing about what was understood
};

// "every weekday at 9:00", "every 15 minutes from 9:00 to 17:45 on weekdays",
// "the 1st of the month at 8:30", "after start-up", "when I log in" …
Parsed parseWords(const QString &text);
// Five cron fields ("*/15 9-17 * * 1-5"), or @hourly, @daily, @weekly,
// @monthly, @yearly, @annually, @midnight, @reboot
Parsed parseCron(const QString &text);
// A crontab line: the schedule and the command after it
Parsed parseCronLine(const QString &line, QString *command);
// systemd calendar text: one expression per line. Common forms become the
// model; anything else is kept as written (Schedule::raw), checked by the
// caller with systemd-analyze.
Parsed parseCalendar(const QString &text);

// "Every weekday at 9:00". Empty for raw systemd text.
QString toWords(const Schedule &s);
// "0 9 * * 1-5", "@reboot"; empty when cron can't say it (raw text, at login)
QString toCron(const Schedule &s);
// OnCalendar= lines: one, or two when either day may match
QStringList toCalendar(const Schedule &s);

// The next count times after `after` (raw text: none, ask systemd)
QList<QDateTime> nextRuns(const Schedule &s, const QDateTime &after, int count);
// Every run between the two times (at most `limit`)
QList<QDateTime> runsBetween(const Schedule &s, const QDateTime &from, const QDateTime &to, int limit = 500);
// Whether the job runs on this day at all
bool runsOnDay(const Schedule &s, const QDate &day);

QString timeText(int hour, int minute);   // "9:00"
QString weekdayName(int weekday);         // 1 → "Monday"

// JSON-friendly form, kept in the job's file
QVariantMap toMap(const Schedule &s);
Schedule fromMap(const QVariantMap &m);

}
