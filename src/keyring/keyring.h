#pragma once
// The keyring as a whole: its collections, their locked and unlocked
// states, the items, password changes, and the encrypted export file.
// No policy here (who may read what, prompts, the five-minute grace): that
// is the Broker's job. Everything is on the main thread.
//
// Collections:
//   login      app secrets (Mail's passwords and tokens). Open from login to
//              logout. Alias "default".
//   passwords  what the Passwords app shows: website logins, verification
//              codes, secure notes. Its list opens with the login keyring;
//              its secrets only with the password typed again.
//   others     made by apps through the Secret Service; open with login.
//   box_…      a Lockers box's own keyring (0.9.7, "Its own keyring"): what
//              the apps in that one box keep, on the box's own bus
//              (boxbuses.h). Open with login; nothing else sees it, and it
//              sees nothing else. It goes when Lockers removes the box with
//              its home folder. Never exported: it belongs to the box.
#include "collection.h"
#include "csvimport.h"
#include "secure.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QStringList>

#include <functional>
#include <memory>
#include <optional>

namespace keyring
{
/** Changes to a Passwords entry; nullopt leaves a field as it is, "" clears it. */
struct EntryChanges
{
    std::optional<QString> kind, title, username;
    std::optional<QStringList> sites;
    std::optional<QString> password, notes, otp;   // secrets
    void wipe();
};

class Keyring : public QObject
{
    Q_OBJECT

  public:
    static inline const QString kLogin = QStringLiteral("login");
    static inline const QString kPasswords = QStringLiteral("passwords");
    static constexpr int kDeletedDays = 30;
    // Secret fields of an item; login and other collections use only "value".
    static inline const QString kValue = QStringLiteral("value");
    static inline const QString kNotes = QStringLiteral("notes");
    static inline const QString kOtp = QStringLiteral("otp");
    // A passkey's private key (PKCS#8 DER): only passkey items have this field.
    static inline const QString kPasskey = QStringLiteral("passkey");

    explicit Keyring(const QString &dir, QObject *parent = nullptr);
    ~Keyring() override;
    /** $HOME/.local/share/zirah/keyring (the PAM helper knows only HOME). */
    static QString defaultDir(const QString &home = QString());
    QString dir() const { return m_dir; }
    QString lastError() const { return m_error; }

    /** Read the files again; everything is locked afterwards. */
    bool load();
    bool exists() const { return m_cols.contains(kLogin); }
    bool isOpen() const;
    bool isPasswordsOpen() const;

    enum class Result { Ok, Created, WrongPassword, Damaged, Failed };
    /** A new keyring (login and passwords) locked with this password. */
    Result create(const SecureBytes &password);
    /** Open the login keyring (and the passwords list, not its secrets). */
    Result unlock(const SecureBytes &password);
    /** Unwrap the passwords secret key: the re-ask. */
    Result openPasswords(const SecureBytes &password);
    /** Wipe the passwords secret key (the grace ended). */
    void closePasswords();
    // ---- fingerprint login (fingerlink.h): the keys the password makes, used without it
    /** Argon2id of the password with the login collection's own settings ("" if none). */
    SecureBytes loginKey(const SecureBytes &password) const;
    /** The same with the passwords collection's settings. */
    SecureBytes passwordsKey(const SecureBytes &password) const;
    /** Open the login keyring with its key (after a finger login: the broker's sealed copy). */
    Result unlockWithKey(const SecureBytes &key);
    /** Open the passwords' secrets with their key (a finger at Passwords' question). */
    Result openPasswordsWithKey(const SecureBytes &key);
    void lock();
    /** Wrap the keys with a new password (works locked or open). */
    Result changePassword(const SecureBytes &oldPassword, const SecureBytes &newPassword);
    /** Set the old files aside (in a dated folder, still encrypted) and start a new keyring. */
    bool reset(const SecureBytes &password, QString *keptIn = nullptr);

    // ---- collections
    QStringList collectionIds() const;
    Collection *collection(const QString &id) const;
    /** An app's own collection, opened with login. Returns its id. */
    QString createCollection(const QString &label);
    bool deleteCollection(const QString &id);
    // ---- a Lockers box's own keyring
    static bool isBoxCollection(const QString &id) { return id.startsWith(QLatin1String("box_")); }
    /** Its id: "box_" and 16 hexadecimal digits of the box's name (names are Podman's: letters, digits, _ . -). */
    static QString boxCollectionId(const QString &box);
    /** The box's keyring, made the first time it's needed (needs the login keyring open). Returns its id, "" if it can't be. */
    QString openBoxCollection(const QString &box);
    QString aliasTarget(const QString &alias) const;
    bool setAlias(const QString &alias, const QString &id);
    QStringList aliasesOf(const QString &id) const;
    bool setCollectionLabel(const QString &id, const QString &label);

    // ---- items of any collection (the Secret Service view)
    QString addItem(const QString &cid, QJsonObject meta, const QByteArray &secret);
    bool setItemMeta(const QString &cid, const QString &iid, const QJsonObject &meta);
    bool setItemSecret(const QString &cid, const QString &iid, const QByteArray &secret);
    bool readSecret(const QString &cid, const QString &iid, const QString &field, SecureBytes *out) const;
    bool removeItem(const QString &cid, const QString &iid);

    // ---- Passwords entries
    QString addEntry(EntryChanges changes, const QJsonObject &extraMeta = {});
    bool updateEntry(const QString &iid, EntryChanges changes);
    bool markUsed(const QString &iid);
    /** Into or out of Recently deleted. */
    bool setDeleted(const QString &iid, bool deleted);
    /** Delete for good (only from Recently deleted). */
    bool purge(const QString &iid);
    /** Delete what has been in Recently deleted for 30 days. */
    int purgeExpired();
    /**
     * A new passkey (kind "passkey"). meta: title, sites, username and the
     * "passkey" object (rpId, credentialId, userHandle…, see FORMAT.md);
     * the private key goes into the "passkey" secret field. Like saving a
     * login, it needs only the meta key: the key is sealed to the public key.
     */
    QString addPasskey(QJsonObject meta, const SecureBytes &privateKey);
    /** After a sign-in: when it was used (the signature counter is always 0, so none is kept). */
    bool passkeyUsed(const QString &iid);
    static bool isPasskey(const Item &item) { return item.meta.value("kind").toString() == QLatin1String("passkey"); }
    /** A keyed fingerprint of a password, to tell same from changed without decrypting. */
    QString passwordCheck(const QString &password) const;
    /** The settings kept in the passwords index (e.g. "neverSave": [hosts]). */
    QJsonObject passwordsSettings() const;
    bool setPasswordsSettings(const QJsonObject &settings);
    /** Secret Service attributes shown for an entry. */
    static QJsonObject entryAttributes(const QJsonObject &meta);

    // ---- moving to a new computer (needs the passwords secrets open)
    using Take = std::function<bool(const Collection &, const Item &)>;
    /** Everything but Recently deleted; with `take`, exactly the items it wants (those too). */
    QByteArray exportFile(const SecureBytes &passphrase, int *count, const Take &take = {});
    /** `keepDeleted`: what was in Recently deleted goes back there (travelBack); otherwise it comes in as any other. */
    Result importFile(const QByteArray &file, const SecureBytes &passphrase, int *added, int *skipped, bool keepDeleted = false);

    // ---- Travel mode (src/travel/CONTRACT.md): what doesn't come along waits at home, sealed
    /**
     * An export of what stays at home: every Passwords entry but `come` (passkeys and Recently deleted too), and
     * the login collection's items matching one of `apps` (attributes: an account's tokens, Backup's password).
     * What was handed over is noted in the passwords' own index, for travelForget().
     */
    QByteArray travelOut(const SecureBytes &passphrase, const QStringList &come, const QList<QMap<QString, QString>> &apps, int *home, int *here);
    /**
     * The trip is sealed and compared: what travelOut() handed over is removed, and the files that held it are
     * written over. An item changed since then stays (`kept`). Nothing handed over: nothing to do. Needs only the login keyring.
     */
    bool travelForget(int *removed, int *kept);
    /** They're back: importFile(), and the note of the trip goes. */
    Result travelBack(const QByteArray &file, const SecureBytes &passphrase, int *added, int *skipped);
    /** A CSV from another manager, already read (rows are wiped). */
    bool importRows(QList<csv::Row> &rows, int *added, int *skipped);

    qint64 now() const;
    void setClock(std::function<qint64()> clock) { m_clock = std::move(clock); }

  signals:
    void itemCreated(const QString &cid, const QString &iid);
    void itemChanged(const QString &cid, const QString &iid);
    void itemDeleted(const QString &cid, const QString &iid);
    void collectionCreated(const QString &cid);
    void collectionDeleted(const QString &cid);
    void collectionChanged(const QString &cid);
    void stateChanged();

  private:
    /** `scrub`: the file it replaces is written over, not only dropped. */
    bool save(Collection *c, bool scrub = false);
    bool saveAliases();
    QString insertItem(Collection *c, QJsonObject meta, const QMap<QString, QByteArray> &secrets);
    bool applyEntry(Collection *c, Item &item, EntryChanges &changes, bool creating);
    QByteArray fingerprint(const Collection *c, const Item &item) const;
    bool openOthers(const SecureBytes &loginMeta);
    bool upgradeKdf(const SecureBytes &password);
    Result fail(Result r, const QString &why);

    QString m_dir;
    QHash<QString, Collection *> m_cols;
    QHash<QString, QString> m_aliases;
    QString m_error;
    std::function<qint64()> m_clock;
};
}
