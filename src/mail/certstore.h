#pragma once
// The person's certificate store, shared with Control Panel › Certificates:
//
//   ~/.local/share/zirah/certificates/            (0700)
//     yours/<id>/cert.pem    the person's certificate, then optionally its chain
//     yours/<id>/key.pem     its private key, PKCS#8 PEM (0600)
//     yours/<id>/meta.json   {"name", "purposes": [email-sign, email-encrypt, doc-sign, client-auth], "created"}
//     people/<sha256>.pem    other people's certificates
//     authorities/<sha256>.pem   authorities the person added (trusted with the system's)
//     distrusted/<sha256>.pem    authorities the person turned off
//
// Kept free of Qt GUI and of Mail's own types so it can move to src/common.
#include "ossl.h"

#include <QDateTime>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

namespace mail
{
class CertStore
{
  public:
    struct Identity
    {
        QString id, name, dir;
        QStringList purposes, emails;
        QDateTime notBefore, notAfter;
        QString issuer, fingerprint;
        bool hasKey = false;
        bool keyLocked = false;        // the key file has a passphrase
        bool validNow() const;
    };
    struct Person
    {
        QString fingerprint, path, name, issuer;
        QStringList emails;
        QDateTime notAfter;
    };

    explicit CertStore(const QString &base = defaultBase());
    static QString defaultBase();
    static QString systemBundle();
    QString base() const { return m_base; }

    // ---- yours ----
    QList<Identity> yours() const;
    /** The best of the person's identities for an address and purpose ("email-sign", "email-encrypt"). */
    std::optional<Identity> yoursFor(const QString &email, const QString &purpose) const;
    /** Certificate, key and chain of an identity. */
    bool load(const Identity &identity, X509Ptr &cert, PkeyPtr &key, X509StackPtr &chain, QString *error) const;

    // ---- people ----
    QList<Person> people() const;
    /** The newest certificate for an address that is valid now, or null. */
    X509Ptr personCert(const QString &email) const;
    bool hasPersonCert(const QString &email) const { return personCert(email) != nullptr; }
    /** Keep someone's certificate; returns its path, or "" and why not. */
    QString savePerson(X509 *cert, QString *error = nullptr) const;
    bool hasSaved(X509 *cert) const;

    // ---- trust ----
    /** The system's authorities plus the person's own, minus the ones turned off. */
    StorePtr trustStore() const;
    QSet<QString> distrusted() const;

    // ---- helpers ----
    static QString fingerprint(X509 *cert);                 // sha256, lower-case hex
    static QStringList emailsOf(X509 *cert);                // lower case
    static QString commonName(X509 *cert);
    static QString issuerName(X509 *cert);                  // CN, else O
    static QDateTime notBefore(X509 *cert);
    static QDateTime notAfter(X509 *cert);
    static bool selfSigned(X509 *cert);
    static X509Ptr readPem(const QByteArray &pem);
    static std::vector<X509Ptr> readAllPem(const QByteArray &pem);
    static QByteArray toPem(X509 *cert);
    static bool makePrivateDir(const QString &path);

  private:
    QString m_base;
};
}
