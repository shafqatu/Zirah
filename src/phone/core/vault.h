#pragma once
// The phone link keeps messages on this computer encrypted (the user's
// answer, 4 Dec 2026: "30 days, encrypted, not in Backup"): every file the
// engine writes about what a phone said is XChaCha20-Poly1305 (libsodium)
// under one random 32-byte key, and that key lives only in the Zirah
// keyring (org.zirah.Phone, "message key"), which opens with the login.
// Without a keyring nothing is written: messages stay in memory while the
// phone is linked.
//
// File: "FXPH1" + 24-byte nonce + ciphertext (with its 16-byte tag).
#include <QByteArray>
#include <QString>

namespace phone
{
class Vault
{
  public:
    Vault();
    ~Vault();
    Vault(const Vault &) = delete;
    Vault &operator=(const Vault &) = delete;

    /** A key of 32 bytes; it is copied into locked memory and @key wiped. */
    void setKey(QByteArray &key);
    bool hasKey() const { return m_key != nullptr; }
    void forget();

    QByteArray seal(const QByteArray &plain) const;
    bool open(const QByteArray &sealed, QByteArray *plain) const;
    /** Written whole or not at all (0600). */
    bool writeFile(const QString &path, const QByteArray &plain) const;
    bool readFile(const QString &path, QByteArray *plain) const;

    /** 32 random bytes for a new key. */
    static QByteArray newKey();
    static void wipe(QByteArray &b);

  private:
    unsigned char *m_key = nullptr;
};
}
