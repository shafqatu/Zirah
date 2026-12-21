#include "store.h"

#include "ical.h"
#include "vcard.h"

#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>

#include <sqlite3.h>

namespace pim
{
namespace
{
// A prepared statement that binds by position and finalizes itself
class Q
{
  public:
    Q(sqlite3 *db, const char *sql) : m_db(db)
    {
        if (sqlite3_prepare_v2(db, sql, -1, &m_st, nullptr) != SQLITE_OK) {
            qWarning("zirah-pim: %s: %s", sql, sqlite3_errmsg(db));
            m_st = nullptr;
        }
    }
    ~Q() { if (m_st) sqlite3_finalize(m_st); }
    Q(const Q &) = delete;
    Q &operator=(const Q &) = delete;
    Q &b(const QString &s)
    {
        const QByteArray u = s.toUtf8();
        if (m_st) sqlite3_bind_text(m_st, ++m_i, u.constData(), int(u.size()), SQLITE_TRANSIENT);
        return *this;
    }
    Q &b(const char *s) { return b(QString::fromUtf8(s)); }
    Q &b(const QByteArray &bytes)
    {
        if (m_st) sqlite3_bind_blob(m_st, ++m_i, bytes.constData(), int(bytes.size()), SQLITE_TRANSIENT);
        return *this;
    }
    Q &b(qint64 v) { if (m_st) sqlite3_bind_int64(m_st, ++m_i, v); return *this; }
    Q &b(int v) { return b(qint64(v)); }
    Q &b(bool v) { return b(qint64(v ? 1 : 0)); }
    bool step() { return m_st && sqlite3_step(m_st) == SQLITE_ROW; }
    bool run() { return m_st && sqlite3_step(m_st) == SQLITE_DONE; }
    QString s(int c) const { const auto *t = sqlite3_column_text(m_st, c); return t ? QString::fromUtf8(reinterpret_cast<const char *>(t)) : QString(); }
    QByteArray blob(int c) const
    {
        const void *p = sqlite3_column_blob(m_st, c);
        return p ? QByteArray(static_cast<const char *>(p), sqlite3_column_bytes(m_st, c)) : QByteArray();
    }
    qint64 i(int c) const { return sqlite3_column_int64(m_st, c); }

  private:
    sqlite3 *m_db;
    sqlite3_stmt *m_st = nullptr;
    int m_i = 0;
};

const char *kSchema = R"(
PRAGMA journal_mode=WAL;
PRAGMA synchronous=NORMAL;
PRAGMA foreign_keys=ON;
CREATE TABLE IF NOT EXISTS collections(
  id TEXT PRIMARY KEY, account TEXT NOT NULL, kind TEXT NOT NULL, source TEXT NOT NULL, url TEXT, name TEXT, color TEXT,
  description TEXT, readonly INTEGER DEFAULT 0, enabled INTEGER DEFAULT 1, ctag TEXT, synctoken TEXT, sort INTEGER DEFAULT 0,
  synced INTEGER DEFAULT 0);
CREATE TABLE IF NOT EXISTS events(
  row INTEGER PRIMARY KEY, collection TEXT NOT NULL REFERENCES collections(id) ON DELETE CASCADE, href TEXT, etag TEXT,
  uid TEXT NOT NULL, ics BLOB NOT NULL, dirty INTEGER DEFAULT 0, start INTEGER, until INTEGER, recurring INTEGER, allday INTEGER,
  summary TEXT, location TEXT, UNIQUE(collection, uid));
CREATE INDEX IF NOT EXISTS events_time ON events(start, until);
CREATE INDEX IF NOT EXISTS events_uid ON events(uid);
CREATE TABLE IF NOT EXISTS cards(
  row INTEGER PRIMARY KEY, collection TEXT NOT NULL REFERENCES collections(id) ON DELETE CASCADE, href TEXT, etag TEXT,
  uid TEXT NOT NULL, vcf BLOB NOT NULL, dirty INTEGER DEFAULT 0, name TEXT, sortkey TEXT, emails TEXT, phones TEXT, org TEXT,
  birthday TEXT, favourite INTEGER DEFAULT 0, hasphoto INTEGER DEFAULT 0, UNIQUE(collection, uid));
CREATE INDEX IF NOT EXISTS cards_uid ON cards(uid);
CREATE TABLE IF NOT EXISTS photos(uid TEXT PRIMARY KEY, data BLOB);
CREATE TABLE IF NOT EXISTS favourites(uid TEXT PRIMARY KEY);
CREATE TABLE IF NOT EXISTS written(email TEXT PRIMARY KEY, name TEXT, last INTEGER, count INTEGER DEFAULT 1);
CREATE TABLE IF NOT EXISTS devices(key TEXT PRIMARY KEY, card TEXT, name TEXT, linked INTEGER);
CREATE TABLE IF NOT EXISTS links(a TEXT, b TEXT, PRIMARY KEY(a, b));
CREATE TABLE IF NOT EXISTS notsame(a TEXT, b TEXT, PRIMARY KEY(a, b));
CREATE TABLE IF NOT EXISTS reminded(key TEXT PRIMARY KEY, at INTEGER);
CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY, value TEXT);
CREATE TABLE IF NOT EXISTS traffic(account TEXT, day TEXT, bytes INTEGER, PRIMARY KEY(account, day));
)";

EventRow eventFrom(const Q &q)
{
    EventRow e;
    e.row = q.i(0);
    e.collection = q.s(1);
    e.href = q.s(2);
    e.etag = q.s(3);
    e.uid = q.s(4);
    e.ics = q.blob(5);
    e.dirty = int(q.i(6));
    e.start = q.i(7);
    e.until = q.i(8);
    e.recurring = q.i(9) != 0;
    e.allDay = q.i(10) != 0;
    e.summary = q.s(11);
    e.location = q.s(12);
    return e;
}
#define EVENT_COLS "row, collection, href, etag, uid, ics, dirty, start, until, recurring, allday, summary, location"

CardRow cardFrom(const Q &q)
{
    CardRow c;
    c.row = q.i(0);
    c.collection = q.s(1);
    c.href = q.s(2);
    c.etag = q.s(3);
    c.uid = q.s(4);
    c.vcf = q.blob(5);
    c.dirty = int(q.i(6));
    c.name = q.s(7);
    c.sortKey = q.s(8);
    c.emails = q.s(9);
    c.phones = q.s(10);
    c.org = q.s(11);
    c.birthday = q.s(12);
    c.favourite = q.i(13) != 0;
    c.hasPhoto = q.i(14) != 0;
    return c;
}
#define CARD_COLS "row, collection, href, etag, uid, vcf, dirty, name, sortkey, emails, phones, org, birthday, " \
                  "EXISTS(SELECT 1 FROM favourites f WHERE f.uid = cards.uid), hasphoto"

Collection collectionFrom(const Q &q)
{
    Collection c;
    c.id = q.s(0);
    c.account = q.s(1);
    c.kind = q.s(2);
    c.source = q.s(3);
    c.url = q.s(4);
    c.name = q.s(5);
    c.color = q.s(6);
    c.description = q.s(7);
    c.readOnly = q.i(8) != 0;
    c.enabled = q.i(9) != 0;
    c.ctag = q.s(10);
    c.syncToken = q.s(11);
    c.sort = int(q.i(12));
    c.synced = q.i(13);
    return c;
}
#define COLLECTION_COLS "id, account, kind, source, url, name, color, description, readonly, enabled, ctag, synctoken, sort, synced"
}

Store::~Store()
{
    if (m_db) sqlite3_close(m_db);
}

QString Store::defaultPath()
{
    const QString env = qEnvironmentVariable("ZIRAH_PIM_DB");
    if (!env.isEmpty()) return env;
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/zirah/pim/pim.sqlite");
}

bool Store::open(const QString &path, QString *error)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile::setPermissions(QFileInfo(path).absolutePath(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    if (sqlite3_open_v2(path.toUtf8().constData(), &m_db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, nullptr) != SQLITE_OK) {
        if (error) *error = QString::fromUtf8(sqlite3_errmsg(m_db));
        return false;
    }
    sqlite3_busy_timeout(m_db, 5000);
    if (!exec(kSchema)) {
        if (error) *error = QString::fromUtf8(sqlite3_errmsg(m_db));
        return false;
    }
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

bool Store::exec(const char *sql) const
{
    char *err = nullptr;
    if (sqlite3_exec(m_db, sql, nullptr, nullptr, &err) != SQLITE_OK) {
        qWarning("zirah-pim: %s", err ? err : "sqlite error");
        sqlite3_free(err);
        return false;
    }
    return true;
}

void Store::begin() { exec("BEGIN"); }
void Store::commit() { exec("COMMIT"); }

// ---- collections ----

QList<Collection> Store::collections(const QString &kind) const
{
    QList<Collection> out;
    Q q(m_db, kind.isEmpty() ? "SELECT " COLLECTION_COLS " FROM collections ORDER BY sort, name"
                             : "SELECT " COLLECTION_COLS " FROM collections WHERE kind = ? ORDER BY sort, name");
    if (!kind.isEmpty()) q.b(kind);
    while (q.step()) out << collectionFrom(q);
    return out;
}

std::optional<Collection> Store::collection(const QString &id) const
{
    Q q(m_db, "SELECT " COLLECTION_COLS " FROM collections WHERE id = ?");
    q.b(id);
    if (q.step()) return collectionFrom(q);
    return std::nullopt;
}

void Store::putCollection(const Collection &c)
{
    Q q(m_db, "INSERT INTO collections(" COLLECTION_COLS ") VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?) "
              "ON CONFLICT(id) DO UPDATE SET account=excluded.account, kind=excluded.kind, source=excluded.source, url=excluded.url, "
              "name=excluded.name, color=excluded.color, description=excluded.description, readonly=excluded.readonly, "
              "enabled=excluded.enabled, ctag=excluded.ctag, synctoken=excluded.synctoken, sort=excluded.sort, synced=excluded.synced");
    q.b(c.id).b(c.account).b(c.kind).b(c.source).b(c.url).b(c.name).b(c.color).b(c.description).b(c.readOnly).b(c.enabled)
        .b(c.ctag).b(c.syncToken).b(c.sort).b(c.synced);
    q.run();
}

void Store::removeCollection(const QString &id)
{
    { Q q(m_db, "DELETE FROM events WHERE collection = ?"); q.b(id).run(); }
    { Q q(m_db, "DELETE FROM cards WHERE collection = ?"); q.b(id).run(); }
    { Q q(m_db, "DELETE FROM collections WHERE id = ?"); q.b(id).run(); }
    exec("DELETE FROM photos WHERE uid NOT IN (SELECT uid FROM cards)");
}

void Store::removeAccount(const QString &account)
{
    for (const Collection &c : collections())
        if (c.account == account) removeCollection(c.id);
}

// ---- events ----

QList<EventRow> Store::eventsBetween(qint64 from, qint64 to, const QStringList &collections) const
{
    QList<EventRow> out;
    Q q(m_db, "SELECT " EVENT_COLS " FROM events WHERE dirty < 2 AND start < ? AND until > ?");
    q.b(to).b(from);
    while (q.step()) {
        EventRow e = eventFrom(q);
        if (collections.isEmpty() || collections.contains(e.collection)) out << e;
    }
    return out;
}

std::optional<EventRow> Store::event(const QString &collection, const QString &uid) const
{
    Q q(m_db, "SELECT " EVENT_COLS " FROM events WHERE collection = ? AND uid = ?");
    q.b(collection).b(uid);
    if (q.step()) return eventFrom(q);
    return std::nullopt;
}

std::optional<EventRow> Store::eventByHref(const QString &collection, const QString &href) const
{
    Q q(m_db, "SELECT " EVENT_COLS " FROM events WHERE collection = ? AND href = ?");
    q.b(collection).b(href);
    if (q.step()) return eventFrom(q);
    return std::nullopt;
}

QList<EventRow> Store::events(const QString &collection, bool withRemoved) const
{
    QList<EventRow> out;
    Q q(m_db, withRemoved ? "SELECT " EVENT_COLS " FROM events WHERE collection = ?" : "SELECT " EVENT_COLS " FROM events WHERE collection = ? AND dirty < 2");
    q.b(collection);
    while (q.step()) out << eventFrom(q);
    return out;
}

QList<EventRow> Store::eventsWithUid(const QString &uid) const
{
    QList<EventRow> out;
    Q q(m_db, "SELECT " EVENT_COLS " FROM events WHERE uid = ? AND dirty < 2");
    q.b(uid);
    while (q.step()) out << eventFrom(q);
    return out;
}

QList<EventRow> Store::dirtyEvents(const QString &collection) const
{
    QList<EventRow> out;
    Q q(m_db, "SELECT " EVENT_COLS " FROM events WHERE collection = ? AND dirty > 0");
    q.b(collection);
    while (q.step()) out << eventFrom(q);
    return out;
}

QList<EventRow> Store::searchEvents(const QString &text, int limit) const
{
    QList<EventRow> out;
    Q q(m_db, "SELECT " EVENT_COLS " FROM events WHERE dirty < 2 AND (summary LIKE ? ESCAPE '\\' OR location LIKE ? ESCAPE '\\') "
              "ORDER BY start DESC LIMIT ?");
    QString pat = text;
    pat.replace("\\", "\\\\").replace("%", "\\%").replace("_", "\\_");
    pat = "%" + pat + "%";
    q.b(pat).b(pat).b(limit);
    while (q.step()) out << eventFrom(q);
    return out;
}

void Store::putEvent(EventRow &e)
{
    const QList<ical::Summary> s = ical::summarize(e.ics);
    if (!s.isEmpty()) {
        const ical::Summary &f = s.first();
        if (e.uid.isEmpty()) e.uid = f.uid;
        e.start = f.start;
        e.until = f.until;
        e.recurring = f.recurring;
        e.allDay = f.allDay;
        e.summary = f.summary;
        e.location = f.location;
    }
    if (e.uid.isEmpty()) return;
    Q q(m_db, "INSERT INTO events(collection, href, etag, uid, ics, dirty, start, until, recurring, allday, summary, location) "
              "VALUES(?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(collection, uid) DO UPDATE SET href=excluded.href, etag=excluded.etag, "
              "ics=excluded.ics, dirty=excluded.dirty, start=excluded.start, until=excluded.until, recurring=excluded.recurring, "
              "allday=excluded.allday, summary=excluded.summary, location=excluded.location");
    q.b(e.collection).b(e.href).b(e.etag).b(e.uid).b(e.ics).b(e.dirty).b(e.start).b(e.until).b(e.recurring).b(e.allDay).b(e.summary).b(e.location);
    q.run();
}

void Store::removeEvent(const QString &collection, const QString &uid)
{
    Q q(m_db, "DELETE FROM events WHERE collection = ? AND uid = ?");
    q.b(collection).b(uid).run();
}

int Store::countEvents(const QString &collection) const
{
    Q q(m_db, "SELECT COUNT(*) FROM events WHERE collection = ? AND dirty < 2");
    q.b(collection);
    return q.step() ? int(q.i(0)) : 0;
}

// ---- cards ----

QList<CardRow> Store::cards(const QStringList &collections) const
{
    QList<CardRow> out;
    Q q(m_db, "SELECT " CARD_COLS " FROM cards WHERE dirty < 2 ORDER BY sortkey");
    while (q.step()) {
        CardRow c = cardFrom(q);
        if (collections.isEmpty() || collections.contains(c.collection)) out << c;
    }
    return out;
}

std::optional<CardRow> Store::card(const QString &uid) const
{
    Q q(m_db, "SELECT " CARD_COLS " FROM cards WHERE uid = ? AND dirty < 2");
    q.b(uid);
    if (q.step()) return cardFrom(q);
    return std::nullopt;
}

std::optional<CardRow> Store::card(const QString &collection, const QString &uid) const
{
    Q q(m_db, "SELECT " CARD_COLS " FROM cards WHERE collection = ? AND uid = ?");
    q.b(collection).b(uid);
    if (q.step()) return cardFrom(q);
    return std::nullopt;
}

std::optional<CardRow> Store::cardByHref(const QString &collection, const QString &href) const
{
    Q q(m_db, "SELECT " CARD_COLS " FROM cards WHERE collection = ? AND href = ?");
    q.b(collection).b(href);
    if (q.step()) return cardFrom(q);
    return std::nullopt;
}

QList<CardRow> Store::cardsIn(const QString &collection, bool withRemoved) const
{
    QList<CardRow> out;
    Q q(m_db, withRemoved ? "SELECT " CARD_COLS " FROM cards WHERE collection = ?" : "SELECT " CARD_COLS " FROM cards WHERE collection = ? AND dirty < 2");
    q.b(collection);
    while (q.step()) out << cardFrom(q);
    return out;
}

QList<CardRow> Store::dirtyCards(const QString &collection) const
{
    QList<CardRow> out;
    Q q(m_db, "SELECT " CARD_COLS " FROM cards WHERE collection = ? AND dirty > 0");
    q.b(collection);
    while (q.step()) out << cardFrom(q);
    return out;
}

QList<CardRow> Store::cardsWithEmail(const QString &email) const
{
    QList<CardRow> out;
    Q q(m_db, "SELECT " CARD_COLS " FROM cards WHERE dirty < 2 AND instr(char(10) || emails || char(10), char(10) || ? || char(10)) > 0");
    q.b(email.toLower().trimmed());
    while (q.step()) out << cardFrom(q);
    return out;
}

void Store::putCard(CardRow &c, const QByteArray &photo)
{
    const QJsonObject o = vcard::read(c.vcf);
    if (c.uid.isEmpty()) c.uid = o.value("uid").toString();
    if (c.uid.isEmpty()) return;
    QStringList emails, phones;
    for (const QJsonValue &v : o.value("emails").toArray()) emails << v.toObject().value("value").toString().toLower().trimmed();
    for (const QJsonValue &v : o.value("phones").toArray()) phones << v.toObject().value("value").toString();
    c.name = o.value("name").toString();
    c.sortKey = vcard::sortKey(o);
    c.emails = emails.join('\n');
    c.phones = phones.join('\n');
    c.org = o.value("org").toString();
    c.birthday = o.value("birthday").toString();
    c.hasPhoto = !photo.isEmpty();
    Q q(m_db, "INSERT INTO cards(collection, href, etag, uid, vcf, dirty, name, sortkey, emails, phones, org, birthday, hasphoto) "
              "VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?) ON CONFLICT(collection, uid) DO UPDATE SET href=excluded.href, etag=excluded.etag, "
              "vcf=excluded.vcf, dirty=excluded.dirty, name=excluded.name, sortkey=excluded.sortkey, emails=excluded.emails, "
              "phones=excluded.phones, org=excluded.org, birthday=excluded.birthday, hasphoto=excluded.hasphoto");
    q.b(c.collection).b(c.href).b(c.etag).b(c.uid).b(c.vcf).b(c.dirty).b(c.name).b(c.sortKey).b(c.emails).b(c.phones).b(c.org)
        .b(c.birthday).b(c.hasPhoto);
    q.run();
    if (photo.isEmpty()) {
        Q d(m_db, "DELETE FROM photos WHERE uid = ? AND NOT EXISTS(SELECT 1 FROM cards WHERE uid = ? AND hasphoto = 1)");
        d.b(c.uid).b(c.uid).run();
    } else {
        Q p(m_db, "INSERT OR REPLACE INTO photos(uid, data) VALUES(?, ?)");
        p.b(c.uid).b(photo).run();
    }
}

void Store::removeCard(const QString &collection, const QString &uid)
{
    { Q q(m_db, "DELETE FROM cards WHERE collection = ? AND uid = ?"); q.b(collection).b(uid).run(); }
    { Q q(m_db, "DELETE FROM photos WHERE uid = ? AND NOT EXISTS(SELECT 1 FROM cards WHERE uid = ?)"); q.b(uid).b(uid).run(); }
}

void Store::setFavourite(const QString &uid, bool on)
{
    Q q(m_db, on ? "INSERT OR IGNORE INTO favourites(uid) VALUES(?)" : "DELETE FROM favourites WHERE uid = ?");
    q.b(uid).run();
}

QByteArray Store::photo(const QString &uid) const
{
    Q q(m_db, "SELECT data FROM photos WHERE uid = ?");
    q.b(uid);
    return q.step() ? q.blob(0) : QByteArray();
}

int Store::countCards(const QString &collection) const
{
    Q q(m_db, "SELECT COUNT(*) FROM cards WHERE collection = ? AND dirty < 2");
    q.b(collection);
    return q.step() ? int(q.i(0)) : 0;
}

// ---- written to ----

void Store::wroteTo(const QString &email, const QString &name)
{
    const QString e = email.trimmed().toLower();
    if (e.isEmpty() || !e.contains('@') || e.size() > 320) return;
    Q q(m_db, "INSERT INTO written(email, name, last, count) VALUES(?,?,?,1) ON CONFLICT(email) DO UPDATE SET "
              "name = CASE WHEN excluded.name <> '' THEN excluded.name ELSE written.name END, last = excluded.last, count = written.count + 1");
    q.b(e).b(name.trimmed().left(200)).b(QDateTime::currentSecsSinceEpoch()).run();
    Q prune(m_db, "DELETE FROM written WHERE last < ?");
    prune.b(QDateTime::currentSecsSinceEpoch() - 366LL * 86400).run();
}

QList<QJsonObject> Store::written(const QString &prefix, int limit) const
{
    QList<QJsonObject> out;
    Q q(m_db, "SELECT email, name, last FROM written WHERE (email LIKE ? ESCAPE '\\' OR name LIKE ? ESCAPE '\\' OR name LIKE ? ESCAPE '\\') "
              "AND last >= ? ORDER BY count DESC, last DESC LIMIT ?");
    QString p = prefix.trimmed().toLower();
    p.replace("\\", "\\\\").replace("%", "\\%").replace("_", "\\_");
    q.b(p + "%").b(p + "%").b("% " + p + "%").b(QDateTime::currentSecsSinceEpoch() - 366LL * 86400).b(limit);
    while (q.step()) out << QJsonObject{{"email", q.s(0)}, {"name", q.s(1)}, {"last", double(q.i(2))}};
    return out;
}

bool Store::knownAddress(const QString &email) const
{
    const QString e = email.trimmed().toLower();
    if (e.isEmpty()) return false;
    { Q q(m_db, "SELECT 1 FROM written WHERE email = ?"); q.b(e); if (q.step()) return true; }
    return !cardsWithEmail(e).isEmpty();
}

// ---- devices ----

void Store::linkDevice(const QString &key, const QString &cardUid, const QString &deviceName)
{
    if (cardUid.isEmpty()) {
        Q q(m_db, "DELETE FROM devices WHERE key = ?");
        q.b(key).run();
        return;
    }
    Q q(m_db, "INSERT OR REPLACE INTO devices(key, card, name, linked) VALUES(?,?,?,?)");
    q.b(key).b(cardUid).b(deviceName.left(200)).b(QDateTime::currentSecsSinceEpoch()).run();
}

QString Store::deviceCard(const QString &key) const
{
    Q q(m_db, "SELECT card FROM devices WHERE key = ?");
    q.b(key);
    return q.step() ? q.s(0) : QString();
}

QList<QJsonObject> Store::devicesOf(const QString &cardUid) const
{
    QList<QJsonObject> out;
    Q q(m_db, "SELECT name, linked FROM devices WHERE card = ? ORDER BY linked DESC LIMIT 5");
    q.b(cardUid);
    while (q.step()) out << QJsonObject{{"name", q.s(0)}, {"linked", double(q.i(1))}};
    return out;
}

// ---- links ----

void Store::link(const QString &a, const QString &b)
{
    if (a == b) return;
    Q q(m_db, "INSERT OR IGNORE INTO links(a, b) VALUES(?, ?)");
    q.b(qMin(a, b)).b(qMax(a, b)).run();
}

void Store::unlink(const QString &uid)
{
    Q q(m_db, "DELETE FROM links WHERE a = ? OR b = ?");
    q.b(uid).b(uid).run();
}

QStringList Store::linkedTo(const QString &uid) const
{
    QStringList out;
    Q q(m_db, "SELECT CASE WHEN a = ? THEN b ELSE a END FROM links WHERE a = ? OR b = ?");
    q.b(uid).b(uid).b(uid);
    while (q.step()) out << q.s(0);
    return out;
}

void Store::notSame(const QString &a, const QString &b)
{
    Q q(m_db, "INSERT OR IGNORE INTO notsame(a, b) VALUES(?, ?)");
    q.b(qMin(a, b)).b(qMax(a, b)).run();
}

bool Store::markedNotSame(const QString &a, const QString &b) const
{
    Q q(m_db, "SELECT 1 FROM notsame WHERE a = ? AND b = ?");
    q.b(qMin(a, b)).b(qMax(a, b));
    return q.step();
}

// ---- reminders ----

bool Store::reminded(const QString &key) const
{
    Q q(m_db, "SELECT 1 FROM reminded WHERE key = ?");
    q.b(key);
    return q.step();
}

void Store::setReminded(const QString &key, qint64 when)
{
    Q q(m_db, "INSERT OR REPLACE INTO reminded(key, at) VALUES(?, ?)");
    q.b(key).b(when).run();
}

void Store::pruneReminders(qint64 before)
{
    Q q(m_db, "DELETE FROM reminded WHERE at < ?");
    q.b(before).run();
}

// ---- settings ----

QString Store::setting(const QString &key, const QString &fallback) const
{
    Q q(m_db, "SELECT value FROM settings WHERE key = ?");
    q.b(key);
    return q.step() ? q.s(0) : fallback;
}

void Store::setSetting(const QString &key, const QString &value)
{
    Q q(m_db, "INSERT OR REPLACE INTO settings(key, value) VALUES(?, ?)");
    q.b(key).b(value).run();
}

// ---- traffic ----

void Store::addTraffic(const QString &account, qint64 bytes)
{
    if (bytes <= 0 || account.isEmpty()) return;
    Q q(m_db, "INSERT INTO traffic(account, day, bytes) VALUES(?,?,?) ON CONFLICT(account, day) DO UPDATE SET bytes = traffic.bytes + excluded.bytes");
    q.b(account).b(QDate::currentDate().toString(Qt::ISODate)).b(bytes).run();
    Q prune(m_db, "DELETE FROM traffic WHERE day < ?");
    prune.b(QDate::currentDate().addDays(-31).toString(Qt::ISODate)).run();
}

QJsonObject Store::trafficToday() const
{
    QJsonObject out;
    Q q(m_db, "SELECT account, bytes FROM traffic WHERE day = ?");
    q.b(QDate::currentDate().toString(Qt::ISODate));
    while (q.step()) out.insert(q.s(0), double(q.i(1)));
    return out;
}
}
