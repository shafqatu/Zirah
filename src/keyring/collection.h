#pragma once
// One collection file (~/.local/share/zirah/keyring/<id>.keyring): its
// header, its wrapped keys and its sealed items. FORMAT.md describes the
// layout byte by byte; this class reads it, checks it and writes it.
//
// Each collection has two keys:
//   meta key    (AES-256-GCM)  seals each item's details and the index;
//   secret key  (X25519)       item secrets are sealed to its public half.
// Each key is wrapped either by a key derived from the login password
// (Argon2id) or by the login collection's meta key:
//                 meta key       secret key
//   login         password       password
//   passwords     login          password   ← the list shows while logged in,
//                                              secrets need the password again
//   other         login          login      ← apps' own collections
#include "crypto.h"
#include "secure.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QString>

#include <memory>
#include <optional>

namespace keyring
{
struct Item
{
    QString id;
    QJsonObject meta;                  // the details, while the meta key is open
    QString sealedMeta;                // base64, as on disk
    QMap<QString, QString> secrets;    // field → base64, sealed to the public key
};

enum class KeyBy { Password, Login };

class Collection
{
  public:
    static constexpr int kVersion = 1;

    QString id;
    QString label;                     // shown while locked; the index has the trusted copy
    qint64 created = 0, modified = 0;  // from the index
    QJsonObject extra;                 // collection settings kept in the index (e.g. sites never to save)
    KeyBy metaBy = KeyBy::Password, secretBy = KeyBy::Password;
    std::optional<crypto::KdfParams> kdf;   // when a key is wrapped by the password
    QByteArray publicKey;
    QString wrappedMeta, wrappedSecret;      // base64
    QString sealedIndex;                     // base64
    QList<Item> items;
    SecureBytes metaKey, secretKey;

    /** A new collection with fresh keys, open. `kek` is the password key or the login meta key. */
    static std::unique_ptr<Collection> create(const QString &id, const QString &label, KeyBy metaBy, KeyBy secretBy,
                                              const crypto::KdfParams *kdf, const SecureBytes *passwordKey,
                                              const SecureBytes *loginKey);
    /** Parse a file. Nothing is decrypted yet. */
    static std::unique_ptr<Collection> fromJson(const QByteArray &file, QString *error);
    /** The file's contents. Needs the meta key (the index is sealed again). */
    QByteArray toJson(QString *error = nullptr);

    bool isMetaOpen() const { return !metaKey.isEmpty(); }
    bool isSecretOpen() const { return !secretKey.isEmpty(); }

    /** Unwrap a key with the password key or the login meta key; false if it doesn't open. */
    bool unwrapMeta(const SecureBytes &kek, SecureBytes *out) const;
    bool unwrapSecret(const SecureBytes &kek, SecureBytes *out) const;
    /** Wrap again (password change, stronger Argon2id settings). */
    void rewrapMeta(const SecureBytes &kek);
    void rewrapSecret(const SecureBytes &kek);

    /** With the meta key: check the index against the items and decrypt every item's details. */
    bool openMeta(SecureBytes key, QString *error);
    /** With the secret key: it must match the public key. */
    bool openSecret(SecureBytes key);
    void closeSecret() { secretKey.clear(); }

    Item *item(const QString &id);
    const Item *item(const QString &id) const;
    /** Seal an item's details again after changing item.meta. */
    bool sealMeta(Item &item) const;
    /** Seal a secret field to the public key (works while the secret key is wrapped). */
    QString sealSecret(const QString &itemId, const QString &field, const QByteArray &plain) const;
    /** Needs the secret key. An empty field (never set) reads as empty. */
    bool readSecret(const Item &item, const QString &field, SecureBytes *out) const;

    static QByteArray wrapAad(const QString &collection, const QString &which, KeyBy by, const QString &kdf, const QByteArray &pub);
    static QByteArray metaAad(const QString &collection, const QString &item);
    static QByteArray secretAad(const QString &collection, const QString &item, const QString &field);
    static QByteArray indexAad(const QString &collection);

  private:
    QByteArray digest() const;
};

/** Write a file atomically (0600, fsync, rename, fsync the folder). */
bool writeFileAtomically(const QString &path, const QByteArray &data);
/** Make the folder (0700) and check it is ours and not a symlink. */
bool makePrivateDir(const QString &path);
}
