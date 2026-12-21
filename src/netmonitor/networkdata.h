#pragma once
// Network Monitor's data: what Zirah's security service (org.zirah.Security1
// on the system bus) says apps did on the network, made into what the window
// shows: the apps, the selected app's sites, lines for the map, what waits in
// Decide later, and the blocklists. Asked every 2 seconds while the window is
// visible, and again whenever the service sends Changed. Countries and
// companies are worked out on this computer (lookup.h) on a worker thread;
// nothing is ever looked up online.
//
// ZIRAH_NETMON_SAMPLE=/path/sample.json reads {"monitor": Monitor(),
// "later": Later(), "blocklists": Blocklists()} from that file instead, for
// development and screenshots (see sample.json). Its made-up addresses can be
// placed with "countries": {"192.0.2.10": "DE"}, and its times are moved to
// today. Actions are then only logged.
#include <QDBusConnection>
#include <QDateTime>
#include <QFutureWatcher>
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

namespace zirah { class RowsModel; }
class QAbstractItemModel;
class QDBusError;
class QDBusMessage;
class QDBusServiceWatcher;

namespace netmon
{
/** One reading, digested on the worker thread. */
struct Digest
{
    bool monitorOk = false;
    QString monitorProblem;
    QVariantList apps;      // rows, each with its "sites"
    QVariantList links;     // lines for the map: {key, cc, country, x, y, state}
    QVariantMap totals;
    bool quiet = false;
    qint64 quietUntil = 0;
    QVariantList later;
};
}

class NetworkData : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Network)
    QML_SINGLETON
    // loading (no answer yet), ok, missing (no service: the empty state), error
    Q_PROPERTY(QString status READ status NOTIFY statusChanged)
    Q_PROPERTY(QString problem READ problem NOTIFY statusChanged)          // a plain sentence when not ok
    Q_PROPERTY(bool sample READ sample CONSTANT)
    Q_PROPERTY(QString range READ range WRITE setRange NOTIFY rangeChanged)        // now, today, month
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)   // the window is visible
    Q_PROPERTY(QString selected READ selected WRITE setSelected NOTIFY selectedChanged) // an app's key, "" for none
    Q_PROPERTY(QVariantMap selectedApp READ selectedApp NOTIFY updated)
    Q_PROPERTY(QAbstractItemModel *apps READ apps CONSTANT)
    Q_PROPERTY(QAbstractItemModel *sites READ sites CONSTANT)      // the selected app's
    Q_PROPERTY(QAbstractItemModel *later READ later CONSTANT)      // Decide later
    Q_PROPERTY(int appCount READ appCount NOTIFY updated)
    Q_PROPERTY(int laterCount READ laterCount NOTIFY updated)
    Q_PROPERTY(QVariantList links READ links NOTIFY updated)
    Q_PROPERTY(QVariantMap home READ home CONSTANT)                // {known, x, y}
    Q_PROPERTY(QVariantList blocklists READ blocklists NOTIFY blocklistsChanged)
    Q_PROPERTY(QString totalsLine READ totalsLine NOTIFY updated)
    Q_PROPERTY(bool quiet READ quiet NOTIFY updated)
    Q_PROPERTY(QString quietLine READ quietLine NOTIFY updated)
    Q_PROPERTY(bool anyWaiting READ anyWaiting NOTIFY updated)
    Q_PROPERTY(QString startSite READ startSite CONSTANT)          // --site: "What is this?" open at start

  public:
    static NetworkData *instance();
    static NetworkData *create(QQmlEngine *, QJSEngine *);

    QString status() const { return m_status; }
    QString problem() const { return m_problem; }
    bool sample() const { return !m_samplePath.isEmpty(); }
    QString range() const { return m_range; }
    void setRange(const QString &range);
    bool watching() const { return m_watching; }
    void setWatching(bool on);
    QString selected() const { return m_selected; }
    void setSelected(const QString &key);
    QVariantMap selectedApp() const { return m_selectedApp; }
    QAbstractItemModel *apps() const;
    QAbstractItemModel *sites() const;
    QAbstractItemModel *later() const;
    int appCount() const;
    int laterCount() const;
    QVariantList links() const { return m_links; }
    QVariantMap home() const { return m_home; }
    QVariantList blocklists() const { return m_blocklists; }
    QString totalsLine() const { return m_totalsLine; }
    bool quiet() const { return m_quiet; }
    QString quietLine() const { return m_quietLine; }
    bool anyWaiting() const { return m_anyWaiting; }
    QString startSite() const { return m_startSite; }
    void setStartSite(const QString &host) { m_startSite = host; }

    Q_INVOKABLE void refresh();
    /** verdict: "allow" or "deny". */
    Q_INVOKABLE void decideLater(const QString &id, const QString &verdict);
    /** 0 turns Quiet mode off; 4294967295 keeps it on until it's turned off. */
    Q_INVOKABLE void setQuiet(double minutes);
    Q_INVOKABLE void setBlocklist(const QString &id, bool on);
    /** appKey "*" means every app; host is the site's name, or its address when it has none. */
    Q_INVOKABLE void setSiteRule(const QString &appKey, const QString &appName, const QString &host, const QString &verdict);
    Q_INVOKABLE void clearHistory();
    /** Another start asked for the window (and maybe an app). */
    void requestShow(const QString &appKey);

  signals:
    void statusChanged();
    void rangeChanged();
    void watchingChanged();
    void selectedChanged();
    void updated();
    void blocklistsChanged();
    void notice(const QString &text);         // a sentence for a short message in the window
    void showRequested(const QString &appKey);

  private slots:
    void onChanged();

  private:
    explicit NetworkData(QObject *parent = nullptr);
    void tick();
    void fetchMonitor();
    void fetchLater();
    void fetchBlocklists();
    void readSample();
    void digestLater();
    void apply(const netmon::Digest &d);
    void applyBlocklists(const QByteArray &json);
    void setStatus(const QString &status, const QString &problem);
    void updateSites();
    QString describe(const QDBusError &error) const;
    using Reply = std::function<void(const QDBusMessage &)>;
    void call(const QString &method, const QVariantList &args, int timeout, Reply ok,
              std::function<void(const QDBusError &)> fail);
    void act(const QString &method, const QVariantList &args, const QString &failure, const QString &success = {});
    void colour(QVariantMap &row);

    QDBusConnection m_bus;
    QDBusServiceWatcher *m_watcher = nullptr;
    QTimer m_timer, m_changed;
    QString m_samplePath;
    QDateTime m_sampleRead;
    QHash<QString, QString> m_sampleCountries;
    bool m_monitorBusy = false, m_laterBusy = false, m_listsBusy = false;

    QString m_status = QStringLiteral("loading"), m_problem;
    QString m_range = QStringLiteral("now");
    bool m_watching = false;
    QString m_selected, m_startSite;
    QVariantMap m_selectedApp;

    // The latest answers, digested together on a worker
    QByteArray m_rawMonitor, m_rawLater;
    QString m_rawRange;
    bool m_digestBusy = false, m_digestAgain = false;
    QFutureWatcher<netmon::Digest> m_digest;

    zirah::RowsModel *m_apps, *m_sites, *m_later;
    QVariantList m_appRows, m_links, m_blocklists;
    QVariantMap m_home;
    QString m_totalsLine, m_quietLine;
    bool m_quiet = false, m_anyWaiting = false;
    QHash<QString, int> m_colourOf;   // app key → palette entry, in the order apps appear
    QHash<QString, bool> m_hasIcon;
};
