#pragma once
// Control Panel › Search (canvas board SearchSettings): asks each person's
// search service (zirah-search, org.zirah.Search on the session bus) how
// its index is and changes its settings through it (~/.config/zirah/search.json
// is the service's own; this page never writes it). Every call is
// asynchronous; the service's Changed signal brings a fresh status.
//
//   status     the service's Status(): {on, state, reason, files, read, waiting,
//              groups, folders, work, cpuPercent, memoryMB, indexBytes,
//              lastChange, drives, notSearched, settings…}
//   sample     the page's own little search box (Query(), limit 3)
//   tree       the home folder's folders, one level down where it matters,
//              each with how search treats it: searched, names, yours, always
//   disk       this computer's disk: {encrypted, sizeGB}
//   boxes      Lockers' boxes whose apps search finds: [{name, letter, hue, apps}]
//   appCount   the apps the box can find (the applications folders' shown ones)
#include <QDBusPendingCallWatcher>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class SearchCenter : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(SearchCenter)
    QML_SINGLETON
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(QVariantMap status READ status NOTIFY changed)
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY changed)
    Q_PROPERTY(QVariantMap sample READ sample NOTIFY sampleChanged)
    Q_PROPERTY(QVariantList tree READ tree NOTIFY changed)
    Q_PROPERTY(QVariantMap disk READ disk CONSTANT)
    Q_PROPERTY(QVariantList boxes READ boxes NOTIFY changed)
    Q_PROPERTY(int appCount READ appCount NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // The page is open: the status is asked again every 20 s, the apps every 2 min
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)

  public:
    explicit SearchCenter(QObject *parent = nullptr);
    bool available() const { return m_available; }
    QVariantMap status() const { return m_status; }
    QVariantMap settings() const { return m_status.value(QStringLiteral("settings")).toMap(); }
    QVariantMap sample() const { return m_sample; }
    QVariantList tree() const { return m_tree; }
    QVariantMap disk() const;
    QVariantList boxes() const { return m_boxes; }
    int appCount() const { return m_appCount; }
    QString error() const { return m_error; }
    bool watching() const { return m_tick.isActive(); }
    void setWatching(bool on);

    Q_INVOKABLE void refresh();
    /** One setting ("find.inside", "kinds.ocr", "recentDays", "battery", …); the value as JSON would have it */
    Q_INVOKABLE void set(const QString &key, const QVariant &value);
    Q_INVOKABLE void pause(int minutes);
    Q_INVOKABLE void rebuild();
    Q_INVOKABLE void clearRecent();
    Q_INVOKABLE void trySearch(const QString &text);
    /** Left out: add or take back a folder ("~/Downloads/ISOs" or a full path) */
    Q_INVOKABLE void leaveOut(const QString &folder);
    Q_INVOKABLE void takeBack(const QString &folder);
    /** Folders to pick for "Add a folder…": the home folder's, two levels down */
    Q_INVOKABLE QVariantList folderChoices(bool all = false) const;   // all: also those left out of search already

  signals:
    void changed();
    void sampleChanged();
    void watchingChanged();

  private slots:
    void onChanged();

  private:
    void call(const QString &method, const QVariantList &args, const std::function<void(const QString &)> &then);
    void buildTree();
    void readBoxes();
    bool m_available = false;
    QVariantMap m_status, m_sample;
    QVariantList m_tree, m_boxes;
    int m_appCount = 0;
    QString m_error;
    quint64 m_sampleSerial = 0;
    QTimer m_tick, m_appsTick;
    bool m_appsStale = false;   // not looked at since the page was last open
};
