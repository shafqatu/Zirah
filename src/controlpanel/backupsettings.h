#pragma once
// Control Panel › Backup: where the backup goes (a drive, found by its
// filesystem UUID, or another computer over SSH), what and when, first-time
// setup, Back up now, the status the background program writes
// (zirah-backup, run by a user timer: src/backup), the backups you can go
// back to, and getting files back from them (Restore a file).
//
// Every restic run goes through `zirah-backup restic …`, which takes the
// password from the keyring and hands it to restic in restic's environment.
// The password reaches this process only to be shown: once, from
// `zirah-backup init`, to be written down; and on "Show the password…",
// read from the keyring here (the keyring asks the person, as the password
// was saved by zirah-backup). All of it asynchronous: the window never
// waits on restic or the keyring.
#include "../backup/backupcore.h"

#include <QDateTime>
#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QQmlEngine>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>
#include <memory>

class BackupSettings : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Backup)
    QML_SINGLETON
    // The page sets this while it's open: drives are looked at and the status watched only then
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    // While a Backup dialog is open, Escape closes it (the window's own Escape goes back to all settings)
    Q_PROPERTY(bool keepEscape READ keepEscape WRITE setKeepEscape NOTIFY keepEscapeChanged)

    Q_PROPERTY(bool setUp READ setUp NOTIFY changed)
    Q_PROPERTY(bool enabled READ enabled NOTIFY changed)
    Q_PROPERTY(int every READ every NOTIFY changed)                 // minutes: 60 or 1440
    // {kind (drive|sftp), place, label, usb, size, total, free, plugged, mount, target, host}
    Q_PROPERTY(QVariantMap where READ where NOTIFY changed)
    Q_PROPERTY(QStringList leaveOut READ leaveOut NOTIFY changed)   // relative to home
    Q_PROPERTY(QString hostName READ hostName CONSTANT)             // "ana@laptop"
    Q_PROPERTY(QString busy READ busy NOTIFY changed)               // "", setup, schedule, start, stop, unlock, password
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString errorKind READ errorKind NOTIFY changed)
    // From the status file: {running, starting, phase, percent, filesDone, files, bytesDone, bytes, secondsLeft,
    // lastSuccess, lastAttempt, lastError, lastErrorKind, lastErrorAt, lastAdded, lastFiles, homeBytes, repoBytes,
    // unreadable, unreadableExample, thinnedCount, thinnedAt, nextRun, times}; times in ms since 1970
    Q_PROPERTY(QVariantMap status READ status NOTIFY statusChanged)
    // Drives plugged in now: [{uuid, label, mount, size, free, fsType, readOnly, usb, current, hasMine, backups: [{folder, name, mine}]}]
    Q_PROPERTY(QVariantList drives READ drives NOTIFY drivesChanged)
    // Every backup, oldest first: [{id, short, time, root, host}]
    Q_PROPERTY(QVariantList snapshots READ snapshots NOTIFY snapshotsChanged)
    Q_PROPERTY(bool loadingSnapshots READ loadingSnapshots NOTIFY snapshotsChanged)
    Q_PROPERTY(QString snapshotsError READ snapshotsError NOTIFY snapshotsChanged)

    // ---- Restore a file ----
    Q_PROPERTY(QString browseSnapshot READ browseSnapshot NOTIFY browseChanged)
    Q_PROPERTY(QString browseRel READ browseRel NOTIFY browseChanged)      // the folder, relative to home ("" = home)
    // [{name, path, rel, folder, type, dir, size, mtime, mode, kind, hidden, today, todayPath, todayMtime, differs, gone}]
    Q_PROPERTY(QVariantList entries READ entries NOTIFY browseChanged)
    Q_PROPERTY(bool listing READ listing NOTIFY browseChanged)
    Q_PROPERTY(QString browseError READ browseError NOTIFY browseChanged)
    Q_PROPERTY(QString findText READ findText NOTIFY findChanged)
    Q_PROPERTY(QVariantList found READ found NOTIFY findChanged)
    Q_PROPERTY(bool finding READ finding NOTIFY findChanged)
    Q_PROPERTY(bool foundMore READ foundMore NOTIFY findChanged)
    Q_PROPERTY(QString findError READ findError NOTIFY findChanged)
    // The chosen file as it was: {snapshot, rel, kind, loading, source (a picture's URL), text, error}
    Q_PROPERTY(QVariantMap preview READ preview NOTIFY previewChanged)
    // {active, done, total, current}
    Q_PROPERTY(QVariantMap restoring READ restoring NOTIFY restoreChanged)

  public:
    explicit BackupSettings(QObject *parent = nullptr);
    ~BackupSettings() override;

    bool active() const { return m_active; }
    void setActive(bool on);
    bool keepEscape() const { return m_keepEscape; }
    void setKeepEscape(bool on);

    bool setUp() const { return m_config.ready; }
    bool enabled() const { return m_config.ready && m_config.enabled; }
    int every() const { return m_config.every; }
    QVariantMap where() const;
    QStringList leaveOut() const { return m_config.leaveOut; }
    QString hostName() const;
    QString busy() const { return m_busy; }
    QString error() const { return m_error; }
    QString errorKind() const { return m_errorKind; }
    QVariantMap status() const { return m_status; }
    QVariantList drives() const { return m_drives; }
    QVariantList snapshots() const { return m_snapshots; }
    bool loadingSnapshots() const { return m_loadingSnapshots; }
    QString snapshotsError() const { return m_snapshotsError; }

    QString browseSnapshot() const { return m_browseSnapshot; }
    QString browseRel() const { return m_browseRel; }
    QVariantList entries() const { return m_entries; }
    bool listing() const { return m_listing; }
    QString browseError() const { return m_browseError; }
    QString findText() const { return m_findText; }
    QVariantList found() const { return m_found; }
    bool finding() const { return m_finding; }
    bool foundMore() const { return m_foundMore; }
    QString findError() const { return m_findError; }
    QVariantMap preview() const { return m_preview; }
    QVariantMap restoring() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void loadSnapshots();
    Q_INVOKABLE void clearError();

    // ---- Setting up ----
    /** A new backup on this drive (its password is shown once: passwordShown(…, true)). */
    Q_INVOKABLE void setUpDrive(const QString &uuid);
    /** The backup in this folder on the drive, with its password. */
    Q_INVOKABLE void useDrive(const QString &uuid, const QString &folder, const QString &password);
    Q_INVOKABLE void setUpServer(const QString &target);
    Q_INVOKABLE void useServer(const QString &target, const QString &password);
    /** "sftp:login:folder" from what the person typed, or "" if it can't be one. */
    Q_INVOKABLE QString serverTarget(const QString &login, const QString &folder) const;
    /** The password again, for the backup in use (after the keyring lost it). */
    Q_INVOKABLE void retypePassword(const QString &password);

    // ---- What and when ----
    /** 60 (hourly), 1440 (daily), or 0: only when the person clicks Back up now. */
    Q_INVOKABLE void setEvery(int minutes);
    /** The folders in home: [{rel, name, leftOut}] */
    Q_INVOKABLE QVariantList homeFolders() const;
    Q_INVOKABLE void setLeaveOut(const QStringList &topLevel);

    // ---- Running ----
    // first: after a disk warning, the most important folders first (zirah-backup run --first)
    Q_INVOKABLE void backUpNow(bool first = false);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void unlock();
    Q_INVOKABLE void revealPassword();

    // ---- Restore a file ----
    /** List a folder (relative to home, "" = home) in a backup. */
    Q_INVOKABLE void browse(const QString &snapshot, const QString &rel);
    /** Files and folders whose names contain this, in a backup. */
    Q_INVOKABLE void find(const QString &snapshot, const QString &text);
    Q_INVOKABLE void clearFind();
    Q_INVOKABLE void showPreview(const QString &snapshot, const QVariantMap &entry);
    Q_INVOKABLE void clearPreview();
    /** A copy of the file as it was, read-only, in its app. */
    Q_INVOKABLE void openVersion(const QString &snapshot, const QVariantMap &entry);
    /** Where "Restore to a folder…" can put things: [{value, label, sub}] */
    Q_INVOKABLE QVariantList restoreFolders() const;
    /** "27 Nov": what's added to the names of restored files from this backup. */
    Q_INVOKABLE QString dateTag(const QString &snapshot) const;
    /** The name this would come back as, in place (beside today's). */
    Q_INVOKABLE QString restoredName(const QString &snapshot, const QVariantMap &entry) const;
    /** Restore entries, in place ("") or into a folder. Never over anything. */
    Q_INVOKABLE void restore(const QString &snapshot, const QVariantList &entries, const QString &folder);
    /** The dialog closed: stop listing and previewing. */
    Q_INVOKABLE void endBrowsing();

    Q_INVOKABLE QString bytes(double n) const;

  signals:
    void activeChanged();
    void keepEscapeChanged();
    void changed();
    void statusChanged();
    void drivesChanged();
    void snapshotsChanged();
    void browseChanged();
    void findChanged();
    void previewChanged();
    void restoreChanged();
    /** The backup password, to show: fresh = just made (shown this once). Forget it when the dialog closes. */
    void passwordShown(const QString &password, bool fresh);
    void setUpDone();
    void restored(bool ok, const QString &message, const QString &folder);
    /** Something to tell the person (a toast). */
    void message(const QString &text);

  protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

  private:
    using Done = std::function<void(int code, const QByteArray &out, const QByteArray &err)>;
    struct RestoreJob
    {
        QString snapshot, root, folder, tag, tagTime;
        QVariantList items;
        int index = 0;
        QStringList done, failed;
        QString part;   // the file being written, removed if we stop half-way
    };

    QProcess *spawn(const QString &program, const QStringList &args, Done done, const QString &outFile = {},
                    const QByteArray &input = {});
    /** zirah-backup with these arguments */
    QProcess *tool(const QStringList &args, Done done, const QString &outFile = {}) { return spawn(program(), args, std::move(done), outFile); }
    static QString program();
    void cancel(QPointer<QProcess> &p);
    void reload();
    void readStatus();
    void watchStatus();
    void refreshDrives();
    void init(const QStringList &args, QByteArray password);
    void applyTimer();
    void setBusy(const QString &what);
    void setError(const QString &words, const QString &kind = {});
    zirah::backup::Problem problem(int code, const QByteArray &err) const;
    QString rootOf(const QString &snapshot) const;
    QDateTime timeOf(const QString &snapshot) const;
    QVariantList withToday(QVariantList list, const QString &root) const;
    void restoreNext();
    void finishRestore();
    QTemporaryDir *scratch();

    bool m_active = false;
    bool m_keepEscape = false;
    zirah::backup::Config m_config;
    QString m_busy, m_error, m_errorKind;
    QVariantMap m_status;
    QVariantList m_drives, m_snapshots;
    bool m_loadingSnapshots = false;
    QString m_snapshotsError;
    bool m_plugged = false;
    zirah::backup::Drive m_drive;   // the backup's drive, while it's plugged in
    bool m_wasRunning = false;
    QDateTime m_startingUntil;       // "Back up now" clicked; the backup hasn't written its status yet

    QFileSystemWatcher m_watcher;
    QTimer m_poll;
    QTimer m_statusSoon;

    QString m_browseSnapshot, m_browseRel, m_browseError;
    QString m_listKey;                          // the listing under way
    QVariantList m_entries;
    bool m_listing = false;
    QHash<QString, QVariantList> m_listCache;   // "snapshot\npath" → nodes
    QStringList m_listOrder;
    QString m_findText, m_findError;
    QVariantList m_found;
    bool m_finding = false, m_foundMore = false;
    QVariantMap m_preview;
    quint64 m_listGen = 0, m_findGen = 0, m_previewGen = 0;
    QPointer<QProcess> m_snapProc, m_listProc, m_findProc, m_previewProc;
    std::unique_ptr<RestoreJob> m_job;
    std::unique_ptr<QTemporaryDir> m_scratch;
};
