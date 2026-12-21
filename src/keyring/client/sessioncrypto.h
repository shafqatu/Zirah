#pragma once
// The encrypted session between a program and the keyring daemon on
// org.zirah.Keyring, so passwords, verification-code seeds and passphrases
// never cross the session bus in the clear (other programs of the same user
// can watch the bus).
//
//   client: OpenSession(client public key) → (session path, server public key)
//   both:   key = HKDF-SHA256(X25519 shared secret,
//                             salt = client public ‖ server public,
//                             info = "zirah-keyring/1 bus-session"), 32 bytes
//   each secret-carrying argument or reply: AES-256-GCM over a small JSON
//   object, sealed = nonce (12) ‖ ciphertext ‖ tag (16), associated data
//   "zirah-keyring/1|<c2s or s2c>|<method>|<session path>", so a sealed
//   value can't be replayed into another method, direction or session.
#include <QByteArray>
#include <QJsonObject>
#include <QString>

namespace zirah::keyring
{
class BusSession
{
  public:
    BusSession();
    ~BusSession();
    BusSession(const BusSession &) = delete;
    BusSession &operator=(const BusSession &) = delete;

    /** A fresh X25519 key pair; its public half goes to the other side. */
    QByteArray start();
    /** Derive the session key from the other side's public key. */
    bool finish(const QByteArray &peerPublic, const QByteArray &clientPublic, const QByteArray &serverPublic);
    bool isReady() const { return m_ready; }
    void reset();

    QString path;   // the session's object path, from OpenSession

    QByteArray seal(const QJsonObject &plain, const QString &direction, const QString &method) const;
    /** False when it doesn't open (wrong session, tampered, other method). */
    bool open(const QByteArray &sealed, const QString &direction, const QString &method, QJsonObject *plain) const;

  private:
    void *m_key = nullptr;          // EVP_PKEY, our X25519 key
    unsigned char *m_secret = nullptr;   // 32 bytes in OpenSSL's secure heap
    bool m_ready = false;
};

/** Drop a decrypted JSON object as early as possible (Qt's copy can't be wiped). */
void wipeJson(QJsonObject &object);
}
