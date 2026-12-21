#include "identity.h"
#include "packet.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QSaveFile>
#include <QUuid>

#include <openssl/bio.h>
#include <openssl/bn.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rand.h>
#include <openssl/x509.h>

#include <cstdlib>
#include <memory>

namespace phone
{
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

bool writePrivate(const QString &path, const QByteArray &bytes)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(bytes);
    return f.commit();
}
}

bool Identity::make(const QString &id, QByteArray *keyPem, QByteArray *certPem)
{
    PKey key(EVP_EC_gen("P-256"));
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
    // A year back (phones with a clock behind), ten ahead, as KDE Connect does
    X509_gmtime_adj(X509_getm_notBefore(x.get()), -365L * 24 * 3600);
    X509_gmtime_adj(X509_getm_notAfter(x.get()), 10L * 365 * 24 * 3600);
    X509_set_pubkey(x.get(), key.get());
    X509_NAME *name = X509_get_subject_name(x.get());
    const QByteArray cn = id.toLatin1();
    X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char *>(cn.constData()), -1, -1, 0);
    X509_NAME_add_entry_by_txt(name, "O", MBSTRING_ASC, reinterpret_cast<const unsigned char *>("Zirah"), -1, -1, 0);
    X509_NAME_add_entry_by_txt(name, "OU", MBSTRING_ASC, reinterpret_cast<const unsigned char *>("Zirah Phone"), -1, -1, 0);
    X509_set_issuer_name(x.get(), name);
    if (!X509_sign(x.get(), key.get(), EVP_sha256())) return false;
    Bio kb(BIO_new(BIO_s_mem())), cb(BIO_new(BIO_s_mem()));
    if (!PEM_write_bio_PrivateKey(kb.get(), key.get(), nullptr, nullptr, 0, nullptr, nullptr)) return false;
    if (!PEM_write_bio_X509(cb.get(), x.get())) return false;
    *keyPem = bioBytes(kb.get());
    *certPem = bioBytes(cb.get());
    OPENSSL_cleanse(serial, sizeof serial);
    return !keyPem->isEmpty() && !certPem->isEmpty();
}

bool Identity::load(const QString &dir)
{
    QDir().mkpath(dir);
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    const QString keyPath = dir + QStringLiteral("/private.pem"), certPath = dir + QStringLiteral("/certificate.pem");
    QFile kf(keyPath), cf(certPath);
    if (kf.open(QIODevice::ReadOnly) && cf.open(QIODevice::ReadOnly)) {
        QByteArray kp = kf.readAll();
        m_key = QSslKey(kp, QSsl::Ec, QSsl::Pem);
        OPENSSL_cleanse(kp.data(), size_t(kp.size()));
        const QList<QSslCertificate> certs = QSslCertificate::fromData(cf.readAll(), QSsl::Pem);
        if (!m_key.isNull() && !certs.isEmpty()) {
            m_cert = certs.first();
            const QStringList cn = m_cert.subjectInfo(QSslCertificate::CommonName);
            m_id = cn.isEmpty() ? QString() : cn.first();
            if (validDeviceId(m_id) && m_cert.expiryDate() > QDateTime::currentDateTimeUtc().addDays(30)) return true;
        }
    }
    kf.close();
    cf.close();
    // A new one: 32 hex digits, as KDE Connect makes them
    const QString id = QUuid::createUuid().toString(QUuid::Id128);
    QByteArray keyPem, certPem;
    if (!make(id, &keyPem, &certPem)) { m_error = QStringLiteral("couldn't make a key"); return false; }
    if (!writePrivate(keyPath, keyPem) || !writePrivate(certPath, certPem)) { m_error = QStringLiteral("couldn't save the key in %1").arg(dir); return false; }
    m_key = QSslKey(keyPem, QSsl::Ec, QSsl::Pem);
    OPENSSL_cleanse(keyPem.data(), size_t(keyPem.size()));
    m_cert = QSslCertificate(certPem, QSsl::Pem);
    m_id = id;
    return !m_key.isNull() && !m_cert.isNull();
}

QString verificationKey(const QSslCertificate &mine, const QSslCertificate &theirs, qint64 timestamp)
{
    QByteArray a = mine.publicKey().toDer(), b = theirs.publicKey().toDer();
    if (a < b) std::swap(a, b);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(a);
    hash.addData(b);
    hash.addData(QByteArray::number(timestamp));
    return QString::fromLatin1(hash.result().toHex().left(8).toUpper());
}

bool freshPairing(qint64 timestamp, qint64 now)
{
    return timestamp > 0 && std::llabs(timestamp - now) <= 1800;
}
}
