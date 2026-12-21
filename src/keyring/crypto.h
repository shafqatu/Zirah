#pragma once
// The keyring's cryptography, all from OpenSSL 3:
//   - Argon2id turns the login password into a key-encryption key.
//   - AES-256-GCM seals keys, item details and the collection index; every
//     seal has a fresh random 96-bit nonce and associated data naming what it
//     is (collection, item, field), so nothing can be moved or swapped.
//   - Item secrets are sealed to the collection's X25519 public key (an
//     ephemeral key per seal, HKDF-SHA256, AES-256-GCM): new passwords can be
//     saved while the private key stays wrapped, and reading needs it.
//   - The Secret Service's "dh-ietf1024-sha256-aes128-cbc-pkcs7" session.
// Plaintexts are padded to a multiple of 32 bytes before sealing, so the files
// don't give away how long a password or a title is.
#include "secure.h"

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <optional>

namespace keyring::crypto
{
QByteArray randomBytes(int count);
SecureBytes randomKey(int count = 32);
/** Lower-case hex of `count` random bytes (ids). */
QString randomId(int count = 8);

// ---- Argon2id -------------------------------------------------------------
struct KdfParams
{
    quint32 t = 3;          // passes
    quint32 m = 65536;      // memory in KiB (64 MiB)
    quint32 p = 4;          // lanes
    QByteArray salt;        // 16 random bytes
    /** A stable text form, bound into the wrapped keys as associated data. */
    QString canonical() const;
    QJsonObject toJson() const;
    static std::optional<KdfParams> fromJson(const QJsonObject &json);
    /** At least as strong as `other` (same or more passes, memory and lanes). */
    bool atLeast(const KdfParams &other) const { return t >= other.t && m >= other.m && p >= other.p; }
};
/**
 * The parameters new keys get: t=3, m=64 MiB, p=4 (RFC 9106's second
 * choice), about 0.3 s on a mid-range laptop. ZIRAH_KEYRING_KDF=fast (with
 * ZIRAH_KEYRING_TEST=1) makes tests quick. Always with a fresh salt.
 */
KdfParams defaultKdf();
/** Stronger, for export files that leave the computer: t=4, m=256 MiB. */
KdfParams exportKdf();
/** Refuse files asking for absurd amounts of work (a denial of service). */
bool kdfSane(const KdfParams &params);
SecureBytes argon2id(const SecureBytes &password, const KdfParams &params, int outLen = 32);
/** With the optional secret and associated data of RFC 9106 (for its test vector). */
SecureBytes argon2idFull(const QByteArray &password, const QByteArray &salt, const QByteArray &secret,
                         const QByteArray &ad, quint32 t, quint32 m, quint32 p, int outLen);

// ---- AES-256-GCM seals -------------------------------------------------------
/** version (1) ‖ nonce (12) ‖ ciphertext ‖ tag (16) of the padded plaintext. */
QByteArray seal(const SecureBytes &key, const QByteArray &plain, const QByteArray &aad);
QByteArray sealSecure(const SecureBytes &key, const SecureBytes &plain, const QByteArray &aad);
/** Empty result (and false) when it doesn't open. */
bool open(const SecureBytes &key, const QByteArray &sealed, const QByteArray &aad, SecureBytes *plain);

// ---- X25519 sealing ----------------------------------------------------------
struct KeyPair
{
    QByteArray publicKey;      // 32 bytes
    SecureBytes privateKey;    // 32 bytes
};
KeyPair x25519Generate();
QByteArray x25519Public(const SecureBytes &privateKey);
/** version (1) ‖ ephemeral public (32) ‖ nonce (12) ‖ ciphertext ‖ tag (16). */
QByteArray sealTo(const QByteArray &recipientPublic, const QByteArray &plain, const QByteArray &aad);
bool openWith(const SecureBytes &privateKey, const QByteArray &sealed, const QByteArray &aad, SecureBytes *plain);

// ---- hashes -----------------------------------------------------------------------
QByteArray sha256(const QByteArray &data);
QByteArray hmacSha256(const SecureBytes &key, const QByteArray &data);
SecureBytes hkdfSha256(const SecureBytes &ikm, const QByteArray &salt, const QByteArray &info, int outLen);
bool constantTimeEquals(const QByteArray &a, const QByteArray &b);

// ---- Secret Service transport --------------------------------------------------
/**
 * Server side of dh-ietf1024-sha256-aes128-cbc-pkcs7: from the client's
 * public value, our public value and the 16-byte AES key. The shared secret
 * is padded to the prime's 128 bytes before HKDF, as libsecret does.
 */
bool dhServer(const QByteArray &clientPublic, QByteArray *serverPublic, SecureBytes *aesKey);
/** The client side (for tests): a key pair, then the key from the server's value. */
struct DhClient
{
    QByteArray publicValue;
    SecureBytes privateValue;
};
DhClient dhClientStart();
SecureBytes dhClientFinish(const DhClient &client, const QByteArray &serverPublic);
QByteArray aes128CbcEncrypt(const SecureBytes &key, const QByteArray &plain, QByteArray *iv);
bool aes128CbcDecrypt(const SecureBytes &key, const QByteArray &iv, const QByteArray &cipher, SecureBytes *plain);

/** The last OpenSSL error in words (for the log), and clear the queue. */
QString lastError();
}
