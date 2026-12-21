#pragma once
// Control Panel › Certificates: the person's certificates (with a private
// key, to sign and decrypt), other people's (to encrypt to them and check
// what they sign), and the authorities this account trusts.
//
// The store is shared with Mail and Zirah Reader:
//   ~/.local/share/zirah/certificates/            (0700)
//     yours/<id>/cert.pem      the certificate, optionally followed by its chain
//     yours/<id>/key.pem       its private key, PKCS#8 PEM (0600)
//     yours/<id>/meta.json     {"name", "purposes": [email-sign, email-encrypt, doc-sign, client-auth], "created"}
//     yours/<id>/request.csr   a request waiting for the organization's answer (no cert.pem yet,
//                              or a renewal of the one there)
//     people/<sha256>.pem      other people's certificates
//     authorities/<sha256>.pem authorities added by the person (trusted with the system's)
//     distrusted/<sha256>.pem  authorities the person turned off
#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

class CertificateManager : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Certificates)
    QML_SINGLETON
    Q_PROPERTY(int revision READ revision NOTIFY changed)
  public:
    explicit CertificateManager(QObject *parent = nullptr);
    int revision() const { return m_revision; }

    /** Rows for "yours", "people" or "authorities": {id, name, sub, state, kind, color, group}. */
    Q_INVOKABLE QVariantList list(const QString &kind) const;
    /** {name, line, validity, used (0..1), facts: [{label, value, code}], actions: [{id, label, danger}]} */
    Q_INVOKABLE QVariantMap details(const QString &kind, const QString &id) const;

    /** options: {purpose: email|docs|login, vouch: org|self, key: ec|rsa, name, email}
     *  → {id, request (path of the request file, for org)} or {error} */
    Q_INVOKABLE QVariantMap create(const QVariantMap &options);
    /** A new certificate (self-made) or a new request (organization) for the same key. */
    Q_INVOKABLE QVariantMap renew(const QString &id);

    /** Certificate files in Downloads, Documents and on the Desktop: [{path, name, folder}] */
    Q_INVOKABLE QVariantList findFiles() const;
    /** What a file holds: {what: identity|answer|person|authority|password|error, name, text} */
    Q_INVOKABLE QVariantMap inspect(const QString &path, const QString &password) const;
    /** Adds a file to the store; "" when done, else why not. asAuthority confirms adding an authority. */
    Q_INVOKABLE QString importFile(const QString &path, const QString &password, bool asAuthority);

    /** format: crt (certificate to share), p12 (with the private key, locked by password), csr
     *  → {path} or {error}. Files go to Documents. */
    Q_INVOKABLE QVariantMap exportItem(const QString &kind, const QString &id, const QString &format, const QString &password);
    /** Yours go to the Trash (the private key with them); people's and added authorities are deleted. */
    Q_INVOKABLE QString remove(const QString &kind, const QString &id);
    /** Turn an authority that comes with Zirah off, or on again. */
    Q_INVOKABLE QString setTrusted(const QString &id, bool trusted);

  signals:
    void changed();

  private:
    void touch();
    int m_revision = 0;
};
