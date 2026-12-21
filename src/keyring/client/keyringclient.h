#pragma once
// The keyring for Zirah's own programs: the Passwords app and the Firefox
// add-on's native-messaging bridge link this (Qt Core + QtDBus + OpenSSL,
// no QML) instead of calling org.zirah.Keyring by hand. It opens the
// encrypted session, seals what goes out and opens what comes back, so no
// password, verification-code seed or passphrase crosses the session bus in
// the clear. See ../org.zirah.Keyring.xml for what each call does and
// which ones show the re-ask prompt.
//
// Every call is asynchronous: the callback runs on the caller's thread
// (an event loop is needed) with the result and an Error. Calls that may
// show a prompt wait as long as the person takes (up to the prompt's three
// minutes).
//
//   zirah::keyring::Client keyring;
//   keyring.list(Group::All, {}, [](QList<Entry> items, Error e) {
//       if (e.locked()) …show "Passwords is locked" with an Unlock button…
//   });
//   keyring.unlock("open", {}, [](bool allowed, Error) { … });
//   keyring.secrets(id, "copy", [](Secrets s, Error e) { …; s.wipe(); });
#include <QDateTime>
#include <QJsonObject>
#include <QMap>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <functional>
#include <memory>
#include <optional>

class QDBusMessage;

namespace zirah::keyring
{
/** A Passwords item, without secrets. */
struct Entry
{
    QString id, kind, title, username;   // kind: login, note, code, passkey
    QStringList sites;                   // hosts: "github.com"
    bool hasPassword = false, hasNotes = false, hasCode = false;
    int strength = 0;                    // 0 (very weak) … 4 (strong)
    bool weak = false, reused = false;
    QDateTime created, modified, lastUsed;
    QDateTime deleted, purgeAt;          // set for Recently deleted
    // Passkeys only: the site's RP ID, the account's display name, the app it was saved in
    QString rpId, userDisplayName, madeIn;
    static Entry fromMap(const QVariantMap &map);
};

/** A passkey offered for a site (PasskeysFor): no key, no secrets. */
struct PasskeyListing
{
    QString id;                          // the credential id (base64url): what the site knows it by
    QString title, username, displayName;
    QDateTime lastUsed;
};

/** An item's secrets. Call wipe() when done with them. */
struct Secrets
{
    QString password, notes, otpauth;    // otpauth: an otpauth://totp/… link or ""
    void wipe();
};

/** Secrets to set in create() and update(): nullopt leaves one as it is, "" clears it. */
struct SecretChanges
{
    std::optional<QString> password, notes, otpauth;   // otpauth also takes a bare base32 key
    void wipe();
};

struct Code
{
    QString code;
    int secondsLeft = 0, period = 30, digits = 6;
};

/** A login offered for a website (LoginsFor): no password. */
struct Login
{
    QString id, title, username;
    QString site;     // the host it was saved for
    QString match;    // exact, subdomain, related
    QDateTime lastUsed;
};

struct AuditResult
{
    QString id;
    int strength = 0;
    bool weak = false, reused = false;
    QStringList reusedWith;
};

struct Status
{
    bool exists = false, unlocked = false, passwordsUnlocked = false, needsOldPassword = false, canPrompt = false;
    int graceSeconds = 0;
};

struct Counts
{
    int all = 0, logins = 0, codes = 0, notes = 0, security = 0, deleted = 0, passkeys = 0;
};

struct ImportResult
{
    int added = 0, skipped = 0, rejected = 0;
    QString layout;   // CSV only: chrome, firefox, safari, bitwarden
};

struct SaveCheck
{
    QString state;    // new, update, same, never
    QString id;
};

struct SaveResult
{
    QString result;   // created, updated, unchanged
    QString id;
};

struct GeneratorOptions
{
    bool strong = true;                  // "kofmuz-vyqwep-bin2Ta"; the rest is for custom ones
    int length = 20;
    bool lower = true, upper = true, digits = true, symbols = false;
    QString exclude;
};

struct Error
{
    QString name;      // the D-Bus error name, "" when it worked
    QString message;
    bool ok() const { return name.isEmpty(); }
    /** Passwords (or the whole keyring) are locked for this program: call unlock(). */
    bool locked() const;
    /** The person said no or closed the prompt. */
    bool cancelled() const;
};

enum class Group { All, Logins, Codes, Notes, Security, Deleted, Passkeys };

class Client : public QObject
{
    Q_OBJECT

  public:
    template <typename T> using Callback = std::function<void(T, Error)>;
    using Done = std::function<void(Error)>;

    explicit Client(QObject *parent = nullptr);
    ~Client() override;
    /** The keyring runs or can be started on this session bus. */
    bool isAvailable() const;
    /**
     * Zirah Passwords' bridge for a Chrome-type browser: `socketFd` is its
     * connection to the browser's sandbox (zirah-browser-host). Every call
     * after this first hands the keyring that connection (SpeakFor), so the
     * keyring, which reads the far end itself, names the browser in its
     * prompts, also after it restarted. The descriptor is copied.
     */
    void speakFor(int socketFd);

    // ---- state
    void status(Callback<Status> done);
    void counts(Callback<Counts> done);
    /**
     * The re-ask, for this program: purpose is open, show, copy, fill, edit,
     * update, code, export, import, audit or delete; itemId (optional) lets
     * the prompt name the site.
     */
    void unlock(const QString &purpose, const QString &itemId, Callback<bool> done);
    /** End every program's grace now. */
    void lock();
    /** Lock the whole keyring. */
    void lockAll();

    // ---- items (list and get need grace: unlock first)
    void list(Group group, const QString &search, Callback<QList<Entry>> done);
    void get(const QString &id, Callback<Entry> done);
    /** purpose: show, copy, fill or edit. Shows the re-ask without grace. */
    void secrets(const QString &id, const QString &purpose, Callback<Secrets> done);
    void code(const QString &id, Callback<Code> done);
    /** fields: kind, title, sites (QStringList), username. Never asks. */
    void create(const QVariantMap &fields, SecretChanges secrets, Callback<QString> done);
    void update(const QString &id, const QVariantMap &fields, SecretChanges secrets, Done done);
    void remove(const QString &id, Done done);     // into Recently deleted
    void restore(const QString &id, Done done);
    void purge(const QString &id, Done done);      // for good, from Recently deleted
    void markUsed(const QString &id);

    // ---- the browser
    void loginsFor(const QString &site, Callback<QList<Login>> done);
    void checkSave(const QString &site, const QString &username, QString password, Callback<SaveCheck> done);
    void saveLogin(const QString &site, const QString &username, QString password, const QString &title, Callback<SaveResult> done);
    void neverSave(const QString &site, Done done);
    void allowSave(const QString &site, Done done);
    void neverSaveList(Callback<QStringList> done);

    // ---- tools
    void generate(const GeneratorOptions &options, Callback<QString> done);
    void audit(Callback<QList<AuditResult>> done);
    /** The daemon's own prompt asks for the passphrase (recommended). Returns the item count. */
    void exportTo(const QString &path, Callback<int> done);
    void exportTo(const QString &path, QString passphrase, Callback<int> done);
    void importFrom(const QString &path, Callback<ImportResult> done);
    void importFrom(const QString &path, QString passphrase, Callback<ImportResult> done);
    /** A CSV from another browser or manager. Offer to move it to the Trash afterwards. */
    void importCsv(const QString &path, Callback<ImportResult> done);

    // ---- Travel mode's engine (zirah-travel-engine) only
    struct TravelCounts { int home = 0, here = 0; };
    /** What stays at home, into a new file sealed with the trip's password; nothing is removed. */
    void travelOut(const QString &path, QString passphrase, const QStringList &come, const QList<QMap<QString, QString>> &apps, Callback<TravelCounts> done);
    /** What travelOut() handed over goes for good (the sealed copy has been compared). Again: nothing more to do. */
    void travelForget(Callback<int> done);
    void travelBack(const QString &path, QString passphrase, Callback<ImportResult> done);

    // ---- passkeys (the Firefox add-on's bridge); requests and results as in org.zirah.Keyring.xml
    /** The passkeys a page from origin may use for rpId ("" = its host). No prompt. */
    void passkeysFor(const QString &origin, const QString &rpId, Callback<QList<PasskeyListing>> done);
    /** navigator.credentials.create(): the keyring's Save sheet; the result is what the page gets. */
    void passkeyCreate(const QJsonObject &request, Callback<QJsonObject> done);
    /** navigator.credentials.get(): the Sign in sheet (or none with the five minutes and a pick). */
    void passkeyGet(const QJsonObject &request, Callback<QJsonObject> done);
    /** Close the sheet of a request the page gave up on. */
    void passkeyCancel(const QString &token);

  signals:
    /** The passwords changed: list again. */
    void itemsChanged();
    /** Locked, unlocked, grace began or ended: ask status() again. */
    void stateChanged();

  private:
    struct Private;
    std::unique_ptr<Private> d;
    using Reply = std::function<void(const QDBusMessage &, Error)>;
    void call(const QString &method, const QVariantList &args, bool mayPrompt, Reply reply);
    void callWithSession(const QString &method, std::function<QVariantList(const QString &session)> args, bool mayPrompt, Reply reply,
                         bool retried = false);
    void withSession(std::function<void(Error)> then);
    bool openSealed(const QByteArray &sealed, const QString &method, QJsonObject *out) const;
    QByteArray sealed(const QJsonObject &plain, const QString &method) const;
};
}
