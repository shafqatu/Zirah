// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The counting behind the professor's weekly report (../CONTRACT.md): a day's
// sum from what Zirah writes down anyway, a week from seven of them, what's
// new in it against the four weeks before, and what's forgotten when. Plain
// functions on JSON: no files, no clock, no words for people (those are in
// words.h, so a report reads right in whatever language it's opened in).
#include "places.h"

#include <QDate>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QStringList>

#include <functional>

namespace weekly
{
// Site names go after this many days, as in the firewall's own log
inline constexpr int kNameDays = 30;
// The weeks before that a week is compared with
inline constexpr int kCompareDays = 28;
// Day sums are kept this long: enough to make a week's sum late, and to
// compare it with the four before
inline constexpr int kDayFiles = 70;
// A year of weeks
inline constexpr int kWeeksKept = 53;

inline const QStringList kParts{"went", "stopped", "used", "updates", "files", "computer"};

/** A week, Monday to Sunday, numbered as ISO 8601 does (28 December 2026 to
 *  3 January 2027 is week 53 of 2026). */
struct Week
{
    int year = 0, number = 0;
    bool valid() const { return number > 0; }
    QString key() const;                         // "2026-W52"
    QDate monday() const;
    QDate sunday() const { return monday().addDays(6); }
    static Week of(const QDate &day);
    static Week fromKey(const QString &key);
    Week before() const { return of(monday().addDays(-1)); }
    Week after() const { return of(monday().addDays(7)); }
    bool operator==(const Week &o) const { return year == o.year && number == o.number; }
};
/** The last week that's over on this day. */
Week lastWeek(const QDate &today);

// ---- a day ---------------------------------------------------------------------

/** One use of the camera, the microphone or the screen on one day. */
struct Use
{
    QString what, app, from;                     // camera|mic|screen, as the shell logged it, "14:05"
    int secs = 0;
};
/** The uses on `day` from the shell's log (local times; "" = still going at `now`):
 *  one past midnight counts on both days, each its own part. */
QList<Use> usesOn(const QDate &day, const QJsonArray &log, const QDateTime &now);

/** A program that stopped by itself. A Windows app has the name and the icon the
 *  locker diary gives; what systemd's crash files tell of has neither. */
struct Crash
{
    int n = 0;
    QString name, icon;
};

/** Everything a day is counted from. Any part may be missing. */
struct DaySources
{
    QDate day;
    QDateTime now;
    bool over = false;                           // the day has ended
    QStringList parts;                           // switched on
    QJsonObject net;                             // the security service's Day(), {} if it didn't answer
    Lookup lookup;
    std::function<QStringList(const QString &key)> categories;
    std::function<QDate(const QString &key)> changedOn;   // when the app's program was last put there
    QJsonArray uses;                             // privacy-log.json
    QDateTime usesUntil;                         // when it was last written: "still on" means until then
    QJsonArray history;                          // zirah-updated's History
    int appsUpdated = -1;                        // store apps and others whose program came today
    QJsonObject backup;                          // {on, times: [epoch], missed: {"2026-12-24": "away"}}
    int versions = -1;                           // older versions kept, now
    qint64 diskUsed = -1, diskTotal = -1;        // now
    QString health;                              // ok|warn|bad|"" , now
    QHash<QString, Crash> crashes;               // program, or "windows:tinytasks" → times it stopped by itself on this day
    bool diary = false;                          // the locker diary answered for this day: its word replaces what it said before
    bool diaryLate = false;                      // it's there and didn't answer in time: the day is counted once more
    int starts = -1;
    QJsonObject doctor;                          // Zirah Doctor's monthly check-up of this day: {n, titles}, {} if none
};
/** The day's sum. `before` is the sum made earlier on the same day, if any: what
 *  can only be read on the day itself (how full the disk is) is kept from it. */
QJsonObject sumDay(const DaySources &s, const QJsonObject &before = {});
/** Marks the places an app went to on this day that it wasn't at in any of the
 *  28 days before ("new"), for apps that have been around for a week or more.
 *  Done as the day ends, while those days still have their names. */
void markNew(QJsonObject &day, const QHash<QDate, QJsonObject> &days);

// ---- a week --------------------------------------------------------------------

/** The sum of a week from its days' sums and the 28 before (by date). `sites`:
 *  how many ad and tracking companies were stopped in all, or -1 if only the days'
 *  own counts are there; `known`: "what|app" used before any of these days. */
QJsonObject sumWeek(const Week &w, const QHash<QDate, QJsonObject> &days, int sites = -1, const QSet<QString> &known = {});

/** True if nothing in it is worth a look that hasn't been called fine. */
bool quiet(const QJsonObject &week, const QJsonObject &fine);
/** The findings not called fine: week["looks"], in order. */
QJsonArray looks(const QJsonObject &week, const QJsonObject &fine);

// ---- forgetting ----------------------------------------------------------------

/** Takes the crashes the locker diary told of out of a day's sum, for the apps
 *  `gone` says yes to; true if something went. */
bool dropCrashes(QJsonObject &day, const std::function<bool(const QString &key)> &gone);

/** Takes the names of sites last seen more than 30 days before `today` out of a
 *  day's or a week's sum; true if something went. `all`: every name at once. */
bool dropNames(QJsonObject &sum, const QDate &today, bool all = false);
/** True once a week's sum (a year) or a day's is too old to keep. */
bool weekTooOld(const Week &w, const QDate &today);
bool dayTooOld(const QDate &day, const QDate &today);
}
