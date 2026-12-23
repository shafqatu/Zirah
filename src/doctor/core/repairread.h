// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  Updates and repair (board DoctorAround › Repair). Zirah's system is sealed,
    so nothing in it goes missing or gets damaged: repair means going back to
    the version that worked, keeping a backup, and knowing which apps crashed.

      updates    org.zirah.Updates1 Status() (src/updated): the two copies (A/B),
                 the running and the kept version, what went back, the history
      starts     /var/lib/zirah-updated/starts.log: "TIME VERSION TRY OF trying|ok|failed WHY"
      backup     ~/.config/zirah/backup.json and ~/.local/state/zirah/backup-status.json (src/backup)
      crashes    coredumpctl --json=short list --since -7d, as Console reads it
      shortcuts  ~/.local/share/applications and ~/Desktop: .desktop files whose program is gone

    Everything here takes what was read (a JSON, a file's text) so tests can
    feed it; app/repair.cpp reads, asks D-Bus and runs coredumpctl.
*/
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace doctor::repair
{
// ---- updates ----------------------------------------------------------------------------

struct Slot
{
    QString letter, version;
    QString state;        // in-use ready waiting writing failed skipped empty kept
};
struct Updates
{
    bool here = false;                  // the update service answered (sealed Zirah)
    QString current, previous, available, ready, state, error, mode;
    QString wentBack, userWentBack;     // a version that didn't start; one the person left
    bool security = false;              // what's coming is a security fix
    qint64 lastCheck = 0, updatedAt = 0;
    QList<Slot> copies;                 // the two copies of the system, A and B
    QJsonArray history;                 // newest first: {version, time, event, text}
};
Updates readUpdates(const QJsonObject &status);

struct Span
{
    qint64 from = 0, to = 0;            // 0: not known; to 0 with from set: still running
};
/** When `version` ran here, from the history: its own "installed"/"updated" to the next switch. */
Span ran(const QJsonArray &history, const QString &version);
/** Starts of `version` that failed, from the start check's log. */
int failedStarts(const QString &startsLog, const QString &version);

// ---- backup -----------------------------------------------------------------------------

struct Backup
{
    bool setUp = false;                 // a drive or a server, and its password in the keyring
    bool enabled = true;                // it backs up by itself
    int every = 60;                     // minutes
    QString kind;                       // drive | sftp
    qint64 last = 0;                    // the last one that finished
    qint64 tried = 0;                   // the last try
    QString error;                      // why the last try failed, in Backup's own words
};
Backup readBackup(const QJsonObject &config, const QJsonObject &status);
/** Backup's times ("2026-12-23T09:10:00Z", restic's longer fractions too) in seconds; 0 when none. */
qint64 isoSeconds(const QString &text);

// ---- crashes ----------------------------------------------------------------------------

struct Crash
{
    QString exe, program;               // "/usr/bin/zirah-paint", "zirah-paint"
    qint64 when = 0;                    // seconds
    int pid = 0, signal = 0;
    bool core = false;                  // its report is still kept
};
/** coredumpctl's --json=short list (its times are in microseconds); only those since `since`. */
QList<Crash> readCrashes(const QByteArray &json, qint64 since = 0);

struct CrashGroup
{
    QString exe, program;
    QString app, appId;                 // the installed app's name and id (app side), or ""
    int times = 0;
    qint64 last = 0;
    int pid = 0, signal = 0;            // the newest one's
    bool core = false;
};
/** One group per program, the most often first, then the newest. */
QList<CrashGroup> byProgram(const QList<Crash> &crashes);

// ---- shortcuts that lead nowhere ----------------------------------------------------------

struct Shortcut
{
    QString path, name;
    QString program;                    // what it would start
    bool onDesktop = false;
};
/** The program an Exec= line starts: its first word, after `env` and NAME=VALUE words. */
QString programOf(const QString &exec);
/** "flatpak run [--opts] ID …" → ID; "" for anything else. */
QString flatpakOf(const QString &exec);
/** .desktop files in these folders whose program (TryExec=, else Exec='s) isn't there, or whose
 *  flatpak isn't installed. Hidden ones, links and folders are left alone. */
QList<Shortcut> brokenShortcuts(const QStringList &folders, const QString &desktopFolder,
                                const std::function<bool(const QString &program)> &programHere,
                                const std::function<bool(const QString &flatpak)> &flatpakHere);

// ---- what the check-up says ----------------------------------------------------------------

struct Look
{
    Updates updates;
    bool sealed = false;
    int previousFailed = 0;             // failed starts of the kept version
    Backup backup;
    bool backupRead = true;
    QList<CrashGroup> crashes;
    bool crashesRead = false;           // coredumpctl answered
    QList<Shortcut> shortcuts;
    bool reports = false;               // problem reports have somewhere to go
    qint64 now = 0;
};
QVariantList findings(const Look &look);
QVariantList fine(const Look &look);
/** { tone, toneText, foot, lines: [{ tone, text }] }: the version and the seal, the last backup, crashes this week */
QVariantMap glance(const Look &look);
/** "today", "yesterday", "3 days ago", "on 2 Dec" */
QString whenWords(qint64 when, qint64 now);
}
