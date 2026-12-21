#pragma once
// This computer's key for Nearby Share: a private key and a self-signed
// certificate, made the first time Nearby Share runs and kept in
// ~/.local/share/zirah/nearby (only this person can read them).
//
// LocalSend's apps know a device by its certificate: the "fingerprint" they
// announce is the SHA-256 of it, and since LocalSend 1.19 both sides show
// theirs when they connect (the sender as a TLS client certificate), so a
// device can't pretend to be one you know by using its name.
#include <QByteArray>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QString>

class Identity
{
public:
    /** Loads the key from dir, making a new one there if there is none. "" or why not. */
    QString load(const QString &dir);

    QSslCertificate certificate() const { return m_cert; }
    QSslKey key() const { return m_key; }
    /** SHA-256 of the certificate, as LocalSend writes it (64 upper-case hex digits). */
    QString fingerprint() const { return m_fingerprint; }

    /** For our server: our certificate, and the other side asked for theirs (not required). */
    QSslConfiguration serverConfig() const;
    /** For connecting to another device: our certificate as the client's, theirs checked by fingerprint afterwards. */
    QSslConfiguration clientConfig() const;

    /** A certificate's fingerprint in LocalSend's form. */
    static QString fingerprintOf(const QSslCertificate &cert);
    /** Short form for people: "7F3A 91C2 4B0E D512". */
    static QString shortForm(const QString &fingerprint);

private:
    QSslCertificate m_cert;
    QSslKey m_key;
    QString m_fingerprint;
};
