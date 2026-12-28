#pragma once
// Zirah Store's model for the QML pages (the singleton "Store"): Flathub's
// catalogue (AppStream, per remote), what Flatpak has installed, sizes and
// walls, the helpers' state files (/var/lib/zirah-store: history, apps kept
// at a version, the timer's status), ratings from ODRS, and the jobs running
// through the root helpers (zirah-store-helper and zirah-store-admin, via
// pkexec), with their progress.
//
// ZIRAH_STORE_SAMPLE=src/store/sample.json shows made-up apps and runs
// nothing (pictures in every theme).
//
// While this computer is lent (src/lend/CONTRACT.md), the borrower's store
// installs, updates and removes in their own user installation, through
// zirah-store-helper --user (no root, no polkit: org.zirah.store.* is refused
// to lent accounts), from Flathub's checked apps only; a child, or a lending
// without installs, installs nothing. The owner's store is as it was.
#include "appstream.h"
#include "flatpakdata.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QNetworkAccessManager;
class QQmlEngine;
class QJSEngine;

namespace store
{
class Store : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Store)
    QML_SINGLETON
    Q_PROPERTY(QString status READ status NOTIFY changed)            // loading, ok, empty, error
    Q_PROPERTY(QString statusText READ statusText NOTIFY changed)
    Q_PROPERTY(int revision READ revision NOTIFY changed)            // pages re-ask when it moves
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY changed)        // installed, updates, held
    Q_PROPERTY(QVariantMap jobs READ jobs NOTIFY jobsChanged)        // app id → {kind, progress, status}
    Q_PROPERTY(bool communityOn READ communityOn NOTIFY changed)
    Q_PROPERTY(bool autoUpdate READ autoUpdate NOTIFY changed)
    Q_PROPERTY(bool showReviews READ showReviews NOTIFY changed)
    Q_PROPERTY(double diskBytes READ diskBytes NOTIFY changed)
    Q_PROPERTY(bool sample READ sample CONSTANT)
    Q_PROPERTY(QVariantList sections READ sections CONSTANT)
    // While this computer is lent (src/lend), for the borrower: apps go into their own
    // space (the helper's --user), and none at all for a child or with installs off
    Q_PROPERTY(bool lent READ lent NOTIFY lentChanged)
    Q_PROPERTY(bool noInstalls READ noInstalls NOTIFY lentChanged)

  public:
    static Store *instance();
    static Store *create(QQmlEngine *, QJSEngine *) { return instance(); }

    QString status() const { return m_status; }
    QString statusText() const { return m_statusText; }
    int revision() const { return m_revision; }
    QVariantMap counts() const;
    QVariantMap jobs() const { return m_jobs; }
    bool communityOn() const;
    bool autoUpdate() const;
    bool showReviews() const { return m_showReviews; }
    double diskBytes() const;
    bool sample() const { return m_sample; }
    QVariantList sections() const;
    bool lent() const;
    bool noInstalls() const;

    // Pages
    Q_INVOKABLE QVariantMap home() const;
    Q_INVOKABLE QVariantList section(const QString &key) const;
    Q_INVOKABLE QVariantList search(const QString &text) const;
    Q_INVOKABLE QVariantMap app(const QString &id);
    Q_INVOKABLE QVariantMap installedPage() const;
    Q_INVOKABLE QVariantMap updatesPage() const;
    Q_INVOKABLE QVariantMap sectionInfo(const QString &key) const;
    Q_INVOKABLE QVariantList shelf(bool community) const;   // four apps for Settings' shelves

    // Changes (each through a helper; the administrator's ones ask for the password)
    Q_INVOKABLE void install(const QString &id);
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void updateApps(const QStringList &ids);   // empty: everything waiting
    Q_INVOKABLE void goBack(const QString &id);
    Q_INVOKABLE void release(const QString &id);
    Q_INVOKABLE void setCommunity(bool on);
    Q_INVOKABLE void setAutoUpdate(bool on);
    Q_INVOKABLE void setShowReviews(bool on);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void launch(const QString &id);
    Q_INVOKABLE bool needsAdmin(const QString &id) const;
    Q_INVOKABLE void startProgram(const QString &name, const QStringList &args = {});
    // Store › Games (the Gaming board, G1 and G10): Steam by one click, the
    // administrator's password once; its state: installed, chip ("x86_64",
    // "aarch64"), and whether Valve makes it for this chip
    Q_INVOKABLE QVariantMap games() const;
    Q_INVOKABLE void getSteam();

    // Words
    Q_INVOKABLE QString niceSize(double bytes) const;
    Q_INVOKABLE QString whenWords(double secs, bool withTime = false) const;
    Q_INVOKABLE QVariantMap metered() const;

    void requestShow(const QString &id) { emit showRequested(id); }

  signals:
    void changed();
    void jobsChanged();
    void done(const QString &id, const QString &kind, bool ok, const QString &text);
    void showRequested(const QString &id);
    void lentChanged();

  private:
    explicit Store(QObject *parent = nullptr);
    void load(bool withUpdates);
    void loadSample();
    void applySnapshot(const Snapshot &s);
    void readState();
    void fetchRatings();
    void runHelper(const QString &id, const QString &kind, bool admin, const QStringList &args);
    void fakeJob(const QString &id, const QString &kind);
    void stopHelpers();   // when the Store quits
    QVariantMap card(const App &a) const;
    const App *find(const QString &id) const;
    const InstalledInfo *installedInfo(const QString &id) const;
    QVariantMap ratingOf(const QString &id) const;
    QString runtimeWords(const QString &runtime) const;
    void setStatus(const QString &s, const QString &text);
    // Installs started outside the window (Control Panel › Browser, at login:
    // zirah-browser), shown as the store's own jobs: $XDG_RUNTIME_DIR/zirah/store-jobs
    void readOutsideJobs();
    QString ownersOnly() const;

    bool m_sample = false;
    QString m_stateDir;
    QString m_status = QStringLiteral("loading");
    QString m_statusText;
    int m_revision = 0;
    QList<App> m_apps;
    QHash<QString, int> m_index;
    Snapshot m_snap;
    QHash<QString, QVariantMap> m_ratings;
    QJsonObject m_history, m_held, m_stateStatus, m_settings;
    QVariantMap m_jobs;
    QHash<QString, QByteArray> m_fetchedMeta;
    // What installing each app brings (planInstall), worked out when its page
    // opens; forgotten when what's installed changes
    void planFor(const QString &id, const QString &remote, const QString &ref);
    QString partWords(const PlanPart &p, const QString &runtime) const;
    QHash<QString, InstallPlan> m_plans;
    QSet<QString> m_planning;
    QString m_plansFor;          // the installed refs the plans were made against
    QVariantMap m_sampleExtra;   // the sample's installed/updates pages
    bool m_showReviews = true;
    bool m_loading = false, m_reloadAgain = false;
    bool m_refreshedOnce = false;
    QFileSystemWatcher m_watch;
    QFileSystemWatcher m_outside;
    QTimer m_reload;
    QNetworkAccessManager *m_net = nullptr;
};
}
