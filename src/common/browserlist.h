#pragma once
// Your browser for QML (browsers.h): Control Panel › Browser, and the shell's
// app menu of a web app ("Open Teams in…"). The work is zirah-browser's (get,
// stop) and zirah-site's (move); the choice itself is written here.
//
// In Control Panel, `live: true` watches the files that say what's where (the
// apps installed, browser.conf, mimeapps.list, the downloads in progress, the
// web apps); the shell's menu calls refresh() when it opens.
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class QFileSystemWatcher;
class QTimer;

class BrowserList : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Browsers)
    QML_SINGLETON
    // [{id, name, letter, color, flatpakId, maker, packaging (builtin|volunteers|maker|open),
    //   downloadMB, diskMB, x86Only, protectedVideo, available, installed, yours,
    //   state: builtin|installed|missing|notforchip|starting|waiting|running|stopping|failed,
    //   progress (0…1), doneMB, totalMB, error}]
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)
    // The one links open in ("" when it's another app: otherApp names it)
    Q_PROPERTY(QString yours READ yours NOTIFY changed)
    Q_PROPERTY(QString otherApp READ otherApp NOTIFY changed)
    // browser.conf: the pick (maybe not installed yet: pending), and whether web apps follow it
    Q_PROPERTY(QString choice READ choice NOTIFY changed)
    Q_PROPERTY(bool pending READ pending NOTIFY changed)
    Q_PROPERTY(bool webApps READ webApps NOTIFY changed)
    // Where web apps open unless moved
    Q_PROPERTY(QString followTarget READ followTarget NOTIFY changed)
    // Web apps that are on: [{id, name, icon, letter, browser, moved, protectedVideo}] (live only)
    Q_PROPERTY(QVariantList sites READ sites NOTIFY changed)
    Q_PROPERTY(int movedCount READ movedCount NOTIFY changed)
    // Zirah's helpers in your browser: {program, known, available, passwords, downloads, busy}
    Q_PROPERTY(QVariantMap helpers READ helpers NOTIFY changed)
    Q_PROPERTY(QString arch READ arch CONSTANT)
    Q_PROPERTY(bool live READ live WRITE setLive NOTIFY liveChanged)
    // Pictures (offscreen, with ZIRAH_SNAPSHOT): the Get sheet of this browser open
    Q_PROPERTY(QString snapshotSheet READ snapshotSheet CONSTANT)

public:
    explicit BrowserList(QObject *parent = nullptr);
    QVariantList list() const { return m_list; }
    QString yours() const { return m_yours; }
    QString otherApp() const { return m_otherApp; }
    QString choice() const { return m_choice; }
    bool pending() const { return m_pending; }
    bool webApps() const { return m_webApps; }
    QString followTarget() const { return m_follow; }
    QVariantList sites() const { return m_sites; }
    int movedCount() const { return m_movedCount; }
    QVariantMap helpers() const { return m_helpers; }
    QString arch() const;
    bool live() const { return m_live; }
    QString snapshotSheet() const;
    void setLive(bool on);

    /** Read again what's installed, the choice and the downloads (cheap: no programs run). */
    Q_INVOKABLE void refresh();
    /** One browser's entry from list (empty when unknown). */
    Q_INVOKABLE QVariantMap browser(const QString &id) const;
    /** Get it from Flathub, through Zirah Store's helper; with makeIt, yours when it's ready. */
    Q_INVOKABLE void get(const QString &id, bool makeIt);
    Q_INVOKABLE void stop(const QString &id);
    /** Make an installed browser (or Firefox) the one links open in. */
    Q_INVOKABLE bool use(const QString &id);
    /** Web apps open in your browser (true) or stay in Firefox (false). */
    Q_INVOKABLE void setWebApps(bool follow);
    /** Open one web app in another browser from now on ("": with the others). */
    Q_INVOKABLE void moveApp(const QString &siteId, const QString &browserId);
    /** Where a web app opens now (read fresh: the shell's menu). */
    Q_INVOKABLE QString forSite(const QString &siteId) const;
    /** The browser a web app was moved to, or "". */
    Q_INVOKABLE QString movedTo(const QString &siteId) const;
    /** Browsers a web app can open in here: installed, made for this chip, playing its video. */
    Q_INVOKABLE QVariantList hostsFor(const QString &siteId) const;
    /** Close a web app (the shell's "Quit Teams"). */
    Q_INVOKABLE void quitApp(const QString &siteId);
    /** Turn Zirah Passwords ("passwords") or Zirah Downloads ("downloads") on or off in your browser. */
    Q_INVOKABLE void setHelper(const QString &kind, bool on);

signals:
    void changed();
    void liveChanged();
    /** A move or a download couldn't be done; text says why. */
    void failed(const QString &text);

private:
    void readSites();
    void readHelpers();
    void watch();
    bool siteNeedsProtectedVideo(const QString &siteId) const;

    QVariantList m_list, m_sites;
    QString m_yours, m_otherApp, m_choice, m_follow;
    bool m_pending = false, m_webApps = true, m_live = false;
    int m_movedCount = 0;
    QVariantMap m_helpers;
    QString m_helpersFor;
    bool m_helpersBusy = false;
    bool m_sitesBusy = false;
    QFileSystemWatcher *m_watch = nullptr;
    QTimer *m_poll = nullptr, *m_soon = nullptr;
};
