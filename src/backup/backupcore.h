#pragma once
// Zirah Backup's shared pieces, used by zirah-backup (the background
// program) and by the Control Panel's Backup page: the settings file, where
// the backup lives (a drive found by its filesystem UUID among the mounted
// ones, or another computer over SFTP), what is left out, restic's
// environment, the status file, and restic's failures in plain words.
//
// Files:
//   ~/.config/zirah/backup.json               the settings (written by the page; where, by `zirah-backup init`)
//   ~/.local/state/zirah/backup-status.json   what happened (written by `zirah-backup run`)
//   $XDG_RUNTIME_DIR/zirah-backup.lock         one backup at a time
#include <QByteArray>
#include <QDateTime>
#include <QJsonObject>
#include <QList>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

namespace zirah::backup
{
// The folder on a drive that holds Zirah's backups: one restic repository
// per person and computer inside it ("Zirah Backup/ana@laptop"), so a drive
// can serve several computers and nothing else on it is touched.
inline constexpr char kDriveFolder[] = "Zirah Backup";

// Exit codes of zirah-backup's own failures (restic's are 1, 3, 10, 11, 12, 130)
enum Code {
    Ok = 0,
    Failed = 1,
    DriveMissing = 20,   // the drive isn't plugged in
    NotSetUp = 21,       // no backup chosen yet
    NoPassword = 22,     // the keyring has no password for it (or said no)
    NoRestic = 23,       // restic isn't installed
    Busy = 24,           // another backup is running
    NotAllowed = 25,     // `zirah-backup restic` with a command it doesn't pass on
    Exists = 26,         // `init` where a backup is already
};

struct Config
{
    bool ready = false;       // a repository was made (or connected) and its password is in the keyring
    bool enabled = true;      // the timer backs up by itself
    int every = 60;           // minutes between backups: 60 or 1440
    QString kind;             // "drive" or "sftp"
    QString driveUuid;        // the drive's filesystem UUID
    QString driveLabel;
    QString driveFolder;      // the repository, relative to the drive's root
    qint64 driveSize = 0;
    bool driveUsb = false;
    QString sftp;             // sftp:user@host:/path
    QString repoId;           // the keyring item's key
    QStringList leaveOut;     // folders left out, relative to home (besides the caches and the Trash)
};

struct Drive
{
    QString uuid, label, mount, device, fsType;
    qint64 size = 0, free = 0;
    bool readOnly = false;
    bool usb = false;
};

struct Problem
{
    QString kind;    // drive-missing, not-set-up, password, password-missing, locked, missing, full, read-only,
                     // drive-error, unreachable, ssh-login, ssh-host-key, stopped, no-restic, other
    QString words;   // for the person, plain
};

QString configPath();
QString statusPath();
QString lockPath();

Config readConfig();
bool writeConfig(const Config &c, QString *why = nullptr);
QJsonObject readStatus();
bool writeStatus(const QJsonObject &status);

/** Mounted filesystems under /media/$USER and /run/media/$USER, where the desktop mounts plugged-in drives. */
QList<Drive> removableDrives();
/** The mounted filesystem with this UUID, anywhere; an empty mount if it isn't mounted. */
Drive driveByUuid(const QString &uuid);

/** The restic repository for these settings, or "" (code: DriveMissing, NotSetUp). */
QString repository(const Config &c, int *code = nullptr);
/** Options restic needs for this place (SSH without questions, for SFTP). */
QStringList extraOptions(const Config &c);
/** restic backup's arguments for what is left out. */
QStringList leaveOutArgs(const Config &c);
QStringList defaultLeaveOut();
/** Virtual machines Lockers copied this past week (zirah-lockers backup): their folders are left out. */
QStringList lockerKeptMachines();
/** Tags on Lockers' copies in the backup (zirah-backup locker put): Zirah Backup's own thinning leaves them alone. */
inline constexpr char kLockerTag[] = "zirah-locker";
/** restic's environment: the repository and the password, nothing of the person's own RESTIC_* settings. */
QProcessEnvironment resticEnvironment(const QString &repository, const QByteArray &password);
/** RESTIC_* variables that would override ours (a password file, another repository). */
QList<QByteArray> foreignVariables();
/** A path as a restic pattern that matches only itself (wildcards escaped). */
QString literalPattern(const QString &path);

/** A failure, from zirah-backup's exit code or restic's (and what restic wrote), in plain words. */
Problem explain(int exitCode, const QString &errorText, const Config &c);

/** "ana@laptop": this person on this computer, the repository's folder on a drive. */
QString hostFolderName();
/** The computer's name in an sftp: target. */
QString serverName(const QString &target);
QString resticProgram();

/** restic's times have nanoseconds; Qt reads milliseconds. */
QDateTime parseTime(const QString &text);
QString isoTime(const QDateTime &t);
/** Whether a backup is due: `every` minutes since the last (a few minutes early keeps them on the hour). */
bool isDue(const QDateTime &lastSuccess, int every, const QDateTime &now);
/** When the timer (every 15 minutes) next finds one due. */
QDateTime nextRun(const QDateTime &lastSuccess, int every);

/** Overwrite a secret before it's freed. */
void wipe(QByteArray &secret);
}
