#pragma once
// zirah-clouds: cloud drives in Files, one per person (a user service).
//
// Each drive is a FUSE mount at ~/Clouds/<drive> made by rclone (rclone.h):
// an rclone "union" of the drive's kept folders (real local copies, read
// first) over the service itself, with rclone's file cache ("full": what's
// opened stays, up to 10 GB for 30 days by default). Kept folders are synced
// both ways with rclone bisync every 5 minutes and soon after a change; a
// file changed on both sides is kept twice (Files' "Changed in two places").
//
// The service answers Files and Control Panel › Accounts over its socket
// (cloudswire.h): the drives and what each file is doing, sign-ins (WebDAV,
// Nextcloud's Login Flow v2, iCloud Drive, and Google, Microsoft and Dropbox
// once Zirah has its registrations), keeping folders, conflicts, share
// links and the services' bins. It names each drive's account in
// ~/.config/zirah/accounts.json (the Accounts page's list, src/pim), with a
// "files" part.
#include "rclone.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QLocalServer>
#include <QNetworkAccessManager>
#include <QNetworkRequest>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>

#include <functional>

class QLocalSocket;

struct KeptFolder
{
    QString path;                 // in the drive, "Taxes 2026" or "Work/Plans"
    QString state = "fetching";   // fetching | ok | syncing | error
    QString problem;
    qint64 bytes = 0, files = 0;  // the folder's size at the service (when kept)
    qint64 done = 0, total = 0;   // this sync's progress
    qint64 lastSync = 0;
    bool resync = true;           // the first sync (or a recovery) compares both sides afresh
    bool force = false;           // the next sync passes bisync's "too many deletes" check (asked, or Zirah's own renames)
    int job = 0;
};

struct Drive
{
    // kept in drives.json
    QString id, account, kind, name, email, server, user;
    bool on = true, experimental = false, sharedDrives = false;
    qint64 created = 0;
    QList<KeptFolder> kept;
    // while running
    bool mounted = false, busy = false;
    QString status = "starting";  // starting | ok | syncing | offline | needs | error | off
    QString problem;
    QJsonObject quota;            // {total, used, free, trashed}
    QJsonArray queue;             // rclone's upload queue
    QHash<QString, qint64> queued;   // name → size, to count what went up
    qint64 cacheBytes = 0;
    int erroredFiles = 0;
    QJsonArray conflicts;
    qint64 lastSync = 0, lastAbout = 0;
    qint64 upToday = 0, downToday = 0;
    // Can the service be reached? (a quick TCP connection, at most every 20 s):
    // nothing that would wait on it (refreshing listings, syncing, quota) is
    // asked of rclone while it can't, so folders never hang offline
    qint64 probedAt = 0;
    bool reachable = true;
    QString remote() const { return QStringLiteral("fxc-") + id; }   // the service itself
    QString view() const { return QStringLiteral("fxv-") + id; }     // what the mount shows
    QString mountPoint() const;
    QString keptRoot() const;
};

class CloudsService : public QObject
{
    Q_OBJECT
  public:
    explicit CloudsService(QObject *parent = nullptr);
    ~CloudsService() override;
    bool start(QString *error);

  private:
    struct Client
    {
        QLocalSocket *socket = nullptr;
        QByteArray buffer;
        bool watch = false;
    };
    using Reply = std::function<void(const QJsonObject &)>;

    // ---- connections
    void accept();
    void onFrame(Client *c, const QJsonObject &req);
    void handle(const QString &op, const QJsonObject &req, Reply reply);
    void pushState();
    void push(const QJsonObject &o);
    QJsonObject stateJson() const;

    // ---- drives
    void load();
    void save() const;
    void writeKeptList() const;
    Drive *drive(const QString &id);
    Drive *driveForPath(const QString &path, QString *rel = nullptr);
    void ensureEngine();
    void mount(Drive &d);
    void unmount(Drive &d, std::function<void()> then = {});
    void createDrive(Drive d, const QJsonObject &params, const QString &secret, Reply reply);
    void removeDrive(const QString &id, Reply reply);
    void linkAccount(Drive &d);
    void unlinkAccount(const Drive &d);
    QString uniqueName(const QString &wanted) const;
    void watchAccounts();
    void accountsChanged();

    // ---- keeping folders and syncing
    void keep(const QString &path, Reply reply);
    void unkeep(const QString &path, Reply reply);
    void syncKept(Drive &d, int index, std::function<void()> then = {});
    void syncAll();
    void runNextSync();
    void scanConflicts(Drive &d);
    void resolve(const QString &path, const QString &how, Reply reply);
    void watchKeptFolders();

    // ---- what's moving
    void poll();
    void pollQuota(Drive &d);
    void refresh(Drive &d, const QString &rel);
    void refreshNow(Drive &d, const QString &rel);
    void aboutNow(Drive &d);
    void checkNetwork();
    void applyHolds();
    void countTraffic(Drive &d, qint64 up, qint64 down);
    /** The app firewall's hosts for the engine (zirah-securityd's CloudHosts): the drives' and the sign-ins'. */
    void updateFirewall();
    /** `fresh`: ask now (a listing is about to be read), not the answer of the last 20 s. */
    void probe(Drive &d, std::function<void(bool)> then, bool fresh = false);
    void setReachable(Drive &d, bool ok);

    // ---- sign-ins (signin.cpp)
    void addWebdav(const QJsonObject &req, Reply reply);
    void nextcloudStart(const QJsonObject &req, Reply reply);
    void pollNextcloud(const QString &flow);
    void icloudStart(const QJsonObject &req, Reply reply);
    void icloudCode(const QJsonObject &req, Reply reply);
    void oauthStart(const QJsonObject &req, Reply reply);
    QString registrationProblem(const QString &kind) const;

    // ---- the services' own pages (web.cpp)
    void shareLink(const QJsonObject &req, Reply reply);
    void stopSharing(const QJsonObject &req, Reply reply);
    void listShares(const QJsonObject &req, Reply reply);
    void listBin(const QJsonObject &req, Reply reply);
    void restoreFromBin(const QJsonObject &req, Reply reply);
    void emptyBin(const QJsonObject &req, Reply reply);
    void webAddress(const QJsonObject &req, Reply reply);
    QNetworkRequest serverRequest(const Drive &d, const QString &path) const;
    QByteArray secretOf(const Drive &d) const;

    Rclone m_rclone;
    // Systemd's socket (zirah-clouds.socket) when started by it: never closed by
    // us, since Qt would remove the socket's file and systemd couldn't start us again
    QLocalServer *m_server = nullptr;
    bool m_activated = false;
    QList<Client *> m_clients;
    QList<Drive> m_drives;
    QNetworkAccessManager m_net;
    QTimer m_pushSoon, m_pollTimer, m_syncTimer, m_netTimer, m_refreshTimer, m_idleTimer, m_keptSoon;
    QFileSystemWatcher m_accountsWatch, m_keptWatch;
    QList<QPair<QString, int>> m_syncQueue;   // drive id, kept index
    bool m_syncing = false;
    bool m_online = true, m_metered = false, m_paused = false;
    QString m_networkName;
    // settings
    int m_cacheGB = 10, m_cacheDays = 30;
    QString m_meteredMode = "open";   // open (only what I open comes down) | wait (nothing moves) | normal
    QString m_version;
    QString m_engineProblem;
    // Folders Files looks at (refreshed every minute while open)
    QHash<QString, qint64> m_looked;   // drive id + "\n" + rel → when
    // Sign-ins under way
    struct Flow
    {
        QString kind, server, poll, token, login;
        QJsonObject req;
        qint64 started = 0;
        Drive draft;
        QString state;   // iCloud: rclone's config state
    };
    QHash<QString, Flow> m_flows;
    QSet<QString> m_keptDirty;   // drive id + "\n" + kept path: changed here, sync soon
    QByteArray m_firewall;       // what the security service was last told
};
