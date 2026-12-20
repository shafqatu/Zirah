#pragma once
// The contents of one folder for the Files window: names, kinds, sizes,
// dates, a short description per item, sorting, history, searching and live
// updates.
//
// Two places aren't plain folders:
//   "recent:"        the files opened lately, newest first, each with where
//                    it is
//   "applications:"  the installed apps (a view, not a real folder: nothing
//                    in it can be moved or broken), each with its icon
//   software packages anywhere show the app inside them (its own name and
//                    icon, read in the background by ferrix::PackageInfo),
//                    never the file's name or format
//
// Searching (filter) lists the folder's own matches at once, then looks
// through its subfolders in the background and adds what it finds there
// (each with where it is), nearest folders first, up to a few hundred.
#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QHash>
#include <QQmlEngine>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <atomic>
#include <memory>

class QFileInfo;

class FolderModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
    Q_PROPERTY(QString title READ title NOTIFY pathChanged)
    Q_PROPERTY(bool isTrash READ isTrash NOTIFY pathChanged)
    Q_PROPERTY(bool isApps READ isApps NOTIFY pathChanged)
    Q_PROPERTY(bool isRecent READ isRecent NOTIFY pathChanged)
    Q_PROPERTY(bool isNetwork READ isNetwork NOTIFY pathChanged)
    Q_PROPERTY(bool canGoBack READ canGoBack NOTIFY pathChanged)
    Q_PROPERTY(bool canGoForward READ canGoForward NOTIFY pathChanged)
    Q_PROPERTY(bool canGoUp READ canGoUp NOTIFY pathChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    Q_PROPERTY(QString filter READ filter WRITE setFilter NOTIFY filterChanged)
    Q_PROPERTY(QString sortKey READ sortKey WRITE setSortKey NOTIFY sortChanged)            // name, size, kind, modified
    Q_PROPERTY(bool sortDescending READ sortDescending WRITE setSortDescending NOTIFY sortChanged)
    Q_PROPERTY(bool searching READ searching NOTIFY searchingChanged)                     // looking through subfolders
    Q_PROPERTY(int count READ count NOTIFY contentsChanged)
    Q_PROPERTY(int folderCount READ folderCount NOTIFY contentsChanged)
    Q_PROPERTY(int webCount READ webCount NOTIFY contentsChanged)   // how many came from the internet
    Q_PROPERTY(QString statusText READ statusText NOTIFY contentsChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    // A server can take its time, and takes more of it while something is
    // copied there: with this on, its folders are read in the background,
    // and what's there comes when it comes (contentsChanged)
    Q_PROPERTY(bool unhurried MEMBER m_unhurried NOTIFY unhurriedChanged)
    Q_PROPERTY(bool reading READ reading NOTIFY readingChanged)     // opened, and not known yet what's there
    Q_PROPERTY(QString freeText READ freeText NOTIFY freeChanged)   // room left, as read with a server's folder

  public:
    enum Roles {
        NameRole = Qt::UserRole + 1, PathRole, IsDirRole, KindRole, SubRole, HiddenRole, IconRole, AppIdRole, BadgeRole, FadedRole,
        SizeRole, ModifiedRole, KindLabelRole, SizeTextRole, ModifiedTextRole, ThumbRole, WhereRole, MimeRole, TagsRole,
        CloudRole, WebRole
    };
    struct Item
    {
        QString name, path, kind, sub;
        QString icon;      // a picture for the item (an app's icon), or "" for the kind's drawing
        QString appId;     // apps in Applications
        QString kindLabel; // "PNG image", "Folder", "Software package"
        QString mime;
        QString where;     // a search result in a subfolder: where it is ("Documents/Work"), else ""
        QStringList tags;  // colour tags (user.xdg.tags): red, orange, yellow, green, blue, purple, gray
        qint64 size = -1;  // bytes; a folder's item count (sorting), -1 when unknown
        qint64 modified = 0;   // ms since the epoch
        bool isDir = false, hidden = false;
        bool badge = false;   // a software package: the app's icon with a box badge
        bool faded = false;   // a software package already installed (no longer needed)
        bool thumb = false;   // a picture (or PDF) Files can draw a preview of
        bool web = false;     // came from the internet (its marks say so, origin.h): a globe on its icon
        // In a cloud drive (~/Clouds, src/clouds): kept | here | online | uploading | fetching | needs; "" elsewhere
        QString cloud;
        bool operator==(const Item &o) const
        {
            return name == o.name && path == o.path && kind == o.kind && sub == o.sub && isDir == o.isDir && hidden == o.hidden
                && icon == o.icon && appId == o.appId && badge == o.badge && faded == o.faded && size == o.size
                && modified == o.modified && kindLabel == o.kindLabel && where == o.where && thumb == o.thumb && tags == o.tags
                && cloud == o.cloud && web == o.web;
        }
    };
    static constexpr const char *kAppsPath = "applications:";
    static constexpr const char *kRecentPath = "recent:";   // the files opened lately (recent.h), newest first
    static constexpr const char *kNetworkPath = "network:";   // other computers' shared folders (NetworkView.qml; no items here)

    explicit FolderModel(QObject *parent = nullptr);
    ~FolderModel() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    const QList<Item> &items() const { return m_items; }
    QString path() const { return m_path; }
    void setPath(const QString &path);
    QString title() const;
    bool isTrash() const;
    bool isApps() const { return m_path == QLatin1String(kAppsPath); }
    bool isRecent() const { return m_path == QLatin1String(kRecentPath); }
    bool isNetwork() const { return m_path == QLatin1String(kNetworkPath); }
    bool canGoBack() const { return !m_back.isEmpty(); }
    bool canGoForward() const { return !m_forward.isEmpty(); }
    bool canGoUp() const;
    bool showHidden() const { return m_showHidden; }
    void setShowHidden(bool show);
    QString filter() const { return m_filter; }
    void setFilter(const QString &filter);
    QString sortKey() const { return m_sortKey; }
    void setSortKey(const QString &key);
    bool sortDescending() const { return m_sortDescending; }
    void setSortDescending(bool descending);
    bool searching() const { return m_searching; }
    bool reading() const { return m_fresh; }
    QString freeText() const { return m_freeText; }
    int count() const { return m_items.size(); }
    int folderCount() const;
    int webCount() const;
    QString statusText() const;
    QString error() const { return m_error; }

    Q_INVOKABLE void back();
    Q_INVOKABLE void forward();
    Q_INVOKABLE void up();
    Q_INVOKABLE void refresh();
    /** The same, in the background if it's on a server */
    Q_INVOKABLE void refreshSoon();
    /** A tab's place and its history, to come back to: { path, back, forward } */
    Q_INVOKABLE QVariantMap saveState() const;
    Q_INVOKABLE void restoreState(const QVariantMap &state);
    Q_INVOKABLE int indexOfName(const QString &name) const;
    Q_INVOKABLE int indexOfPath(const QString &path) const;
    Q_INVOKABLE QString pathAt(int row) const;
    Q_INVOKABLE bool isDirAt(int row) const;
    Q_INVOKABLE QString appIdAt(int row) const;
    Q_INVOKABLE QString nameAt(int row) const;
    /** All the roles of one row, for the details pane: { name, path, kind, kindLabel, … }. */
    Q_INVOKABLE QVariantMap itemAt(int row) const;
    /** Where a file came from (its marks, origin.h), for the status line, or "". */
    Q_INVOKABLE QString originOf(const QString &path) const;
    /** What a selection adds up to: { bytes, files, folders }. */
    Q_INVOKABLE QVariantMap measure(const QStringList &paths) const;
    /** The first row (from @from, wrapping) whose name starts with @prefix, or -1: type to select. */
    Q_INVOKABLE int find(const QString &prefix, int from = 0) const;

    static QString trashFilesPath();
    /** "1.4 MB", "971 kB", "12 bytes": sizes as people read them (SI units, as GNOME and macOS do). */
    static QString sizeText(qint64 bytes);
    /** "Today 14:21", "Yesterday 09:02", "12 Nov 09:14", "21 Aug 2025". */
    static QString whenText(const class QDateTime &when);
    /** How to draw it without reading it: { kind, thumb }, for ItemIcon. */
    static QVariantMap lookOf(const QString &path, bool folder, qint64 size);

  signals:
    void pathChanged();
    void showHiddenChanged();
    void filterChanged();
    void sortChanged();
    void searchingChanged();
    void contentsChanged();
    void errorChanged();
    void unhurriedChanged();
    void readingChanged();
    void freeChanged();

  private:
    /** How a folder is read; without a model, in the background: packages are looked into after */
    struct View { bool showHidden, inCloud, trash; FolderModel *model; };
    struct Listing { QList<Item> items; QString freeText; };
    static Item describe(const QFileInfo &info, int &dirsCounted, const View &view);
    static QList<Item> list(const QString &path, const QString &filter, const View &view);
    void update();                              // as the window asked for it
    void show(QList<Item> items);               // what's in the folder, as it was read
    void readAway();
    void setFresh(bool fresh);
    bool go(const QString &path, bool record);
    void setError(const QString &error);
    Item describe(const QFileInfo &info, int &dirsCounted);
    QList<Item> installedApps() const;
    void describePackage(Item &it, const QString &path);
    void watchApps();
    void sortItems(QList<Item> &items) const;
    void resort();
    void setItems(const QList<Item> &items);
    void startDeepSearch();
    void stopDeepSearch();
    void setSearching(bool on);
    /** Cloud drives: each item's state again (uploads finished, a folder kept…). */
    void updateCloudStates();

    QString m_path;
    bool m_inCloud = false;    // the folder is in a cloud drive (~/Clouds/<drive>)
    QTimer m_cloudTimer;       // listings there are looked at again now and then (the service refreshes them)
    QStringList m_back, m_forward;
    bool m_showHidden = false;
    QString m_filter;
    QString m_sortKey = "name";
    bool m_sortDescending = false;
    QString m_error;
    QList<Item> m_items;
    QList<Item> m_local, m_deep;     // a search's matches in the folder itself, and in the folders inside it
    QHash<QString, int> m_rowOf;
    QFileSystemWatcher m_watcher;
    QTimer m_refresh;
    QSet<QString> m_reading;   // packages being read in the background
    bool m_onServer = false, m_unhurried = false;
    bool m_fresh = false;      // just opened: nothing known about it yet
    int m_away = 0;            // folders on a server being read in the background
    bool m_awayAgain = false;  // ...and it changed meanwhile
    int m_awaySerial = 0;
    QString m_freeText;

    // Searching subfolders
    bool m_searching = false;
    int m_searchGeneration = 0;
    std::shared_ptr<std::atomic_bool> m_searchCancel;
    QFutureWatcher<QStringList> *m_search = nullptr;
};
