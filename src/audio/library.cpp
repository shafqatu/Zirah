#include "library.h"

#include "artcache.h"
#include "formats.h"
#include "models.h"
#include "playlistfile.h"
#include "scanclient.h"

#include <sqlite3.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QLocale>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QtConcurrent>

#include <cmath>

namespace Audio
{
namespace
{
Library *g_current = nullptr;
constexpr int kSchemaVersion = 1;
constexpr int kMaxWatched = 12000;
constexpr int kFlushEvery = 200;

const char kSchema[] = R"SQL(
CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT);
CREATE TABLE IF NOT EXISTS artists(id INTEGER PRIMARY KEY, name TEXT NOT NULL UNIQUE);
CREATE TABLE IF NOT EXISTS albums(id INTEGER PRIMARY KEY, title TEXT NOT NULL, artist_id INTEGER NOT NULL, year INTEGER, art TEXT,
                                  UNIQUE(title, artist_id));
CREATE TABLE IF NOT EXISTS songs(
    id INTEGER PRIMARY KEY, path TEXT NOT NULL UNIQUE, mtime INTEGER NOT NULL, size INTEGER NOT NULL,
    title TEXT NOT NULL, artist TEXT, album TEXT, album_artist TEXT, genre TEXT, composer TEXT, comment TEXT, lyrics TEXT,
    year INTEGER, track INTEGER, tracks INTEGER, disc INTEGER, discs INTEGER, length REAL,
    codec TEXT, bitrate INTEGER, rate INTEGER, bits INTEGER, channels INTEGER, art TEXT,
    rg_track_gain REAL, rg_track_peak REAL, rg_album_gain REAL, rg_album_peak REAL,
    album_id INTEGER, artist_id INTEGER, recording INTEGER NOT NULL DEFAULT 0, known INTEGER NOT NULL DEFAULT 1,
    added INTEGER NOT NULL);
CREATE INDEX IF NOT EXISTS songs_album ON songs(album_id);
CREATE INDEX IF NOT EXISTS songs_artist ON songs(artist_id);
CREATE INDEX IF NOT EXISTS songs_added ON songs(added);
CREATE TABLE IF NOT EXISTS plays(path TEXT PRIMARY KEY, count INTEGER NOT NULL DEFAULT 0, last INTEGER);
CREATE TABLE IF NOT EXISTS loved(path TEXT PRIMARY KEY, since INTEGER);
CREATE TABLE IF NOT EXISTS playlists(path TEXT PRIMARY KEY, name TEXT NOT NULL, mtime INTEGER, count INTEGER, length REAL, art TEXT);
CREATE VIRTUAL TABLE IF NOT EXISTS songs_fts USING fts5(title, artist, album, genre, content='', contentless_delete=1,
                                                        tokenize='unicode61 remove_diacritics 2');
CREATE TRIGGER IF NOT EXISTS songs_fts_insert AFTER INSERT ON songs BEGIN
    INSERT INTO songs_fts(rowid, title, artist, album, genre)
    VALUES (new.id, new.title, coalesce(new.artist, '') || ' ' || coalesce(new.album_artist, ''), coalesce(new.album, ''), coalesce(new.genre, ''));
END;
CREATE TRIGGER IF NOT EXISTS songs_fts_delete AFTER DELETE ON songs BEGIN
    DELETE FROM songs_fts WHERE rowid = old.id;
END;
CREATE TRIGGER IF NOT EXISTS songs_fts_update AFTER UPDATE OF title, artist, album_artist, album, genre ON songs BEGIN
    DELETE FROM songs_fts WHERE rowid = old.id;
    INSERT INTO songs_fts(rowid, title, artist, album, genre)
    VALUES (new.id, new.title, coalesce(new.artist, '') || ' ' || coalesce(new.album_artist, ''), coalesce(new.album, ''), coalesce(new.genre, ''));
END;
)SQL";

// The columns a Song is read from, in rowToSong's order
const char kColumns[] = "s.id, s.path, s.title, s.artist, s.album, s.album_artist, s.genre, s.composer, s.year, s.track, s.tracks, s.disc, "
                        "s.discs, s.length, s.codec, s.bitrate, s.rate, s.bits, s.channels, s.art, s.rg_track_gain, s.rg_track_peak, "
                        "s.rg_album_gain, s.rg_album_peak, s.album_id, s.artist_id, s.recording, s.added, coalesce(p.count, 0), "
                        "coalesce(p.last, 0), l.path IS NOT NULL, s.known";
const char kFrom[] = " FROM songs s LEFT JOIN plays p ON p.path = s.path LEFT JOIN loved l ON l.path = s.path";

Song rowToSong(const SqlQuery &q)
{
    Song s;
    s.id = q.i64(0);
    s.path = q.text(1);
    s.title = q.text(2);
    s.artist = q.text(3);
    s.album = q.text(4);
    s.albumArtist = q.text(5);
    s.genre = q.text(6);
    s.composer = q.text(7);
    s.year = int(q.i64(8));
    s.track = int(q.i64(9));
    s.tracks = int(q.i64(10));
    s.disc = int(q.i64(11));
    s.discs = int(q.i64(12));
    s.length = q.isNull(13) ? 0 : q.dbl(13);
    s.codec = q.text(14);
    s.bitrate = int(q.i64(15));
    s.rate = int(q.i64(16));
    s.bits = int(q.i64(17));
    s.channels = int(q.i64(18));
    s.art = q.text(19);
    s.rgTrackGain = q.dbl(20);
    s.rgTrackPeak = q.dbl(21);
    s.rgAlbumGain = q.dbl(22);
    s.rgAlbumPeak = q.dbl(23);
    s.albumId = q.i64(24);
    s.artistId = q.i64(25);
    s.recording = q.i64(26) != 0;
    s.added = q.i64(27);
    s.plays = int(q.i64(28));
    s.lastPlayed = q.i64(29);
    s.loved = q.i64(30) != 0;
    s.known = q.i64(31) != 0;
    return s;
}

// "a/b" under "a"? (or "a" itself)
bool under(const QString &path, const QString &folder) { return path == folder || path.startsWith(folder + u'/'); }

// The rows of a folder: paths from "folder/" up to (not including) "folder0" ('0' follows '/')
QVariantList folderRange(const QString &folder) { return {folder + u'/', folder + u'0'}; }

QString cleanName(QString s)
{
    s.replace(u'/', u'-');
    s.replace(QChar(0), u' ');
    s = s.simplified();
    while (s.startsWith(u'.')) s.remove(0, 1);
    return s.left(120).trimmed();
}

qint64 now() { return QDateTime::currentSecsSinceEpoch(); }
}

// ---- SqlQuery --------------------------------------------------------------------------------------

SqlQuery::SqlQuery(sqlite3 *db, const QString &sql) : m_db(db)
{
    if (!db) return;
    const QByteArray s = sql.toUtf8();
    if (sqlite3_prepare_v2(db, s.constData(), int(s.size()), &m_stmt, nullptr) != SQLITE_OK) {
        qWarning("zirah-audio: SQL: %s in %s", sqlite3_errmsg(db), s.left(160).constData());
        m_stmt = nullptr;
    }
}

SqlQuery::~SqlQuery()
{
    if (m_stmt) sqlite3_finalize(m_stmt);
}

SqlQuery &SqlQuery::bind(int index, const QVariant &v)
{
    if (!m_stmt) return *this;
    switch (v.typeId()) {
    case QMetaType::UnknownType:
    case QMetaType::Nullptr:
        sqlite3_bind_null(m_stmt, index);
        break;
    case QMetaType::Bool:
    case QMetaType::Int:
    case QMetaType::UInt:
    case QMetaType::Long:
    case QMetaType::LongLong:
    case QMetaType::ULongLong:
        sqlite3_bind_int64(m_stmt, index, v.toLongLong());
        break;
    case QMetaType::Double:
    case QMetaType::Float: {
        const double d = v.toDouble();
        if (std::isfinite(d)) sqlite3_bind_double(m_stmt, index, d);
        else sqlite3_bind_null(m_stmt, index);
        break;
    }
    default: {
        const QByteArray b = v.toString().toUtf8();
        sqlite3_bind_text(m_stmt, index, b.constData(), int(b.size()), SQLITE_TRANSIENT);
    }
    }
    return *this;
}

SqlQuery &SqlQuery::bindAll(const QVariantList &values)
{
    for (int i = 0; i < values.size(); ++i) bind(i + 1, values.at(i));
    return *this;
}

bool SqlQuery::next() { return m_stmt && sqlite3_step(m_stmt) == SQLITE_ROW; }

bool SqlQuery::exec()
{
    if (!m_stmt) return false;
    int rc;
    while ((rc = sqlite3_step(m_stmt)) == SQLITE_ROW) {}
    if (rc != SQLITE_DONE) qWarning("zirah-audio: SQL: %s", sqlite3_errmsg(m_db));
    return rc == SQLITE_DONE;
}

void SqlQuery::reset()
{
    if (!m_stmt) return;
    sqlite3_reset(m_stmt);
    sqlite3_clear_bindings(m_stmt);
}

qint64 SqlQuery::i64(int col) const { return m_stmt ? sqlite3_column_int64(m_stmt, col) : 0; }
double SqlQuery::dbl(int col) const { return !m_stmt || isNull(col) ? NAN : sqlite3_column_double(m_stmt, col); }
bool SqlQuery::isNull(int col) const { return !m_stmt || sqlite3_column_type(m_stmt, col) == SQLITE_NULL; }

QString SqlQuery::text(int col) const
{
    if (!m_stmt) return {};
    const auto *t = reinterpret_cast<const char *>(sqlite3_column_text(m_stmt, col));
    return t ? QString::fromUtf8(t, sqlite3_column_bytes(m_stmt, col)) : QString();
}

// ---- opening ---------------------------------------------------------------------------------------

Library::Library(QObject *parent) : QObject(parent)
{
    if (!g_current) g_current = this;
    m_flush.setSingleShot(true);
    m_flush.setInterval(250);
    connect(&m_flush, &QTimer::timeout, this, &Library::flush);
    // While a big scan runs, the lists are told at most once a second
    m_notify.setSingleShot(true);
    m_notify.setInterval(1000);
    connect(&m_notify, &QTimer::timeout, this, [this] {
        countAll();
        bump();
    });
    m_dirtyTimer.setSingleShot(true);
    m_dirtyTimer.setInterval(1500);
    connect(&m_dirtyTimer, &QTimer::timeout, this, [this] {
        Job job;
        QStringList dirs(m_dirty.begin(), m_dirty.end());
        m_dirty.clear();
        std::sort(dirs.begin(), dirs.end());
        for (const QString &d : dirs)
            if (job.places.isEmpty() || !under(d, job.places.last())) job.places << d;
        queueJob(job);
    });
    m_playlistTimer.setSingleShot(true);
    m_playlistTimer.setInterval(500);
    connect(&m_playlistTimer, &QTimer::timeout, this, &Library::refreshPlaylists);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, [this](const QString &dir) {
        if (dir == playlistsFolder()) {
            m_playlistTimer.start();
            return;
        }
        m_dirty.insert(dir);
        m_dirtyTimer.start();
    });
    m_scanner = new ScanClient(ScanClient::Tags, this);
    connect(m_scanner, &ScanClient::result, this, &Library::onResult);
    connect(m_scanner, &ScanClient::progress, this, [this](int done, int total) {
        m_scanDone = done;
        m_scanTotal = total;
        emit progressChanged();
    });
    connect(m_scanner, &ScanClient::finished, this, &Library::finishScan);
    m_folders = {defaultMusicFolder()};
}

Library::~Library()
{
    if (g_current == this) g_current = nullptr;
    m_scanner->cancel();
    if (m_db) sqlite3_close(m_db);
}

Library *Library::current() { return g_current; }

QString Library::defaultMusicFolder()
{
    QString music = QStandardPaths::writableLocation(QStandardPaths::MusicLocation);
    if (music.isEmpty()) music = QDir::homePath() + QStringLiteral("/Music");
    return QDir::cleanPath(music);
}

bool Library::exec(const QString &sql)
{
    char *err = nullptr;
    if (sqlite3_exec(m_db, sql.toUtf8().constData(), nullptr, nullptr, &err) != SQLITE_OK) {
        qWarning("zirah-audio: SQL: %s", err ? err : "?");
        sqlite3_free(err);
        return false;
    }
    return true;
}

bool Library::open(const QString &file)
{
    const QString path = file.isEmpty() ? QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/audio/library.sqlite")
                                        : file;
    QDir().mkpath(QFileInfo(path).path());
    const bool made = !QFile::exists(path);
    if (sqlite3_open_v2(QFile::encodeName(path).constData(), &m_db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr) != SQLITE_OK) {
        setError(tr("The music library couldn't be opened: %1").arg(QString::fromUtf8(sqlite3_errmsg(m_db))));
        sqlite3_close(m_db);
        m_db = nullptr;
        return false;
    }
    // What was played and when is the person's own: theirs alone to read
    if (made) QFile::setPermissions(path, QFile::ReadOwner | QFile::WriteOwner);
    sqlite3_busy_timeout(m_db, 3000);
    exec(QStringLiteral("PRAGMA journal_mode=WAL; PRAGMA synchronous=NORMAL; PRAGMA temp_store=MEMORY;"));
    if (!migrate()) {
        setError(tr("The music library couldn't be set up."));
        return false;
    }
    countAll();
    refreshPlaylists();
    return true;
}

bool Library::migrate()
{
    SqlQuery v(m_db, QStringLiteral("PRAGMA user_version"));
    const int version = v.next() ? int(v.i64(0)) : 0;
    if (version >= kSchemaVersion) return true;
    if (!exec(QString::fromUtf8(kSchema))) return false;
    return exec(QStringLiteral("PRAGMA user_version = %1").arg(kSchemaVersion));
}

void Library::setError(const QString &text)
{
    if (m_error == text) return;
    m_error = text;
    emit errorChanged();
}

// ---- folders ---------------------------------------------------------------------------------------

void Library::setFolders(const QStringList &folders)
{
    QStringList clean;
    for (const QString &f : folders) {
        const QString c = QDir::cleanPath(f);
        if (c.isEmpty() || !QFileInfo(c).isAbsolute()) continue;
        bool covered = false;
        for (const QString &o : std::as_const(clean))
            if (under(c, o)) covered = true;
        if (covered) continue;
        // A folder above ones already there takes their place
        clean.erase(std::remove_if(clean.begin(), clean.end(), [&c](const QString &o) { return under(o, c); }), clean.end());
        clean << c;
    }
    if (clean.isEmpty()) clean << defaultMusicFolder();
    if (clean == m_folders) return;
    m_folders = clean;
    emit foldersChanged();
}

bool Library::addFolder(const QString &path)
{
    const QString c = QDir::cleanPath(path.startsWith(QLatin1String("file:")) ? QUrl(path).toLocalFile() : path);
    if (!QFileInfo(c).isDir() || inLibrary(c)) return false;
    setFolders(m_folders + QStringList{c});
    Job job;
    job.places << c;
    queueJob(job);
    return true;
}

void Library::removeFolder(const QString &path)
{
    const QString c = QDir::cleanPath(path);
    if (!m_folders.contains(c) || m_folders.size() == 1) return;
    m_folders.removeAll(c);
    emit foldersChanged();
    SqlQuery q(m_db, QStringLiteral("DELETE FROM songs WHERE path >= ?1 AND path < ?2"));
    q.bindAll(folderRange(c)).exec();
    tidy();
    countAll();
    bump();
    watch({}, true);
}

bool Library::inLibrary(const QString &path) const
{
    const QString c = QDir::cleanPath(path);
    for (const QString &f : m_folders)
        if (under(c, f)) return true;
    return false;
}

bool Library::isRecording(const QString &path) const { return under(QDir::cleanPath(path), recordingsFolder()); }

QString Library::addToLibrary(const QString &path, const QVariantMap &info)
{
    const QFileInfo fi(path);
    if (!fi.isFile()) return {};
    if (inLibrary(fi.absoluteFilePath())) return fi.absoluteFilePath();
    QString dir = musicFolder();
    const QString owner = cleanName(info.value("albumArtist").toString().isEmpty() ? info.value("artist").toString() : info.value("albumArtist").toString());
    const QString album = cleanName(info.value("album").toString());
    if (!owner.isEmpty() && owner != tr("Unknown artist")) dir += u'/' + owner;
    if (!album.isEmpty()) dir += u'/' + album;
    if (!QDir().mkpath(dir)) return {};
    QString dest = dir + u'/' + fi.fileName();
    for (int n = 2; QFileInfo::exists(dest); ++n) dest = dir + QStringLiteral("/%1 (%2).%3").arg(fi.completeBaseName()).arg(n).arg(fi.suffix());
    if (!QFile::copy(fi.absoluteFilePath(), dest)) return {};
    // Its words come along
    const QString lrc = fi.absolutePath() + u'/' + fi.completeBaseName() + QStringLiteral(".lrc");
    if (QFileInfo::exists(lrc)) QFile::copy(lrc, QFileInfo(dest).absolutePath() + u'/' + QFileInfo(dest).completeBaseName() + QStringLiteral(".lrc"));
    rescanFiles({dest});
    return dest;
}

// ---- scanning --------------------------------------------------------------------------------------

void Library::start()
{
    SqlQuery q(m_db, QStringLiteral("SELECT value FROM meta WHERE key = 'scanned'"));
    if (q.next()) {
        rescan();
    } else {
        // Everything is new on the first start: "recently added" goes by the files' own dates then
        m_firstScan = true;
        fullRescan();
    }
}

void Library::rescan()
{
    Job job;
    job.places = m_folders;
    queueJob(job);
}

void Library::fullRescan()
{
    Job job;
    job.places = m_folders;
    job.full = true;
    queueJob(job);
}

void Library::rescanFiles(const QStringList &paths)
{
    Job job;
    for (const QString &p : paths)
        if (inLibrary(p)) job.files << QDir::cleanPath(p);
    if (!job.files.isEmpty()) queueJob(job);
}

void Library::queueJob(const Job &job)
{
    if (!m_db) return;
    // A walk of every folder covers smaller ones waiting
    if (!m_jobs.isEmpty() && job.files.isEmpty()) {
        Job &last = m_jobs.last();
        if (last.files.isEmpty() && last.full == job.full) {
            for (const QString &p : job.places)
                if (!last.places.contains(p)) last.places << p;
            return;
        }
    }
    m_jobs << job;
    if (!m_scanning) runNext();
}

Library::Walked Library::walk(const QStringList &places, const QStringList &files, const QString &playlists)
{
    Walked w;
    for (const QString &place : places) {
        if (!QFileInfo(place).isDir()) continue;
        w.dirs << place;
        // Hidden files and folders are left out (a recording still being made is one)
        QDirIterator it(place, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot | QDir::Readable, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            it.next();
            const QFileInfo fi = it.fileInfo();
            const QString path = it.filePath();
            if (fi.isDir()) {
                if (!fi.isSymLink() && !under(path, playlists)) w.dirs << path;
                continue;
            }
            if (!isAudioFile(path) || under(path, playlists)) continue;
            w.files.insert(path, {fi.lastModified().toMSecsSinceEpoch(), fi.size()});
        }
    }
    for (const QString &path : files) {
        const QFileInfo fi(path);
        if (fi.isFile()) w.files.insert(path, {fi.lastModified().toMSecsSinceEpoch(), fi.size()});
    }
    return w;
}

void Library::runNext()
{
    if (m_jobs.isEmpty()) return;
    m_running = m_jobs.takeFirst();
    m_updated.clear();
    if (!m_scanning) {
        m_scanning = true;
        emit scanningChanged();
    }
    m_scanDone = m_scanTotal = 0;
    emit progressChanged();
    // Walking the folders can take a moment: not on the window's thread
    auto *watcher = new QFutureWatcher<Walked>(this);
    connect(watcher, &QFutureWatcher<Walked>::finished, this, [this, watcher] {
        watcher->deleteLater();
        compare(m_running, watcher->result());
    });
    watcher->setFuture(QtConcurrent::run(&Library::walk, m_running.places, m_running.files, playlistsFolder()));
}

void Library::compare(const Job &job, const Walked &walked)
{
    // What the library has now for the places and files walked
    QHash<QString, QPair<qint64, qint64>> known;
    for (const QString &place : job.places) {
        SqlQuery q(m_db, QStringLiteral("SELECT path, mtime, size FROM songs WHERE path >= ?1 AND path < ?2 OR path = ?3"));
        q.bindAll(folderRange(place)).bind(3, place);
        while (q.next()) known.insert(q.text(0), {q.i64(1), q.i64(2)});
    }
    for (const QString &file : job.files) {
        SqlQuery q(m_db, QStringLiteral("SELECT path, mtime, size FROM songs WHERE path = ?1"));
        q.bind(1, file);
        if (q.next()) known.insert(q.text(0), {q.i64(1), q.i64(2)});
    }
    // Gone: out of the library
    QStringList gone;
    for (auto it = known.cbegin(); it != known.cend(); ++it)
        if (!walked.files.contains(it.key()) || !inLibrary(it.key())) gone << it.key();
    if (!gone.isEmpty()) {
        exec(QStringLiteral("BEGIN"));
        SqlQuery del(m_db, QStringLiteral("DELETE FROM songs WHERE path = ?1"));
        for (const QString &p : gone) {
            del.reset();
            del.bind(1, p).exec();
        }
        exec(QStringLiteral("COMMIT"));
    }
    // New or changed (or everything, for a full rescan): read
    QStringList read;
    for (auto it = walked.files.cbegin(); it != walked.files.cend(); ++it) {
        if (!inLibrary(it.key())) continue;
        const auto k = known.constFind(it.key());
        if (job.full || k == known.cend() || *k != it.value() || job.files.contains(it.key())) read << it.key();
    }
    std::sort(read.begin(), read.end());
    m_stat = walked.files;
    // Watch what was walked: everything, after a walk of every folder
    if (!job.places.isEmpty()) {
        const QSet<QString> all(m_folders.begin(), m_folders.end());
        const QSet<QString> walkedPlaces(job.places.begin(), job.places.end());
        watch(walked.dirs, walkedPlaces == all);
    }
    if (read.isEmpty()) {
        finishScan();
        return;
    }
    m_scanTotal = int(read.size());
    emit progressChanged();
    QStringList roots;
    for (const QString &f : m_folders)
        if (QFileInfo(f).isDir()) roots << f;
    m_scanner->start(roots, {read});
}

void Library::onResult(const QJsonObject &line)
{
    m_results << line;
    if (m_results.size() >= kFlushEvery) flush();
    else if (!m_flush.isActive()) m_flush.start();
}

void Library::flush()
{
    m_flush.stop();
    if (m_results.isEmpty() || !m_db) return;
    exec(QStringLiteral("BEGIN"));
    for (const QJsonObject &line : std::as_const(m_results)) {
        const QString path = line.value("path").toString();
        const auto stat = m_stat.constFind(path);
        if (stat == m_stat.cend()) continue;
        if (line.contains("art")) ArtCache::store(line.value("art").toObject());
        Song s = Song::fromScan(line);
        // A picture that couldn't be kept isn't pointed at
        if (!s.art.isEmpty() && !ArtCache::has(s.art)) s.art.clear();
        store(s, stat->first, stat->second, m_firstScan ? std::min(now(), stat->first / 1000) : now());
        if (m_running.files.contains(path)) m_updated << path;
    }
    exec(QStringLiteral("COMMIT"));
    m_results.clear();
    if (!m_notify.isActive()) m_notify.start();
}

qint64 Library::artistId(const QString &name)
{
    const auto it = m_artistIds.constFind(name);
    if (it != m_artistIds.cend()) return *it;
    SqlQuery ins(m_db, QStringLiteral("INSERT OR IGNORE INTO artists(name) VALUES (?1)"));
    ins.bind(1, name).exec();
    SqlQuery q(m_db, QStringLiteral("SELECT id FROM artists WHERE name = ?1"));
    q.bind(1, name);
    const qint64 id = q.next() ? q.i64(0) : 0;
    m_artistIds.insert(name, id);
    return id;
}

qint64 Library::albumId(const QString &title, qint64 artist)
{
    const QString key = title + QChar(0x1f) + QString::number(artist);
    const auto it = m_albumIds.constFind(key);
    if (it != m_albumIds.cend()) return *it;
    SqlQuery ins(m_db, QStringLiteral("INSERT OR IGNORE INTO albums(title, artist_id) VALUES (?1, ?2)"));
    ins.bind(1, title).bind(2, artist).exec();
    SqlQuery q(m_db, QStringLiteral("SELECT id FROM albums WHERE title = ?1 AND artist_id = ?2"));
    q.bind(1, title).bind(2, artist);
    const qint64 id = q.next() ? q.i64(0) : 0;
    m_albumIds.insert(key, id);
    return id;
}

void Library::store(const Song &s, qint64 mtime, qint64 size, qint64 added)
{
    // Recordings stay out of the songs, albums and artists
    const bool recording = isRecording(s.path);
    qint64 artist = 0, album = 0;
    if (!recording) {
        artist = artistId(s.albumOwner());
        if (!s.album.isEmpty()) album = albumId(s.album, artist);
    }
    SqlQuery q(m_db, QStringLiteral(
        "INSERT INTO songs(path, mtime, size, title, artist, album, album_artist, genre, composer, comment, lyrics, year, track, tracks, "
        "disc, discs, length, codec, bitrate, rate, bits, channels, art, rg_track_gain, rg_track_peak, rg_album_gain, rg_album_peak, "
        "album_id, artist_id, recording, known, added) "
        "VALUES (?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, ?13, ?14, ?15, ?16, ?17, ?18, ?19, ?20, ?21, ?22, ?23, ?24, ?25, ?26, "
        "?27, ?28, ?29, ?30, ?31, ?32) "
        "ON CONFLICT(path) DO UPDATE SET mtime = excluded.mtime, size = excluded.size, title = excluded.title, artist = excluded.artist, "
        "album = excluded.album, album_artist = excluded.album_artist, genre = excluded.genre, composer = excluded.composer, "
        "comment = excluded.comment, lyrics = excluded.lyrics, year = excluded.year, track = excluded.track, tracks = excluded.tracks, "
        "disc = excluded.disc, discs = excluded.discs, length = excluded.length, codec = excluded.codec, bitrate = excluded.bitrate, "
        "rate = excluded.rate, bits = excluded.bits, channels = excluded.channels, art = excluded.art, "
        "rg_track_gain = excluded.rg_track_gain, rg_track_peak = excluded.rg_track_peak, rg_album_gain = excluded.rg_album_gain, "
        "rg_album_peak = excluded.rg_album_peak, album_id = excluded.album_id, artist_id = excluded.artist_id, "
        "recording = excluded.recording, known = excluded.known"));
    q.bindAll({s.path, mtime, size, s.title, s.artist, s.album, s.albumArtist, s.genre, s.composer, s.comment, s.lyrics, s.year, s.track,
               s.tracks, s.disc, s.discs, s.length, s.codec, s.bitrate, s.rate, s.bits, s.channels, s.art, s.rgTrackGain, s.rgTrackPeak,
               s.rgAlbumGain, s.rgAlbumPeak, album ? QVariant(album) : QVariant(), artist ? QVariant(artist) : QVariant(), recording ? 1 : 0,
               s.known ? 1 : 0, added});
    q.exec();
}

void Library::tidy()
{
    exec(QStringLiteral(
        "DELETE FROM albums WHERE id NOT IN (SELECT DISTINCT album_id FROM songs WHERE album_id IS NOT NULL);"
        "DELETE FROM artists WHERE id NOT IN (SELECT DISTINCT artist_id FROM songs WHERE artist_id IS NOT NULL);"
        "UPDATE albums SET year = (SELECT max(year) FROM songs WHERE album_id = albums.id), "
        "art = coalesce((SELECT art FROM songs WHERE album_id = albums.id AND art != '' ORDER BY disc, track LIMIT 1), '');"));
    m_artistIds.clear();
    m_albumIds.clear();
}

qint64 Library::recentSince() { return now() - 30 * 24 * 3600; }

void Library::countAll()
{
    SqlQuery q(m_db, QStringLiteral(
        "SELECT (SELECT count(*) FROM songs WHERE recording = 0), (SELECT count(*) FROM albums), "
        "(SELECT count(*) FROM artists), (SELECT count(*) FROM songs WHERE recording = 1), "
        "(SELECT count(*) FROM songs WHERE recording = 0 AND added >= ?1), "
        "(SELECT count(*) FROM songs s JOIN loved l ON l.path = s.path WHERE s.recording = 0), "
        "(SELECT coalesce(sum(size), 0) FROM songs)"));
    q.bind(1, recentSince());
    if (q.next()) {
        for (int i = 0; i < 6; ++i) m_counts[i] = int(q.i64(i));
        m_bytes = q.i64(6);
    }
}

QString Library::sizeText() const { return QLocale().formattedDataSize(m_bytes, 0, QLocale::DataSizeTraditionalFormat); }

void Library::addDemoSong(const Song &s, qint64 added, qint64 size)
{
    store(s, 0, size, added);
}

void Library::finishDemo()
{
    tidy();
    countAll();
    bump();
    refreshPlaylists();
}

void Library::bump()
{
    ++m_revision;
    emit changed();
    emit countsChanged();
}

void Library::finishScan()
{
    flush();
    tidy();
    if (m_running.full || !m_running.places.isEmpty()) {
        SqlQuery q(m_db, QStringLiteral("INSERT OR REPLACE INTO meta(key, value) VALUES ('scanned', ?1)"));
        q.bind(1, now()).exec();
        m_firstScan = false;
    }
    m_notify.stop();
    countAll();
    bump();
    refreshPlaylists();
    if (!m_updated.isEmpty()) emit songsUpdated(m_updated);
    m_updated.clear();
    m_stat.clear();
    m_running = Job();
    if (!m_jobs.isEmpty()) {
        runNext();
        return;
    }
    m_scanning = false;
    emit scanningChanged();
    emit scanFinished();
}

bool Library::waitForScans(int timeoutMs)
{
    QElapsedTimer t;
    t.start();
    while (m_scanning || !m_jobs.isEmpty() || m_dirtyTimer.isActive()) {
        if (t.elapsed() > timeoutMs) return false;
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    return true;
}

void Library::watch(const QStringList &dirs, bool replace)
{
    if (replace && !m_watcher.directories().isEmpty()) m_watcher.removePaths(m_watcher.directories());
    QStringList add;
    const QStringList have = m_watcher.directories();
    const QSet<QString> watched(have.begin(), have.end());
    for (const QString &d : dirs + m_folders + QStringList{playlistsFolder()})
        if (!watched.contains(d) && !add.contains(d) && QFileInfo(d).isDir()) add << d;
    const int room = kMaxWatched - int(watched.size());
    if (add.size() > room) add = add.mid(0, std::max(0, room));
    if (!add.isEmpty()) m_watcher.addPaths(add);
}

// ---- reading ---------------------------------------------------------------------------------------

QList<Song> Library::query(const QString &where, const QVariantList &binds, const QString &order, int limit) const
{
    QList<Song> out;
    if (!m_db) return out;
    QString sql = QString::fromLatin1(kColumns).prepend(QStringLiteral("SELECT ")) + QString::fromLatin1(kFrom);
    if (where.startsWith(QLatin1String(" JOIN"))) sql += where;   // a join (search's ranking) and its WHERE
    else if (!where.isEmpty()) sql += QStringLiteral(" WHERE ") + where;
    if (!order.isEmpty()) sql += QStringLiteral(" ORDER BY ") + order;
    if (limit > 0) sql += QStringLiteral(" LIMIT %1").arg(limit);
    SqlQuery q(m_db, sql);
    q.bindAll(binds);
    while (q.next()) out << rowToSong(q);
    return out;
}

Song Library::song(const QString &path) const
{
    const QList<Song> rows = query(QStringLiteral("s.path = ?1"), {QDir::cleanPath(path)}, QString(), 1);
    if (rows.isEmpty()) return Song::fromPath(path);
    Song s = rows.first();
    SqlQuery q(m_db, QStringLiteral("SELECT lyrics, comment FROM songs WHERE id = ?1"));
    q.bind(1, s.id);
    if (q.next()) {
        s.lyrics = q.text(0);
        s.comment = q.text(1);
    }
    return s;
}

bool Library::contains(const QString &path) const
{
    SqlQuery q(m_db, QStringLiteral("SELECT 1 FROM songs WHERE path = ?1"));
    q.bind(1, QDir::cleanPath(path));
    return q.next();
}

QVariantMap Library::songInfo(const QString &path) const { return song(path).toMap(); }

QString Library::lyricsOf(const QString &path) const
{
    SqlQuery q(m_db, QStringLiteral("SELECT lyrics FROM songs WHERE path = ?1"));
    q.bind(1, QDir::cleanPath(path));
    return q.next() ? q.text(0) : QString();
}

QVariantMap Library::albumInfo(qint64 id) const
{
    SqlQuery q(m_db, QStringLiteral(
        "SELECT a.id, a.title, ar.name, a.artist_id, a.year, a.art, count(s.id), sum(s.length), "
        "(SELECT genre FROM songs WHERE album_id = a.id AND genre != '' LIMIT 1), "
        "(SELECT path FROM songs WHERE album_id = a.id ORDER BY disc, track LIMIT 1), "
        "(SELECT rg_album_gain FROM songs WHERE album_id = a.id AND rg_album_gain IS NOT NULL LIMIT 1) "
        "FROM albums a JOIN artists ar ON ar.id = a.artist_id JOIN songs s ON s.album_id = a.id WHERE a.id = ?1 GROUP BY a.id"));
    q.bind(1, id);
    if (!q.next()) return {};
    // The album's sound, as its first song has it
    const Song first = song(q.text(9));
    QVariantMap info{{"albumId", q.i64(0)}, {"title", q.text(1)}, {"artist", q.text(2)}, {"artistId", q.i64(3)}, {"year", q.i64(4)},
                     {"artUrl", ArtCache::url(q.text(5), 128)}, {"artUrlLarge", ArtCache::url(q.text(5), 512)}, {"songs", q.i64(6)},
                     {"length", q.dbl(7)}, {"lengthText", clockText(q.dbl(7))}, {"genre", q.text(8)}, {"quality", qualityText(first)},
                     {"badge", qualityBadge(first.codec, first.bits, first.rate)}};
    if (!q.isNull(10)) info.insert("albumGain", q.dbl(10));
    return info;
}

QVariantMap Library::artistInfo(qint64 id) const
{
    SqlQuery q(m_db, QStringLiteral(
        "SELECT ar.id, ar.name, count(DISTINCT s.album_id), count(s.id), "
        "(SELECT art FROM songs WHERE artist_id = ar.id AND art != '' ORDER BY year DESC LIMIT 1) "
        "FROM artists ar JOIN songs s ON s.artist_id = ar.id WHERE ar.id = ?1 GROUP BY ar.id"));
    q.bind(1, id);
    if (!q.next()) return {};
    return {{"artistId", q.i64(0)}, {"name", q.text(1)}, {"albums", q.i64(2)}, {"songs", q.i64(3)},
            {"artUrl", ArtCache::url(q.text(4), 128)}, {"artUrlLarge", ArtCache::url(q.text(4), 512)}};
}

QStringList Library::albumPaths(qint64 id) const
{
    QStringList out;
    SqlQuery q(m_db, QStringLiteral("SELECT path FROM songs WHERE album_id = ?1 ORDER BY disc, track, title COLLATE NOCASE"));
    q.bind(1, id);
    while (q.next()) out << q.text(0);
    return out;
}

QStringList Library::artistPaths(qint64 id) const
{
    QStringList out;
    SqlQuery q(m_db, QStringLiteral("SELECT s.path FROM songs s LEFT JOIN albums a ON a.id = s.album_id WHERE s.artist_id = ?1 "
                                    "ORDER BY a.year, a.title COLLATE NOCASE, s.disc, s.track, s.title COLLATE NOCASE"));
    q.bind(1, id);
    while (q.next()) out << q.text(0);
    return out;
}

QString Library::ftsQuery(const QString &text, const QString &columns)
{
    static const QRegularExpression split(QStringLiteral("[\\s\\p{P}\\p{S}]+"));
    QStringList words;
    for (const QString &w : text.split(split, Qt::SkipEmptyParts)) words << u'"' + w + QStringLiteral("\"*");
    if (words.isEmpty()) return {};
    const QString all = words.join(u' ');
    return columns.isEmpty() ? all : QStringLiteral("{%1} : (%2)").arg(columns, all);
}

QVariantMap Library::search(const QString &text, int limit) const
{
    QVariantMap out;
    const QString q = ftsQuery(text);
    if (q.isEmpty() || !m_db) return out;
    QVariantList songs;
    for (const Song &s : query(QStringLiteral(" JOIN (SELECT rowid AS fid, rank AS frank FROM songs_fts WHERE songs_fts MATCH ?1) f "
                                              "ON f.fid = s.id WHERE s.recording = 0"),
                               {q}, QStringLiteral("f.frank"), limit))
        songs << s.toMap();
    out.insert("songs", songs);
    QVariantList albums;
    SqlQuery a(m_db, QStringLiteral(
        "SELECT a.id, a.title, ar.name, a.year, a.art FROM albums a JOIN artists ar ON ar.id = a.artist_id "
        "WHERE a.id IN (SELECT album_id FROM songs WHERE id IN (SELECT rowid FROM songs_fts WHERE songs_fts MATCH ?1)) "
        "ORDER BY a.title COLLATE NOCASE LIMIT ?2"));
    a.bind(1, ftsQuery(text, QStringLiteral("album artist"))).bind(2, limit);
    while (a.next())
        albums << QVariantMap{{"albumId", a.i64(0)}, {"title", a.text(1)}, {"artist", a.text(2)}, {"year", a.i64(3)},
                              {"artUrl", ArtCache::url(a.text(4), 128)}};
    out.insert("albums", albums);
    QVariantList artists;
    const QString firstWord = text.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts).value(0);
    SqlQuery r(m_db, QStringLiteral(
        "SELECT ar.id, ar.name, (SELECT art FROM songs WHERE artist_id = ar.id AND art != '' ORDER BY year DESC LIMIT 1) "
        "FROM artists ar WHERE ar.id IN (SELECT artist_id FROM songs WHERE id IN (SELECT rowid FROM songs_fts WHERE songs_fts MATCH ?1)) "
        "AND ar.name LIKE '%' || ?3 || '%' ORDER BY ar.name COLLATE NOCASE LIMIT ?2"));
    r.bind(1, ftsQuery(text, QStringLiteral("artist"))).bind(2, limit).bind(3, firstWord);
    while (r.next()) artists << QVariantMap{{"artistId", r.i64(0)}, {"name", r.text(1)}, {"artUrl", ArtCache::url(r.text(2), 128)}};
    out.insert("artists", artists);
    return out;
}

// ---- loved and played ------------------------------------------------------------------------------

void Library::setLoved(const QString &path, bool on)
{
    const QString p = QDir::cleanPath(path);
    SqlQuery q(m_db, on ? QStringLiteral("INSERT OR IGNORE INTO loved(path, since) VALUES (?1, ?2)") : QStringLiteral("DELETE FROM loved WHERE path = ?1"));
    q.bind(1, p);
    if (on) q.bind(2, now());
    q.exec();
    countAll();
    emit countsChanged();
    emit statsChanged(p);
}

bool Library::isLoved(const QString &path) const
{
    SqlQuery q(m_db, QStringLiteral("SELECT 1 FROM loved WHERE path = ?1"));
    q.bind(1, QDir::cleanPath(path));
    return q.next();
}

void Library::countPlay(const QString &path)
{
    const QString p = QDir::cleanPath(path);
    if (!contains(p)) return;   // a file opened from elsewhere leaves no trace
    SqlQuery q(m_db, QStringLiteral("INSERT INTO plays(path, count, last) VALUES (?1, 1, ?2) "
                                    "ON CONFLICT(path) DO UPDATE SET count = count + 1, last = excluded.last"));
    q.bind(1, p).bind(2, now()).exec();
    emit statsChanged(p);
}

// ---- playlists -------------------------------------------------------------------------------------

void Library::refreshPlaylists()
{
    QVariantList list;
    const QDir dir(playlistsFolder());
    QStringList files = dir.entryList({QStringLiteral("*.m3u8"), QStringLiteral("*.m3u"), QStringLiteral("*.pls")}, QDir::Files | QDir::Readable);
    std::sort(files.begin(), files.end(), [](const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) < 0; });
    if (m_db) exec(QStringLiteral("BEGIN; DELETE FROM playlists;"));
    SqlQuery song(m_db, QStringLiteral("SELECT length, art FROM songs WHERE path = ?1"));
    SqlQuery keep(m_db, QStringLiteral("INSERT OR REPLACE INTO playlists(path, name, mtime, count, length, art) VALUES (?1, ?2, ?3, ?4, ?5, ?6)"));
    for (const QString &name : files) {
        const QString file = dir.absoluteFilePath(name);
        const QStringList paths = PlaylistFile::read(file);
        double length = 0;
        QString art;
        for (const QString &p : paths) {
            song.reset();
            song.bind(1, p);
            if (!song.next()) continue;
            length += song.isNull(0) ? 0 : song.dbl(0);
            if (art.isEmpty()) art = song.text(1);
        }
        list << QVariantMap{{"playlist", file}, {"name", PlaylistFile::name(file)}, {"count", int(paths.size())}, {"length", length},
                            {"lengthText", clockText(length)}, {"artUrl", ArtCache::url(art, 128)}, {"artUrlLarge", ArtCache::url(art, 512)}};
        keep.reset();
        keep.bindAll({file, PlaylistFile::name(file), QFileInfo(file).lastModified().toMSecsSinceEpoch(), int(paths.size()), length, art}).exec();
    }
    if (m_db) exec(QStringLiteral("COMMIT"));
    if (list == m_playlists) return;
    m_playlists = list;
    emit playlistsChanged();
}

QStringList Library::playlistPaths(const QString &playlist) const { return PlaylistFile::read(playlist); }

// Zirah's own playlists only (those in ~/Music/Playlists); one that isn't .m3u8
// is written as .m3u8 when changed. The file to write, and its songs.
QString Library::writablePlaylist(const QString &playlist, QStringList *paths) const
{
    const QFileInfo fi(playlist);
    if (!fi.isFile() || fi.absolutePath() != QDir(playlistsFolder()).absolutePath()) return {};
    if (paths) *paths = PlaylistFile::read(fi.absoluteFilePath());
    return fi.absolutePath() + u'/' + fi.completeBaseName() + QStringLiteral(".m3u8");
}

bool Library::savePlaylist(const QString &file, const QStringList &paths)
{
    SqlQuery q(m_db, QStringLiteral("SELECT length, title, artist, album_artist FROM songs WHERE path = ?1"));
    const bool ok = PlaylistFile::write(file, paths, [&q](const QString &p) {
        q.reset();
        q.bind(1, p);
        PlaylistFile::Info info;
        if (q.next()) {
            info.seconds = q.isNull(0) ? -1 : int(std::lround(q.dbl(0)));
            const QString artist = q.text(2).isEmpty() ? q.text(3) : q.text(2);
            info.text = artist.isEmpty() ? q.text(1) : artist + QStringLiteral(" - ") + q.text(1);
        }
        return info;
    });
    refreshPlaylists();
    return ok;
}

QString Library::createPlaylist(const QString &name, const QStringList &paths)
{
    QString base = cleanName(name);
    if (base.isEmpty()) base = tr("New playlist");
    QString file = playlistsFolder() + u'/' + base + QStringLiteral(".m3u8");
    for (int n = 2; QFileInfo::exists(file); ++n) file = playlistsFolder() + QStringLiteral("/%1 %2.m3u8").arg(base).arg(n);
    return savePlaylist(file, paths) ? file : QString();
}

QString Library::renamePlaylist(const QString &playlist, const QString &name)
{
    const QFileInfo fi(playlist);
    const QString base = cleanName(name);
    if (base.isEmpty() || writablePlaylist(playlist, nullptr).isEmpty()) return {};
    const QString file = fi.absolutePath() + u'/' + base + u'.' + fi.suffix();
    if (file == fi.absoluteFilePath()) return file;
    if (QFileInfo::exists(file) || !QFile::rename(fi.absoluteFilePath(), file)) return {};
    refreshPlaylists();
    return file;
}

bool Library::addToPlaylist(const QString &playlist, const QStringList &paths)
{
    QStringList items;
    const QString file = writablePlaylist(playlist, &items);
    if (file.isEmpty()) return false;
    for (const QString &p : paths) items << QDir::cleanPath(p);
    if (!savePlaylist(file, items)) return false;
    if (file != QFileInfo(playlist).absoluteFilePath()) QFile::remove(playlist);
    refreshPlaylists();
    return true;
}

bool Library::movePlaylistItem(const QString &playlist, int from, int to)
{
    QStringList items;
    const QString file = writablePlaylist(playlist, &items);
    if (file.isEmpty() || from < 0 || from >= items.size() || to < 0 || to >= items.size()) return false;
    items.move(from, to);
    if (!savePlaylist(file, items)) return false;
    if (file != QFileInfo(playlist).absoluteFilePath()) QFile::remove(playlist);
    refreshPlaylists();
    return true;
}

bool Library::removeFromPlaylist(const QString &playlist, int index)
{
    QStringList items;
    const QString file = writablePlaylist(playlist, &items);
    if (file.isEmpty() || index < 0 || index >= items.size()) return false;
    items.removeAt(index);
    if (!savePlaylist(file, items)) return false;
    if (file != QFileInfo(playlist).absoluteFilePath()) QFile::remove(playlist);
    refreshPlaylists();
    return true;
}

bool Library::deletePlaylist(const QString &playlist)
{
    if (writablePlaylist(playlist, nullptr).isEmpty()) return false;
    // To the bin, where it can be got back
    QFile f(playlist);
    const bool ok = f.moveToTrash() || f.remove();
    refreshPlaylists();
    return ok;
}
}
