#pragma once
// Zirah Clocks' arithmetic, shared by the agent, the app, the shell's side
// and the tests: an alarm and when it rings next, in the computer's current
// time zone (the design's rules: a time skipped by summer time rings at the
// next minute there is, a repeated hour rings once), and the alarm sounds.
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

namespace clocks
{
struct Alarm
{
    QString id;
    int hour = 7;
    int minute = 0;
    QList<int> days;       // 1 Monday … 7 Sunday; empty: once
    QString date;          // once: the day it rings ("yyyy-MM-dd"), set when saved
    QString name;
    QString sound = QStringLiteral("harbour-bell");
    double loud = 0.8;     // the loudest it gets, 0.1 … 1
    int rampSec = 30;      // from soft to the loudest
    int snoozeMin = 9;
    int ringMin = 10;      // then "Missed alarm"
    bool wake = true;      // wakes the computer from sleep
    bool on = true;
    QString skip;          // one day left out ("yyyy-MM-dd"), e.g. a holiday

    static Alarm fromJson(const QJsonObject &o);
    QJsonObject toJson() const;
    bool once() const { return days.isEmpty(); }
};

/** The local time `h:m` on `day`: a skipped time is the first minute after the gap; a repeated one, its first. */
QDateTime atLocal(const QDate &day, int h, int m);
/** When `a` rings next, strictly after `after`; invalid when it won't (off, or a past one-off). */
QDateTime nextRing(const Alarm &a, const QDateTime &after);
/** For a one-off being saved: today if the time is still to come, otherwise tomorrow. */
QString onceDate(int h, int m, const QDateTime &now);
/** "Weekdays", "Every day", "Tue and Thu", "Once". */
QString daysWords(const QList<int> &days);

// ---- Sounds ----
/** Zirah's five, in the order the sheet shows them. */
QStringList zirahSounds();
/** "Harbour bell"; "Freedesktop alarm"; a song's file name. */
QString soundName(const QString &sound);
/** The file to play: Zirah's, freedesktop's, or "file:" a song. Empty when it's gone. */
QString soundFile(const QString &sound);
}   // namespace clocks
