#include "index.h"
#include "foldtokenizer.h"
#include "kinds.h"
#include "scrubfile.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSet>

#include <sqlite3.h>
#include <sys/stat.h>

#include <algorithm>

namespace
{
// Set when SQLite finds the file damaged, by any of the statements here
bool g_damaged = false;
void watchFor(int rc) { if (rc == SQLITE_CORRUPT || rc == SQLITE_NOTADB) g_damaged = true; }

// 2 (13 Dec 2026): names and contents through the "zirah" tokenizer, which
// folds Arabic and Urdu letter forms and vowel marks (foldtokenizer.h)
constexpr int kSchema = 2;

QString col(sqlite3_stmt *s, int i)
{
    const auto *t = reinterpret_cast<const char *>(sqlite3_column_text(s, i));
    return t ? QString::fromUtf8(t, sqlite3_column_bytes(s, i)) : QString();
}

void bind(sqlite3_stmt *s, int i, const QString &v)
{
    const QByteArray b = v.toUtf8();
    sqlite3_bind_text(s, i, b.constData(), int(b.size()), SQLITE_TRANSIENT);
}

void bindAll(sqlite3_stmt *s, const QVariantList &values, int first = 1)
{
    for (int i = 0; i < values.size(); ++i) {
        const QVariant &v = values[i];
        if (v.typeId() == QMetaType::LongLong || v.typeId() == QMetaType::Int) sqlite3_bind_int64(s, first + i, v.toLongLong());
        else bind(s, first + i, v.toString());
    }
}

struct Stmt
{
    sqlite3_stmt *s = nullptr;
    explicit Stmt(sqlite3_stmt *st) : s(st) {}
    ~Stmt() { sqlite3_finalize(s); }
    bool step() { return s && rc(sqlite3_step(s)) == SQLITE_ROW; }
    bool run() { return s && rc(sqlite3_step(s)) == SQLITE_DONE; }
    static int rc(int code) { watchFor(code); return code; }
    operator bool() const { return s != nullptr; }
};

// A word for FTS5's MATCH: quoted, with any quote in it doubled
QString quoted(const QString &w)
{
    QString q = w;
    q.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QLatin1Char('"') + q + QLatin1Char('"');
}

QString homeShort(const QString &folder)
{
    const QString home = QDir::homePath();
    if (folder == home) return QStringLiteral("Home");
    if (folder.startsWith(home + QLatin1Char('/'))) {
        QStringList bits = folder.mid(home.size() + 1).split(QLatin1Char('/'));
        // "Documents › Money", the way the box shows where a file is
        if (bits.size() > 3) bits = QStringList{bits.first(), QStringLiteral("…"), bits.last()};
        return bits.join(QStringLiteral(" › "));
    }
    return folder;
}

// The filters as SQL on the files table (alias f)
QString filterSql(const Query &q, QVariantList &binds)
{
    QStringList c;
    if (!q.kinds.isEmpty()) {
        QStringList marks;
        for (const QString &k : q.kinds) {
            marks << QStringLiteral("?");
            binds << k;
        }
        c << QStringLiteral("f.filter IN (%1)").arg(marks.join(QLatin1Char(',')));
    }
    if (q.year > 0) {
        const qint64 from = QDateTime(QDate(q.year, 1, 1), QTime(0, 0)).toSecsSinceEpoch();
        const qint64 to = QDateTime(QDate(q.year + 1, 1, 1), QTime(0, 0)).toSecsSinceEpoch();
        c << QStringLiteral("f.mtime >= ? AND f.mtime < ?");
        binds << from << to;
    }
    if (!q.in.isEmpty()) {
        c << QStringLiteral("instr(zirah_fold(f.folder || '/'), ?) > 0");
        binds << zirah::fold(QLatin1Char('/') + q.in + QLatin1Char('/'));
    }
    if (q.after > 0) {
        c << QStringLiteral("f.mtime >= ?");
        binds << q.after;
    }
    if (q.before > 0) {
        c << QStringLiteral("f.mtime < ?");
        binds << q.before;
    }
    if (!q.name.isEmpty()) {
        c << QStringLiteral("instr(zirah_fold(f.name), ?) > 0");
        binds << zirah::fold(q.name);
    }
    return c.isEmpty() ? QString() : QStringLiteral(" AND ") + c.join(QStringLiteral(" AND "));
}

// How well a name matches the words: the whole of it first, then words at the start of its words
int nameScore(const QString &name, const QStringList &words, qint64 mtime)
{
    // As search compares text (textfold.h): كتاب is کتاب, capitals and vowel marks don't count
    const QString n = zirah::fold(name);
    const QString all = zirah::fold(words.join(QLatin1Char(' ')));
    int score = 0;
    if (n == all || n.section(QLatin1Char('.'), 0, -2) == all) score += 200;
    else if (n.startsWith(all)) score += 120;
    for (const QString &w0 : words) {
        const QString w = zirah::fold(w0);
        if (w.isEmpty()) continue;
        const qsizetype at = n.indexOf(w);
        if (at < 0) return -1;
        if (at == 0) score += 40;
        else if (!n.at(at - 1).isLetterOrNumber()) score += 25;
        else score += 5;
    }
    const qint64 age = QDateTime::currentSecsSinceEpoch() - mtime;
    if (age < 7 * 86400) score += 15;
    else if (age < 30 * 86400) score += 8;
    score -= int(qMin<qsizetype>(n.size(), 60) / 6);   // shorter names that match are closer
    return score;
}
}

Index::~Index() { close(); }

bool Index::damaged() const { return g_damaged; }

void Index::close()
{
    if (m_db) sqlite3_close_v2(m_db);
    m_db = nullptr;
}

bool Index::exec(const char *sql)
{
    char *err = nullptr;
    if (const int rc = sqlite3_exec(m_db, sql, nullptr, nullptr, &err); rc != SQLITE_OK) {
        watchFor(rc);
        qWarning("zirah-search: %s (%s)", err ? err : "?", sql);
        sqlite3_free(err);
        return false;
    }
    return true;
}

sqlite3_stmt *Index::prepare(const char *sql)
{
    sqlite3_stmt *s = nullptr;
    if (const int rc = sqlite3_prepare_v2(m_db, sql, -1, &s, nullptr); rc != SQLITE_OK) {
        watchFor(rc);
        qWarning("zirah-search: %s (%s)", sqlite3_errmsg(m_db), sql);
        return nullptr;
    }
    return s;
}

bool Index::open(const QString &path, QString *error)
{
    close();
    g_damaged = false;
    m_path = path;
    const QString dir = QFileInfo(path).absolutePath();
    QDir().mkpath(dir);
    ::chmod(QFile::encodeName(dir).constData(), 0700);
    if (sqlite3_open_v2(QFile::encodeName(path).constData(), &m_db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX, nullptr) != SQLITE_OK) {
        if (error) *error = QString::fromUtf8(sqlite3_errmsg(m_db));
        close();
        return false;
    }
    ::chmod(QFile::encodeName(path).constData(), 0600);
    sqlite3_busy_timeout(m_db, 2000);
    exec("PRAGMA journal_mode=WAL");
    exec("PRAGMA synchronous=NORMAL");
    exec("PRAGMA temp_store=MEMORY");
    if (!zirah::fts::install(m_db)) {
        if (error) *error = QStringLiteral("SQLite's full-text search can't take Zirah's tokenizer");
        close();
        return false;
    }
    // An index made before the tokenizer: its words are found again (names at
    // once from the files table, contents as the files are read again)
    exec("CREATE TABLE IF NOT EXISTS kv(key TEXT PRIMARY KEY, value TEXT)");
    const QString was = kv(QStringLiteral("schema"));
    if (!was.isEmpty() && was.toInt() < 2) {
        exec("UPDATE files SET done = 0 WHERE id IN (SELECT DISTINCT file FROM parts)");
        exec("DROP TABLE IF EXISTS bodyvocab");
        exec("DROP TABLE IF EXISTS body");
        exec("DROP TABLE IF EXISTS names");
        exec("DELETE FROM parts");
    }
    const bool ok = exec("CREATE TABLE IF NOT EXISTS kv(key TEXT PRIMARY KEY, value TEXT)")
                    && exec("CREATE TABLE IF NOT EXISTS files(id INTEGER PRIMARY KEY, path TEXT NOT NULL UNIQUE, name TEXT NOT NULL,"
                            " folder TEXT NOT NULL, kind TEXT, grp TEXT, filter TEXT, reader TEXT, size INTEGER, mtime INTEGER,"
                            " done INTEGER DEFAULT 0, title TEXT, meta TEXT, thumb TEXT)")
                    && exec("CREATE INDEX IF NOT EXISTS files_folder ON files(folder)")
                    && exec("CREATE INDEX IF NOT EXISTS files_done ON files(done, mtime)")
                    && exec("CREATE INDEX IF NOT EXISTS files_mtime ON files(mtime)")
                    && exec("CREATE VIRTUAL TABLE IF NOT EXISTS names USING fts5(name, tokenize='zirah trigram')")
                    && exec("CREATE TABLE IF NOT EXISTS parts(id INTEGER PRIMARY KEY, file INTEGER NOT NULL, n INTEGER NOT NULL)")
                    && exec("CREATE INDEX IF NOT EXISTS parts_file ON parts(file)")
                    && exec("CREATE VIRTUAL TABLE IF NOT EXISTS body USING fts5(text, tokenize='zirah unicode61 remove_diacritics 2')")
                    && exec("CREATE VIRTUAL TABLE IF NOT EXISTS bodyvocab USING fts5vocab(body, 'row')")
                    && exec("CREATE TABLE IF NOT EXISTS recent(kind TEXT, key TEXT, title TEXT, detail TEXT, at INTEGER, PRIMARY KEY(kind, key))")
                    && exec("CREATE TABLE IF NOT EXISTS work(hour INTEGER PRIMARY KEY, cpu INTEGER, files INTEGER)");
    if (!ok || g_damaged) {
        if (error) *error = QString::fromUtf8(sqlite3_errmsg(m_db));
        const bool again = g_damaged && !m_again;
        close();
        if (!again) return false;
        // Damaged: everything in it comes from the person's files, so it's made again from them
        qWarning("zirah-search: the index is damaged; making it again");
        for (const char *suffix : {"", "-wal", "-shm"}) QFile::remove(path + QLatin1String(suffix));
        m_again = true;
        const bool opened = open(path, error);
        m_again = false;
        return opened;
    }
    if (!was.isEmpty() && was.toInt() < 2) exec("INSERT INTO names(rowid, name) SELECT id, name FROM files");
    // What's deleted is overwritten at once (a file deleted, left out, packed for
    // travel): SQLite's pages with zeros, FTS5's lists without the old words.
    // An index from before this has old pages: clean() sees to them, once
    exec("PRAGMA secure_delete=ON");
    for (const char *t : {"INSERT INTO names(names, rank) VALUES('secure-delete', 1)", "INSERT INTO body(body, rank) VALUES('secure-delete', 1)"}) exec(t);
    if (was.isEmpty()) setKv(QStringLiteral("clean"), QStringLiteral("1"));
    if (kv(QStringLiteral("schema")) != QString::number(kSchema)) setKv(QStringLiteral("schema"), QString::number(kSchema));
    return true;
}

void Index::begin() { exec("BEGIN IMMEDIATE"); }
void Index::commit() { exec("COMMIT"); }

QHash<QString, Index::Known> Index::known(const QString &folder)
{
    QHash<QString, Known> out;
    Stmt s(folder.isEmpty() ? prepare("SELECT path, id, size, mtime, done FROM files")
                            : prepare("SELECT path, id, size, mtime, done FROM files WHERE path = ?1 OR substr(path, 1, length(?1) + 1) = ?1 || '/'"));
    if (!s) return out;
    if (!folder.isEmpty()) bind(s.s, 1, folder);
    while (s.step()) out.insert(col(s.s, 0), {sqlite3_column_int64(s.s, 1), sqlite3_column_int64(s.s, 2), sqlite3_column_int64(s.s, 3), sqlite3_column_int(s.s, 4)});
    return out;
}

qint64 Index::put(const QString &path, qint64 size, qint64 mtime, int done, bool folder)
{
    const QFileInfo fi(path);
    const QString name = fi.fileName();
    const kinds::Kind k = folder ? kinds::Kind{"", "folder", "Folder", "folder"} : kinds::of(name);
    qint64 id = 0;
    {
        Stmt s(prepare("SELECT id FROM files WHERE path = ?"));
        bind(s.s, 1, path);
        if (s.step()) id = sqlite3_column_int64(s.s, 0);
    }
    if (id) {
        if (done == 0 || done == 3) {
            // Changed (or now names only): its old words go, new ones are read again
            Stmt d1(prepare("DELETE FROM body WHERE rowid IN (SELECT id FROM parts WHERE file = ?)"));
            sqlite3_bind_int64(d1.s, 1, id);
            d1.run();
            Stmt d2(prepare("DELETE FROM parts WHERE file = ?"));
            sqlite3_bind_int64(d2.s, 1, id);
            d2.run();
        }
        Stmt u(prepare("UPDATE files SET size = ?, mtime = ?, done = ?, reader = ? WHERE id = ?"));
        sqlite3_bind_int64(u.s, 1, qMax<qint64>(size, 0));
        sqlite3_bind_int64(u.s, 2, mtime);
        sqlite3_bind_int(u.s, 3, done);
        bind(u.s, 4, QString::fromLatin1(k.reader));
        sqlite3_bind_int64(u.s, 5, id);
        u.run();
        return id;
    }
    Stmt i(prepare("INSERT INTO files(path, name, folder, kind, grp, filter, reader, size, mtime, done) VALUES (?,?,?,?,?,?,?,?,?,?)"));
    bind(i.s, 1, path);
    bind(i.s, 2, name);
    bind(i.s, 3, fi.absolutePath());
    bind(i.s, 4, QString::fromLatin1(k.label));
    bind(i.s, 5, QString::fromLatin1(k.group));
    bind(i.s, 6, QString::fromLatin1(k.filter));
    bind(i.s, 7, QString::fromLatin1(k.reader));
    sqlite3_bind_int64(i.s, 8, qMax<qint64>(size, 0));
    sqlite3_bind_int64(i.s, 9, mtime);
    sqlite3_bind_int(i.s, 10, done);
    if (!i.run()) return 0;
    id = sqlite3_last_insert_rowid(m_db);
    Stmt n(prepare("INSERT INTO names(rowid, name) VALUES (?, ?)"));
    sqlite3_bind_int64(n.s, 1, id);
    bind(n.s, 2, name);
    n.run();
    return id;
}

void Index::remove(qint64 id)
{
    QString thumb;
    {
        Stmt t(prepare("SELECT thumb FROM files WHERE id = ?"));
        sqlite3_bind_int64(t.s, 1, id);
        if (t.step()) thumb = col(t.s, 0);
    }
    if (!thumb.isEmpty()) QFile::remove(thumb);
    for (const char *sql : {"DELETE FROM body WHERE rowid IN (SELECT id FROM parts WHERE file = ?)", "DELETE FROM parts WHERE file = ?",
                            "DELETE FROM names WHERE rowid = ?", "DELETE FROM files WHERE id = ?"}) {
        Stmt s(prepare(sql));
        sqlite3_bind_int64(s.s, 1, id);
        s.run();
    }
}

void Index::removeUnder(const QString &folder)
{
    const QHash<QString, Known> under = known(folder);
    for (const Known &k : under) remove(k.id);
}

void Index::forget(const QStringList &paths)
{
    begin();
    for (const QString &p : paths) {
        const QString path = QDir::cleanPath(p);
        if (!path.startsWith(QLatin1Char('/')) || path == QLatin1String("/")) continue;
        {
            // The small previews are written over, not only let go of
            Stmt t(prepare("SELECT thumb FROM files WHERE thumb <> '' AND (path = ?1 OR substr(path, 1, length(?1) + 1) = ?1 || '/')"));
            bind(t.s, 1, path);
            while (t.step()) zirah::scrubAndRemove(QFile::encodeName(col(t.s, 0)).constData());
        }
        removeUnder(path);
        Stmt s(prepare("DELETE FROM recent WHERE kind = 'file' AND (key = ?1 OR substr(key, 1, length(?1) + 1) = ?1 || '/')"));
        bind(s.s, 1, path);
        s.run();
    }
    commit();
    clean();
}

void Index::clean()
{
    if (kv(QStringLiteral("clean")).isEmpty()) {
        // Once, for an index from before deleted things were overwritten
        exec("INSERT INTO names(names) VALUES('optimize')");
        exec("INSERT INTO body(body) VALUES('optimize')");
        setKv(QStringLiteral("clean"), QStringLiteral("1"));
        exec("VACUUM");
    }
    exec("PRAGMA wal_checkpoint(TRUNCATE)");
}

QJsonObject Index::file(qint64 id, const Query &q)
{
    QVariantList binds{id};
    const QString sql = QStringLiteral("SELECT f.path, f.name, f.folder, f.kind, f.filter, f.size, f.mtime, f.title, f.thumb, f.meta, f.grp FROM files f WHERE f.id = ?")
                        + filterSql(q, binds);
    Stmt s(prepare(sql.toUtf8().constData()));
    if (!s) return {};
    bindAll(s.s, binds);
    if (!s.step()) return {};
    QJsonObject j = fileJson(col(s.s, 0), col(s.s, 1), col(s.s, 2), col(s.s, 3), col(s.s, 4), sqlite3_column_int64(s.s, 5), sqlite3_column_int64(s.s, 6));
    if (!col(s.s, 7).isEmpty()) j["title"] = col(s.s, 7);
    if (!col(s.s, 8).isEmpty()) j["thumb"] = col(s.s, 8);
    const QJsonObject meta = QJsonDocument::fromJson(col(s.s, 9).toUtf8()).object();
    if (!meta.isEmpty()) j["meta"] = meta;
    j["group"] = col(s.s, 10);
    return j;
}

qint64 Index::idOf(const QString &path)
{
    Stmt s(prepare("SELECT id FROM files WHERE path = ?"));
    bind(s.s, 1, path);
    return s.step() ? sqlite3_column_int64(s.s, 0) : 0;
}

QStringList Index::missing(qint64 id, const QStringList &words)
{
    QStringList out;
    for (const QString &w : words) {
        Stmt s(prepare("SELECT instr(zirah_fold(f.name), ?2) > 0 OR EXISTS (SELECT 1 FROM parts p JOIN body b ON b.rowid = p.id"
                       " WHERE p.file = f.id AND instr(zirah_fold(b.text), ?2) > 0) FROM files f WHERE f.id = ?1"));
        sqlite3_bind_int64(s.s, 1, id);
        bind(s.s, 2, zirah::fold(w));
        if (s.step() && !sqlite3_column_int(s.s, 0)) out << w;
    }
    return out;
}

QList<Index::Pending> Index::pending(int limit)
{
    QList<Pending> out;
    Stmt s(prepare("SELECT id, path, reader FROM files WHERE done = 0 ORDER BY mtime DESC LIMIT ?"));
    sqlite3_bind_int(s.s, 1, limit);
    while (s.step()) out.append({sqlite3_column_int64(s.s, 0), col(s.s, 1), col(s.s, 2)});
    return out;
}

int Index::pendingCount()
{
    Stmt s(prepare("SELECT count(*) FROM files WHERE done = 0"));
    return s.step() ? sqlite3_column_int(s.s, 0) : 0;
}

void Index::store(qint64 id, const QJsonObject &result, const QString &thumbPath)
{
    for (const char *sql : {"DELETE FROM body WHERE rowid IN (SELECT id FROM parts WHERE file = ?)", "DELETE FROM parts WHERE file = ?"}) {
        Stmt s(prepare(sql));
        sqlite3_bind_int64(s.s, 1, id);
        s.run();
    }
    const QJsonArray parts = result.value("parts").toArray();
    int n = 0;
    for (const QJsonValue &p : parts) {
        const QString text = p.toString();
        if (!text.trimmed().isEmpty()) {
            Stmt ip(prepare("INSERT INTO parts(file, n) VALUES (?, ?)"));
            sqlite3_bind_int64(ip.s, 1, id);
            sqlite3_bind_int(ip.s, 2, n);
            if (ip.run()) {
                Stmt ib(prepare("INSERT INTO body(rowid, text) VALUES (?, ?)"));
                sqlite3_bind_int64(ib.s, 1, sqlite3_last_insert_rowid(m_db));
                bind(ib.s, 2, text);
                ib.run();
            }
        }
        ++n;
    }
    QJsonObject meta = result.value("meta").toObject();
    if (result.contains("table")) meta["table"] = result.value("table");
    if (!meta.contains("pages") && parts.size() > 1) meta["pages"] = int(parts.size());
    Stmt u(prepare("UPDATE files SET done = 1, title = ?, meta = ?, thumb = ? WHERE id = ?"));
    bind(u.s, 1, result.value("title").toString());
    bind(u.s, 2, QString::fromUtf8(QJsonDocument(meta).toJson(QJsonDocument::Compact)));
    bind(u.s, 3, thumbPath);
    sqlite3_bind_int64(u.s, 4, id);
    u.run();
}

void Index::setDone(qint64 id, int done)
{
    Stmt u(prepare("UPDATE files SET done = ? WHERE id = ?"));
    sqlite3_bind_int(u.s, 1, done);
    sqlite3_bind_int64(u.s, 2, id);
    u.run();
}

QJsonObject Index::fileJson(const QString &path, const QString &name, const QString &folder, const QString &kindLabel, const QString &filter,
                            qint64 size, qint64 mtime)
{
    return {{"path", path}, {"name", name}, {"where", homeShort(folder)}, {"folder", folder}, {"kind", QObject::tr(kindLabel.toUtf8().constData())},   // (kept in English in the index: kinds.h)
            {"filter", filter}, {"size", double(size)}, {"mtime", double(mtime)}};
}

QJsonObject Index::search(const Query &q, int limit, bool inside)
{
    QJsonArray files, insideList;
    QSet<qint64> seen;
    int namesTotal = 0, insideTotal = 0;
    QStringList words = q.words;
    // ---- by name ----
    {
        QVariantList binds;
        QString sql;
        // (the trigram table needs three letters of each word, as folded: vowel marks don't count)
        const bool trigram = !words.isEmpty() && std::all_of(words.cbegin(), words.cend(), [](const QString &w) { return zirah::fold(w).size() >= 3; });
        if (trigram) {
            QStringList m;
            for (const QString &w : words) m << quoted(w);
            sql = QStringLiteral("SELECT f.id, f.path, f.name, f.folder, f.kind, f.filter, f.size, f.mtime, f.title, f.thumb FROM names"
                                 " JOIN files f ON f.id = names.rowid WHERE names MATCH ?");
            binds << m.join(QStringLiteral(" AND "));
        } else {
            sql = QStringLiteral("SELECT f.id, f.path, f.name, f.folder, f.kind, f.filter, f.size, f.mtime, f.title, f.thumb FROM files f WHERE 1");
            for (const QString &w : words) {
                sql += QStringLiteral(" AND instr(zirah_fold(f.name), ?) > 0");
                binds << zirah::fold(w);
            }
        }
        sql += filterSql(q, binds) + QStringLiteral(" LIMIT 400");
        Stmt s(prepare(sql.toUtf8().constData()));
        if (s) {
            bindAll(s.s, binds);
            struct Hit
            {
                int score;
                QJsonObject json;
                qint64 id;
            };
            QList<Hit> hits;
            while (s.step()) {
                const QString name = col(s.s, 2);
                const qint64 mtime = sqlite3_column_int64(s.s, 7);
                const int score = words.isEmpty() ? int(mtime / 86400) : nameScore(name, words, mtime);
                if (score < 0) continue;
                QJsonObject j = fileJson(col(s.s, 1), name, col(s.s, 3), col(s.s, 4), col(s.s, 5), sqlite3_column_int64(s.s, 6), mtime);
                if (!col(s.s, 8).isEmpty()) j["title"] = col(s.s, 8);
                if (!col(s.s, 9).isEmpty()) j["thumb"] = col(s.s, 9);
                j["score"] = score;
                hits.append({score, j, sqlite3_column_int64(s.s, 0)});
            }
            std::stable_sort(hits.begin(), hits.end(), [](const Hit &a, const Hit &b) { return a.score > b.score; });
            namesTotal = int(hits.size());
            for (const Hit &h : std::as_const(hits)) {
                if (files.size() >= limit) break;
                files.append(h.json);
                seen.insert(h.id);
            }
        }
    }
    // ---- by what's inside ----
    if (inside && !words.isEmpty()) {
        QStringList m;
        for (const QString &w : words) m << quoted(w) + QLatin1Char('*');
        QVariantList binds{m.join(QStringLiteral(" AND "))};
        const QString sql = QStringLiteral("SELECT f.id, f.path, f.name, f.folder, f.kind, f.filter, f.size, f.mtime, p.n,"
                                           " snippet(body, 0, char(1), char(2), '…', 14), bm25(body), f.meta, f.title, f.thumb"
                                           " FROM body JOIN parts p ON p.id = body.rowid JOIN files f ON f.id = p.file"
                                           " WHERE body MATCH ?")
                            + filterSql(q, binds) + QStringLiteral(" ORDER BY bm25(body) LIMIT 600");
        Stmt s(prepare(sql.toUtf8().constData()));
        if (s) {
            bindAll(s.s, binds);
            QHash<qint64, int> at;   // file → its place in the list
            while (s.step()) {
                const qint64 id = sqlite3_column_int64(s.s, 0);
                if (seen.contains(id)) continue;
                if (at.contains(id)) {
                    QJsonObject j = insideList[at.value(id)].toObject();
                    j["matches"] = j.value("matches").toInt() + 1;
                    insideList[at.value(id)] = j;
                    continue;
                }
                QJsonObject j = fileJson(col(s.s, 1), col(s.s, 2), col(s.s, 3), col(s.s, 4), col(s.s, 5), sqlite3_column_int64(s.s, 6),
                                         sqlite3_column_int64(s.s, 7));
                j["page"] = sqlite3_column_int(s.s, 8) + 1;
                j["snippet"] = col(s.s, 9).simplified();
                j["matches"] = 1;
                const QJsonObject meta = QJsonDocument::fromJson(col(s.s, 11).toUtf8()).object();
                if (meta.contains("pages")) j["pages"] = meta.value("pages");
                if (!col(s.s, 12).isEmpty()) j["title"] = col(s.s, 12);
                if (!col(s.s, 13).isEmpty()) j["thumb"] = col(s.s, 13);
                at.insert(id, int(insideList.size()));
                insideList.append(j);
            }
            insideTotal = int(insideList.size());
            while (insideList.size() > limit) insideList.removeLast();
        }
    }
    return {{"files", files}, {"inside", insideList}, {"filesTotal", namesTotal}, {"insideTotal", insideTotal}};
}

QJsonObject Index::preview(const QString &path, const QStringList &words)
{
    QJsonObject out;
    qint64 id = 0;
    {
        Stmt s(prepare("SELECT id, name, folder, kind, filter, size, mtime, title, meta, thumb, done FROM files WHERE path = ?"));
        bind(s.s, 1, path);
        if (!s.step()) return out;
        id = sqlite3_column_int64(s.s, 0);
        out = fileJson(path, col(s.s, 1), col(s.s, 2), col(s.s, 3), col(s.s, 4), sqlite3_column_int64(s.s, 5), sqlite3_column_int64(s.s, 6));
        if (!col(s.s, 7).isEmpty()) out["title"] = col(s.s, 7);
        const QJsonObject meta = QJsonDocument::fromJson(col(s.s, 8).toUtf8()).object();
        if (!meta.isEmpty()) out["meta"] = meta;
        if (!col(s.s, 9).isEmpty()) out["thumb"] = col(s.s, 9);
        out["done"] = sqlite3_column_int(s.s, 10);
    }
    QStringList m;
    for (const QString &w : words) m << quoted(w) + QLatin1Char('*');
    int total = 0, firstPage = -1;
    QString text;
    if (!m.isEmpty()) {
        Stmt s(prepare("SELECT p.n, highlight(body, 0, char(1), char(2)) FROM body JOIN parts p ON p.id = body.rowid"
                       " WHERE body MATCH ? AND p.file = ? ORDER BY p.n"));
        bind(s.s, 1, m.join(QStringLiteral(" AND ")));
        sqlite3_bind_int64(s.s, 2, id);
        while (s.step()) {
            const QString t = col(s.s, 1);
            total += int(t.count(QChar(1)));
            if (firstPage < 0) {
                firstPage = sqlite3_column_int(s.s, 0);
                text = t;
            }
        }
    }
    if (text.isEmpty()) {
        Stmt s(prepare("SELECT p.n, body.text FROM body JOIN parts p ON p.id = body.rowid WHERE p.file = ? ORDER BY p.n LIMIT 1"));
        sqlite3_bind_int64(s.s, 1, id);
        if (s.step()) {
            firstPage = sqlite3_column_int(s.s, 0);
            text = col(s.s, 1);
        }
    }
    // Around the first match: a page's worth before and after
    const qsizetype first = text.indexOf(QChar(1));
    if (first > 400) text = QStringLiteral("…") + text.mid(text.lastIndexOf(QLatin1Char('\n'), first - 300) + 1);
    if (text.size() > 5000) text = text.left(5000) + QStringLiteral("…");
    out["text"] = text;
    out["page"] = firstPage + 1;
    out["matches"] = total;
    return out;
}

QString Index::suggest(const QString &word)
{
    const QString w = zirah::fold(word);   // the words in bodyvocab are folded (foldtokenizer.h)
    if (w.size() < 3) return {};
    // Words that start the same way and are about as long; the one in most files wins
    auto distance = [](const QString &a, const QString &b) {
        QList<int> prev(b.size() + 1), cur(b.size() + 1);
        for (int j = 0; j <= b.size(); ++j) prev[j] = j;
        for (int i = 1; i <= a.size(); ++i) {
            cur[0] = i;
            for (int j = 1; j <= b.size(); ++j)
                cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
            std::swap(prev, cur);
        }
        return prev[b.size()];
    };
    Stmt s(prepare("SELECT term, doc FROM bodyvocab WHERE term >= ? AND term < ? AND length(term) BETWEEN ? AND ?"));
    bind(s.s, 1, w.left(1));
    bind(s.s, 2, w.left(1) + QChar(0xFFFF));
    sqlite3_bind_int(s.s, 3, int(w.size()) - 2);
    sqlite3_bind_int(s.s, 4, int(w.size()) + 2);
    QString best;
    int bestDist = 3, bestDocs = 0;
    while (s.step()) {
        const QString t = col(s.s, 0);
        if (t == w) return {};
        const int d = distance(w, t);
        const int docs = sqlite3_column_int(s.s, 1);
        if (d < bestDist || (d == bestDist && docs > bestDocs)) {
            best = t;
            bestDist = d;
            bestDocs = docs;
        }
    }
    return bestDist <= 2 ? best : QString();
}

Index::Counts Index::counts()
{
    Counts c;
    const QString home = QDir::homePath();
    QHash<QString, QJsonObject> folders;
    Stmt s(prepare("SELECT path, size, grp, done FROM files"));
    while (s.step()) {
        const QString path = col(s.s, 0);
        const qint64 size = sqlite3_column_int64(s.s, 1);
        const QString grp = col(s.s, 2);
        const int done = sqlite3_column_int(s.s, 3);
        if (grp == QLatin1String("folder")) continue;
        ++c.files;
        if (done == 1) ++c.read;
        else if (done == 0) ++c.waiting;
        else if (done == 2) ++c.failed;
        QJsonObject g = c.groups.value(grp).toObject();
        g["files"] = g.value("files").toInt() + 1;
        if (done == 1) g["read"] = g.value("read").toInt() + 1;
        g["bytes"] = g.value("bytes").toDouble() + double(size);
        c.groups[grp] = g;
        if (path.startsWith(home + QLatin1Char('/'))) {
            const QString rest = path.mid(home.size() + 1);
            const qsizetype slash = rest.indexOf(QLatin1Char('/'));
            const QString top = slash < 0 ? QStringLiteral("") : rest.left(slash);
            QJsonObject f = folders.value(top);
            f["files"] = f.value("files").toInt() + 1;
            f["bytes"] = f.value("bytes").toDouble() + double(size);
            QJsonObject by = f.value("groups").toObject();
            by[grp] = by.value(grp).toInt() + 1;
            f["groups"] = by;
            folders.insert(top, f);
        }
    }
    QList<QJsonObject> list;
    for (auto it = folders.begin(); it != folders.end(); ++it) {
        QJsonObject f = it.value();
        f["name"] = it.key().isEmpty() ? QStringLiteral("(home)") : it.key();
        f["path"] = it.key().isEmpty() ? home : home + QLatin1Char('/') + it.key();
        // Its main kind, for the map's colour
        QString main;
        int most = -1;
        const QJsonObject by = f.value("groups").toObject();
        for (auto g = by.begin(); g != by.end(); ++g)
            if (g.value().toInt() > most) { most = g.value().toInt(); main = g.key(); }
        f["group"] = main;
        f.remove("groups");
        list.append(f);
    }
    std::sort(list.begin(), list.end(), [](const QJsonObject &a, const QJsonObject &b) { return a.value("files").toInt() > b.value("files").toInt(); });
    for (const QJsonObject &f : std::as_const(list)) c.folders.append(f);
    return c;
}

qint64 Index::lastChange() { return kv(QStringLiteral("lastChange")).toLongLong(); }

void Index::noteUsed(const QString &kind, const QString &key, const QString &title, const QString &detail, qint64 at)
{
    Stmt s(prepare("INSERT INTO recent(kind, key, title, detail, at) VALUES (?,?,?,?,?)"
                   " ON CONFLICT(kind, key) DO UPDATE SET title = excluded.title, detail = excluded.detail, at = excluded.at"));
    bind(s.s, 1, kind);
    bind(s.s, 2, key);
    bind(s.s, 3, title);
    bind(s.s, 4, detail);
    sqlite3_bind_int64(s.s, 5, at);
    s.run();
}

QJsonArray Index::recent(const QString &kind, int limit, qint64 since)
{
    QJsonArray out;
    Stmt s(prepare("SELECT key, title, detail, at FROM recent WHERE kind = ? AND at >= ? ORDER BY at DESC LIMIT ?"));
    bind(s.s, 1, kind);
    sqlite3_bind_int64(s.s, 2, since);
    sqlite3_bind_int(s.s, 3, limit);
    while (s.step()) out.append(QJsonObject{{"key", col(s.s, 0)}, {"title", col(s.s, 1)}, {"detail", col(s.s, 2)}, {"at", double(sqlite3_column_int64(s.s, 3))}});
    return out;
}

void Index::clearRecent() { exec("DELETE FROM recent"); }

void Index::prune(qint64 olderThan)
{
    Stmt s(prepare("DELETE FROM recent WHERE at < ?"));
    sqlite3_bind_int64(s.s, 1, olderThan);
    s.run();
    Stmt w(prepare("DELETE FROM work WHERE hour < ?"));
    sqlite3_bind_int64(w.s, 1, QDateTime::currentSecsSinceEpoch() / 3600 - 24 * 8);
    w.run();
}

void Index::addWork(qint64 hour, qint64 cpuMs, int files)
{
    Stmt s(prepare("INSERT INTO work(hour, cpu, files) VALUES (?,?,?) ON CONFLICT(hour) DO UPDATE SET cpu = cpu + excluded.cpu, files = files + excluded.files"));
    sqlite3_bind_int64(s.s, 1, hour);
    sqlite3_bind_int64(s.s, 2, cpuMs);
    sqlite3_bind_int(s.s, 3, files);
    s.run();
}

QJsonArray Index::work(qint64 fromHour, int hours)
{
    QHash<qint64, QPair<qint64, int>> got;
    Stmt s(prepare("SELECT hour, cpu, files FROM work WHERE hour >= ? AND hour < ?"));
    sqlite3_bind_int64(s.s, 1, fromHour);
    sqlite3_bind_int64(s.s, 2, fromHour + hours);
    while (s.step()) got.insert(sqlite3_column_int64(s.s, 0), {sqlite3_column_int64(s.s, 1), sqlite3_column_int(s.s, 2)});
    QJsonArray out;
    for (int h = 0; h < hours; ++h) {
        const auto v = got.value(fromHour + h);
        out.append(QJsonObject{{"cpuMs", double(v.first)}, {"files", v.second}});
    }
    return out;
}

QString Index::kv(const QString &key)
{
    Stmt s(prepare("SELECT value FROM kv WHERE key = ?"));
    bind(s.s, 1, key);
    return s.step() ? col(s.s, 0) : QString();
}

void Index::setKv(const QString &key, const QString &value)
{
    Stmt s(prepare("INSERT INTO kv(key, value) VALUES (?, ?) ON CONFLICT(key) DO UPDATE SET value = excluded.value"));
    bind(s.s, 1, key);
    bind(s.s, 2, value);
    s.run();
}
