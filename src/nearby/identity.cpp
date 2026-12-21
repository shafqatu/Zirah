#include "identity.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QSaveFile>

#include <openssl/bio.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/x509.h>

#include <memory>

namespace
{
template <typename T, void (*F)(T *)>
struct Free { void operator()(T *p) const { F(p); } };
using PKey = std::unique_ptr<EVP_PKEY, Free<EVP_PKEY, EVP_PKEY_free>>;
using Cert = std::unique_ptr<X509, Free<X509, X509_free>>;
using Bio = std::unique_ptr<BIO, Free<BIO, BIO_free_all>>;

QByteArray bioBytes(BIO *b)
{
    char *data = nullptr;
    const long n = BIO_get_mem_data(b, &data);
    return n > 0 ? QByteArray(data, int(n)) : QByteArray();
}

// A new RSA-2048 key (as the LocalSend apps make) and a certificate for it,
// good for 30 years (LocalSend never renews one: a new certificate would be a
// new device to everyone)
bool makeKey(QByteArray *keyPem, QByteArray *certPem)
{
    PKey key(EVP_RSA_gen(2048));
    if (!key) return false;
    Cert x(X509_new());
    if (!x) return false;
    X509_set_version(x.get(), 2);
    unsigned char serial[16];
    if (RAND_bytes(serial, sizeof serial) != 1) return false;
    serial[0] &= 0x7f;
    BIGNUM *bn = BN_bin2bn(serial, sizeof serial, nullptr);
    BN_to_ASN1_INTEGER(bn, X509_get_serialNumber(x.get()));
    BN_free(bn);
    X509_gmtime_adj(X509_getm_notBefore(x.get()), -24 * 3600);
    X509_gmtime_adj(X509_getm_notAfter(x.get()), 30L * 365 * 24 * 3600);
    X509_set_pubkey(x.get(), key.get());
    X509_NAME *name = X509_get_subject_name(x.get());
    X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char *>("LocalSend User"), -1, -1, 0);
    X509_NAME_add_entry_by_txt(name, "O", MBSTRING_ASC, reinterpret_cast<const unsigned char *>("Zirah"), -1, -1, 0);
    X509_set_issuer_name(x.get(), name);
    if (!X509_sign(x.get(), key.get(), EVP_sha256())) return false;

    Bio kb(BIO_new(BIO_s_mem())), cb(BIO_new(BIO_s_mem()));
    if (!PEM_write_bio_PrivateKey(kb.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr)) return false;
    if (!PEM_write_bio_X509(cb.get(), x.get())) return false;
    *keyPem = bioBytes(kb.get());
    *certPem = bioBytes(cb.get());
    return !keyPem->isEmpty() && !certPem->isEmpty();
}

bool writePrivate(const QString &path, const QByteArray &data)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(data);
    return f.commit();
}
}

QString Identity::load(const QString &dir)
{
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    const QString keyPath = dir + QStringLiteral("/key.pem"), certPath = dir + QStringLiteral("/cert.pem");
    QByteArray keyPem, certPem;
    QFile kf(keyPath), cf(certPath);
    if (kf.open(QIODevice::ReadOnly) && cf.open(QIODevice::ReadOnly)) {
        keyPem = kf.readAll();
        certPem = cf.readAll();
    }
    m_key = QSslKey(keyPem, QSsl::Rsa);
    m_cert = QSslCertificate(certPem);
    if (m_key.isNull() || m_cert.isNull()) {
        if (!makeKey(&keyPem, &certPem)) return QStringLiteral("couldn’t make a key");
        if (!writePrivate(keyPath, keyPem) || !writePrivate(certPath, certPem)) return QStringLiteral("couldn’t save the key in %1").arg(dir);
        m_key = QSslKey(keyPem, QSsl::Rsa);
        m_cert = QSslCertificate(certPem);
        if (m_key.isNull() || m_cert.isNull()) return QStringLiteral("the new key doesn’t load");
    }
    m_fingerprint = fingerprintOf(m_cert);
    return {};
}

QSslConfiguration Identity::serverConfig() const
{
    QSslConfiguration c = QSslConfiguration::defaultConfiguration();
    c.setLocalCertificate(m_cert);
    c.setPrivateKey(m_key);
    // Ask for the sender's certificate (LocalSend 1.19 shows it); one that
    // has none, or an older app, is still let in, as a device not known
    c.setPeerVerifyMode(QSslSocket::QueryPeer);
    c.setProtocol(QSsl::TlsV1_2OrLater);
    return c;
}

QSslConfiguration Identity::clientConfig() const
{
    QSslConfiguration c = QSslConfiguration::defaultConfiguration();
    c.setLocalCertificate(m_cert);
    c.setPrivateKey(m_key);
    // Every device's certificate is its own, signed by itself: checked by its
    // fingerprint once connected (Peer pinning), not by an authority
    c.setPeerVerifyMode(QSslSocket::VerifyNone);
    c.setProtocol(QSsl::TlsV1_2OrLater);
    c.setAllowedNextProtocols({QByteArrayLiteral("http/1.1")});
    return c;
}

QString Identity::fingerprintOf(const QSslCertificate &cert)
{
    if (cert.isNull()) return {};
    return QString::fromLatin1(QCryptographicHash::hash(cert.toDer(), QCryptographicHash::Sha256).toHex()).toUpper();
}

QString Identity::shortForm(const QString &fingerprint)
{
    const QString f = fingerprint.toUpper();
    QStringList parts;
    for (int i = 0; i + 4 <= f.size() && parts.size() < 4; i += 4) parts << f.mid(i, 4);
    return parts.join(u' ');
}
