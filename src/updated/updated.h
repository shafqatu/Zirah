#pragma once
// zirah-updated: Zirah's update service (sealed Zirah), on the system bus as
// org.zirah.Updates (/org/zirah/Updates, interface org.zirah.Updates1).
//
// It wraps systemd-sysupdate (Debian's 257 has no systemd-sysupdated), which
// writes a new version into the spare copy of Zirah (/usr, its verity hashes
// and signature into the other partitions; the UKI with 3 tries onto the ESP),
// and reads the rest from the disk itself, so it never disagrees with what
// will start:
//   - the running version: IMAGE_VERSION in /usr/lib/os-release;
//   - the two copies: the root disk's usr partitions, labelled
//     zirah_<version> or _empty;
//   - the start files on the ESP: zirah_<version>.efi (good),
//     zirah_<version>+<left>-<done>.efi (on trial, or with no tries left:
//     didn't start, or left with Go back);
//   - the tries: /var/lib/zirah-updated/starts.log, written by Zirah's start
//     check (/usr/lib/zirah/zirah-boot-check).
// What it keeps itself (/var/lib/zirah-updated/state.json): the switches,
// when it last looked, skipped versions, the history, what's new per version.
// The channel and server live in /etc/zirah/updates.conf (defaults:
// /usr/lib/zirah/updates.conf); another channel than the image's gets
// copies of the transfer files in /etc/sysupdate.d pointing at it.
//
// System add-ons (addons.cpp; docs/design.md "System add-ons"): signed
// sysext images built for one Zirah version each, kept in
// /var/lib/zirah/addons/NAME/NAME_<version>.raw and downloaded with
// systemd-sysupdate's component addon-NAME. Installed add-ons are part of
// every update: once a version is downloaded, its add-ons are fetched too,
// and until they're all there the version is "held" (its start file has no
// tries, so it doesn't take over at a restart; state.json "held" says why).
// A security fix can go in without them ("Update now, with simple graphics").
//
// Smaller updates (smaller.cpp, pieces.cpp; docs/design.md, "Smaller
// updates"): when the channel has piece lists, a version is put together in
// /var/lib/zirah-updated/staging/VERSION/ from the pieces this computer
// already has (both copies, the start files) and byte ranges of the plain
// files for the rest, then written from there by systemd-sysupdate; anything
// that doesn't check out means the whole update, downloaded as before.
// Add-ons the same way, from their earlier version.
//
// Nothing is sent anywhere but the update check and the download themselves.
// Who may do what is polkit's (org.zirah.updates.policy): checking,
// downloading and restarting are for the person at the computer; the channel
// and Go back need an administrator's password.
#include <QDBusContext>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QStringList>
#include <QTimer>

#include <functional>

#include "pieces.h"

class FileFetch;

class QNetworkReply;
class QProcess;
class QSocketNotifier;

class Updates : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Updates1")
    Q_PROPERTY(QString Current READ current)
    Q_PROPERTY(QString Previous READ previous)
    Q_PROPERTY(QString Available READ available)
    Q_PROPERTY(QString Ready READ ready)
    Q_PROPERTY(QString State READ state)
    Q_PROPERTY(uint Progress READ progress)
    Q_PROPERTY(qulonglong Size READ size)
    Q_PROPERTY(QString Channel READ channel)
    Q_PROPERTY(bool AutoDownload READ autoDownload)
    Q_PROPERTY(QString Mode READ mode)
    Q_PROPERTY(bool WaitOnMetered READ waitOnMetered)
    Q_PROPERTY(QString Metered READ metered)
    Q_PROPERTY(qlonglong LastCheck READ lastCheck)
    Q_PROPERTY(QString WentBack READ wentBack)
    Q_PROPERTY(QStringList Skipped READ skipped)
    Q_PROPERTY(QString History READ historyJson)

public:
    explicit Updates(QObject *parent = nullptr);
    ~Updates() override;
    bool start();

    QString current() const { return m_current; }
    QString previous() const;
    QString available() const;
    QString ready() const;
    QString state() const;
    uint progress() const { return m_progress; }
    qulonglong size() const;
    QString channel() const;
    bool autoDownload() const;
    QString mode() const;   // auto | ask | manual
    QStringList userSkipped() const;
    bool waitOnMetered() const;
    // The network now, as Zirah's security service tells it (/run/zirah-net/network.json): yes | no | unknown
    QString metered() const;
    qlonglong lastCheck() const;
    QString wentBack() const;
    QStringList skipped() const;
    QString historyJson() const;

public slots:
    // Everything above and more, as one JSON object (what Control Panel reads)
    QString Status();
    void Check();
    void Download();
    void Pause();
    void RestartToUpdate();
    void GoBack();
    void TryAgain(const QString &version);
    void Skip(const QString &version);
    void SetChannel(const QString &channel);
    void SetAutoDownload(bool on);
    // How updates come: auto (by themselves), ask (after asking), manual (only when checked)
    void SetMode(const QString &how);
    // A version the person skipped: offered again ("Take it after all")
    void Unskip(const QString &version);
    // The next start is the running version's, this once (an update stays ready)
    void KeepForNextStart();
    void SetWaitOnMetered(bool on);

    // System add-ons: what this computer has and could have, as a JSON array
    // (anyone may ask; see docs/design.md for the keys)
    QString Addons();
    // The same for the add-ons named (at most 64), hidden ones too, which
    // Addons() leaves out until they're here: a language's pack before it
    // comes (its size, and how far its download is). Anyone may ask.
    QString AddonsNamed(const QStringList &names);
    // Download the add-on for the running version (and for an update that's
    // waiting); it comes in at the next restart. An administrator's password.
    void InstallAddon(const QString &name);
    // Every version's copy goes; the merged one stays until the restart.
    // An administrator's password.
    void RemoveAddon(const QString &name);
    // An add-on that was left out after failed starts: try it at the next start
    void RetryAddon(const QString &name);
    // A held update (its add-ons aren't ready) that is a security fix: let it
    // take over at the next restart without them (simple graphics until they come)
    void UpdateWithoutAddons(const QString &version);

signals:
    void Changed();

private:
    struct Entry {
        QString file;       // name on the ESP
        QString version;
        int left = -1;      // tries left; -1: no counter (marked good)
        int done = 0;
    };
    struct Slot {
        QString path, label, version;   // version "" when _empty
    };

    // What's on the disk
    void rescan();
    QList<Entry> entries() const;
    QString espLinux() const;
    const Entry *entryFor(const QString &version) const;
    QJsonObject trial() const;
    void noteStartup();

    // Checking and downloading
    void runCheck(bool manual);
    void fetchInfo(const QString &version);
    void fetchAddonInfo(const QString &version);
    static bool lentNow();
    // "disc" or "ventoy" when Zirah started from a DVD or Ventoy (zirah-medium), else ""
    static QString readOnlyStart();
    // Files the channel lists in its SHA256SUMS, once both its signatures
    // check out (GnuPG and ML-DSA); failed(why) when something didn't
    void fetchListed(const QStringList &names, const std::function<void(const QString &, const QByteArray &)> &done,
                     const std::function<void(const QString &)> &failed = nullptr);
    // The ML-DSA-65 signature of a SHA256SUMS (the image's key)
    static bool mlDsaVerifies(const QString &list, const QString &sig);
    void startDownload(const QString &version);
    // After a download: is the start file systemd-sysupdate wrote the one
    // both signatures vouch for? (removes it when not)
    bool checkDownloaded(const QString &version);
    void readNotify();
    void finishDownload(int code, const QString &err);
    void maybeAutoDownload();
    // On battery an automatic download waits for the charger (docs/design.md,
    // "Less power and less memory", option 14): not a security fix, and for
    // 3 days at most. "Download now" never waits
    bool waitForPower(const QString &version);
    bool securityFix(const QString &version) const;
    // The automatic work at the back of the queue: this thread's priority for
    // the processor and the disk, which what it starts meanwhile inherits
    void gentle(bool on);
    void retryDownload(const QString &version);
    // What went wrong in a systemd-sysupdate run, from its log (updated.cpp)
    static QString downloadTrouble(const QString &log);
    void reboot(const QString &switchingTo);
    void setSysupdate(QProcess *p, const QStringList &args);

    // Settings and state
    QString baseUrl() const;
    QString defaultUrl() const;
    QString sourceUrl() const;
    void writeTransferOverrides();
    void load();
    void save();
    void addHistory(const QString &version, const QString &event, const QString &text);
    void setError(const QString &text);
    bool renameEntry(const Entry &e, int left, int done);

    // Smaller updates (smaller.cpp)
    struct Pieced {
        QString version, dir, usr, efi;   // the folder; /usr's and the start file's plain names
        QStringList whole;                // what comes whole: the piece lists, the verity data, its signature
        QList<PieceJob *> jobs;           // the start file, /usr
        QString step;                     // lists, comparing, downloading, writing
        bool resumed = false;             // carrying on from an earlier start
        bool fresh = false;               // everything from the server (pieces from here didn't check out before)
        qint64 need = 0;                  // room it needs on the data partition (when there wasn't enough)
        qint64 wholeBytes = 0, fetchedBefore = 0, wholeNow = 0;
    };
    void noteSums(const QByteArray &list);
    void fetchSizes();
    QJsonObject sizeEstimate(const QString &version) const;
    bool piecesWorth(const QString &addon, const QString &version, const QString &from) const;
    QString stageDir(const QString &version) const;
    bool startPieces(const QString &version);
    void fetchWholeFiles(int i);
    QList<PieceJob::Source> usrSources() const;
    QList<PieceJob::Source> ukiSources() const;
    void piecesJobs();
    void pieceJobDone(PieceJob *job, const QString &result);
    void noteProgress();
    void stopPieces();
    void piecesFailed(const QString &why);
    bool writeLocalDefinitions(const QString &from, const QString &into, const QString &stage);
    void launchLocalSysupdate(const QString &version);
    void piecesWritten(const QString &version, bool ok);
    void noteDownloaded(const QString &version, qint64 bytes, const QString &mode);
    QJsonObject downloadStatus() const;
    QJsonArray downloadHistory() const;
    void pauseDownload();
    void cleanStaging();
    bool startAddonPieces(const QString &name, const QString &version);
    void addonPiecesFailed(const QString &name, const QString &version, const QString &why);
    QString addonImage(const QString &name, const QString &version) const;
    bool linkCarriedAddon();
    void addonWhole();
    void fetchAddonWhole(const QString &image);
    void installStagedAddon(const QString &stage);
    void pruneAddonImages(const QString &name);
    void storeAddonInfo(const QString &version, const QString &file, const QByteArray &body);
    bool addonBusy() const;
    void stopAddonPieces();

    // System add-ons (addons.cpp)
    struct AddonJob {
        QString name, version;
        bool install = false;   // the person asked (a failure undoes it)
        bool infoTried = false; // its addon-NAME_<version>.json was asked for (carried over?)
    };
    QJsonArray addonCatalog() const;
    QStringList installedAddons() const;
    bool addonHas(const QString &name, const QString &version) const;
    QJsonObject addonState(const QJsonObject &entry) const;
    QStringList heldVersions() const;
    QJsonObject gpuList() const;
    void afterDownload(const QString &version);
    void holdVersion(const QString &version, const QStringList &names);
    void releaseHold(const QString &version);
    void reconsiderHolds();
    void retryAddons();
    void queueAddon(const QString &name, const QString &version, bool install);
    void runAddonJobs();
    bool stepAside();
    void nextAddon();
    void afterAddons();
    void wantAddonInfo();
    void runAddonSysupdate(const AddonJob &job);
    void addonJobDone(const AddonJob &job, int code, const QString &err, bool unavailable);
    void mergeLive(const QString &name);

    // polkit: may the caller do this? Then do it (and reply).
    // The caller's uid, or kNoCaller when the bus can't say (never 0 then)
    static constexpr uint kNoCaller = uint(-1);
    uint callerUid() const;
    void authorize(const QString &action, const std::function<QString()> &then);

    QString m_current;
    QList<Entry> m_entries;
    QList<Slot> m_slots;
    QJsonObject m_state;
    QStringList m_offered;          // versions the server offers (last check)
    QString m_phase = QStringLiteral("idle");   // idle, checking, downloading
    QString m_downloading;
    uint m_progress = 0;
    QString m_error;
    QProcess *m_proc = nullptr;
    QString m_procErr;
    bool m_pausing = false;
    int m_notifyFd = -1;
    QSocketNotifier *m_notifier = nullptr;
    QNetworkAccessManager m_net;
    QTimer m_daily;
    QTimer m_retry;               // a download that broke off starts again
    QString m_retryVersion;
    int m_retries = 0;            // in a row, for m_retryVersion
    bool m_powerWait = false;     // an automatic download waits for the charger (waitForPower)
    bool m_gentle = false;        // the work now is automatic: low priority (gentle)
    QHash<QString, QString> m_verifiedUki;   // version → its start file's SHA-256, from the doubly signed list
    QStringList m_refused;        // versions whose download was refused (signatures); not downloaded again by itself
    QList<AddonJob> m_addonJobs;
    QProcess *m_addonProc = nullptr;
    AddonJob m_addonJob;
    uint m_addonProgress = 0;
    QHash<QString, QString> m_addonErrors;   // name → what went wrong last
    mutable QHash<QString, QString> m_addonLog;   // "name/kind" → the log line why it didn't load (this start)
    // Smaller updates
    QHash<QString, QString> m_sums;   // the channel's SHA256SUMS (name → SHA-256), once both signatures checked out
    Pieced m_pc;
    bool m_pieced = false;            // m_pc is in use
    QString m_fallback;               // why the version downloading comes whole: mismatch, noRanges, space, local
    uint m_writePct = 0;              // systemd-sysupdate writing a version put together here
    QTimer m_progressTimer;           // Changed() at most every 0.4 s while pieces come
    PieceJob *m_addonPieces = nullptr;
    FileFetch *m_addonFetch = nullptr;            // an add-on's piece list, or its whole .xz (fetch.h: carries on where it broke off)
    QTimer m_addonRetry;                          // add-ons whose download broke off, tried again after 1, 5, 15 minutes
    int m_addonRetries = 0;                       // in a row
    bool m_addonInfoWait = false;                 // its .json first
    QString m_aside;                              // the version whose download waits while an add-on asked for comes
    // The add-ons' details for the running version, while they aren't here
    QTimer m_infoRetry;
    int m_infoTries = 0;
    qint64 m_infoAsked = 0;                       // ms since the epoch, the last try
    QString m_infoWhy;                            // asking, unreachable, none (not in the channel)
};
