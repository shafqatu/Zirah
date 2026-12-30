#include "store.h"

#include "scrubfile.h"

#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <sqlite3.h>
#include <sys/stat.h>
#include <unistd.h>

namespace versions
{
namespace
{
// Statements are prepared once for each database and used again: preparing
// is most of what a small query costs, and keeping one version asks about a
// dozen. One that's in use already (asked again inside its own loop) gets a
// new one of its own, finalized after.
struct Prepared
{
    sqlite3_stmt *st = nullptr;
    bool busy = false;
};
std::mutex g_preparedLock;
QHash<std::pair<sqlite3 *, QByteArray>, Prepared *> g_prepared;

void forgetPrepared(sqlite3 *db)
{
    std::lock_guard l(g_preparedLock);
    for (auto it = g_prepared.begin(); it != g_prepared.end();) {
        if (it.key().first != db) {
            ++it;
            continue;
        }
        sqlite3_finalize((*it)->st);
        delete *it;
        it = g_prepared.erase(it);
    }
}

// A prepared statement that binds by position and is put back (or finalized) after
class Q
{
  public:
    Q(sqlite3 *db, const char *sql) : m_db(db)
    {
        {
            std::lock_guard l(g_preparedLock);
            const auto it = g_prepared.constFind({db, QByteArray::fromRawData(sql, qsizetype(qstrlen(sql)))});
            if (it != g_prepared.constEnd() && !(*it)->busy) {
                m_kept = *it;
                m_kept->busy = true;
                m_st = m_kept->st;
                return;
            }
        }
        if (sqlite3_prepare_v2(db, sql, -1, &m_st, nullptr) != SQLITE_OK) {
            qWarning("older versions: %s: %s", sql, sqlite3_errmsg(db));
            m_st = nullptr;
            return;
        }
        std::lock_guard l(g_preparedLock);
        Prepared *&kept = g_prepared[{db, QByteArray(sql)}];
        if (!kept) m_kept = kept = new Prepared{m_st, true};
    }
    ~Q()
    {
        if (!m_st) return;
        if (!m_kept) {
            sqlite3_finalize(m_st);
            return;
        }
        // As a new one would be: not stepped (no read left open), nothing bound
        sqlite3_reset(m_st);
        sqlite3_clear_bindings(m_st);
        std::lock_guard l(g_preparedLock);
        m_kept->busy = false;
    }
    Q(const Q &) = delete;
    Q &operator=(const Q &) = delete;
    Q &b(const QByteArray &bytes)
    {
        ++m_i;
        // (a null pointer would bind NULL, which equals nothing)
        if (m_st) sqlite3_bind_blob(m_st, m_i, bytes.isEmpty() ? "" : bytes.constData(), int(bytes.size()), SQLITE_TRANSIENT);
        return *this;
    }
    Q &b(qint64 v) { if (m_st) sqlite3_bind_int64(m_st, ++m_i, v); return *this; }
    bool step() { return m_st && sqlite3_step(m_st) == SQLITE_ROW; }
    bool run()
    {
        if (m_st && sqlite3_step(m_st) == SQLITE_DONE) return true;
        qWarning("older versions: %s", sqlite3_errmsg(m_db));
        return false;
    }
    QByteArray blob(int c) const
    {
        const void *p = sqlite3_column_blob(m_st, c);
        return p ? QByteArray(static_cast<const char *>(p), sqlite3_column_bytes(m_st, c)) : QByteArray();
    }
    qint64 i(int c) const { return sqlite3_column_int64(m_st, c); }

  private:
    sqlite3 *m_db;
    sqlite3_stmt *m_st = nullptr;
    Prepared *m_kept = nullptr;
    int m_i = 0;
};

const char *kSchema = R"(
PRAGMA journal_mode=WAL;
PRAGMA synchronous=NORMAL;
CREATE TABLE IF NOT EXISTS files(
  id INTEGER PRIMARY KEY, uid INTEGER NOT NULL, path BLOB NOT NULL, dev INTEGER DEFAULT 0, ino INTEGER DEFAULT 0, born INTEGER DEFAULT 0,
  gone INTEGER DEFAULT 0, UNIQUE(uid, path));
CREATE INDEX IF NOT EXISTS files_ino ON files(uid, ino);
CREATE TABLE IF NOT EXISTS versions(
  id INTEGER PRIMARY KEY AUTOINCREMENT, file INTEGER NOT NULL, time INTEGER NOT NULL, kept INTEGER NOT NULL, size INTEGER NOT NULL,
  hash BLOB, burst INTEGER NOT NULL, fixed INTEGER DEFAULT 0, slow INTEGER DEFAULT 0, pending INTEGER DEFAULT 0);
CREATE INDEX IF NOT EXISTS versions_file ON versions(file, id);
CREATE INDEX IF NOT EXISTS versions_kept ON versions(kept);
CREATE TABLE IF NOT EXISTS choices(uid INTEGER PRIMARY KEY, choice BLOB);
)";

// What a file takes on the disk, near enough
qint64 onDisk(qint64 size) { return ((size + 4095) / 4096) * 4096; }

// Everything inside a folder sorts between "folder/" and "folder0" ('0' is the character after '/')
QByteArray inside(const QByteArray &folder) { return folder + '/'; }
QByteArray past(const QByteArray &folder) { return folder + '0'; }

struct Transaction
{
    explicit Transaction(sqlite3 *db) : db(db) { sqlite3_exec(db, "SAVEPOINT work", nullptr, nullptr, nullptr); }
    ~Transaction() { sqlite3_exec(db, "RELEASE work", nullptr, nullptr, nullptr); }
    sqlite3 *db;
};
}

Store::Store(const QString &folder) : m_folder(folder) {}

Store::~Store()
{
    if (!m_db) return;
    forgetPrepared(m_db);
    sqlite3_close(m_db);
}

bool Store::exec(const char *sql)
{
    char *error = nullptr;
    if (sqlite3_exec(m_db, sql, nullptr, nullptr, &error) == SQLITE_OK) return true;
    qWarning("older versions: %s", error ? error : "SQLite failed");
    sqlite3_free(error);
    return false;
}

bool Store::open(QString *why)
{
    const auto folder = [&](const QString &path) {
        if (::mkdir(QFile::encodeName(path).constData(), 0700) == 0 || errno == EEXIST) return true;
        if (why) *why = QStringLiteral("%1: %2").arg(path, QString::fromLocal8Bit(std::strerror(errno)));
        return false;
    };
    if (!folder(m_folder) || !folder(m_folder + QStringLiteral("/objects")) || !folder(newFolder())) return false;
    const QString db = m_folder + QStringLiteral("/index.db");
    if (sqlite3_open_v2(QFile::encodeName(db).constData(), &m_db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK
        || !exec(kSchema)) {
        if (why) *why = QStringLiteral("%1: %2").arg(db, QString::fromUtf8(m_db ? sqlite3_errmsg(m_db) : "no memory"));
        forgetPrepared(m_db);
        sqlite3_close(m_db);
        m_db = nullptr;
        return false;
    }
    sqlite3_busy_timeout(m_db, 2000);
    clean();
    Q q(m_db, "SELECT COALESCE(SUM((size + 4095) / 4096 * 4096), 0) FROM versions");
    if (q.step()) m_used = q.i(0);
    return true;
}

// After a power cut: copies that were never finished, bytes without a line in
// the index, lines without their bytes
void Store::clean()
{
    for (const QFileInfo &f : QDir(newFolder()).entryInfoList(QDir::Files | QDir::Hidden)) QFile::remove(f.filePath());
    QSet<qint64> have;
    QDirIterator it(m_folder + QStringLiteral("/objects"), QDir::Files | QDir::Hidden, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next();
        bool ok = false;
        const qint64 id = it.fileName().toLongLong(&ok);
        if (ok && it.filePath() == object(id)) have.insert(id);
        else QFile::remove(it.filePath());
    }
    QList<qint64> lost;
    Q q(m_db, "SELECT id FROM versions");
    while (q.step())
        if (!have.remove(q.i(0))) lost += q.i(0);
    for (qint64 id : have) QFile::remove(object(id));
    Transaction t(m_db);
    for (qint64 id : lost) Q(m_db, "DELETE FROM versions WHERE id=?").b(id).run();
    exec("DELETE FROM files WHERE id NOT IN (SELECT file FROM versions)");
    // Copies waiting for a change when the power went: the change may have been under way
    exec("UPDATE versions SET pending=0 WHERE pending<>0");
}

QString Store::object(qint64 id) const
{
    return m_folder + QStringLiteral("/objects/%1/%2").arg(uint(id & 0xff), 2, 16, QLatin1Char('0')).arg(id);
}

// ---- What each person chose ----------------------------------------------

Choice Store::choice(uint uid) const
{
    const auto known = m_choices.constFind(uid);
    if (known != m_choices.constEnd()) return *known;
    Choice c;
    Q q(m_db, "SELECT choice FROM choices WHERE uid=?");
    if (q.b(qint64(uid)).step()) {
        const QJsonObject o = QJsonDocument::fromJson(q.blob(0)).object();
        c.on = o.value(QLatin1String("on")).toBool(true);
        const int days = o.value(QLatin1String("days")).toInt(kDays);
        c.days = days == 7 || days == 90 ? days : kDays;
        for (const QJsonValue &v : o.value(QLatin1String("left")).toArray()) c.left += QByteArray::fromPercentEncoding(v.toString().toLatin1());
    }
    m_choices.insert(uid, c);
    return c;
}

void Store::setChoice(uint uid, const Choice &c)
{
    QJsonArray left;
    for (const QByteArray &path : c.left) left += QString::fromLatin1(path.toPercentEncoding("/"));   // any bytes, not only words
    const QByteArray json = QJsonDocument(QJsonObject{{"on", c.on}, {"days", c.days}, {"left", left}}).toJson(QJsonDocument::Compact);
    Q(m_db, "INSERT INTO choices(uid, choice) VALUES(?, ?) ON CONFLICT(uid) DO UPDATE SET choice=excluded.choice").b(qint64(uid)).b(json).run();
    m_choices.insert(uid, c);
}

// ---- Counting ------------------------------------------------------------

qint64 Store::usedBy(uint uid) const
{
    Q q(m_db, "SELECT COALESCE(SUM((v.size + 4095) / 4096 * 4096), 0) FROM versions v JOIN files f ON f.id=v.file WHERE f.uid=?");
    return q.b(qint64(uid)).step() ? q.i(0) : 0;
}

int Store::filesOf(uint uid) const
{
    // (copies waiting for a change aren't versions yet: a file with only those has none)
    Q q(m_db, "SELECT COUNT(*) FROM files f WHERE uid=? AND gone=0 AND EXISTS (SELECT 1 FROM versions WHERE file=f.id AND pending=0)");
    return q.b(qint64(uid)).step() ? int(q.i(0)) : 0;
}

int Store::versionsOf(uint uid) const
{
    Q q(m_db, "SELECT COUNT(*) FROM versions v JOIN files f ON f.id=v.file WHERE f.uid=? AND f.gone=0 AND v.pending=0");
    return q.b(qint64(uid)).step() ? int(q.i(0)) : 0;
}

// ---- In ------------------------------------------------------------------

qint64 Store::file(uint uid, const QByteArray &path, bool make)
{
    {
        Q q(m_db, "SELECT id FROM files WHERE uid=? AND path=?");
        if (q.b(qint64(uid)).b(path).step()) return q.i(0);
    }
    if (!make || !Q(m_db, "INSERT INTO files(uid, path) VALUES(?, ?)").b(qint64(uid)).b(path).run()) return 0;
    return sqlite3_last_insert_rowid(m_db);
}

// Room for `size` more bytes of this file: first its own oldest, when one
// file would take too much, then everyone's oldest, never the last day's (so
// a program that rewrites everything can't push out what it's rewriting)
bool Store::room(qint64 file, qint64 size, qint64 now)
{
    if (m_cap <= 0) return false;
    const qint64 own = qint64(double(m_cap) * kFileShare), need = onDisk(size);
    if (need > own) return false;
    QList<Row> mine;
    qint64 used = 0;
    {
        Q q(m_db, "SELECT id, size FROM versions WHERE file=? ORDER BY id");
        q.b(file);
        while (q.step()) {
            mine += {q.i(0), q.i(1)};
            used += onDisk(q.i(1));
        }
    }
    QList<Row> out;
    while (!mine.isEmpty() && used + need > own) {
        out += mine.takeFirst();
        used -= onDisk(out.last().size);
    }
    erase(out);
    if (m_used + need > m_cap) trim(now, 0);
    while (m_used + need > m_cap) {
        Q q(m_db, "SELECT id, size FROM versions WHERE kept<? ORDER BY kept, id LIMIT 1");
        if (!q.b(now - kDay).step()) return false;
        const Row oldest{q.i(0), q.i(1)};
        erase({oldest});
    }
    return true;
}

qint64 Store::add(const State &s, qint64 now, bool *fresh)
{
    if (fresh) *fresh = false;
    const QByteArray copy = QFile::encodeName(s.copy);
    struct Cleanup { const QByteArray &file; ~Cleanup() { ::unlink(file.constData()); } } cleanup{copy};   // (gone already when it was moved)
    Transaction t(m_db);
    const bool had = known(s.uid, s.path);
    const qint64 f = file(s.uid, s.path, true);
    if (!f) return 0;

    qint64 last = 0, lastTime = 0, lastKept = 0;
    {
        Q q(m_db, "SELECT id, time, kept, size, hash, pending FROM versions WHERE file=? ORDER BY id DESC LIMIT 1");
        if (q.b(f).step()) {
            last = q.i(0); lastTime = q.i(1); lastKept = q.i(2);
            // The same as the newest one: saved again without a change, or only touched
            if (q.i(3) == s.size && (lastTime == s.time || (!s.hash.isEmpty() && q.blob(4) == s.hash))) {
                if (s.fixed) Q(m_db, "UPDATE versions SET fixed=1, pending=0 WHERE id=?").b(last).run();
                return last;
            }
            // Whatever the newest was waiting for has happened: here's another state after it
            if (q.i(5)) settle(last);
        }
    }
    // It stood for a moment only and is one that's kept already: an old one put back, and that undone
    if (!s.hash.isEmpty() && now >= s.time && now - s.time < kBurst) {
        Q q(m_db, "SELECT id FROM versions WHERE file=? AND size=? AND hash=? ORDER BY id DESC LIMIT 1");
        if (q.b(f).b(s.size).b(s.hash).step()) {
            const qint64 same = q.i(0);
            if (s.fixed) Q(m_db, "UPDATE versions SET fixed=1 WHERE id=?").b(same).run();
            return same;
        }
    }
    Q(m_db, "UPDATE files SET dev=?, ino=?, born=? WHERE id=?").b(qint64(s.inode.dev)).b(qint64(s.inode.ino)).b(s.inode.born).b(f).run();
    if (!room(f, s.size, now)) {
        if (!had) Q(m_db, "DELETE FROM files WHERE id=?").b(f).run();
        return 0;
    }
    // An older time than the one before it (an old file put over a newer one): when it was set aside, then
    const qint64 time = last && s.time < lastTime ? std::max(now, lastTime + 1) : s.time;
    if (!Q(m_db, "INSERT INTO versions(file, time, kept, size, hash, burst, fixed, slow, pending) VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?)")
             .b(f).b(time).b(std::max(now, lastKept)).b(s.size).b(s.hash).b(time).b(qint64(s.fixed)).b(qint64(s.slow)).b(qint64(s.pending)).run())
        return 0;
    const qint64 id = sqlite3_last_insert_rowid(m_db);
    const QByteArray to = QFile::encodeName(object(id));
    if (::rename(copy.constData(), to.constData()) != 0) {
        ::mkdir(to.left(to.lastIndexOf('/')).constData(), 0700);
        if (::rename(copy.constData(), to.constData()) != 0) {
            qWarning("older versions: %s: %s", to.constData(), std::strerror(errno));
            Q(m_db, "DELETE FROM versions WHERE id=?").b(id).run();
            return 0;
        }
    }
    m_used += onDisk(s.size);
    if (!s.pending) merge(id);
    if (fresh) *fresh = true;
    return id;
}

void Store::settle(qint64 id)
{
    Transaction t(m_db);
    // (once only: settled already, or kept on purpose meanwhile, it took the place of the one before it or not then)
    if (!Q(m_db, "UPDATE versions SET pending=0 WHERE id=? AND pending<>0").b(id).run() || sqlite3_changes(m_db) == 0) return;
    merge(id);
}

// Saved within five minutes of the first of a run of saves: it takes the
// place of the one before it, unless a good part of the file is gone since
// (then the one before is just what the person may want back)
void Store::merge(qint64 id)
{
    Row before;
    qint64 burst = 0;
    {
        Q q(m_db, "SELECT v.file, v.time, v.size, v.slow, p.id, p.time, p.size, p.burst, p.fixed FROM versions v "
                  "JOIN versions p ON p.id=(SELECT MAX(id) FROM versions WHERE file=v.file AND id<v.id) WHERE v.id=?");
        if (!q.b(id).step() || q.i(8)) return;
        const qint64 time = q.i(1), size = q.i(2), window = q.i(3) ? kHour : kBurst;
        before = {q.i(4), q.i(6)};
        burst = q.i(7);
        if (time < q.i(5) || time - burst >= window || size * 10 < before.size * 8) return;
    }
    Q(m_db, "UPDATE versions SET burst=? WHERE id=?").b(burst).b(id).run();
    erase({before});
}

void Store::erase(const QList<Row> &rows)
{
    for (const Row &r : rows) {
        {
            Q q(m_db, "DELETE FROM versions WHERE id=?");
            if (!q.b(r.id).run() || sqlite3_changes(m_db) == 0) continue;
        }
        ::unlink(QFile::encodeName(object(r.id)).constData());
        m_used -= onDisk(r.size);
    }
}

void Store::eraseFile(qint64 file)
{
    QList<Row> rows;
    {
        Q q(m_db, "SELECT id, size FROM versions WHERE file=?");
        q.b(file);
        while (q.step()) rows += {q.i(0), q.i(1)};
    }
    erase(rows);
    Q(m_db, "DELETE FROM files WHERE id=?").b(file).run();
}

bool Store::drop(qint64 id)
{
    qint64 file = 0, size = 0;
    {
        Q q(m_db, "SELECT file, size, pending FROM versions WHERE id=?");
        if (!q.b(id).step()) return true;
        if (!q.i(2)) return false;   // a state that counts now: not this one's to drop
        file = q.i(0);
        size = q.i(1);
    }
    Transaction t(m_db);
    erase({{id, size}});
    Q(m_db, "DELETE FROM files WHERE id=? AND id NOT IN (SELECT file FROM versions)").b(file).run();
    return true;
}

int Store::waiting(qint64 id) const
{
    Q q(m_db, "SELECT pending FROM versions WHERE id=?");
    return q.b(id).step() ? (q.i(0) ? 1 : 0) : -1;
}

bool Store::retime(qint64 id, qint64 time)
{
    qint64 file = 0;
    {
        Q q(m_db, "SELECT file, time FROM versions WHERE id=? AND pending<>0");
        if (!q.b(id).step()) return false;
        if (q.i(1) == time) return true;
        file = q.i(0);
    }
    {
        // (never before the one before it: they're in the order they stood in)
        Q q(m_db, "SELECT time FROM versions WHERE file=? AND id<? ORDER BY id DESC LIMIT 1");
        if (q.b(file).b(id).step() && time < q.i(0)) return false;
    }
    return Q(m_db, "UPDATE versions SET time=?, burst=? WHERE id=?").b(time).b(time).b(id).run();
}

// ---- Out -----------------------------------------------------------------

QList<Kept> Store::list(uint uid, const QByteArray &path) const
{
    QList<Kept> out;
    Q q(m_db, "SELECT v.id, v.time, v.kept, v.size FROM versions v JOIN files f ON f.id=v.file WHERE f.uid=? AND f.path=? ORDER BY v.id");
    q.b(qint64(uid)).b(path);
    while (q.step()) out += {q.i(0), q.i(1), q.i(2), q.i(3)};
    return out;
}

Kept Store::newest(uint uid, const QByteArray &path) const
{
    Q q(m_db, "SELECT v.id, v.time, v.kept, v.size FROM versions v JOIN files f ON f.id=v.file WHERE f.uid=? AND f.path=? ORDER BY v.id DESC LIMIT 1");
    return q.b(qint64(uid)).b(path).step() ? Kept{q.i(0), q.i(1), q.i(2), q.i(3)} : Kept{};
}

QByteArray Store::hashOf(qint64 id) const
{
    Q q(m_db, "SELECT hash FROM versions WHERE id=?");
    return q.b(id).step() ? q.blob(0) : QByteArray();
}

bool Store::known(uint uid, const QByteArray &path) const
{
    Q q(m_db, "SELECT 1 FROM files WHERE uid=? AND path=?");
    return q.b(qint64(uid)).b(path).step();
}

int Store::openVersion(uint uid, qint64 id, Kept *what) const
{
    Q q(m_db, "SELECT v.time, v.kept, v.size FROM versions v JOIN files f ON f.id=v.file WHERE v.id=? AND f.uid=? AND f.gone=0");
    if (!q.b(id).b(qint64(uid)).step()) return -1;
    if (what) *what = {id, q.i(0), q.i(1), q.i(2)};
    return ::open(QFile::encodeName(object(id)).constData(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
}

QList<Recent> Store::recent(uint uid, int most) const
{
    QList<Recent> out;
    Q q(m_db, "SELECT f.path, MAX(v.kept) AS at, COUNT(*) FROM files f JOIN versions v ON v.file=f.id WHERE f.uid=? AND f.gone=0 AND v.pending=0 GROUP BY f.id ORDER BY at DESC LIMIT ?");
    q.b(qint64(uid)).b(qint64(most));
    while (q.step()) out += {q.blob(0), q.i(1), int(q.i(2))};
    return out;
}

// ---- Names ---------------------------------------------------------------

QList<qint64> Store::under(uint uid, const QByteArray &path, bool folder) const
{
    QList<qint64> out;
    if (folder) {
        Q q(m_db, "SELECT id FROM files WHERE uid=? AND path>=? AND path<? AND gone=0");
        q.b(qint64(uid)).b(inside(path)).b(past(path));
        while (q.step()) out += q.i(0);
    } else {
        Q q(m_db, "SELECT id FROM files WHERE uid=? AND path=? AND gone=0");
        if (q.b(qint64(uid)).b(path).step()) out += q.i(0);
    }
    return out;
}

void Store::moved(uint uid, const QByteArray &from, const QByteArray &to, bool folder)
{
    if (from == to) return;
    const QList<qint64> files = under(uid, from, folder);
    if (files.isEmpty()) return;
    Transaction t(m_db);
    for (qint64 id : files) {
        QByteArray path = to;
        if (folder) {
            Q q(m_db, "SELECT path FROM files WHERE id=?");
            if (!q.b(id).step()) continue;
            path = to + q.blob(0).mid(from.size());
        }
        // Another file had that name: one shelf for both (what it held was kept as it was replaced)
        const qint64 other = file(uid, path, false);
        if (other && other != id) {
            Q(m_db, "UPDATE versions SET file=? WHERE file=?").b(id).b(other).run();
            Q(m_db, "DELETE FROM files WHERE id=?").b(other).run();
        }
        Q(m_db, "UPDATE files SET path=? WHERE id=?").b(path).b(id).run();
    }
}

QByteArray Store::nameOf(uint uid, const Inode &inode) const
{
    if (inode.ino == 0) return {};
    Q q(m_db, "SELECT path FROM files WHERE uid=? AND ino=? AND dev=? AND born=? AND gone=0");
    return q.b(qint64(uid)).b(qint64(inode.ino)).b(qint64(inode.dev)).b(inode.born).step() ? q.blob(0) : QByteArray();
}

bool Store::adopt(uint uid, const QByteArray &path, const Inode &inode)
{
    if (known(uid, path)) return false;
    const QByteArray before = nameOf(uid, inode);
    struct stat st{};
    if (before.isEmpty() || ::lstat(before.constData(), &st) == 0) return false;   // it's still where it was
    moved(uid, before, path, false);
    return true;
}

// ---- Away ----------------------------------------------------------------

void Store::hide(uint uid, const QByteArray &path, bool folder, qint64 now)
{
    Transaction t(m_db);
    // Another name no file can have: a new file by the old name starts afresh
    for (qint64 id : under(uid, path, folder))
        Q(m_db, "UPDATE files SET gone=?, path=? WHERE id=?").b(now).b("gone " + QByteArray::number(id)).b(id).run();
}

bool Store::hideLost(uint uid, const QByteArray &folder, qint64 now)
{
    QList<QByteArray> lost;
    {
        Q q(m_db, "SELECT path FROM files WHERE uid=? AND path>=? AND path<? AND gone=0");
        q.b(qint64(uid)).b(inside(folder)).b(past(folder));
        struct stat st{};
        while (q.step())
            if (const QByteArray path = q.blob(0); ::lstat(path.constData(), &st) != 0 && errno == ENOENT) lost += path;
    }
    for (const QByteArray &path : std::as_const(lost)) hide(uid, path, false, now);
    return !lost.isEmpty();
}

void Store::forget(uint uid, const QByteArray &path, bool folder)
{
    Transaction t(m_db);
    for (qint64 id : under(uid, path, folder)) eraseFile(id);
}

void Store::forgetAll(uint uid)
{
    QList<qint64> files;
    {
        Q q(m_db, "SELECT id FROM files WHERE uid=?");
        q.b(qint64(uid));
        while (q.step()) files += q.i(0);
    }
    Transaction t(m_db);
    for (qint64 id : files) eraseFile(id);
}

// ---- Travel mode: a folder's versions leave, and come back -----------------

QList<KeptIn> Store::listIn(uint uid, const QByteArray &folder) const
{
    QList<KeptIn> out;
    Q q(m_db, "SELECT f.path, v.id, v.time, v.kept, v.size FROM files f JOIN versions v ON v.file=f.id "
              "WHERE f.uid=? AND f.gone=0 AND ((f.path>=? AND f.path<?) OR f.path=?) ORDER BY f.path, v.id");
    q.b(qint64(uid)).b(inside(folder)).b(past(folder)).b(folder);
    while (q.step()) out += {q.blob(0), {q.i(1), q.i(2), q.i(3), q.i(4)}};
    return out;
}

qint64 Store::putBack(const State &s, qint64 kept, qint64 now)
{
    const QByteArray copy = QFile::encodeName(s.copy);
    struct Cleanup { const QByteArray &file; ~Cleanup() { ::unlink(file.constData()); } } cleanup{copy};
    if (kept <= 0 || kept > now || now - kept > qint64(choice(s.uid).days) * kDay) return 0;
    Transaction t(m_db);
    const bool had = known(s.uid, s.path);
    const qint64 f = file(s.uid, s.path, true);
    if (!f) return 0;
    {
        // There already: it was put back before a power cut
        Q q(m_db, "SELECT id FROM versions WHERE file=? AND time=? AND size=? AND kept=?");
        if (q.b(f).b(s.time).b(s.size).b(kept).step()) return q.i(0);
    }
    if (!room(f, s.size, now)) {
        if (!had) Q(m_db, "DELETE FROM files WHERE id=?").b(f).run();
        return 0;
    }
    const auto insert = [&](qint64 time, qint64 size, qint64 at) -> qint64 {
        return Q(m_db, "INSERT INTO versions(file, time, kept, size, hash, burst, fixed) VALUES(?, ?, ?, ?, ?, ?, 1)").b(f).b(time).b(at).b(size).b(QByteArray()).b(time).run()
                   ? sqlite3_last_insert_rowid(m_db) : 0;
    };
    const auto put = [&](const QByteArray &from, qint64 id) {
        const QByteArray to = QFile::encodeName(object(id));
        ::mkdir(to.left(to.lastIndexOf('/')).constData(), 0700);
        return ::rename(from.constData(), to.constData()) == 0;
    };
    const qint64 id = insert(s.time, s.size, kept);
    if (!id) return 0;
    if (!put(copy, id)) {
        Q(m_db, "DELETE FROM versions WHERE id=?").b(id).run();
        return 0;
    }
    m_used += onDisk(s.size);
    // Versions are told apart by their numbers, the newest last: what was kept on the trip gets new ones after it
    struct Later { qint64 id, time, kept, size; };
    QList<Later> later;
    {
        Q q(m_db, "SELECT id, time, kept, size FROM versions WHERE file=? AND id<? AND kept>? ORDER BY id");
        q.b(f).b(id).b(kept);
        while (q.step()) later += {q.i(0), q.i(1), q.i(2), q.i(3)};
    }
    for (const Later &l : std::as_const(later)) {
        const qint64 next = insert(l.time, l.size, l.kept);
        if (!next) break;
        if (put(QFile::encodeName(object(l.id)), next)) Q(m_db, "DELETE FROM versions WHERE id=?").b(l.id).run();
        else Q(m_db, "DELETE FROM versions WHERE id=?").b(next).run();
    }
    return id;
}

void Store::scrub(uint uid, const QByteArray &path)
{
    for (const KeptIn &k : listIn(uid, path)) zirah::scrubAndRemove(QFile::encodeName(object(k.version.id)).constData());
    exec("PRAGMA secure_delete=ON");
    {
        Transaction t(m_db);
        // (gone ones too: hidden after a delete, they'd wait a week)
        QList<qint64> files;
        {
            Q q(m_db, "SELECT id FROM files WHERE uid=? AND ((path>=? AND path<?) OR path=?)");
            q.b(qint64(uid)).b(inside(path)).b(past(path)).b(path);
            while (q.step()) files += q.i(0);
        }
        for (qint64 id : std::as_const(files)) eraseFile(id);
    }
    // The names were in the index's log as well
    exec("PRAGMA wal_checkpoint(TRUNCATE)");
    exec("PRAGMA secure_delete=OFF");
}

int Store::thin(qint64 now)
{
    QHash<qint64, uint> owner;
    QList<qint64> away;
    {
        Q q(m_db, "SELECT id, uid, gone FROM files");
        while (q.step()) {
            owner.insert(q.i(0), uint(q.i(1)));
            if (q.i(2) && q.i(2) < now - kEvery) away += q.i(0);
        }
    }
    QList<Row> out;
    {
        // Newest first in each file: the first one met of a day is that day's last
        Q q(m_db, "SELECT id, file, time, kept, size FROM versions ORDER BY file, id DESC");
        qint64 file = 0, keep = 0;
        QSet<qint64> days;
        while (q.step()) {
            if (q.i(1) != file) {
                file = q.i(1);
                days.clear();
                keep = qint64(choice(owner.value(file)).days) * kDay;
            }
            const qint64 age = now - q.i(3);
            const qint64 day = QDateTime::fromMSecsSinceEpoch(q.i(2)).date().toJulianDay();
            const bool first = !days.contains(day);
            days.insert(day);
            if (age > keep || (age > kEvery && !first)) out += {q.i(0), q.i(4)};
        }
    }
    Transaction t(m_db);
    erase(out);
    for (qint64 id : away) eraseFile(id);
    exec("DELETE FROM files WHERE id NOT IN (SELECT file FROM versions)");
    return int(out.size());
}

int Store::trim(qint64 now, qint64 needed)
{
    QList<Row> out;
    {
        qint64 over = std::max(m_used - m_cap, needed);
        Q q(m_db, "SELECT id, size FROM versions WHERE kept<? ORDER BY kept, id");
        q.b(now - kDay);
        while (over > 0 && q.step()) {
            out += {q.i(0), q.i(1)};
            over -= onDisk(q.i(1));
        }
    }
    if (out.isEmpty()) return 0;
    Transaction t(m_db);
    erase(out);
    exec("DELETE FROM files WHERE id NOT IN (SELECT file FROM versions)");
    return int(out.size());
}
}
