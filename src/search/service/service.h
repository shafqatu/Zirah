#pragma once
// zirah-search's face on the session bus: org.zirah.Search at
// /org/zirah/Search. The launcher asks it while you type, Control Panel ›
// Search reads and changes its settings. Answers are JSON strings.
//
//   Query(s text, s options) → s      files by name, inside files, a sum, a
//                                     spelling suggestion, what wasn't searched
//   Preview(s path, s text) → s       a file's words around the first match
//   Recent() → s                      recent files, apps and settings, today's line
//   Status() → s                      counts, state, the work chart, drives
//   Settings() → s / SetSetting(s key, s json value) → s ("" or why not)
//   Pause(i minutes), Rebuild(), ClearRecent()
//   NoteUsed(s kind, s key, s title, s detail)   an app, setting or file opened from the box
//   Hold(b on)                        the shell: a full-screen app or a call (camera or
//                                     microphone in use) started or ended; a hold
//                                     lapses after 10 minutes unless the shell renews it
//   Changed()                         (signal) the status changed
//
// Search by meaning (src/meaning; off until the person turns it on in Control
// Panel › Search). These answer later, when the model has:
//   Meaning(s text, s options) → s    files and pictures that mean the same,
//                                     without the ones Query finds by the words
//   MeaningPreview(s path, s text, s options) → s   why this one was found
//   Similar(s path, s words, s options) → s         files or pictures like this one
//   Read(s path, s question, i letters) → s         its words about a question, for
//                                     the professor, when the person let him read it
//   Topic(s id, b album, i limit) → s, Albums() → s  its groups, Pictures' albums
//   Warm()                            the box opened: the model is read in
//   ReadNow()                         "Read everything now"
//   Forget(as paths) → s              everything kept about files and folders that
//                                     left goes (travel mode; src/meaning/CONTRACT.md)
#include "crawler.h"
#include "index.h"
#include "meaning.h"
#include "reader.h"
#include "settings.h"
#include "sums.h"

#include <QDBusContext>
#include <QFileSystemWatcher>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

#include <functional>

class Service : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Search")
  public:
    explicit Service(const QString &indexPath, QObject *parent = nullptr);
    bool ready() const { return m_index.isOpen(); }
    /** Tests: walk and read everything now, without waiting for idle time */
    void indexNow();
    zirah::meaning::Meaning *meaning() { return m_meaning; }
    QJsonObject shownInside(QJsonObject answer) const;

  public slots:
    QString Query(const QString &text, const QString &options);
    QString Preview(const QString &path, const QString &text);
    QString Recent();
    QString Status();
    QString Settings();
    QString SetSetting(const QString &key, const QString &jsonValue);
    void Pause(int minutes);
    void Rebuild();
    void ClearRecent();
    void NoteUsed(const QString &kind, const QString &key, const QString &title, const QString &detail);
    void Hold(bool on);
    QString Meaning(const QString &text, const QString &options);
    QString MeaningPreview(const QString &path, const QString &text, const QString &options);
    QString Similar(const QString &path, const QString &words, const QString &options);
    QString Read(const QString &path, const QString &question, int letters);
    QString Topic(const QString &id, bool album, int limit);
    QString Albums();
    void Warm();
    void ReadNow();
    QString Forget(const QStringList &paths);

  signals:
    void Changed();

  private:
    ::Query parse(const QString &text, const QJsonObject &options) const;
    QString pauseReason();
    void pump();
    void readDone(qint64 id, const QJsonObject &result);
    void tick();
    void changedSoon();
    void scanDrives();
    QJsonArray lockedAndShared();
    QJsonArray searchDrives(const ::Query &q, int limit) const;
    QJsonArray recentFiles(int limit, qint64 since);
    void startMeaning();
    /** Answers the call that's being served, later: the returned function sends it */
    std::function<void(const QJsonObject &)> later();
    void readOne();
    // Cloud drives (src/clouds): the folders kept on this computer, as plain
    // files under ~/.local/share/zirah/clouds, listed in
    // ~/.local/state/zirah/clouds/kept.json; read there, shown at their place
    // in ~/Clouds. Online-only files are never touched (crawler.h).
    struct Kept
    {
        QString local, shown;
    };
    void readKept();
    QJsonArray asShown(const QJsonArray &files) const;
    QString toLocal(const QString &path) const;
    QList<Kept> m_kept;
    QFileSystemWatcher m_keptWatch;

    QString m_indexPath;
    ::Settings m_settings;
    Index m_index;
    Crawler *m_crawler = nullptr;
    ReaderClient m_reader;
    zirah::meaning::BusEmbedder *m_embedder = nullptr;
    zirah::meaning::Meaning *m_meaning = nullptr;
    // "Find similar" for something the index doesn't know yet: read by a reader of its own
    struct One
    {
        QString path, kind;
        std::function<void(const QJsonObject &)> then;
    };
    QList<One> m_ones;
    ReaderClient *m_oneReader = nullptr;
    QTimer m_cleanTimer;               // what was deleted leaves the write-ahead log too
    Sums m_sums;
    QTimer m_pumpTimer, m_tick, m_changedTimer;
    QList<Index::Pending> m_queue;
    int m_readThisMinute = 0;
    qint64 m_lastCpuMs = -1;
    QString m_lastReason;
    bool m_onBattery = false;
    qint64 m_holdUntil = 0;   // a full-screen app or a call (the shell says so)
    double m_batteryPercent = 100;
    struct DriveEntry
    {
        QString name, path;
        bool dir;
    };
    struct Drive
    {
        QString label, mount, fs;
        QList<DriveEntry> entries;
    };
    QHash<QString, Drive> m_drives;   // mount point → names, in memory only
    QJsonArray m_notSearched;          // locked drives, network and online folders (lockedAndShared)
    QJsonObject m_countsCache;
    qint64 m_countsAt = 0;
};
