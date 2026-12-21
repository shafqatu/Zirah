#pragma once
// The music library: ~/Music (and any folder added) in SQLite at
// ~/.local/share/zirah/audio/library.sqlite.
//
//   songs       one row per file: tags, sound, cover key, ReplayGain, when added
//   albums      title + album artist (the album artist, else the artist)
//   artists     the album artists
//   plays       play counts and when last played, by path (only here, never in the files)
//   loved       loved songs, by path
//   playlists   ~/Music/Playlists/*.m3u8 (and .m3u, .pls) as last read
//   songs_fts   FTS5 over title, artist, album and genre
// "Recently added" is songs.added. ~/Music/Recordings (Zirah Recorder's)
// is kept as recordings: listed only under "Recordings", never among songs,
// albums or artists.
//
// Updates: everything is read on the first start; after that a quick rescan
// compares each file's mtime and size, and while the app runs the folders
// are watched (inotify) and changed folders read again. Files that have gone
// are taken out. All reading of tags and pictures happens in the sealed
// scanner (ScanClient); this writes the database and the picture cache.
#include "song.h"

#include <QFileSystemWatcher>
#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QSet>
#include <QTimer>
#include <QVariantList>

struct sqlite3;
struct sqlite3_stmt;

namespace Audio
{
class ScanClient;

// A prepared statement, bound by position (1…) and stepped
class SqlQuery
{
  public:
    SqlQuery(sqlite3 *db, const QString &sql);
    ~SqlQuery();
    SqlQuery(const SqlQuery &) = delete;
    SqlQuery &operator=(const SqlQuery &) = delete;
    bool ok() const { return m_stmt != nullptr; }
    SqlQuery &bind(int index, const QVariant &value);
    SqlQuery &bindAll(const QVariantList &values);   // from 1
    bool next();                                      // a row is ready
    bool exec();                                      // runs to the end; false on error
    void reset();
    qint64 i64(int col) const;
    double dbl(int col) const;                        // NaN when null
    QString text(int col) const;
    bool isNull(int col) const;

  private:
    sqlite3 *m_db;
    sqlite3_stmt *m_stmt = nullptr;
};

class Library : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Library)
    QML_UNCREATABLE("Use AudioApp.library")
    Q_PROPERTY(QStringList folders READ folders NOTIFY foldersChanged)
    Q_PROPERTY(bool scanning READ scanning NOTIFY scanningChanged)
    Q_PROPERTY(int scanDone READ scanDone NOTIFY progressChanged)
    Q_PROPERTY(int scanTotal READ scanTotal NOTIFY progressChanged)
    Q_PROPERTY(int songCount READ songCount NOTIFY countsChanged)
    Q_PROPERTY(int albumCount READ albumCount NOTIFY countsChanged)
    Q_PROPERTY(int artistCount READ artistCount NOTIFY countsChanged)
    Q_PROPERTY(int recordingCount READ recordingCount NOTIFY countsChanged)
    Q_PROPERTY(int recentCount READ recentCount NOTIFY countsChanged)          // added in the last 30 days
    Q_PROPERTY(int lovedCount READ lovedCount NOTIFY countsChanged)
    Q_PROPERTY(QString sizeText READ sizeText NOTIFY countsChanged)            // "38 GB": the songs' files together
    Q_PROPERTY(int revision READ revision NOTIFY changed)           // goes up whenever rows change
    Q_PROPERTY(QString musicFolder READ musicFolder CONSTANT)
    Q_PROPERTY(QString recordingsFolder READ recordingsFolder CONSTANT)
    Q_PROPERTY(QString playlistsFolder READ playlistsFolder CONSTANT)
    Q_PROPERTY(QVariantList playlists READ playlists NOTIFY playlistsChanged)   // [{playlist, name, count, length, lengthText, artUrl}]
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

  public:
    explicit Library(QObject *parent = nullptr);
    ~Library() override;
    /** The library the models read (the app's) */
    static Library *current();

    /** Opens (making if needed) the database; "" = the usual place */
    bool open(const QString &file = QString());
    sqlite3 *db() const { return m_db; }
    QString error() const { return m_error; }

    static QString defaultMusicFolder();     // ~/Music (XDG_MUSIC_DIR)
    QString musicFolder() const { return defaultMusicFolder(); }
    QString recordingsFolder() const { return defaultMusicFolder() + QStringLiteral("/Recordings"); }
    QString playlistsFolder() const { return defaultMusicFolder() + QStringLiteral("/Playlists"); }

    // ---- folders ----
    QStringList folders() const { return m_folders; }
    /** From the settings; no scan */
    void setFolders(const QStringList &folders);
    Q_INVOKABLE bool addFolder(const QString &path);
    Q_INVOKABLE void removeFolder(const QString &path);
    /** Inside one of the library's folders? (the file needn't be read yet) */
    Q_INVOKABLE bool inLibrary(const QString &path) const;
    Q_INVOKABLE bool isRecording(const QString &path) const;
    /** A file from elsewhere, copied into ~/Music/<album artist>/<album>/ and read: its new path, or "" */
    Q_INVOKABLE QString addToLibrary(const QString &path, const QVariantMap &info = QVariantMap());

    // ---- scanning ----
    /** Everything the first time, a quick rescan after; then watching */
    void start();
    Q_INVOKABLE void rescan();
    Q_INVOKABLE void fullRescan();
    /** Read these files again (their tags were just written) */
    void rescanFiles(const QStringList &paths);
    bool scanning() const { return m_scanning; }
    int scanDone() const { return m_scanDone; }
    int scanTotal() const { return m_scanTotal; }
    /** For the self-test: handles events until no scan runs or waits */
    bool waitForScans(int timeoutMs);

    // ---- reading ----
    /** Songs matching `where` (SQL over the columns of songs s, plays p, loved l), in `order` */
    QList<Song> query(const QString &where, const QVariantList &binds, const QString &order, int limit = 0) const;
    /** One song with its lyrics and comment; id 0 when it isn't in the library */
    Song song(const QString &path) const;
    bool contains(const QString &path) const;
    Q_INVOKABLE QVariantMap songInfo(const QString &path) const;
    Q_INVOKABLE QString lyricsOf(const QString &path) const;
    /** {albumId, title, artist, artistId, year, genre, artUrl, artUrlLarge, songs, length, lengthText,
     *   quality ("FLAC · 24-bit · 96 kHz"), badge (Hi-Res, Lossless, DSD), albumGain (dB, when measured)} */
    Q_INVOKABLE QVariantMap albumInfo(qint64 id) const;
    /** {artistId, name, albums, songs, artUrl, artUrlLarge} */
    Q_INVOKABLE QVariantMap artistInfo(qint64 id) const;
    Q_INVOKABLE QStringList albumPaths(qint64 id) const;     // disc and track order
    Q_INVOKABLE QStringList artistPaths(qint64 id) const;    // album by album
    /** Quick results as one types: {songs: [song…], albums: [album…], artists: [artist…]} */
    Q_INVOKABLE QVariantMap search(const QString &text, int limit = 8) const;
    /** FTS5's query for what was typed: each word a prefix ("" when nothing to look for) */
    static QString ftsQuery(const QString &text, const QString &columns = QString());

    int songCount() const { return m_counts[0]; }
    int albumCount() const { return m_counts[1]; }
    int artistCount() const { return m_counts[2]; }
    int recordingCount() const { return m_counts[3]; }
    int recentCount() const { return m_counts[4]; }
    int lovedCount() const { return m_counts[5]; }
    QString sizeText() const;
    /** "Recently added": since this many seconds ago */
    static qint64 recentSince();
    int revision() const { return m_revision; }

    // ---- loved and played ----
    Q_INVOKABLE void setLoved(const QString &path, bool on);
    Q_INVOKABLE bool isLoved(const QString &path) const;
    void countPlay(const QString &path);

    // ---- playlists (identified by their file) ----
    QVariantList playlists() const { return m_playlists; }
    /** Makes ~/Music/Playlists/<name>.m3u8; its path, or "" */
    Q_INVOKABLE QString createPlaylist(const QString &name, const QStringList &paths = QStringList());
    /** Its new path, or "" */
    Q_INVOKABLE QString renamePlaylist(const QString &playlist, const QString &name);
    Q_INVOKABLE bool addToPlaylist(const QString &playlist, const QStringList &paths);
    Q_INVOKABLE bool movePlaylistItem(const QString &playlist, int from, int to);
    Q_INVOKABLE bool removeFromPlaylist(const QString &playlist, int index);
    Q_INVOKABLE bool deletePlaylist(const QString &playlist);
    Q_INVOKABLE QStringList playlistPaths(const QString &playlist) const;
    Q_INVOKABLE void refreshPlaylists();

    // ---- --screenshot: rows as the design shows them (files that aren't there) ----
    void addDemoSong(const Song &s, qint64 added, qint64 size);
    void finishDemo();

  signals:
    void changed();
    void countsChanged();
    void foldersChanged();
    void scanningChanged();
    void progressChanged();
    void playlistsChanged();
    void errorChanged();
    void scanFinished();
    /** Plays or loved changed for this song */
    void statsChanged(const QString &path);
    /** These songs were read again */
    void songsUpdated(const QStringList &paths);

  private:
    struct Job
    {
        QStringList places;   // folders, walked
        QStringList files;    // single files, always read again
        bool full = false;    // read every file again
    };
    struct Walked
    {
        QHash<QString, QPair<qint64, qint64>> files;   // path → (mtime, size)
        QStringList dirs;
    };
    static Walked walk(const QStringList &places, const QStringList &files, const QString &playlists);

    bool exec(const QString &sql);
    bool migrate();
    void queueJob(const Job &job);
    void runNext();
    void compare(const Job &job, const Walked &walked);
    void onResult(const QJsonObject &line);
    void flush();
    void finishScan();
    void store(const Song &s, qint64 mtime, qint64 size, qint64 added);
    qint64 artistId(const QString &name);
    qint64 albumId(const QString &title, qint64 artist);
    void tidy();
    void countAll();
    void bump();
    void watch(const QStringList &dirs, bool replace);
    QString writablePlaylist(const QString &playlist, QStringList *paths) const;
    bool savePlaylist(const QString &file, const QStringList &paths);
    void setError(const QString &text);

    sqlite3 *m_db = nullptr;
    QString m_error;
    QStringList m_folders;
    bool m_scanning = false;
    int m_scanDone = 0, m_scanTotal = 0;
    int m_counts[6] = {0, 0, 0, 0, 0, 0};
    qint64 m_bytes = 0;
    bool m_firstScan = false;   // the very first: songs count as added when their files were made
    int m_revision = 0;
    QList<Job> m_jobs;
    Job m_running;
    QHash<QString, QPair<qint64, qint64>> m_stat;      // the running job's files: path → (mtime, size)
    QList<QJsonObject> m_results;                      // read, not stored yet
    QStringList m_updated;                             // explicit files read again in this job
    QHash<QString, qint64> m_artistIds;
    QHash<QString, qint64> m_albumIds;
    ScanClient *m_scanner = nullptr;
    QTimer m_flush, m_notify, m_dirtyTimer, m_playlistTimer;
    QSet<QString> m_dirty;
    QFileSystemWatcher m_watcher;
    QVariantList m_playlists;
};
}
