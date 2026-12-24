// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Reads what the weekly report is counted from: the five records Zirah keeps
// anyway, and the locker diary for Windows apps that fell over (../CONTRACT.md).
// Nothing is watched for it.
//
// ZIRAH_WEEKLY_SOURCES names a folder to read instead (tests and pictures):
// net-2026-12-22.json, privacy-log.json, updates.json, backup-status.json,
// now.json {now, used, total, health, versions, starts…}, coredump/ (crash files),
// doctor/checkups.json (Zirah Doctor's check-ups)
// and diary.json (the diary's Week(), with its Settings() as "settings"; not there:
// it doesn't answer). Nothing of the computer's is read then.
#include "weekly.h"

#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>

namespace weekly
{
class Gather
{
public:
    Gather();

    /** The clock, or the one in now.json. */
    QDateTime now() const { return m_now; }
    /** False when the clock can't be trusted: the computer's battery is flat and it hasn't asked the internet yet. */
    bool clockChecked() const;

    /** The security service's Day(): {} when it didn't answer. */
    QJsonObject net(const QDate &day);
    /** The shell's log of the camera, the microphone and the screen, and when it was last written. */
    QJsonArray uses(QDateTime *written) const;
    QJsonArray updates();
    /** Store apps whose program came on this day, or -1. */
    int appsUpdated(const QDate &day) const;
    /** {on, times, missed} from Zirah Backup's status. */
    QJsonObject backup() const;
    int versions();
    void disk(qint64 *used, qint64 *total) const;
    QString health() const;
    /** Zirah Doctor's monthly check-up made on this day ({} when none): what it found
     *  that is still worth a look, {n, titles}. Doctor keeps it in
     *  ~/.local/state/zirah/doctor/checkups.json (src/doctor/core/checkups.h). */
    QJsonObject doctor(const QDate &day) const;
    /** What stopped by itself on this day: programs from systemd's crash files, and
     *  Windows apps from the locker diary, each from one place only. A Windows app
     *  leaves no file; Store apps and those of Linux boxes do, and the diary has their
     *  crashes from those very files, so what it says of them isn't counted again. */
    QHash<QString, Crash> crashes(const QDate &day);
    /** The crash files of `folder`, without those of Zirah's own support for Windows apps. */
    static QHash<QString, Crash> crashFiles(const QString &folder, uint uid, const QDate &day);
    /** The diary answered, and its days go back that far. */
    bool diaryHas(const QDate &day) const { return m_diary == Answered && day.daysTo(m_now.date()) < m_diaryDays; }
    /** It's on this computer, and didn't answer in time. */
    bool diaryLate() const { return m_diary == Late; }
    /** The person left this app out of the diary, or switched all of the diary off. */
    bool leftOut(const QString &key) const { return m_diary == Answered && (m_diaryOff || m_leftOut.contains(key)); }
    /** This start of the computer, as the kernel names it. */
    QString boot() const;

    /** The day the app's program was last put on this computer. */
    static QDate changedOn(const QString &key);

private:
    QString m_folder;
    QJsonObject m_given;
    QDateTime m_now;
    bool m_noService = false;

    void askDiary(const QDate &from);
    enum { NotAsked, Answered, Silent, Late } m_diary = NotAsked;
    QDate m_diaryFrom;
    int m_diaryDays = 0;
    bool m_diaryOff = false;
    QSet<QString> m_leftOut;
    QHash<QDate, QHash<QString, Crash>> m_fell;
};
}
