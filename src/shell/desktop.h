#pragma once
// The icons on the desktop: Home and the Trash, the drives that are plugged in
// (mounted), then what's in ~/Desktop, each shown or not as Control Panel ›
// Desktop & Dock says. Lists and watches the folder; opening goes through
// ShellController. A workflow's icon (Zirah Workflows' "Dropped on its icon")
// shows its name, takes dropped files and opens in Zirah Workflows; its
// file's Exec= is never run (only the checked id goes to zirah-workflows).
// Trying Zirah from the install stick (the guest), Install Zirah waits
// there first of all.
#include <QAbstractListModel>
#include <QFileSystemWatcher>
#include <QQmlEngine>
#include <QTimer>
#include <QUrl>

class DesktopModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(int count READ count NOTIFY countChanged)
    Q_PROPERTY(QString folder READ folder CONSTANT)
    Q_PROPERTY(bool showHome MEMBER m_showHome WRITE setShowHome NOTIFY shownChanged)
    Q_PROPERTY(bool showTrash MEMBER m_showTrash WRITE setShowTrash NOTIFY shownChanged)
    Q_PROPERTY(bool showDrives MEMBER m_showDrives WRITE setShowDrives NOTIFY shownChanged)
    Q_PROPERTY(bool showFiles MEMBER m_showFiles WRITE setShowFiles NOTIFY shownChanged)
    // Try Zirah's guest, on the install stick (zirah-welcome-helper guest)
    Q_PROPERTY(bool trying READ trying CONSTANT)
    // "disc" or "ventoy" when Zirah started from a DVD or Ventoy, else "" (src/common/onstick.h)
    Q_PROPERTY(QString medium READ medium CONSTANT)

  public:
    enum Roles { NameRole = Qt::UserRole + 1, PathRole, KindRole, SpecialRole, WorkflowRole, TakesRole };
    struct Entry
    {
        QString name, path, kind, special;   // special: "home", "trash", "drive", "install" (Try Zirah) or ""
        QString device;                       // a drive's block device (/dev/sdb1)
        // A workflow's icon (zirah-workflow-<id>.desktop, written by Zirah
        // Workflows): its checked id and what it takes (pictures, pdf, text, files)
        QString workflow, takes;
        bool operator==(const Entry &o) const { return name == o.name && path == o.path && kind == o.kind && special == o.special && device == o.device && workflow == o.workflow && takes == o.takes; }
    };

    explicit DesktopModel(QObject *parent = nullptr);
    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return m_entries.size(); }
    QString folder() const;
    bool trying() const;
    QString medium() const;

    Q_INVOKABLE void refresh();
    Q_INVOKABLE int indexOfPath(const QString &path) const;
    /** Home, the Trash or a drive: not a file that can be renamed or thrown away */
    Q_INVOKABLE bool isSpecial(const QString &path) const;
    /** Unmount a drive and power it off, so it can be pulled out. Returns why not, or "". */
    Q_INVOKABLE QString eject(const QString &path);
    void setShowHome(bool on) { if (m_showHome != on) { m_showHome = on; emit shownChanged(); refresh(); } }
    void setShowTrash(bool on) { if (m_showTrash != on) { m_showTrash = on; emit shownChanged(); refresh(); } }
    void setShowDrives(bool on) { if (m_showDrives != on) { m_showDrives = on; emit shownChanged(); refresh(); } }
    void setShowFiles(bool on) { if (m_showFiles != on) { m_showFiles = on; emit shownChanged(); refresh(); } }
    /** Open an icon: a folder in Files, a file in its app, a workflow in Zirah
     *  Workflows. Returns why not, or "". */
    Q_INVOKABLE QString open(const QString &path) const;
    /** A workflow's icon (never renamed here: its file name carries its id) */
    Q_INVOKABLE bool isWorkflow(const QString &path) const;
    /** Files dragged over the desktop, sorted the way workflows take them:
     *  { pictures, pdf, text, files } of absolute paths; folders and anything
     *  that isn't a local file are left out. */
    Q_INVOKABLE QVariantMap sortDropped(const QList<QUrl> &urls) const;
    /** Run the workflow behind an icon on the files dropped on it (only those
     *  it takes). Returns why not, or "". */
    Q_INVOKABLE QString runWorkflow(const QString &path, const QStringList &files) const;
    Q_INVOKABLE QString moveToTrash(const QStringList &paths);
    /** Make "New Folder" (or "New Folder 2"...) on the desktop; returns its path. */
    Q_INVOKABLE QString newFolder();
    Q_INVOKABLE QString rename(const QString &path, const QString &newName);

  signals:
    void countChanged();
    void shownChanged();

  private:
    void watch();
    QList<Entry> m_entries;
    QFileSystemWatcher m_watcher;
    QTimer m_refresh;
    QTimer m_drivePoll;                    // only if /proc/self/mounts can't be watched
    int m_mountsFd = -1;
    class QSocketNotifier *m_mounts = nullptr;
    bool m_showHome = true, m_showTrash = true, m_showDrives = false, m_showFiles = true;
};
