#pragma once
// Who a guest on a shared board is (share.h), in ways that can't be typed in.
//
// A device key: this computer's own key, made the first time it joins a board
// and never leaving it: in the Mac's keychain, or on Zirah in a file only this
// account can read (0600, ~/.config/zirah/whiteboard-device.pem). A guest signs
// the host's challenge with it (the host's random nonce, the session and the
// key's hash), and the host remembers which key came with which name: "the same
// computer as before", or a warning that it isn't.
//
// An organization's certificate: a certificate and private key the organization
// issued to the person, in the Mac's keychain (a smart card too, if the Mac
// knows it), or on Zirah a PKCS#12 file or a PEM file with the certificate and
// key (~/.config/zirah/whiteboard-identity.p12 or .pem), with a password or
// without, or else a smart card or token, through the PKCS#11 modules p11-kit
// knows (OpenSC's, for most cards). The guest signs the same challenge with it;
// the host checks the chain ends at one of the organization's authorities
// (policy.h, TrustedCertificateAuthority) and shows the name in it with a ✓.
// A file's password or a card's PIN is asked for when it's needed (Signed::needs),
// used for that one signature and never kept. Of a card's certificates, only one
// from an authority the host trusts is offered.
//
// The crypto is the system's: Security.framework on the Mac; on Zirah OpenSSL's
// libcrypto, loaded when first needed (Whiteboard already uses it for sharing).
// Device keys are ECDSA P-256 with SHA-256, the same on both, so a Mac and a
// Zirah computer check each other.
//
// For tests: WB_DEVICE_KEY_FILE (a key in a file, never the keychain),
// WB_IDENTITY_FILE (a PEM identity; on Zirah a .p12 too), WB_TEST_KEYCHAIN
// (search only this keychain), WB_PKCS11_MODULE (on Zirah: this PKCS#11 module
// only, not p11-kit's).
#include <QByteArray>
#include <QList>
#include <QSslCertificate>
#include <QString>

namespace Wb::Identity
{
bool available();
// This computer's key, its public half (SubjectPublicKeyInfo, DER); made the first time
QByteArray devicePublicKey(QString *error = nullptr);
QByteArray signWithDevice(const QByteArray &message, QString *error = nullptr);
bool verifyDevice(const QByteArray &publicKey, const QByteArray &message, const QByteArray &signature);
QByteArray fingerprint(const QByteArray &der);    // SHA-256
// What a guest signs: the host's nonce, the session and the key's hash
QByteArray challenge(const QByteArray &nonce, const QByteArray &session, const QByteArray &publicKey);
// Six digits both sides can read out, to be sure it's this computer: "482 913"
QString shortCode(const QByteArray &nonce, const QByteArray &session, const QByteArray &publicKey);

struct Signed {
    QList<QByteArray> chain;   // DER, the person's certificate first
    QByteArray signature;
    QString error;             // empty, with no chain: there's no certificate here
    // Nothing signed yet: the certificate's key needs the person's "password"
    // (a file) or "pin" (a smart card) first. Ask, and call again with it.
    QString needs;
    QString what;              // the file's name, or the card's label
    bool wrong = false;        // the one given isn't right
    QString warning;           // a card: "low" (few tries left), "last" (one more wrong locks it)
};
// The organization's certificate here, from one of these authorities (their
// certificates, DER, as the host sends them), signing message. `secret` is the
// password or PIN the last call needed (UTF-8); it's used and not kept.
Signed signWithCertificate(const QByteArray &message, const QList<QByteArray> &authorities, const QByteArray &secret = {});

struct Checked {
    bool ok = false;
    QString name;       // the certificate's name (CN), its email if it has no name
    QString email;
    QString issuer;     // the authority's name
    QString why;        // not ok: why
};
Checked checkCertificate(const QList<QByteArray> &chain, const QByteArray &message, const QByteArray &signature,
                         const QList<QSslCertificate> &trusted);
}
