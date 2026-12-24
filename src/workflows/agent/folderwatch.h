#pragma once
// "Files change in a folder" done right (0.9.7): new, changed or gone files,
// only those whose names fit the patterns, in the folders inside too when
// asked, never what tools fill (.git, node_modules, __pycache__, a
// download's .part…), and only once the folder has been quiet for a while,
// so a program saving in pieces or a copy of 300 photos starts one run.
//
// The kernel says when something in the tree changed (inotify on every folder
// in it, up to 2000 a starter); the tree is then looked at again and set
// against what was there, which is kept between logins, so files that came
// while logged out start it too. Elsewhere than Linux (the tests on a Mac),
// Qt's watcher stands in.
#include <QHash>
#include <QObject>
#include <QSet>
#include <QSocketNotifier>
#include <QStringList>
#include <QTimer>

class QFileSystemWatcher;

namespace wf
{
struct FolderSpec
{
    QString key;              // who wants it: a workflow's id (several may watch one folder)
    QString dir;
    QString events;           // new | changed | both | gone
    QStringList patterns;     // "*.pdf", "report*"; none: any
    bool sub = false;         // the folders inside too
    int quietMs = 2000;       // after the last change, before it starts
    bool operator==(const FolderSpec &o) const
    {
        return key == o.key && dir == o.dir && events == o.events && patterns == o.patterns && sub == o.sub && quietMs == o.quietMs;
    }
};

class FolderWatch : public QObject
{
    Q_OBJECT
public:
    explicit FolderWatch(const QString &stateFile, QObject *parent = nullptr);
    ~FolderWatch() override;
    // The folders to watch now; what's new to the watch is taken as it is
    // (unless it was watched before, at an earlier login)
    void setSpecs(const QList<FolderSpec> &specs);
    // While a workflow's run is going its folder's changes wait; after it,
    // its own results (`own`) are taken as seen and the rest is news
    void pause(const QString &key, bool paused, const QStringList &own = {});
    // Look again now (tests; and after a run)
    void lookNow(const QString &key);
    int watchedFolders() const;

    // Whether a file's name is one tools fill, or a download not finished
    static bool skipped(const QString &name, bool isDir);

signals:
    // New or changed files (as asked), and those gone
    void changed(const QString &key, const QStringList &files, const QStringList &gone, const QString &event);

private:
    struct Seen { qint64 mtime = 0; qint64 size = 0; };
    struct Watch
    {
        FolderSpec spec;
        QHash<QString, Seen> known;   // path inside → when changed, size
        QSet<int> wds;
        QStringList dirs;
        QTimer *quiet = nullptr;
        bool paused = false;
        bool capped = false;
    };
    QHash<QString, Seen> scan(const Watch &w, QStringList *dirs, bool *capped) const;
    void look(const QString &key, bool fire);
    void watchDirs(Watch &w, const QStringList &dirs);
    void unwatch(Watch &w);
    void onEvents();
    void touched(const QString &dir);
    void save();
    QHash<QString, QHash<QString, Seen>> load() const;

    QString m_stateFile;
    QHash<QString, Watch> m_watch;
    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
    QHash<int, QString> m_wdDir;                 // inotify watch → folder
    QFileSystemWatcher *m_qt = nullptr;          // elsewhere than Linux
    QTimer m_saveLater;
};
}
