#pragma once
// Where calendars and contacts are kept on this computer:
// ~/.local/share/zirah/pim/pim.sqlite (in Backup, on the encrypted disk).
// Every event and card is kept as the text the server sent; beside it, the
// few columns that find it quickly (times, names, addresses). Changes made
// here wait in the same rows (dirty) until they've reached the server.
#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QString>
#include <QStringList>

#include <optional>

struct sqlite3;

namespace pim
{
struct Collection
{
    QString id;          // ours: "<account>:<hash of url>" or "local:<n>"
    QString account;     // accounts.json id ("local", "holidays", "birthdays" for built-in ones)
    QString kind;        // calendar | contacts
    QString source;      // local | dav | graph | webcal | holidays | birthdays
    QString url;         // the server's collection URL (or the web calendar's link)
    QString name, color, description;
    bool readOnly = false, enabled = true;
    QString ctag, syncToken;
    int sort = 0;
    qint64 synced = 0;   // last time it came in whole
};

struct EventRow
{
    qint64 row = 0;
    QString collection, href, etag, uid;
    QByteArray ics;
    int dirty = 0;       // 0 as on the server, 1 changed here, 2 removed here
    qint64 start = 0, until = 0;
    bool recurring = false, allDay = false;
    QString summary, location;
};

struct CardRow
{
    qint64 row = 0;
    QString collection, href, etag, uid;
    QByteArray vcf;
    int dirty = 0;
    QString name, sortKey, emails, phones, org, birthday;
    bool favourite = false, hasPhoto = false;
};

class Store
{
  public:
    Store() = default;
    ~Store();
    Store(const Store &) = delete;
    Store &operator=(const Store &) = delete;

    static QString defaultPath();
    bool open(const QString &path, QString *error);
    void begin();
    void commit();

    // ---- collections ----
    QList<Collection> collections(const QString &kind = {}) const;
    std::optional<Collection> collection(const QString &id) const;
    void putCollection(const Collection &c);
    void removeCollection(const QString &id);
    void removeAccount(const QString &account);

    // ---- events ----
    /** Events of these collections that may happen between from and to (dirty == 2 left out). */
    QList<EventRow> eventsBetween(qint64 from, qint64 to, const QStringList &collections) const;
    std::optional<EventRow> event(const QString &collection, const QString &uid) const;
    std::optional<EventRow> eventByHref(const QString &collection, const QString &href) const;
    QList<EventRow> events(const QString &collection, bool withRemoved = false) const;
    QList<EventRow> eventsWithUid(const QString &uid) const;
    QList<EventRow> dirtyEvents(const QString &collection) const;
    QList<EventRow> searchEvents(const QString &text, int limit) const;
    /** Insert or replace by (collection, uid); the time columns come from the text. */
    void putEvent(EventRow &e);
    void removeEvent(const QString &collection, const QString &uid);
    int countEvents(const QString &collection) const;

    // ---- cards ----
    QList<CardRow> cards(const QStringList &collections) const;
    std::optional<CardRow> card(const QString &uid) const;
    std::optional<CardRow> card(const QString &collection, const QString &uid) const;
    std::optional<CardRow> cardByHref(const QString &collection, const QString &href) const;
    QList<CardRow> cardsIn(const QString &collection, bool withRemoved = false) const;
    QList<CardRow> dirtyCards(const QString &collection) const;
    /** Cards whose e-mail address is exactly this one (lower case). */
    QList<CardRow> cardsWithEmail(const QString &email) const;
    void putCard(CardRow &c, const QByteArray &photo);
    void removeCard(const QString &collection, const QString &uid);
    void setFavourite(const QString &uid, bool on);
    QByteArray photo(const QString &uid) const;
    int countCards(const QString &collection) const;

    // ---- people written to (Mail tells), kept a year ----
    void wroteTo(const QString &email, const QString &name);
    /** [{email, name, last}] whose address or name begins with `prefix`. */
    QList<QJsonObject> written(const QString &prefix, int limit) const;
    bool knownAddress(const QString &email) const;

    // ---- Nearby Share's devices, by their key ----
    void linkDevice(const QString &key, const QString &cardUid, const QString &deviceName);
    QString deviceCard(const QString &key) const;
    /** [{name, linked}] of the devices linked to this card (Contacts shows them). */
    QList<QJsonObject> devicesOf(const QString &cardUid) const;

    // ---- linked cards (the same person in two accounts) ----
    void link(const QString &a, const QString &b);
    void unlink(const QString &uid);
    QStringList linkedTo(const QString &uid) const;
    void notSame(const QString &a, const QString &b);
    bool markedNotSame(const QString &a, const QString &b) const;

    // ---- reminders already shown ----
    bool reminded(const QString &key) const;
    void setReminded(const QString &key, qint64 when);
    void pruneReminders(qint64 before);

    // ---- small settings ----
    QString setting(const QString &key, const QString &fallback = {}) const;
    void setSetting(const QString &key, const QString &value);

    // ---- traffic (bytes per account per day, for Accounts' "today") ----
    void addTraffic(const QString &account, qint64 bytes);
    QJsonObject trafficToday() const;

  private:
    sqlite3 *m_db = nullptr;
    bool exec(const char *sql) const;
};
}
