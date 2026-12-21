// SPDX-License-Identifier: GPL-3.0-or-later
#include "store.h"

#include <QDate>
#include <QDateTime>
#include <QHash>
#include <QMap>

#include <sqlite3.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace zirah::meaning
{
namespace
{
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

// Files whose words are worth reading: papers, notes, books, code; and the words seen in a picture
#define WORDS "f.grp IN ('text','pdf','office','code','ebook','photo') AND EXISTS (SELECT 1 FROM parts p WHERE p.file = f.id)"
#define PICTURE "f.grp = 'photo' AND f.thumb IS NOT NULL AND f.thumb <> ''"

constexpr const char *kTables[] = {
    "CREATE TABLE IF NOT EXISTS meaning(id INTEGER PRIMARY KEY, file INTEGER NOT NULL, part INTEGER NOT NULL, at INTEGER NOT NULL,"
    " len INTEGER NOT NULL, numbers BLOB NOT NULL)",
    "CREATE INDEX IF NOT EXISTS meaning_file ON meaning(file)",
    "CREATE TABLE IF NOT EXISTS meant(file INTEGER PRIMARY KEY, words INTEGER NOT NULL DEFAULT 0, picture INTEGER NOT NULL DEFAULT 0,"
    " topic TEXT, topichow REAL, x REAL, y REAL)",
    "CREATE INDEX IF NOT EXISTS meant_topic ON meant(topic, topichow)",
    "CREATE TABLE IF NOT EXISTS albums(file INTEGER NOT NULL, album TEXT NOT NULL, how REAL, PRIMARY KEY(file, album)) WITHOUT ROWID",
    "CREATE INDEX IF NOT EXISTS albums_album ON albums(album, how)",
    // The file goes: so does this. Its words go (changed, names only): so do the numbers made from them
    "CREATE TRIGGER IF NOT EXISTS meaning_file_gone AFTER DELETE ON files BEGIN"
    " DELETE FROM meaning WHERE file = OLD.id; DELETE FROM meant WHERE file = OLD.id; DELETE FROM albums WHERE file = OLD.id; END",
    "CREATE TRIGGER IF NOT EXISTS meaning_file_changed AFTER UPDATE OF done ON files WHEN NEW.done <> 1 BEGIN"
    " DELETE FROM meaning WHERE file = OLD.id; DELETE FROM meant WHERE file = OLD.id; DELETE FROM albums WHERE file = OLD.id; END",
    "CREATE TRIGGER IF NOT EXISTS meaning_part_gone AFTER DELETE ON parts BEGIN"
    " DELETE FROM meaning WHERE file = OLD.file AND part = OLD.id; UPDATE meant SET words = 0 WHERE file = OLD.file; END"};
}

Store::~Store() { close(); }

void Store::close()
{
    unload();
    if (m_db) sqlite3_update_hook(m_db, nullptr, nullptr);
    m_db = nullptr;
}

void Store::touched(void *self, int, const char *, const char *table, long long)
{
    if (strcmp(table, "meaning") == 0) static_cast<Store *>(self)->m_stale = true;
}

bool Store::exec(const char *sql)
{
    const int rc = sqlite3_exec(m_db, sql, nullptr, nullptr, nullptr);
    if (rc == SQLITE_OK) return true;
    if (rc == SQLITE_CORRUPT || rc == SQLITE_NOTADB) m_damaged = true;
    qWarning("zirah-search: %s (%.80s)", sqlite3_errmsg(m_db), sql);
    return false;
}

sqlite3_stmt *Store::prepare(const char *sql)
{
    sqlite3_stmt *s = nullptr;
    const int rc = sqlite3_prepare_v2(m_db, sql, -1, &s, nullptr);
    if (rc == SQLITE_OK) return s;
    if (rc == SQLITE_CORRUPT || rc == SQLITE_NOTADB) m_damaged = true;
    qWarning("zirah-search: %s (%.80s)", sqlite3_errmsg(m_db), sql);
    return nullptr;
}

bool Store::step(sqlite3_stmt *s)
{
    if (!s) return false;
    const int rc = sqlite3_step(s);
    if (rc == SQLITE_CORRUPT || rc == SQLITE_NOTADB) m_damaged = true;
    return rc == SQLITE_ROW;
}

void Store::run(sqlite3_stmt *s)
{
    step(s);
    sqlite3_finalize(s);
}

void Store::drop(sqlite3 *db)
{
    for (const char *sql : {"DROP TRIGGER IF EXISTS meaning_file_gone", "DROP TRIGGER IF EXISTS meaning_file_changed", "DROP TRIGGER IF EXISTS meaning_part_gone",
                            "DROP TABLE IF EXISTS meaning", "DROP TABLE IF EXISTS meant", "DROP TABLE IF EXISTS albums", "DELETE FROM kv WHERE key IN ('meaningVersion', 'meaningTopics', 'meaningOnce')"})
        sqlite3_exec(db, sql, nullptr, nullptr, nullptr);
}

void Store::forgetAll()
{
    if (!m_db) return;
    drop(m_db);
    close();
}

bool Store::open(sqlite3 *db, const QString &version)
{
    close();
    m_db = db;
    m_damaged = false;
    if (!db) return false;
    QString was;
    if (sqlite3_stmt *s = prepare("SELECT value FROM kv WHERE key = 'meaningVersion'")) {
        if (step(s)) was = col(s, 0);
        sqlite3_finalize(s);
    }
    if (!was.isEmpty() && was != version) drop(db);
    for (const char *sql : kTables)
        if (!exec(sql)) {
            m_db = nullptr;
            return false;
        }
    if (was != version) {
        sqlite3_stmt *s = prepare("INSERT INTO kv(key, value) VALUES ('meaningVersion', ?) ON CONFLICT(key) DO UPDATE SET value = excluded.value");
        if (s) bind(s, 1, version);
        run(s);
    }
    sqlite3_update_hook(db, &Store::touched, this);
    m_stale = true;
    return !m_damaged;
}

// ---- reading -------------------------------------------------------------------------------------

QList<Store::Waiting> Store::waiting(bool pictures, int limit)
{
    QList<Waiting> out;
    sqlite3_stmt *s = prepare("SELECT f.id, f.path, f.name, f.title, f.thumb,"
                              " (coalesce(m.words, 0) = 0 AND " WORDS ") AS w, (?1 AND coalesce(m.picture, 0) = 0 AND " PICTURE ") AS p"
                              " FROM files f LEFT JOIN meant m ON m.file = f.id"
                              " WHERE f.done = 1 AND (w OR p) ORDER BY f.mtime DESC LIMIT ?2");
    if (!s) return out;
    sqlite3_bind_int(s, 1, pictures);
    sqlite3_bind_int(s, 2, limit);
    while (step(s)) out.append({sqlite3_column_int64(s, 0), col(s, 1), col(s, 2), col(s, 3), col(s, 4), sqlite3_column_int(s, 5) != 0, sqlite3_column_int(s, 6) != 0});
    sqlite3_finalize(s);
    return out;
}

QList<Store::Part> Store::partsOf(qint64 file)
{
    QList<Part> out;
    sqlite3_stmt *s = prepare("SELECT p.id, p.n, b.text FROM parts p JOIN body b ON b.rowid = p.id WHERE p.file = ? ORDER BY p.n");
    if (!s) return out;
    sqlite3_bind_int64(s, 1, file);
    while (step(s)) out.append({sqlite3_column_int64(s, 0), sqlite3_column_int(s, 1), col(s, 2)});
    sqlite3_finalize(s);
    return out;
}

QString Store::partText(qint64 part, int *n)
{
    QString out;
    sqlite3_stmt *s = prepare("SELECT b.text, p.n FROM parts p JOIN body b ON b.rowid = p.id WHERE p.id = ?");
    if (!s) return out;
    sqlite3_bind_int64(s, 1, part);
    if (step(s)) {
        out = col(s, 0);
        if (n) *n = sqlite3_column_int(s, 1);
    }
    sqlite3_finalize(s);
    return out;
}

void Store::place(qint64 file, const Vec &v, bool picture, const TopicSpace &space)
{
    if (!space.ready()) return;
    float topicHow = 0;
    int topic = space.closest(v, picture, &topicHow);
    // A program's own text is code, whatever it's about
    if (sqlite3_stmt *c = prepare("SELECT grp = 'code' FROM files WHERE id = ?")) {
        sqlite3_bind_int64(c, 1, file);
        if (step(c) && sqlite3_column_int(c, 0)) topic = topicIndex(QStringLiteral("code"));
        sqlite3_finalize(c);
    }
    // Its place in its topic's cloud: closer to the middle the closer it is, and
    // turned by two of its own numbers, so things alike lie beside each other
    float a = 0, b = 0;
    for (int i = 0; i < kNumbers; ++i) {
        a += v[size_t(i)] * ((i * 2654435761u >> 7) & 1 ? 1.0f : -1.0f);
        b += v[size_t(i)] * ((i * 2246822519u >> 11) & 1 ? 1.0f : -1.0f);
    }
    const float length = std::max(1e-4f, std::sqrt(a * a + b * b));
    const float far = std::clamp(0.35f + length * 0.45f, 0.1f, 1.0f);
    sqlite3_stmt *s = prepare("UPDATE meant SET topic = ?, topichow = ?, x = ?, y = ? WHERE file = ?");
    if (!s) return;
    if (topic >= 0) bind(s, 1, QString::fromLatin1(topics()[topic].id));
    sqlite3_bind_double(s, 2, double(topicHow));
    sqlite3_bind_double(s, 3, double(a / length * far));
    sqlite3_bind_double(s, 4, double(b / length * far));
    sqlite3_bind_int64(s, 5, file);
    run(s);
    if (!picture) return;
    s = prepare("DELETE FROM albums WHERE file = ?");
    if (s) sqlite3_bind_int64(s, 1, file);
    run(s);
    for (const auto &[album, how] : space.albums(v)) {
        s = prepare("INSERT INTO albums(file, album, how) VALUES (?, ?, ?)");
        if (!s) return;
        sqlite3_bind_int64(s, 1, file);
        bind(s, 2, QString::fromLatin1(topics()[album].id));
        sqlite3_bind_double(s, 3, double(how));
        run(s);
    }
}

void Store::putWords(qint64 file, const QList<Read> &passages, const TopicSpace &space)
{
    exec("SAVEPOINT meaning");
    sqlite3_stmt *d = prepare("DELETE FROM meaning WHERE file = ? AND part <> 0");
    if (d) sqlite3_bind_int64(d, 1, file);
    run(d);
    Vec all{};
    for (const Read &r : passages) {
        sqlite3_stmt *s = prepare("INSERT INTO meaning(file, part, at, len, numbers) SELECT ?1, ?2, ?3, ?4, ?5 WHERE EXISTS (SELECT 1 FROM parts WHERE id = ?2 AND file = ?1)");
        if (!s) break;
        const QByteArray packed = pack(r.numbers);
        sqlite3_bind_int64(s, 1, file);
        sqlite3_bind_int64(s, 2, r.part);
        sqlite3_bind_int(s, 3, r.at);
        sqlite3_bind_int(s, 4, r.length);
        sqlite3_bind_blob(s, 5, packed.constData(), int(packed.size()), SQLITE_TRANSIENT);
        run(s);
        for (int i = 0; i < kNumbers; ++i) all[size_t(i)] += r.numbers[size_t(i)];
    }
    // (only for a file that's still there: it can go while the engine thinks)
    sqlite3_stmt *u = prepare("INSERT INTO meant(file, words) SELECT ?1, 1 WHERE EXISTS (SELECT 1 FROM files WHERE id = ?1 AND done = 1)"
                              " ON CONFLICT(file) DO UPDATE SET words = 1");
    if (u) sqlite3_bind_int64(u, 1, file);
    run(u);
    bool pictureToo = false;
    if (sqlite3_stmt *p = prepare("SELECT picture FROM meant WHERE file = ?")) {
        sqlite3_bind_int64(p, 1, file);
        pictureToo = step(p) && sqlite3_column_int(p, 0) == 1;
        sqlite3_finalize(p);
    }
    // A picture is placed by what's in it, not by the words seen in it
    if (!pictureToo && unit(&all)) place(file, all, false, space);
    exec("RELEASE meaning");
}

void Store::putPicture(qint64 file, const Vec &numbers, const TopicSpace &space)
{
    exec("SAVEPOINT meaning");
    sqlite3_stmt *d = prepare("DELETE FROM meaning WHERE file = ? AND part = 0");
    if (d) sqlite3_bind_int64(d, 1, file);
    run(d);
    const QByteArray packed = pack(numbers);
    sqlite3_stmt *s = prepare("INSERT INTO meaning(file, part, at, len, numbers) SELECT ?1, 0, 0, 0, ?2 WHERE EXISTS (SELECT 1 FROM files WHERE id = ?1 AND done = 1)");
    if (s) {
        sqlite3_bind_int64(s, 1, file);
        sqlite3_bind_blob(s, 2, packed.constData(), int(packed.size()), SQLITE_TRANSIENT);
    }
    run(s);
    sqlite3_stmt *u = prepare("INSERT INTO meant(file, picture) SELECT ?1, 1 WHERE EXISTS (SELECT 1 FROM files WHERE id = ?1 AND done = 1)"
                              " ON CONFLICT(file) DO UPDATE SET picture = 1");
    if (u) sqlite3_bind_int64(u, 1, file);
    run(u);
    place(file, numbers, true, space);
    exec("RELEASE meaning");
}

void Store::couldnt(qint64 file, bool picture)
{
    sqlite3_stmt *u = prepare(picture ? "INSERT INTO meant(file, picture) VALUES (?, 2) ON CONFLICT(file) DO UPDATE SET picture = 2"
                                      : "INSERT INTO meant(file, words) VALUES (?, 2) ON CONFLICT(file) DO UPDATE SET words = 2");
    if (u) sqlite3_bind_int64(u, 1, file);
    run(u);
}

void Store::forgetPictures()
{
    exec("SAVEPOINT meaning");
    exec("DELETE FROM meaning WHERE part = 0");
    exec("UPDATE meant SET topic = NULL, topichow = NULL WHERE picture = 1");
    exec("UPDATE meant SET picture = 0");
    exec("DELETE FROM albums WHERE 1");
    exec("RELEASE meaning");
    m_stale = true;
}

void Store::sortAgain(const TopicSpace &space)
{
    if (!space.ready()) return;
    QList<QPair<qint64, bool>> files;
    if (sqlite3_stmt *s = prepare("SELECT file, picture = 1 FROM meant WHERE words = 1 OR picture = 1")) {
        while (step(s)) files.append({sqlite3_column_int64(s, 0), sqlite3_column_int(s, 1) != 0});
        sqlite3_finalize(s);
    }
    exec("SAVEPOINT meaning");
    for (const auto &[file, picture] : std::as_const(files)) {
        Vec v;
        if (numbersOf(file, picture, &v)) place(file, v, picture, space);
    }
    exec("RELEASE meaning");
}

// ---- searching -------------------------------------------------------------------------------------

void Store::unload()
{
    m_words.clear();
    m_words.squeeze();
    m_pictures.clear();
    m_pictures.squeeze();
    m_wordNumbers = {};
    m_pictureNumbers = {};
    m_loaded = false;
}

void Store::load()
{
    if (m_loaded && !m_stale) return;
    unload();
    sqlite3_stmt *s = prepare("SELECT file, part, at, len, numbers FROM meaning");
    if (!s) return;
    while (step(s)) {
        if (sqlite3_column_bytes(s, 4) != kNumbers) continue;
        const qint64 part = sqlite3_column_int64(s, 1);
        const auto *n = static_cast<const char *>(sqlite3_column_blob(s, 4));
        (part ? m_words : m_pictures).append({sqlite3_column_int64(s, 0), part, sqlite3_column_int(s, 2), sqlite3_column_int(s, 3)});
        (part ? m_wordNumbers : m_pictureNumbers).append(n, kNumbers);
    }
    sqlite3_finalize(s);
    m_loaded = true;
    m_stale = false;
}

QList<Store::Hit> Store::closest(const Vec &to, bool pictures, int limit)
{
    QList<Hit> out;
    if (!m_db) return out;
    load();
    const QList<Row> &rows = pictures ? m_pictures : m_words;
    const QByteArray &numbers = pictures ? m_pictureNumbers : m_wordNumbers;
    QList<float> close(rows.size());
    closeness(to, numbers.constData(), rows.size(), close.data());
    QHash<qint64, qsizetype> best;
    best.reserve(rows.size());
    for (qsizetype i = 0; i < rows.size(); ++i) {
        auto it = best.find(rows[i].file);
        if (it == best.end()) best.insert(rows[i].file, i);
        else if (close[i] > close[*it]) *it = i;
    }
    QList<qsizetype> order = best.values();
    const qsizetype count = qMin<qsizetype>(limit, order.size());
    std::partial_sort(order.begin(), order.begin() + count, order.end(), [&](qsizetype a, qsizetype b) { return close[a] != close[b] ? close[a] > close[b] : rows[a].file > rows[b].file; });
    out.reserve(count);
    for (qsizetype i = 0; i < count; ++i) {
        const Row &r = rows[order[i]];
        out.append({r.file, r.part, r.at, r.length, pictures, close[order[i]]});
    }
    return out;
}

QList<Store::Hit> Store::within(qint64 file, const Vec &to)
{
    QList<Hit> out;
    if (!m_db) return out;
    sqlite3_stmt *s = prepare("SELECT part, at, len, numbers FROM meaning WHERE file = ? AND part <> 0");
    if (!s) return out;
    sqlite3_bind_int64(s, 1, file);
    while (step(s))
        if (sqlite3_column_bytes(s, 3) == kNumbers)
            out.append({file, sqlite3_column_int64(s, 0), sqlite3_column_int(s, 1), sqlite3_column_int(s, 2), false,
                        closeness(to, static_cast<const char *>(sqlite3_column_blob(s, 3)))});
    sqlite3_finalize(s);
    std::sort(out.begin(), out.end(), [](const Hit &a, const Hit &b) { return a.close > b.close; });
    return out;
}

bool Store::numbersOf(qint64 file, bool picture, Vec *out)
{
    if (!m_db) return false;
    sqlite3_stmt *s = prepare(picture ? "SELECT numbers FROM meaning WHERE file = ? AND part = 0" : "SELECT numbers FROM meaning WHERE file = ? AND part <> 0");
    if (!s) return false;
    sqlite3_bind_int64(s, 1, file);
    out->fill(0);
    int n = 0;
    while (step(s)) {
        if (sqlite3_column_bytes(s, 0) != kNumbers) continue;
        const Vec v = unpack(static_cast<const char *>(sqlite3_column_blob(s, 0)));
        for (int i = 0; i < kNumbers; ++i) (*out)[size_t(i)] += v[size_t(i)];
        ++n;
    }
    sqlite3_finalize(s);
    return n > 0 && unit(out);
}

// ---- what it knows ---------------------------------------------------------------------------------

Store::Counts Store::counts(bool pictures)
{
    Counts c;
    if (!m_db) return c;
    const int thisYear = QDate::currentDate().year();
    struct Year
    {
        int files = 0, read = 0;
    };
    QMap<int, Year> years;   // 0: older than the last three
    struct Cloud
    {
        int files = 0;
        QJsonArray dots;
    };
    QHash<QString, Cloud> clouds;
    sqlite3_stmt *s = prepare("SELECT f.mtime, f.done, (f.done = 0 AND f.grp <> 'photo') OR (" WORDS ") AS w, ?1 AND (f.done = 0 OR f.thumb <> '') AND f.grp = 'photo' AS p,"
                              " coalesce(m.words, 0), coalesce(m.picture, 0), m.topic, m.x, m.y"
                              " FROM files f LEFT JOIN meant m ON m.file = f.id"
                              " WHERE f.done IN (0, 1) AND f.reader <> '' AND f.grp IN ('text','pdf','office','code','ebook','photo')");
    if (s) {
        sqlite3_bind_int(s, 1, pictures);
        while (step(s)) {
            const bool w = sqlite3_column_int(s, 2), p = sqlite3_column_int(s, 3);
            if (!w && !p) continue;
            const int words = sqlite3_column_int(s, 4), picture = sqlite3_column_int(s, 5);
            const bool read = sqlite3_column_int(s, 1) == 1 && (!w || words) && (!p || picture);
            const int y = QDateTime::fromSecsSinceEpoch(sqlite3_column_int64(s, 0)).date().year();
            Year &year = years[y > thisYear - 3 ? qMin(y, thisYear) : 0];
            ++year.files;
            ++c.files;
            if (read) {
                ++year.read;
                ++c.read;
            }
            if (words == 1) ++c.words;
            if (picture == 1) ++c.pictures;
            const QString topic = col(s, 6);
            if (!topic.isEmpty()) {
                Cloud &cloud = clouds[topic];
                ++cloud.files;
                // A dot for each, as many as still look like dots
                if (cloud.dots.size() < 56) cloud.dots.append(QJsonArray{qRound(sqlite3_column_double(s, 7) * 1000) / 1000.0, qRound(sqlite3_column_double(s, 8) * 1000) / 1000.0});
            }
        }
        sqlite3_finalize(s);
    }
    for (auto it = years.constEnd(); it != years.constBegin();) {
        --it;
        c.years.append(QJsonObject{{"year", it.key()}, {"files", it->files}, {"read", it->read}});
    }
    for (const Topic &t : topics()) {
        if (!t.group) continue;
        const Cloud cloud = clouds.value(QString::fromLatin1(t.id));
        c.topics.append(QJsonObject{{"id", t.id}, {"label", topicLabel(t)}, {"colour", t.colour}, {"x", double(t.x)}, {"y", double(t.y)}, {"files", cloud.files}, {"dots", cloud.dots}});
    }
    if (sqlite3_stmt *n = prepare("SELECT count(*) FROM meaning WHERE part <> 0")) {
        if (step(n)) c.passages = sqlite3_column_int(n, 0);
        sqlite3_finalize(n);
    }
    return c;
}

QList<qint64> Store::inTopic(const QString &id, bool album, int limit, int *total)
{
    QList<qint64> out;
    if (!m_db) return out;
    if (total) {
        *total = 0;
        if (sqlite3_stmt *n = prepare(album ? "SELECT count(*) FROM albums WHERE album = ?" : "SELECT count(*) FROM meant WHERE topic = ?")) {
            bind(n, 1, id);
            if (step(n)) *total = sqlite3_column_int(n, 0);
            sqlite3_finalize(n);
        }
    }
    sqlite3_stmt *s = prepare(album ? "SELECT file FROM albums WHERE album = ? ORDER BY how DESC LIMIT ?" : "SELECT file FROM meant WHERE topic = ? ORDER BY topichow DESC LIMIT ?");
    if (!s) return out;
    bind(s, 1, id);
    sqlite3_bind_int(s, 2, limit);
    while (step(s)) out.append(sqlite3_column_int64(s, 0));
    sqlite3_finalize(s);
    return out;
}

QJsonArray Store::albums(int covers)
{
    QJsonArray out;
    if (!m_db) return out;
    for (const Topic &t : topics()) {
        if (!t.album) continue;
        int total = 0;
        const QList<qint64> files = inTopic(QString::fromLatin1(t.id), true, covers, &total);
        if (total == 0) continue;
        QJsonArray shown;
        for (qint64 f : files) {
            sqlite3_stmt *s = prepare("SELECT thumb, path FROM files WHERE id = ?");
            if (!s) break;
            sqlite3_bind_int64(s, 1, f);
            if (step(s)) shown.append(QJsonObject{{"thumb", col(s, 0)}, {"path", col(s, 1)}});
            sqlite3_finalize(s);
        }
        out.append(QJsonObject{{"id", t.id}, {"label", topicLabel(t)}, {"files", total}, {"covers", shown}});
    }
    return out;
}

qint64 Store::bytes()
{
    if (!m_db) return 0;
    qint64 n = 0;
    // Rows and their numbers, their place in the lists, and each file's topic
    // and place on the map (10,000 passages and 10,000 pictures: 6.4 MB without topics)
    if (sqlite3_stmt *s = prepare("SELECT (SELECT count(*) FROM meaning), (SELECT count(*) FROM meant)")) {
        if (step(s)) n = sqlite3_column_int64(s, 0) * (kNumbers + 34) + sqlite3_column_int64(s, 1) * 80;
        sqlite3_finalize(s);
    }
    return n;
}
}
