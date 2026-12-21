#pragma once
// Finding the person's files and noticing changes: a walk through the home
// folder (a little at a time, so the service keeps answering), then inotify.
// Hidden folders (.cache, .config, .ssh, .mozilla…), Zirah Passwords' and
// the keyring's files, Mail's messages, the Trash and Lockers' boxes and
// machines all live under hidden folders and are never looked at; nor are
// folders on another computer or online (cloud drives, network shares: FUSE,
// NFS, SMB, 9p), so nothing is listed or downloaded through them; so are the
// folders the person left out (Settings::leftOut). Files are put in the index
// with their name, size and time; whether their words are read is decided
// here too (names only for left-out kinds, "names only" folders, disk images
// and files too big to read).
#include "index.h"

#include <QHash>
#include <QObject>
#include <QSet>
#include <QSocketNotifier>
#include <QStringList>
#include <QTimer>

#include <sys/types.h>

class Index;
class Settings;

class Crawler : public QObject
{
    Q_OBJECT
  public:
    Crawler(Index *index, Settings *settings, QObject *parent = nullptr);
    ~Crawler() override;
    /** Walk everything again (at start, and when settings change what's read) */
    void rescan();
    bool walking() const { return !m_stack.isEmpty(); }
    void setPaused(bool on);
    /** Should files in `dir` be looked at at all? */
    bool leftOut(const QString &dir) const;
    /** Walk one folder now and wait (tests: zirah-search --index-once) */
    void walkAllNow();
    /** Folders walked besides the home folder: cloud drives' kept copies (Service::keptFolders) */
    void setExtraRoots(const QStringList &roots) { m_extraRoots = roots; }

  signals:
    void walkDone();
    void changed();

  private:
    void step();
    void walkDir(const QString &dir);
    void watch(const QString &dir);
    void onInotify();
    void flushDirty();
    int doneFor(const QString &path, qint64 size, const QString &reader) const;
    bool elsewhere(const QString &path, dev_t dev) const;
    void putFile(const QString &path, qint64 size, qint64 mtime);

    Index *m_index;
    Settings *m_settings;
    QStringList m_stack;
    QHash<QString, Index::Known> m_known;
    QSet<QString> m_seen;
    bool m_paused = false;
    int m_fd = -1;
    QSocketNotifier *m_notifier = nullptr;
    QHash<int, QString> m_watches;
    QHash<QString, int> m_watchOf;
    QSet<QString> m_dirtyFiles, m_dirtyDirs, m_gone;
    QTimer m_dirtyTimer;
    bool m_fullWalk = false;
    dev_t m_homeDev = 0;
    QStringList m_extraRoots;
};
