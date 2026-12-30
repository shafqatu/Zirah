#pragma once
// Task Manager's data: what runs on this computer, grouped by the app or the
// service it belongs to (its systemd unit), with each one's processor, memory
// and swap (its cgroup's counters, which anyone may read), network (the
// security service's counts, as Network Monitor shows them), graphics (the
// person's own programs' DRM files) and an estimate of its power. Read every
// 2 seconds on a worker thread while the window shows; the reading itself is
// tmdata.h, so the tests check it on made-up files.
//
// Four views: Running now (one list, sorted and grouped as asked, quiet rows
// folded away), Services (systemd's, with their own numbers and why one
// failed), Since start-up and While on battery (processor time since then,
// from the cgroups and the totals zirah-unplugged noted), and Performance.
#include <QAbstractItemModel>
#include <functional>
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QSettings>
#include <QTimer>
#include <QVariantList>

#include "tmdata.h"

namespace zirah { class RowsModel; }

class SystemMonitor : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Monitor)
    QML_SINGLETON
    // Running now
    Q_PROPERTY(QAbstractItemModel *processes READ processes CONSTANT)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY viewChanged)
    Q_PROPERTY(QString sortBy READ sortBy WRITE setSortBy NOTIFY viewChanged)       // busy name cpu mem swap net gpu power kind
    Q_PROPERTY(bool sortUp READ sortUp WRITE setSortUp NOTIFY viewChanged)          // the other way round
    Q_PROPERTY(bool grouped READ grouped WRITE setGrouped NOTIFY viewChanged)
    Q_PROPERTY(QString selected READ selected WRITE setSelected NOTIFY selectedChanged)   // a row kept out of the fold
    Q_PROPERTY(QString footer READ footer NOTIFY updated)
    // Services
    Q_PROPERTY(QAbstractItemModel *services READ services CONSTANT)
    Q_PROPERTY(QString serviceFilter READ serviceFilter WRITE setServiceFilter NOTIFY viewChanged)
    Q_PROPERTY(QString serviceSort READ serviceSort WRITE setServiceSort NOTIFY viewChanged)   // look name status cpu mem swap starts kind
    Q_PROPERTY(bool serviceSortUp READ serviceSortUp WRITE setServiceSortUp NOTIFY viewChanged)
    Q_PROPERTY(bool serviceGrouped READ serviceGrouped WRITE setServiceGrouped NOTIFY viewChanged)
    Q_PROPERTY(int failedCount READ failedCount NOTIFY servicesChanged)
    Q_PROPERTY(QString servicesFooter READ servicesFooter NOTIFY servicesChanged)
    // Since start-up, While on battery
    Q_PROPERTY(QAbstractItemModel *since READ since CONSTANT)
    Q_PROPERTY(QString sinceMode READ sinceMode WRITE setSinceMode NOTIFY viewChanged)      // start, battery
    Q_PROPERTY(QString sinceSort READ sinceSort WRITE setSinceSort NOTIFY viewChanged)      // share cputime net name kind
    Q_PROPERTY(bool sinceSortUp READ sinceSortUp WRITE setSinceSortUp NOTIFY viewChanged)
    Q_PROPERTY(bool sinceGrouped READ sinceGrouped WRITE setSinceGrouped NOTIFY viewChanged)
    Q_PROPERTY(QVariantMap sinceFacts READ sinceFacts NOTIFY updated)
    // The cards, the battery and Performance
    Q_PROPERTY(QVariantList cards READ cards NOTIFY updated)
    Q_PROPERTY(QVariantMap battery READ battery NOTIFY updated)
    Q_PROPERTY(QVariantList resources READ resources NOTIFY updated)
    Q_PROPERTY(QVariantList memoryParts READ memoryParts NOTIFY updated)
    Q_PROPERTY(QVariantList swapParts READ swapParts NOTIFY updated)
    Q_PROPERTY(QVariantList topMemory READ topMemory NOTIFY updated)
    Q_PROPERTY(int processCount READ processCount NOTIFY updated)
    Q_PROPERTY(int cores READ cores CONSTANT)
    Q_PROPERTY(QString view READ view WRITE setView NOTIFY viewChanged)      // running services since performance
    Q_PROPERTY(bool paused READ paused WRITE setPaused NOTIFY pausedChanged) // the window is hidden
    Q_PROPERTY(bool held READ held WRITE setHeld NOTIFY pausedChanged)       // the person's Pause
    Q_PROPERTY(bool busyAction READ busyAction NOTIFY actionChanged)         // a Restart, Stop… waiting for its answer

  public:
    explicit SystemMonitor(QObject *parent = nullptr);
    QAbstractItemModel *processes() const;
    QAbstractItemModel *services() const;
    QAbstractItemModel *since() const;
    QString filter() const { return m_filter; }
    void setFilter(const QString &f);
    QString sortBy() const { return m_sortBy; }
    void setSortBy(const QString &s);
    bool sortUp() const { return m_sortUp; }
    void setSortUp(bool up);
    bool grouped() const { return m_grouped; }
    void setGrouped(bool g);
    QString selected() const { return m_selected; }
    void setSelected(const QString &k);
    QString footer() const { return m_footer; }
    QString serviceFilter() const { return m_serviceFilter; }
    void setServiceFilter(const QString &f);
    QString serviceSort() const { return m_serviceSort; }
    void setServiceSort(const QString &s);
    bool serviceSortUp() const { return m_serviceSortUp; }
    void setServiceSortUp(bool up);
    bool serviceGrouped() const { return m_serviceGrouped; }
    void setServiceGrouped(bool g);
    int failedCount() const { return m_failedCount; }
    QString servicesFooter() const { return m_servicesFooter; }
    QString sinceMode() const { return m_sinceMode; }
    void setSinceMode(const QString &m);
    QString sinceSort() const { return m_sinceSort; }
    void setSinceSort(const QString &s);
    bool sinceSortUp() const { return m_sinceSortUp; }
    void setSinceSortUp(bool up);
    bool sinceGrouped() const { return m_sinceGrouped; }
    void setSinceGrouped(bool g);
    QVariantMap sinceFacts() const { return m_sinceFacts; }
    QVariantList cards() const { return m_cards; }
    QVariantMap battery() const { return m_battery; }
    QVariantList resources() const { return m_resources; }
    QVariantList memoryParts() const { return m_memoryParts; }
    QVariantList swapParts() const { return m_swapParts; }
    QVariantList topMemory() const { return m_topMemory; }
    int processCount() const { return m_processCount; }
    int cores() const { return m_cores; }
    QString view() const { return m_view; }
    void setView(const QString &v);
    bool paused() const { return m_paused; }
    void setPaused(bool p);
    bool held() const { return m_held; }
    void setHeld(bool h);
    bool busyAction() const { return m_actions > 0; }

    /** Sort a list by a column; the same column again turns it round. what: running, services, since */
    Q_INVOKABLE void sortColumn(const QString &what, const QString &key);
    /** The words for a sort's direction: "Largest first", "A to Z"… */
    Q_INVOKABLE QString directionWords(const QString &key, bool up) const;
    /** Show or fold the quiet rows of a group (Running now) or the finished services */
    Q_INVOKABLE void toggleFold(const QString &group);
    /** The side panel: everything about a row (Running now's key, or a service's "svc:"/"usvc:" key) */
    Q_INVOKABLE QVariantMap details(const QString &key) const;
    Q_INVOKABLE QVariantMap row(const QString &key) const;
    /** End every process of a row; force kills what ignores the polite ask. "" or why not. */
    Q_INVOKABLE QString endTask(const QString &key, bool force);
    /** restart, stop, try (again after it failed), off (don't start it with the computer), on */
    Q_INVOKABLE void serviceAction(const QString &key, const QString &action);
    /** The service's messages: Console (it opens on the newest) */
    Q_INVOKABLE void showMessages(const QString &key);
    Q_INVOKABLE void openApp(const QString &id);
    Q_INVOKABLE void refreshServices();

    struct Sample;     // one reading, made on the worker
    struct Request;    // what the worker is to read this time
    struct Services;   // systemd's services, read on the worker
    struct Live;       // one row of Running now, worked out

  signals:
    void updated();
    void servicesChanged();
    void pausedChanged();
    void viewChanged();
    void selectedChanged();
    void actionChanged();
    /** A service's Restart, Stop… is done (ok) or isn't (message says why) */
    void actionDone(const QString &message, bool ok);

  private:
    void tick();
    void apply(const Sample &s);
    void applyServices(const Services &s);
    void rebuildView();
    void rebuildServices();
    void rebuildSince();
    void save();
    QVariantMap serviceDetails(const QString &key) const;
    QString unitWhat(const QString &unit, bool user) const;
    void callSystemd(bool user, const QString &method, const QVariantList &args, const std::function<void(bool, QString)> &done);

    zirah::RowsModel *m_rowsModel, *m_servicesModel, *m_sinceModel;
    QSettings *m_settings = nullptr;
    QString m_filter, m_sortBy = QStringLiteral("busy"), m_selected, m_footer;
    bool m_sortUp = false, m_grouped = true;
    QString m_serviceFilter, m_serviceSort = QStringLiteral("look"), m_servicesFooter;
    bool m_serviceSortUp = false, m_serviceGrouped = true;
    QString m_sinceMode = QStringLiteral("start"), m_sinceSort = QStringLiteral("share");
    bool m_sinceSortUp = false, m_sinceGrouped = false;
    QSet<QString> m_unfolded;
    QString m_view = QStringLiteral("running");

    QTimer m_timer, m_servicesTimer;
    bool m_busy = false, m_paused = false, m_held = false, m_servicesBusy = false;
    int m_tick = 0, m_actions = 0, m_cores = 1;
    // the last reading, for rates
    QHash<int, quint64> m_lastProcTicks;
    QHash<QString, qint64> m_lastUsage;         // cgroup path → usage_usec
    QHash<QString, tmd::DrmClient> m_lastDrm;    // DRM client → its engines' time
    QHash<int, QStringList> m_drmFds;           // pid → its /proc/<pid>/fdinfo/<n> of DRM files
    quint64 m_lastTotalTicks = 0, m_lastIdleTicks = 0, m_lastNetIn = 0, m_lastNetOut = 0;
    qint64 m_lastAt = 0;                        // ms, monotonic
    QHash<QString, tmd::NetApp> m_net;           // the security service's last answer
    bool m_netOk = false;
    tmd::Battery m_bat;
    bool m_plugged = false;
    QHash<QString, QString> m_boxNames;
    tmd::Unplugged m_unplugged;
    QString m_bootId;
    qint64 m_bootTime = 0;                      // seconds since 1970
    QString m_cpuModel;

    QHash<QString, QList<double>> m_history;    // a resource → its last 150 readings (5 minutes)
    QHash<QString, QList<double>> m_rowCpu, m_rowMem;   // a row → its last 150
    QList<Live> *m_live;                        // Running now's rows, worked out
    QHash<QString, int> m_liveIndex;
    QVariantList m_cards, m_resources, m_memoryParts, m_swapParts, m_topMemory;
    QVariantMap m_battery, m_sinceFacts;
    int m_processCount = 0;
    double m_systemNetRate = 0;
    qint64 m_systemNetToday = 0;

    // systemd's services
    QList<QVariantMap> m_unitList;              // as read: unit, user, active, sub, …
    QHash<QString, QVariantMap> m_unitInfo;     // "unit" or "user:unit" → the same
    int m_failedCount = 0;
};
