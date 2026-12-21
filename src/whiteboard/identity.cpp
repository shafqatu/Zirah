#include "identity.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QStandardPaths>

#ifdef Q_OS_MACOS
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#else
#include <QHash>
#include <QLibrary>
#include <cstdlib>
#include <sys/stat.h>
#include <utility>
#endif

namespace Wb::Identity
{
namespace
{
// SubjectPublicKeyInfo for a P-256 key is this, then the 65-byte point
const QByteArray kP256Spki = QByteArray::fromHex("3059301306072a8648ce3d020106082a8648ce3d030107034200");

[[maybe_unused]] QString deviceKeyFile()
{
    const QString given = qEnvironmentVariable("WB_DEVICE_KEY_FILE");
    if (!given.isEmpty()) return given;
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (base.isEmpty()) base = QDir::homePath() + QStringLiteral("/.config");
    return base + QStringLiteral("/zirah/whiteboard-device.pem");
}

QList<QString> identityFiles()
{
    const QString given = qEnvironmentVariable("WB_IDENTITY_FILE");
    if (!given.isEmpty()) return {given};
#ifdef Q_OS_MACOS
    return {};
#else
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (base.isEmpty()) base = QDir::homePath() + QStringLiteral("/.config");
    return {base + QStringLiteral("/zirah/whiteboard-identity.p12"), base + QStringLiteral("/zirah/whiteboard-identity.pem")};
#endif
}

// A file only this account can read, written whole
bool writePrivate(const QString &path, const QByteArray &data, QString *error)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (error) *error = f.errorString();
        return false;
    }
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(data);
    if (!f.commit()) {
        if (error) *error = f.errorString();
        return false;
    }
    QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    return true;
}

void describe(const QByteArray &leafDer, Checked &c)
{
    const QSslCertificate leaf(leafDer, QSsl::Der);
    c.name = leaf.subjectInfo(QSslCertificate::CommonName).value(0);
    c.email = leaf.subjectInfo(QSslCertificate::EmailAddress).value(0);
    if (c.email.isEmpty()) c.email = leaf.subjectAlternativeNames().value(QSsl::EmailEntry);
    if (c.name.isEmpty()) c.name = c.email;
    c.issuer = leaf.issuerInfo(QSslCertificate::CommonName).value(0);
    if (c.issuer.isEmpty()) c.issuer = leaf.issuerInfo(QSslCertificate::Organization).value(0);
}
}

QByteArray fingerprint(const QByteArray &der) { return QCryptographicHash::hash(der, QCryptographicHash::Sha256); }

QByteArray challenge(const QByteArray &nonce, const QByteArray &session, const QByteArray &publicKey)
{
    return QByteArrayLiteral("zirah-whiteboard-join/1\n") + nonce.toBase64() + '\n' + session + '\n' + fingerprint(publicKey).toBase64();
}

QString shortCode(const QByteArray &nonce, const QByteArray &session, const QByteArray &publicKey)
{
    const QByteArray h = fingerprint(QByteArrayLiteral("code\n") + challenge(nonce, session, publicKey));
    const quint32 n = (quint32(quint8(h[0])) << 24 | quint32(quint8(h[1])) << 16 | quint32(quint8(h[2])) << 8 | quint32(quint8(h[3]))) % 1000000;
    const QString d = QStringLiteral("%1").arg(n, 6, 10, QLatin1Char('0'));
    return d.left(3) + QLatin1Char(' ') + d.mid(3);
}

#ifdef Q_OS_MACOS
// ---- the Mac: Security.framework ------------------------------------------------------------
namespace
{
template <typename T> struct Cf {
    T ref = nullptr;
    Cf() = default;
    explicit Cf(T r) : ref(r) {}
    ~Cf() { if (ref) CFRelease(ref); }
    Cf(const Cf &) = delete;
    Cf &operator=(const Cf &) = delete;
    operator T() const { return ref; }
    T *out() { return &ref; }
};

CFDataRef cfData(const QByteArray &b) { return CFDataCreate(nullptr, reinterpret_cast<const UInt8 *>(b.constData()), b.size()); }
QByteArray qData(CFDataRef d) { return d ? QByteArray(reinterpret_cast<const char *>(CFDataGetBytePtr(d)), CFDataGetLength(d)) : QByteArray(); }
QString errorText(CFErrorRef e)
{
    if (!e) return QStringLiteral("unknown error");
    if (CFErrorGetCode(e) == errSecUserCanceled || CFErrorGetCode(e) == errSecInteractionNotAllowed)
        return QStringLiteral("the keychain didn't let Whiteboard use this computer's key");
    Cf<CFStringRef> s(CFErrorCopyDescription(e));
    return QString::fromCFString(s);
}

const char kTag[] = "org.zirah.Whiteboard.device";

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
// The keychain the tests give (WB_TEST_KEYCHAIN), opened, never added to the search list
SecKeychainRef testKeychain()
{
    const QByteArray path = qgetenv("WB_TEST_KEYCHAIN");
    if (path.isEmpty()) return nullptr;
    SecKeychainRef k = nullptr;
    if (SecKeychainOpen(path.constData(), &k) != errSecSuccess) return nullptr;
    return k;
}
#pragma clang diagnostic pop

CFMutableDictionaryRef dict()
{
    return CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
}

// The device key: from a file when the tests say, else this account's keychain
SecKeyRef deviceKey(QString *error)
{
    const QString file = qEnvironmentVariable("WB_DEVICE_KEY_FILE");
    int bits = 256;
    Cf<CFNumberRef> size(CFNumberCreate(nullptr, kCFNumberIntType, &bits));
    if (!file.isEmpty()) {
        QFile f(file);
        Cf<CFMutableDictionaryRef> a(dict());
        CFDictionarySetValue(a, kSecAttrKeyType, kSecAttrKeyTypeECSECPrimeRandom);
        CFDictionarySetValue(a, kSecAttrKeySizeInBits, size);
        if (f.open(QIODevice::ReadOnly)) {
            const QByteArray raw = QByteArray::fromBase64(f.readAll().trimmed());
            CFDictionarySetValue(a, kSecAttrKeyClass, kSecAttrKeyClassPrivate);
            Cf<CFDataRef> d(cfData(raw));
            Cf<CFErrorRef> e;
            SecKeyRef k = SecKeyCreateWithData(d, a, e.out());
            if (!k && error) *error = errorText(e);
            return k;
        }
        Cf<CFErrorRef> e;
        SecKeyRef k = SecKeyCreateRandomKey(a, e.out());
        if (!k) {
            if (error) *error = errorText(e);
            return nullptr;
        }
        Cf<CFDataRef> raw(SecKeyCopyExternalRepresentation(k, nullptr));
        if (!writePrivate(file, qData(raw).toBase64(), error)) {
            CFRelease(k);
            return nullptr;
        }
        return k;
    }
    Cf<CFDataRef> tag(CFDataCreate(nullptr, reinterpret_cast<const UInt8 *>(kTag), sizeof kTag - 1));
    Cf<SecKeychainRef> keychain(testKeychain());
    {
        Cf<CFMutableDictionaryRef> q(dict());
        CFDictionarySetValue(q, kSecClass, kSecClassKey);
        CFDictionarySetValue(q, kSecAttrApplicationTag, tag);
        CFDictionarySetValue(q, kSecAttrKeyClass, kSecAttrKeyClassPrivate);
        CFDictionarySetValue(q, kSecReturnRef, kCFBooleanTrue);
        if (keychain) {
            const void *one = keychain.ref;
            Cf<CFArrayRef> list(CFArrayCreate(nullptr, &one, 1, &kCFTypeArrayCallBacks));
            CFDictionarySetValue(q, kSecMatchSearchList, list);
        }
        CFTypeRef found = nullptr;
        if (SecItemCopyMatching(q, &found) == errSecSuccess && found) return static_cast<SecKeyRef>(const_cast<void *>(found));
    }
    Cf<CFMutableDictionaryRef> priv(dict());
    CFDictionarySetValue(priv, kSecAttrIsPermanent, kCFBooleanTrue);
    CFDictionarySetValue(priv, kSecAttrApplicationTag, tag);
    CFDictionarySetValue(priv, kSecAttrLabel, CFSTR("Zirah Whiteboard: this computer, for shared boards"));
    Cf<CFMutableDictionaryRef> a(dict());
    CFDictionarySetValue(a, kSecAttrKeyType, kSecAttrKeyTypeECSECPrimeRandom);
    CFDictionarySetValue(a, kSecAttrKeySizeInBits, size);
    CFDictionarySetValue(a, kSecPrivateKeyAttrs, priv);
    if (keychain) CFDictionarySetValue(a, kSecUseKeychain, keychain);
    Cf<CFErrorRef> e;
    SecKeyRef k = SecKeyCreateRandomKey(a, e.out());
    if (!k && error) *error = errorText(e);
    return k;
}

SecKeyAlgorithm algorithmFor(SecKeyRef key)
{
    Cf<CFDictionaryRef> attrs(SecKeyCopyAttributes(key));
    const CFTypeRef type = attrs ? CFDictionaryGetValue(attrs, kSecAttrKeyType) : nullptr;
    if (type && CFEqual(type, kSecAttrKeyTypeRSA)) return kSecKeyAlgorithmRSASignatureMessagePKCS1v15SHA256;
    return kSecKeyAlgorithmECDSASignatureMessageX962SHA256;
}

QByteArray sign(SecKeyRef key, const QByteArray &message, QString *error)
{
    Cf<CFDataRef> d(cfData(message));
    Cf<CFErrorRef> e;
    Cf<CFDataRef> sig(SecKeyCreateSignature(key, algorithmFor(key), d, e.out()));
    if (!sig && error) *error = errorText(e);
    return qData(sig);
}

bool verifyWith(SecKeyRef key, const QByteArray &message, const QByteArray &signature)
{
    Cf<CFDataRef> d(cfData(message)), s(cfData(signature));
    return SecKeyVerifySignature(key, algorithmFor(key), d, s, nullptr);
}

// The chain from the person's certificate to one of the authorities the host trusts, or none.
// (Only such identities are offered: never another of the person's, which would ask to use its key.)
QList<QByteArray> chainTo(SecCertificateRef leaf, const QList<QByteArray> &authorities)
{
    QList<QByteArray> out;
    Cf<CFMutableArrayRef> anchors(CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks));
    for (const QByteArray &der : authorities) {
        Cf<CFDataRef> d(cfData(der));
        Cf<SecCertificateRef> cert(SecCertificateCreateWithData(nullptr, d));
        if (cert) CFArrayAppendValue(anchors, cert);
    }
    if (CFArrayGetCount(anchors) == 0) return out;
    Cf<SecPolicyRef> policy(SecPolicyCreateBasicX509());
    Cf<SecTrustRef> trust;
    if (SecTrustCreateWithCertificates(leaf, policy, trust.out()) != errSecSuccess) return out;
    SecTrustSetAnchorCertificates(trust, anchors);
    SecTrustSetAnchorCertificatesOnly(trust, true);
    if (!SecTrustEvaluateWithError(trust, nullptr)) return out;
    Cf<CFArrayRef> chain(SecTrustCopyCertificateChain(trust));
    for (CFIndex i = 0; chain && i < CFArrayGetCount(chain); ++i) {
        Cf<CFDataRef> der(SecCertificateCopyData(static_cast<SecCertificateRef>(const_cast<void *>(CFArrayGetValueAtIndex(chain, i)))));
        out << qData(der);
    }
    return out;
}
}

bool available() { return true; }

QByteArray devicePublicKey(QString *error)
{
    Cf<SecKeyRef> key(deviceKey(error));
    if (!key) return {};
    Cf<SecKeyRef> pub(SecKeyCopyPublicKey(key));
    Cf<CFDataRef> raw(pub ? SecKeyCopyExternalRepresentation(pub, nullptr) : nullptr);
    const QByteArray point = qData(raw);
    return point.size() == 65 ? kP256Spki + point : QByteArray();
}

QByteArray signWithDevice(const QByteArray &message, QString *error)
{
    Cf<SecKeyRef> key(deviceKey(error));
    return key ? sign(key, message, error) : QByteArray();
}

bool verifyDevice(const QByteArray &publicKey, const QByteArray &message, const QByteArray &signature)
{
    if (!publicKey.startsWith(kP256Spki) || publicKey.size() != kP256Spki.size() + 65) return false;
    int bits = 256;
    Cf<CFNumberRef> size(CFNumberCreate(nullptr, kCFNumberIntType, &bits));
    Cf<CFMutableDictionaryRef> a(dict());
    CFDictionarySetValue(a, kSecAttrKeyType, kSecAttrKeyTypeECSECPrimeRandom);
    CFDictionarySetValue(a, kSecAttrKeyClass, kSecAttrKeyClassPublic);
    CFDictionarySetValue(a, kSecAttrKeySizeInBits, size);
    Cf<CFDataRef> d(cfData(publicKey.mid(kP256Spki.size())));
    Cf<SecKeyRef> key(SecKeyCreateWithData(d, a, nullptr));
    return key && verifyWith(key, message, signature);
}

namespace
{
QList<std::pair<QByteArray, QByteArray>> pemBlocks(const QByteArray &data)   // (kind, DER)
{
    QList<std::pair<QByteArray, QByteArray>> out;
    qsizetype at = 0;
    while ((at = data.indexOf("-----BEGIN ", at)) >= 0) {
        const qsizetype kindEnd = data.indexOf("-----", at + 11);
        if (kindEnd < 0) break;
        const QByteArray kind = data.mid(at + 11, kindEnd - at - 11);
        const qsizetype end = data.indexOf("-----END " + kind + "-----", kindEnd);
        if (end < 0) break;
        out << std::pair{kind, QByteArray::fromBase64(data.mid(kindEnd + 5, end - kindEnd - 5).simplified().replace(' ', ""))};
        at = end + 9;
    }
    return out;
}

// A P-256 key from PKCS#8 or SEC1 DER: its private number (ECPrivateKey: version 1, then
// a 32-byte octet string), with the public point from the person's certificate
SecKeyRef ecKeyFrom(const QByteArray &der, SecCertificateRef leaf)
{
    const qsizetype at = der.indexOf(QByteArray::fromHex("020101" "0420"));
    if (at < 0 || at + 5 + 32 > der.size()) return nullptr;
    const QByteArray d = der.mid(at + 5, 32);
    Cf<SecKeyRef> pub(SecCertificateCopyKey(leaf));
    Cf<CFDataRef> point(pub ? SecKeyCopyExternalRepresentation(pub, nullptr) : nullptr);
    if (qData(point).size() != 65) return nullptr;
    int bits = 256;
    Cf<CFNumberRef> size(CFNumberCreate(nullptr, kCFNumberIntType, &bits));
    Cf<CFMutableDictionaryRef> a(dict());
    CFDictionarySetValue(a, kSecAttrKeyType, kSecAttrKeyTypeECSECPrimeRandom);
    CFDictionarySetValue(a, kSecAttrKeyClass, kSecAttrKeyClassPrivate);
    CFDictionarySetValue(a, kSecAttrKeySizeInBits, size);
    Cf<CFDataRef> raw(cfData(qData(point) + d));
    return SecKeyCreateWithData(raw, a, nullptr);
}
}

Signed signWithCertificate(const QByteArray &message, const QList<QByteArray> &authorities, const QByteArray &secret)
{
    Q_UNUSED(secret)   // (the keychain asks for a smart card's PIN itself)
    Signed out;
    // A PEM file (the tests', or one IT put there): its certificates and key, never into a keychain
    for (const QString &path : identityFiles()) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QByteArray data = f.readAll();
        // EC keys by hand (the Mac's importer doesn't take them in PKCS#8); others by the importer
        Cf<SecCertificateRef> leaf;
        QByteArray keyDer;
        for (const auto &[kind, der] : pemBlocks(data)) {
            if (kind == "CERTIFICATE") {
                out.chain << der;
                if (!leaf) {
                    Cf<CFDataRef> d(cfData(der));
                    leaf.ref = SecCertificateCreateWithData(nullptr, d);
                }
            } else if (kind.endsWith("PRIVATE KEY")) keyDer = der;
        }
        if (leaf && !keyDer.isEmpty()) {
            Cf<SecKeyRef> pub(SecCertificateCopyKey(leaf));
            Cf<CFDictionaryRef> attrs(pub ? SecKeyCopyAttributes(pub) : nullptr);
            const CFTypeRef type = attrs ? CFDictionaryGetValue(attrs, kSecAttrKeyType) : nullptr;
            if (type && CFEqual(type, kSecAttrKeyTypeECSECPrimeRandom)) {
                Cf<SecKeyRef> key(ecKeyFrom(keyDer, leaf));
                if (key) {
                    out.signature = sign(key, message, &out.error);
                    if (out.signature.isEmpty()) out.chain.clear();
                    return out;
                }
            }
        }
        out.chain.clear();
        Cf<CFDataRef> d(cfData(data));
        SecExternalFormat format = kSecFormatUnknown;
        SecExternalItemType type = kSecItemTypeUnknown;
        CFArrayRef items = nullptr;
        if (SecItemImport(d, nullptr, &format, &type, 0, nullptr, nullptr, &items) != errSecSuccess || !items) {
            out.error = QStringLiteral("%1 can't be read").arg(QFileInfo(path).fileName());
            return out;
        }
        Cf<CFArrayRef> all(items);
        SecKeyRef key = nullptr;
        for (CFIndex i = 0; i < CFArrayGetCount(all); ++i) {
            CFTypeRef it = CFArrayGetValueAtIndex(all, i);
            if (CFGetTypeID(it) == SecCertificateGetTypeID()) {
                Cf<CFDataRef> der(SecCertificateCopyData(static_cast<SecCertificateRef>(const_cast<void *>(it))));
                out.chain << qData(der);
            } else if (CFGetTypeID(it) == SecKeyGetTypeID()) {
                key = static_cast<SecKeyRef>(const_cast<void *>(it));
            }
        }
        if (!key || out.chain.isEmpty()) {
            out.chain.clear();
            out.error = QStringLiteral("%1 needs a certificate and its private key").arg(QFileInfo(path).fileName());
            return out;
        }
        out.signature = sign(key, message, &out.error);
        if (out.signature.isEmpty()) out.chain.clear();
        return out;
    }
    // The person's identities in the keychain (a smart card's too)
    Cf<SecKeychainRef> keychain(testKeychain());
    Cf<CFMutableDictionaryRef> q(dict());
    CFDictionarySetValue(q, kSecClass, kSecClassIdentity);
    CFDictionarySetValue(q, kSecReturnRef, kCFBooleanTrue);
    CFDictionarySetValue(q, kSecMatchLimit, kSecMatchLimitAll);
    if (keychain) {
        const void *one = keychain.ref;
        Cf<CFArrayRef> list(CFArrayCreate(nullptr, &one, 1, &kCFTypeArrayCallBacks));
        CFDictionarySetValue(q, kSecMatchSearchList, list);
    }
    CFTypeRef found = nullptr;
    if (SecItemCopyMatching(q, &found) != errSecSuccess || !found) return out;
    Cf<CFArrayRef> identities(static_cast<CFArrayRef>(found));
    for (CFIndex i = 0; i < CFArrayGetCount(identities); ++i) {
        auto *identity = static_cast<SecIdentityRef>(const_cast<void *>(CFArrayGetValueAtIndex(identities, i)));
        Cf<SecCertificateRef> cert;
        if (SecIdentityCopyCertificate(identity, cert.out()) != errSecSuccess) continue;
        const QList<QByteArray> chain = chainTo(cert, authorities);
        if (chain.isEmpty()) continue;
        Cf<SecKeyRef> key;
        if (SecIdentityCopyPrivateKey(identity, key.out()) != errSecSuccess) continue;
        out.signature = sign(key, message, &out.error);
        if (out.signature.isEmpty()) continue;
        out.chain = chain;
        out.error.clear();
        return out;
    }
    return out;
}

Checked checkCertificate(const QList<QByteArray> &chain, const QByteArray &message, const QByteArray &signature, const QList<QSslCertificate> &trusted)
{
    Checked c;
    if (chain.isEmpty()) {
        c.why = QStringLiteral("no certificate");
        return c;
    }
    describe(chain.first(), c);
    if (trusted.isEmpty()) {
        c.why = QStringLiteral("the organization names no authority to check it against");
        return c;
    }
    Cf<CFMutableArrayRef> certs(CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks));
    for (const QByteArray &der : chain) {
        Cf<CFDataRef> d(cfData(der));
        Cf<SecCertificateRef> cert(SecCertificateCreateWithData(nullptr, d));
        if (!cert) {
            c.why = QStringLiteral("a certificate in it can't be read");
            return c;
        }
        CFArrayAppendValue(certs, cert);
    }
    Cf<CFMutableArrayRef> anchors(CFArrayCreateMutable(nullptr, 0, &kCFTypeArrayCallBacks));
    for (const QSslCertificate &t : trusted) {
        Cf<CFDataRef> d(cfData(t.toDer()));
        Cf<SecCertificateRef> cert(SecCertificateCreateWithData(nullptr, d));
        if (cert) CFArrayAppendValue(anchors, cert);
    }
    Cf<SecPolicyRef> policy(SecPolicyCreateBasicX509());
    Cf<SecTrustRef> trust;
    if (SecTrustCreateWithCertificates(certs, policy, trust.out()) != errSecSuccess) {
        c.why = QStringLiteral("it can't be checked");
        return c;
    }
    SecTrustSetAnchorCertificates(trust, anchors);
    SecTrustSetAnchorCertificatesOnly(trust, true);
    Cf<CFErrorRef> e;
    if (!SecTrustEvaluateWithError(trust, e.out())) {
        c.why = QStringLiteral("it isn't from the organization's authority, or has run out (%1)").arg(errorText(e));
        return c;
    }
    Cf<SecKeyRef> key(SecCertificateCopyKey(static_cast<SecCertificateRef>(const_cast<void *>(CFArrayGetValueAtIndex(certs, 0)))));
    if (!key || !verifyWith(key, message, signature)) {
        c.why = QStringLiteral("its signature doesn't match");
        return c;
    }
    c.ok = true;
    return c;
}

#else
// ---- Zirah: OpenSSL's libcrypto, loaded when first needed ------------------------------------
namespace
{
using Ptr = void *;
struct Crypto {
    bool ok = false;
    Ptr (*EVP_PKEY_Q_keygen)(Ptr, const char *, const char *, ...) = nullptr;
    void (*EVP_PKEY_free)(Ptr) = nullptr;
    Ptr (*BIO_new_mem_buf)(const void *, int) = nullptr;
    Ptr (*BIO_s_mem)() = nullptr;
    Ptr (*BIO_new)(Ptr) = nullptr;
    long (*BIO_ctrl)(Ptr, int, long, void *) = nullptr;
    int (*BIO_free)(Ptr) = nullptr;
    int (*PEM_write_bio_PrivateKey)(Ptr, Ptr, Ptr, unsigned char *, int, Ptr, void *) = nullptr;
    Ptr (*PEM_read_bio_PrivateKey)(Ptr, Ptr *, Ptr, void *) = nullptr;
    Ptr (*PEM_read_bio_X509)(Ptr, Ptr *, Ptr, void *) = nullptr;
    int (*i2d_PUBKEY)(Ptr, unsigned char **) = nullptr;
    Ptr (*d2i_PUBKEY)(Ptr *, const unsigned char **, long) = nullptr;
    Ptr (*EVP_MD_CTX_new)() = nullptr;
    void (*EVP_MD_CTX_free)(Ptr) = nullptr;
    Ptr (*EVP_sha256)() = nullptr;
    int (*EVP_DigestSignInit)(Ptr, Ptr *, Ptr, Ptr, Ptr) = nullptr;
    int (*EVP_DigestSign)(Ptr, unsigned char *, size_t *, const unsigned char *, size_t) = nullptr;
    int (*EVP_DigestVerifyInit)(Ptr, Ptr *, Ptr, Ptr, Ptr) = nullptr;
    int (*EVP_DigestVerify)(Ptr, const unsigned char *, size_t, const unsigned char *, size_t) = nullptr;
    Ptr (*d2i_X509)(Ptr *, const unsigned char **, long) = nullptr;
    int (*i2d_X509)(Ptr, unsigned char **) = nullptr;
    void (*X509_free)(Ptr) = nullptr;
    Ptr (*X509_get_pubkey)(Ptr) = nullptr;
    Ptr (*X509_STORE_new)() = nullptr;
    void (*X509_STORE_free)(Ptr) = nullptr;
    int (*X509_STORE_add_cert)(Ptr, Ptr) = nullptr;
    Ptr (*X509_STORE_CTX_new)() = nullptr;
    void (*X509_STORE_CTX_free)(Ptr) = nullptr;
    int (*X509_STORE_CTX_init)(Ptr, Ptr, Ptr, Ptr) = nullptr;
    int (*X509_verify_cert)(Ptr) = nullptr;
    int (*X509_STORE_CTX_get_error)(Ptr) = nullptr;
    const char *(*X509_verify_cert_error_string)(long) = nullptr;
    Ptr (*OPENSSL_sk_new_null)() = nullptr;
    int (*OPENSSL_sk_push)(Ptr, const void *) = nullptr;
    int (*OPENSSL_sk_num)(Ptr) = nullptr;
    Ptr (*OPENSSL_sk_value)(Ptr, int) = nullptr;
    void (*OPENSSL_sk_free)(Ptr) = nullptr;
    Ptr (*d2i_PKCS12_bio)(Ptr, Ptr *) = nullptr;
    int (*PKCS12_parse)(Ptr, const char *, Ptr *, Ptr *, Ptr *) = nullptr;
    void (*PKCS12_free)(Ptr) = nullptr;
    int (*PKCS12_mac_present)(Ptr) = nullptr;
    int (*PKCS12_verify_mac)(Ptr, const char *, int) = nullptr;
    int (*X509_check_ca)(Ptr) = nullptr;
    Ptr (*X509_STORE_CTX_get1_chain)(Ptr) = nullptr;
    Ptr (*OSSL_PROVIDER_try_load)(Ptr, const char *, int) = nullptr;
    int (*OSSL_PROVIDER_unload)(Ptr) = nullptr;
    void (*CRYPTO_free)(void *, const char *, int) = nullptr;
    void (*ERR_clear_error)() = nullptr;
};

const Crypto &crypto()
{
    static Crypto c = [] {
        Crypto c;
        static QLibrary lib(QStringLiteral("crypto"), 3);   // libcrypto.so.3
        if (!lib.load()) {
            lib.setFileNameAndVersion(QStringLiteral("crypto"), QString());
            if (!lib.load()) return c;
        }
        bool all = true;
        auto get = [&](auto &fn, const char *symbol) {
            fn = reinterpret_cast<std::remove_reference_t<decltype(fn)>>(lib.resolve(symbol));
            all = all && fn;
        };
        get(c.EVP_PKEY_Q_keygen, "EVP_PKEY_Q_keygen");
        get(c.EVP_PKEY_free, "EVP_PKEY_free");
        get(c.BIO_new_mem_buf, "BIO_new_mem_buf");
        get(c.BIO_s_mem, "BIO_s_mem");
        get(c.BIO_new, "BIO_new");
        get(c.BIO_ctrl, "BIO_ctrl");
        get(c.BIO_free, "BIO_free");
        get(c.PEM_write_bio_PrivateKey, "PEM_write_bio_PrivateKey");
        get(c.PEM_read_bio_PrivateKey, "PEM_read_bio_PrivateKey");
        get(c.PEM_read_bio_X509, "PEM_read_bio_X509");
        get(c.i2d_PUBKEY, "i2d_PUBKEY");
        get(c.d2i_PUBKEY, "d2i_PUBKEY");
        get(c.EVP_MD_CTX_new, "EVP_MD_CTX_new");
        get(c.EVP_MD_CTX_free, "EVP_MD_CTX_free");
        get(c.EVP_sha256, "EVP_sha256");
        get(c.EVP_DigestSignInit, "EVP_DigestSignInit");
        get(c.EVP_DigestSign, "EVP_DigestSign");
        get(c.EVP_DigestVerifyInit, "EVP_DigestVerifyInit");
        get(c.EVP_DigestVerify, "EVP_DigestVerify");
        get(c.d2i_X509, "d2i_X509");
        get(c.i2d_X509, "i2d_X509");
        get(c.X509_free, "X509_free");
        get(c.X509_get_pubkey, "X509_get_pubkey");
        get(c.X509_STORE_new, "X509_STORE_new");
        get(c.X509_STORE_free, "X509_STORE_free");
        get(c.X509_STORE_add_cert, "X509_STORE_add_cert");
        get(c.X509_STORE_CTX_new, "X509_STORE_CTX_new");
        get(c.X509_STORE_CTX_free, "X509_STORE_CTX_free");
        get(c.X509_STORE_CTX_init, "X509_STORE_CTX_init");
        get(c.X509_verify_cert, "X509_verify_cert");
        get(c.X509_STORE_CTX_get_error, "X509_STORE_CTX_get_error");
        get(c.X509_verify_cert_error_string, "X509_verify_cert_error_string");
        get(c.OPENSSL_sk_new_null, "OPENSSL_sk_new_null");
        get(c.OPENSSL_sk_push, "OPENSSL_sk_push");
        get(c.OPENSSL_sk_num, "OPENSSL_sk_num");
        get(c.OPENSSL_sk_value, "OPENSSL_sk_value");
        get(c.OPENSSL_sk_free, "OPENSSL_sk_free");
        get(c.d2i_PKCS12_bio, "d2i_PKCS12_bio");
        get(c.PKCS12_parse, "PKCS12_parse");
        get(c.PKCS12_free, "PKCS12_free");
        get(c.PKCS12_mac_present, "PKCS12_mac_present");
        get(c.PKCS12_verify_mac, "PKCS12_verify_mac");
        get(c.X509_check_ca, "X509_check_ca");
        get(c.X509_STORE_CTX_get1_chain, "X509_STORE_CTX_get1_chain");
        get(c.OSSL_PROVIDER_try_load, "OSSL_PROVIDER_try_load");
        get(c.OSSL_PROVIDER_unload, "OSSL_PROVIDER_unload");
        get(c.CRYPTO_free, "CRYPTO_free");
        get(c.ERR_clear_error, "ERR_clear_error");
        c.ok = all;
        return c;
    }();
    return c;
}

// libcrypto is the one Qt's TLS uses too, in the same thread: what failed here (the end of a
// PEM file, a chain that doesn't check out) must not stay in its error queue, or the next
// TLS read thinks the connection failed. Every way out of here clears it.
struct ClearErrors {
    ~ClearErrors()
    {
        if (crypto().ok) crypto().ERR_clear_error();
    }
};

QByteArray bioBytes(Ptr bio)
{
    char *data = nullptr;
    const long n = crypto().BIO_ctrl(bio, 3 /* BIO_CTRL_INFO */, 0, &data);
    return n > 0 && data ? QByteArray(data, n) : QByteArray();
}

QByteArray spkiOf(Ptr pkey)
{
    unsigned char *out = nullptr;
    const int n = crypto().i2d_PUBKEY(pkey, &out);
    QByteArray b = n > 0 ? QByteArray(reinterpret_cast<char *>(out), n) : QByteArray();
    if (out) crypto().CRYPTO_free(out, __FILE__, __LINE__);
    return b;
}

QByteArray derOf(Ptr x509)
{
    unsigned char *out = nullptr;
    const int n = crypto().i2d_X509(x509, &out);
    QByteArray b = n > 0 ? QByteArray(reinterpret_cast<char *>(out), n) : QByteArray();
    if (out) crypto().CRYPTO_free(out, __FILE__, __LINE__);
    return b;
}

// A PEM key, with its password if it has one. (Never none at all: OpenSSL would ask on the terminal.)
Ptr readKey(const QByteArray &pem, const QByteArray &password = {})
{
    Ptr bio = crypto().BIO_new_mem_buf(pem.constData(), int(pem.size()));
    Ptr key = crypto().PEM_read_bio_PrivateKey(bio, nullptr, nullptr, const_cast<char *>(password.isNull() ? "" : password.constData()));
    crypto().BIO_free(bio);
    return key;
}

Ptr deviceKey(QString *error)
{
    const Crypto &c = crypto();
    if (!c.ok) {
        if (error) *error = QStringLiteral("OpenSSL's libcrypto isn't here");
        return nullptr;
    }
    const QString path = deviceKeyFile();
    QFile f(path);
    if (f.open(QIODevice::ReadOnly)) {
        if (Ptr k = readKey(f.readAll())) return k;
        if (error) *error = QStringLiteral("%1 can't be read").arg(path);
        return nullptr;
    }
    Ptr k = c.EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "P-256");
    if (!k) {
        if (error) *error = QStringLiteral("a key couldn't be made");
        return nullptr;
    }
    Ptr bio = c.BIO_new(c.BIO_s_mem());
    c.PEM_write_bio_PrivateKey(bio, k, nullptr, nullptr, 0, nullptr, nullptr);
    const QByteArray pem = bioBytes(bio);
    c.BIO_free(bio);
    if (pem.isEmpty() || !writePrivate(path, pem, error)) {
        c.EVP_PKEY_free(k);
        return nullptr;
    }
    return k;
}

QByteArray sign(Ptr key, const QByteArray &message)
{
    const Crypto &c = crypto();
    Ptr ctx = c.EVP_MD_CTX_new();
    QByteArray sig;
    size_t len = 0;
    if (c.EVP_DigestSignInit(ctx, nullptr, c.EVP_sha256(), nullptr, key) == 1
        && c.EVP_DigestSign(ctx, nullptr, &len, reinterpret_cast<const unsigned char *>(message.constData()), size_t(message.size())) == 1) {
        sig.resize(qsizetype(len));
        if (c.EVP_DigestSign(ctx, reinterpret_cast<unsigned char *>(sig.data()), &len, reinterpret_cast<const unsigned char *>(message.constData()),
                             size_t(message.size())) == 1)
            sig.resize(qsizetype(len));
        else sig.clear();
    }
    c.EVP_MD_CTX_free(ctx);
    return sig;
}

bool verifyWith(Ptr key, const QByteArray &message, const QByteArray &signature)
{
    const Crypto &c = crypto();
    Ptr ctx = c.EVP_MD_CTX_new();
    const bool ok = c.EVP_DigestVerifyInit(ctx, nullptr, c.EVP_sha256(), nullptr, key) == 1
                    && c.EVP_DigestVerify(ctx, reinterpret_cast<const unsigned char *>(signature.constData()), size_t(signature.size()),
                                          reinterpret_cast<const unsigned char *>(message.constData()), size_t(message.size())) == 1;
    c.EVP_MD_CTX_free(ctx);
    return ok;
}

Ptr x509Of(const QByteArray &der)
{
    const auto *p = reinterpret_cast<const unsigned char *>(der.constData());
    return crypto().d2i_X509(nullptr, &p, long(der.size()));
}

// The chain from a certificate to one of the authorities (DER, the certificate first; `others`
// may hold the ones between), or none: not from them, or run out
QList<QByteArray> chainTo(const QByteArray &leafDer, const QList<QByteArray> &others, const QList<QByteArray> &authorities)
{
    const Crypto &c = crypto();
    QList<QByteArray> out;
    Ptr leaf = x509Of(leafDer);
    if (!leaf) return out;
    QList<Ptr> owned{leaf};
    Ptr store = c.X509_STORE_new();
    for (const QByteArray &der : authorities)
        if (Ptr x = x509Of(der)) {
            c.X509_STORE_add_cert(store, x);
            owned << x;
        }
    Ptr untrusted = c.OPENSSL_sk_new_null();
    for (const QByteArray &der : others)
        if (der != leafDer)
            if (Ptr x = x509Of(der)) {
                c.OPENSSL_sk_push(untrusted, x);
                owned << x;
            }
    Ptr ctx = c.X509_STORE_CTX_new();
    if (c.X509_STORE_CTX_init(ctx, store, leaf, untrusted) == 1 && c.X509_verify_cert(ctx) == 1)
        if (Ptr chain = c.X509_STORE_CTX_get1_chain(ctx)) {
            for (int i = 0; i < c.OPENSSL_sk_num(chain); ++i) {
                Ptr x = c.OPENSSL_sk_value(chain, i);
                out << derOf(x);
                c.X509_free(x);
            }
            c.OPENSSL_sk_free(chain);
        }
    c.X509_STORE_CTX_free(ctx);
    c.OPENSSL_sk_free(untrusted);
    for (Ptr x : owned) c.X509_free(x);
    c.X509_STORE_free(store);
    return out;
}

bool isAuthority(const QByteArray &der)
{
    Ptr x = x509Of(der);
    const bool ca = !x || crypto().X509_check_ca(x) > 0;
    if (x) crypto().X509_free(x);
    return ca;
}

// ---- smart cards and tokens: PKCS#11, through p11-kit -----------------------------------------
// The few PKCS#11 types and numbers used here, laid out as the standard's are on Linux (no
// packing), so the build needs no PKCS#11 headers; the modules are loaded only when a host asks.
namespace Ck
{
using Ulong = unsigned long;
using Rv = Ulong;
struct Version {
    unsigned char major, minor;
};
struct Attribute {
    Ulong type;
    void *value;
    Ulong length;
};
struct Mechanism {
    Ulong mechanism;
    void *parameter;
    Ulong length;
};
struct InitArgs {
    void *create = nullptr, *destroy = nullptr, *lock = nullptr, *unlock = nullptr;
    Ulong flags = 0x2;   // CKF_OS_LOCKING_OK
    void *reserved = nullptr;
};
struct TokenInfo {
    unsigned char label[32], manufacturer[32], model[16], serial[16];
    Ulong flags, maxSessions, sessions, maxRwSessions, rwSessions, maxPin, minPin, publicMemory, freePublicMemory, privateMemory, freePrivateMemory;
    Version hardware, firmware;
    unsigned char time[16];
};
using Unused = void (*)();
struct Functions {
    Version version;
    Rv (*C_Initialize)(void *);
    Rv (*C_Finalize)(void *);
    Unused C_GetInfo, C_GetFunctionList;
    Rv (*C_GetSlotList)(unsigned char, Ulong *, Ulong *);
    Unused C_GetSlotInfo;
    Rv (*C_GetTokenInfo)(Ulong, TokenInfo *);
    Unused C_GetMechanismList, C_GetMechanismInfo, C_InitToken, C_InitPIN, C_SetPIN;
    Rv (*C_OpenSession)(Ulong, Ulong, void *, void *, Ulong *);
    Rv (*C_CloseSession)(Ulong);
    Unused C_CloseAllSessions, C_GetSessionInfo, C_GetOperationState, C_SetOperationState;
    Rv (*C_Login)(Ulong, Ulong, const unsigned char *, Ulong);
    Rv (*C_Logout)(Ulong);
    Unused C_CreateObject, C_CopyObject, C_DestroyObject, C_GetObjectSize;
    Rv (*C_GetAttributeValue)(Ulong, Ulong, Attribute *, Ulong);
    Unused C_SetAttributeValue;
    Rv (*C_FindObjectsInit)(Ulong, Attribute *, Ulong);
    Rv (*C_FindObjects)(Ulong, Ulong *, Ulong, Ulong *);
    Rv (*C_FindObjectsFinal)(Ulong);
    Unused C_EncryptInit, C_Encrypt, C_EncryptUpdate, C_EncryptFinal, C_DecryptInit, C_Decrypt, C_DecryptUpdate, C_DecryptFinal;
    Unused C_DigestInit, C_Digest, C_DigestUpdate, C_DigestKey, C_DigestFinal;
    Rv (*C_SignInit)(Ulong, Mechanism *, Ulong);
    Rv (*C_Sign)(Ulong, const unsigned char *, Ulong, unsigned char *, Ulong *);
};
constexpr Rv Ok = 0, MechanismInvalid = 0x70, PinIncorrect = 0xa0, PinInvalid = 0xa1, PinLenRange = 0xa2, PinExpired = 0xa3, PinLocked = 0xa4,
             AlreadyLoggedIn = 0x100, AlreadyInitialized = 0x191;
constexpr Ulong SerialSession = 0x4, User = 1, ContextSpecific = 2;
constexpr Ulong LoginRequired = 0x4, ProtectedPath = 0x100, PinCountLow = 0x10000, PinFinalTry = 0x20000, UserPinLocked = 0x40000;
constexpr Ulong Class = 0x0, Value = 0x11, CertificateType = 0x80, KeyType = 0x100, Id = 0x102, AlwaysAuthenticate = 0x202;
constexpr Ulong Certificate = 1, PrivateKey = 3, X509 = 0, Rsa = 0, Ec = 3;
constexpr Ulong RsaPkcs = 0x1, Sha256RsaPkcs = 0x40, Ecdsa = 0x1041, EcdsaSha256 = 0x1044;
}

// libp11-kit, which knows the modules installed for smart cards and tokens (OpenSC's, a token maker's)
struct P11Kit {
    bool ok = false;
    Ck::Functions **(*load)(int) = nullptr;
    void (*release)(Ck::Functions **) = nullptr;
    char *(*name)(Ck::Functions *) = nullptr;
};

const P11Kit &p11kit()
{
    static P11Kit k = [] {
        P11Kit k;
        static QLibrary lib(QStringLiteral("p11-kit"), 0);   // libp11-kit.so.0
        if (!lib.load()) return k;
        k.load = reinterpret_cast<decltype(k.load)>(lib.resolve("p11_kit_modules_load_and_initialize"));
        k.release = reinterpret_cast<decltype(k.release)>(lib.resolve("p11_kit_modules_finalize_and_release"));
        k.name = reinterpret_cast<decltype(k.name)>(lib.resolve("p11_kit_module_get_name"));
        k.ok = k.load && k.release && k.name;
        return k;
    }();
    return k;
}

// The PKCS#11 modules to look in, started for one signature and stopped after it, so a card's
// login doesn't outlast it: the one the tests name, else every one p11-kit knows
class Modules
{
  public:
    Modules()
    {
        const QString given = qEnvironmentVariable("WB_PKCS11_MODULE");
        if (!given.isEmpty()) {
            static QHash<QString, QLibrary *> libs;   // (kept loaded, like libcrypto)
            QLibrary *&lib = libs[given];
            if (!lib) lib = new QLibrary(given);
            using Get = Ck::Rv (*)(Ck::Functions **);
            const auto get = lib->load() ? reinterpret_cast<Get>(lib->resolve("C_GetFunctionList")) : nullptr;
            Ck::Functions *f = nullptr;
            if (!get || get(&f) != Ck::Ok || !f) return;
            Ck::InitArgs args;
            const Ck::Rv rv = f->C_Initialize(&args);
            if (rv == Ck::Ok) m_own = f;
            if (rv == Ck::Ok || rv == Ck::AlreadyInitialized) m_list << f;
            return;
        }
        const P11Kit &k = p11kit();
        if (!k.ok) return;
        m_kit = k.load(0);
        for (Ck::Functions **m = m_kit; m && *m; ++m) {
            char *name = k.name(*m);
            const bool trust = name && qstrcmp(name, "p11-kit-trust") == 0;   // the system's authorities: no one's own
            std::free(name);
            if (!trust) m_list << *m;
        }
    }
    ~Modules()
    {
        if (m_own) m_own->C_Finalize(nullptr);
        if (m_kit) p11kit().release(m_kit);
    }
    Modules(const Modules &) = delete;
    Modules &operator=(const Modules &) = delete;
    const QList<Ck::Functions *> &list() const { return m_list; }

  private:
    QList<Ck::Functions *> m_list;
    Ck::Functions *m_own = nullptr;
    Ck::Functions **m_kit = nullptr;
};

struct Session {
    Ck::Functions *f;
    Ck::Ulong handle = 0;
    bool open = false, loggedIn = false;
    Session(Ck::Functions *f, Ck::Ulong slot) : f(f) { open = f->C_OpenSession(slot, Ck::SerialSession, nullptr, nullptr, &handle) == Ck::Ok; }
    ~Session()
    {
        if (loggedIn) f->C_Logout(handle);
        if (open) f->C_CloseSession(handle);
    }
    Session(const Session &) = delete;
    Session &operator=(const Session &) = delete;

    QByteArray attribute(Ck::Ulong object, Ck::Ulong type) const
    {
        Ck::Attribute a{type, nullptr, 0};
        if (f->C_GetAttributeValue(handle, object, &a, 1) != Ck::Ok || a.length > (1u << 20)) return {};
        QByteArray v(qsizetype(a.length), '\0');
        a.value = v.data();
        if (f->C_GetAttributeValue(handle, object, &a, 1) != Ck::Ok || a.length > Ck::Ulong(v.size())) return {};
        v.resize(qsizetype(a.length));
        return v;
    }
    Ck::Ulong number(Ck::Ulong object, Ck::Ulong type) const
    {
        const QByteArray v = attribute(object, type);
        return v.size() == sizeof(Ck::Ulong) ? *reinterpret_cast<const Ck::Ulong *>(v.constData()) : ~Ck::Ulong(0);
    }
    QList<Ck::Ulong> find(Ck::Ulong kind, const QByteArray &id = {}) const
    {
        QList<Ck::Ulong> out;
        Ck::Ulong x509 = Ck::X509;
        QList<Ck::Attribute> match{{Ck::Class, &kind, sizeof kind}};
        if (kind == Ck::Certificate) match.append({Ck::CertificateType, &x509, sizeof x509});
        if (!id.isNull()) match.append({Ck::Id, const_cast<char *>(id.constData()), Ck::Ulong(id.size())});
        if (f->C_FindObjectsInit(handle, match.data(), Ck::Ulong(match.size())) != Ck::Ok) return out;
        Ck::Ulong found[32], n = 0;
        while (out.size() < 256 && f->C_FindObjects(handle, found, 32, &n) == Ck::Ok && n > 0)
            for (Ck::Ulong i = 0; i < n; ++i) out << found[i];
        f->C_FindObjectsFinal(handle);
        return out;
    }
    Ck::Rv login(Ck::Ulong who, const QByteArray &pin, bool keypad) const
    {
        return keypad ? f->C_Login(handle, who, nullptr, 0)   // the reader's own keypad asks
                      : f->C_Login(handle, who, reinterpret_cast<const unsigned char *>(pin.constData()), Ck::Ulong(pin.size()));
    }
};

// ECDSA from a card is r and s side by side; OpenSSL and the Mac check it as DER
QByteArray derSignature(const QByteArray &raw)
{
    if (raw.isEmpty() || raw.size() % 2) return {};
    auto integer = [](QByteArray v) {
        while (v.size() > 1 && v[0] == 0) v.remove(0, 1);
        if (v[0] & 0x80) v.prepend('\0');
        return QByteArray(1, 0x02) + char(v.size()) + v;
    };
    const QByteArray body = integer(raw.left(raw.size() / 2)) + integer(raw.mid(raw.size() / 2));
    return (body.size() < 128 ? QByteArray(1, 0x30) : QByteArray("\x30\x81", 2)) + char(body.size()) + body;
}

// The card's key signing message with SHA-256: PKCS#1 v1.5 for RSA, ECDSA for EC, as the device key
QByteArray signOnCard(const Session &s, Ck::Ulong key, const QByteArray &message, const QByteArray &pin, bool keypad)
{
    const QByteArray digest = QCryptographicHash::hash(message, QCryptographicHash::Sha256);
    struct Way {
        Ck::Ulong mechanism;
        QByteArray data;
        bool ec;
    };
    QList<Way> ways;
    const Ck::Ulong type = s.number(key, Ck::KeyType);
    if (type == Ck::Rsa)   // (SHA-256's DigestInfo before the hash, for cards that only pad)
        ways = {{Ck::Sha256RsaPkcs, message, false}, {Ck::RsaPkcs, QByteArray::fromHex("3031300d060960864801650304020105000420") + digest, false}};
    else if (type == Ck::Ec)
        ways = {{Ck::Ecdsa, digest, true}, {Ck::EcdsaSha256, message, true}};
    const QByteArray always = s.attribute(key, Ck::AlwaysAuthenticate);
    for (const Way &w : ways) {
        Ck::Mechanism m{w.mechanism, nullptr, 0};
        if (s.f->C_SignInit(s.handle, &m, key) != Ck::Ok) continue;   // (it doesn't sign that way)
        if (always.size() == 1 && always[0]) s.login(Ck::ContextSpecific, pin, keypad);   // a key that asks every time
        unsigned char sig[2048];
        Ck::Ulong len = sizeof sig;
        if (s.f->C_Sign(s.handle, reinterpret_cast<const unsigned char *>(w.data.constData()), Ck::Ulong(w.data.size()), sig, &len) != Ck::Ok)
            return {};
        const QByteArray raw(reinterpret_cast<const char *>(sig), qsizetype(len));
        return w.ec ? derSignature(raw) : raw;
    }
    return {};
}

QString pinWarning(Ck::Ulong flags)
{
    return flags & Ck::PinFinalTry ? QStringLiteral("last") : flags & Ck::PinCountLow ? QStringLiteral("low") : QString();
}

// A smart card's or token's certificate from one of the authorities, its key signing message.
// The card is asked for nothing (not even its PIN) unless it holds such a certificate.
Signed signWithCard(const QByteArray &message, const QList<QByteArray> &authorities, const QByteArray &pin)
{
    Signed out;
    const Modules modules;
    for (Ck::Functions *f : modules.list()) {
        Ck::Ulong count = 0;
        if (f->C_GetSlotList(1, nullptr, &count) != Ck::Ok || count == 0 || count > 64) continue;
        QList<Ck::Ulong> found(qsizetype(count), 0);
        if (f->C_GetSlotList(1, found.data(), &count) != Ck::Ok) continue;
        found.resize(qsizetype(qMin<Ck::Ulong>(count, Ck::Ulong(found.size()))));
        for (const Ck::Ulong slot : std::as_const(found)) {
            Ck::TokenInfo info{};
            if (f->C_GetTokenInfo(slot, &info) != Ck::Ok) continue;
            Session s(f, slot);
            if (!s.open) continue;
            // The person's certificates on it from the host's authorities (others on it may be between)
            QList<std::pair<QByteArray, QByteArray>> certs;   // (DER, id)
            QList<QByteArray> all;
            for (const Ck::Ulong o : s.find(Ck::Certificate)) {
                const QByteArray der = s.attribute(o, Ck::Value);
                if (der.isEmpty()) continue;
                certs.append({der, s.attribute(o, Ck::Id)});
                all << der;
            }
            QList<std::pair<QByteArray, QList<QByteArray>>> mine;   // (id, chain)
            for (const auto &[der, id] : std::as_const(certs)) {
                if (isAuthority(der)) continue;
                const QList<QByteArray> chain = chainTo(der, all, authorities);
                if (!chain.isEmpty()) mine.append({id, chain});
            }
            if (mine.isEmpty()) continue;
            out = Signed();
            out.what = QString::fromUtf8(reinterpret_cast<const char *>(info.label), sizeof info.label).trimmed();
            // Its PIN, or the reader's keypad
            const bool keypad = info.flags & Ck::ProtectedPath;
            if (info.flags & Ck::UserPinLocked) {
                out.error = QStringLiteral("the card “%1” is locked after too many wrong PINs").arg(out.what);
                continue;
            }
            if (info.flags & Ck::LoginRequired) {
                if (pin.isEmpty() && !keypad) {
                    out.needs = QStringLiteral("pin");
                    out.warning = pinWarning(info.flags);
                    return out;
                }
                const Ck::Rv rv = s.login(Ck::User, pin, keypad);
                if (rv == Ck::PinIncorrect || rv == Ck::PinInvalid || rv == Ck::PinLenRange) {
                    Ck::TokenInfo now{};
                    f->C_GetTokenInfo(slot, &now);
                    if (now.flags & Ck::UserPinLocked) {
                        out.error = QStringLiteral("the card “%1” is locked after too many wrong PINs").arg(out.what);
                        return out;
                    }
                    out.needs = QStringLiteral("pin");
                    out.wrong = true;
                    out.warning = pinWarning(now.flags);
                    return out;
                }
                if (rv == Ck::PinLocked || rv == Ck::PinExpired) {
                    out.error = rv == Ck::PinLocked ? QStringLiteral("the card “%1” is locked after too many wrong PINs").arg(out.what)
                                                    : QStringLiteral("the card “%1” needs a new PIN first").arg(out.what);
                    return out;
                }
                if (rv != Ck::Ok && rv != Ck::AlreadyLoggedIn) {
                    out.error = QStringLiteral("the card “%1” didn't let Whiteboard in (PKCS#11 0x%2)").arg(out.what).arg(rv, 0, 16);
                    continue;
                }
                s.loggedIn = rv == Ck::Ok;
            }
            for (const auto &[id, chain] : std::as_const(mine)) {
                for (const Ck::Ulong key : s.find(Ck::PrivateKey, id)) {
                    const QByteArray sig = signOnCard(s, key, message, pin, keypad);
                    // (checked here too: a key that isn't the certificate's is no use to the host)
                    Ptr leaf = x509Of(chain.first());
                    Ptr pub = leaf ? crypto().X509_get_pubkey(leaf) : nullptr;
                    const bool fits = pub && !sig.isEmpty() && verifyWith(pub, message, sig);
                    if (pub) crypto().EVP_PKEY_free(pub);
                    if (leaf) crypto().X509_free(leaf);
                    if (!fits) continue;
                    out.chain = chain;
                    out.signature = sig;
                    out.error.clear();
                    return out;
                }
            }
            out.error = QStringLiteral("the card “%1” couldn't sign with its certificate's key").arg(out.what);
        }
    }
    return out;
}
}

bool available() { return crypto().ok; }

QByteArray devicePublicKey(QString *error)
{
    const ClearErrors clear;
    Ptr k = deviceKey(error);
    if (!k) return {};
    const QByteArray spki = spkiOf(k);
    crypto().EVP_PKEY_free(k);
    return spki;
}

QByteArray signWithDevice(const QByteArray &message, QString *error)
{
    const ClearErrors clear;
    Ptr k = deviceKey(error);
    if (!k) return {};
    const QByteArray sig = sign(k, message);
    crypto().EVP_PKEY_free(k);
    return sig;
}

bool verifyDevice(const QByteArray &publicKey, const QByteArray &message, const QByteArray &signature)
{
    const ClearErrors clear;
    if (!crypto().ok || !publicKey.startsWith(kP256Spki)) return false;
    const auto *p = reinterpret_cast<const unsigned char *>(publicKey.constData());
    Ptr k = crypto().d2i_PUBKEY(nullptr, &p, long(publicKey.size()));
    if (!k) return false;
    const bool ok = verifyWith(k, message, signature);
    crypto().EVP_PKEY_free(k);
    return ok;
}

Signed signWithCertificate(const QByteArray &message, const QList<QByteArray> &authorities, const QByteArray &secret)
{
    Signed out;
    const ClearErrors clear;
    const Crypto &c = crypto();
    if (!c.ok) return out;
    // A file IT put there (the host checks where it's from), with its password if it has one
    for (const QString &path : identityFiles()) {
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) continue;
        const QByteArray data = f.readAll();
        const QString name = QFileInfo(path).fileName();
        auto askPassword = [&] {
            out.needs = QStringLiteral("password");
            out.what = name;
            out.wrong = !secret.isEmpty();
            return out;
        };
        Ptr key = nullptr;
        QList<Ptr> certs;
        if (path.endsWith(QLatin1String(".p12")) || path.endsWith(QLatin1String(".pfx"))) {
            Ptr bio = c.BIO_new_mem_buf(data.constData(), int(data.size()));
            Ptr p12 = c.d2i_PKCS12_bio(bio, nullptr);
            c.BIO_free(bio);
            if (!p12) {
                out.error = QStringLiteral("%1 can't be read").arg(name);
                return out;
            }
            Ptr leaf = nullptr, extra = nullptr;
            auto parse = [&] { return c.PKCS12_parse(p12, secret.constData(), &key, &leaf, &extra) == 1; };
            bool parsed = parse();
            // Not opened: no password or the wrong one, or (the password fits) locked in an old way
            // (RC2, as older Windows and OpenSSL made them) that only OpenSSL's legacy provider reads
            const bool fits = c.PKCS12_mac_present(p12) == 1
                              && (secret.isEmpty() ? c.PKCS12_verify_mac(p12, nullptr, 0) == 1 || c.PKCS12_verify_mac(p12, "", 0) == 1
                                                   : c.PKCS12_verify_mac(p12, secret.constData(), int(secret.size())) == 1);
            if (!parsed && fits) {
                c.ERR_clear_error();
                if (Ptr legacy = c.OSSL_PROVIDER_try_load(nullptr, "legacy", 1)) {
                    parsed = parse();
                    c.OSSL_PROVIDER_unload(legacy);
                }
            }
            c.PKCS12_free(p12);
            if (!parsed) {
                if (!fits) return askPassword();
                out.error = QStringLiteral("%1 can't be opened: it's locked in a way this computer's OpenSSL doesn't read").arg(name);
                return out;
            }
            if (leaf) certs << leaf;
            for (int i = 0; extra && i < c.OPENSSL_sk_num(extra); ++i) certs << c.OPENSSL_sk_value(extra, i);
            if (extra) c.OPENSSL_sk_free(extra);
        } else {
            key = readKey(data, secret);
            if (!key && (data.contains("-----BEGIN ENCRYPTED PRIVATE KEY-----") || data.contains("Proc-Type: 4,ENCRYPTED"))) return askPassword();
            Ptr bio = c.BIO_new_mem_buf(data.constData(), int(data.size()));
            while (Ptr x = c.PEM_read_bio_X509(bio, nullptr, nullptr, nullptr)) certs << x;
            c.BIO_free(bio);
        }
        for (Ptr x : certs) {
            out.chain << derOf(x);
            c.X509_free(x);
        }
        if (!key || out.chain.isEmpty()) {
            if (key) c.EVP_PKEY_free(key);
            out.chain.clear();
            out.error = QStringLiteral("%1 needs a certificate and its private key").arg(name);
            return out;
        }
        out.signature = sign(key, message);
        c.EVP_PKEY_free(key);
        if (out.signature.isEmpty()) {
            out.chain.clear();
            out.error = QStringLiteral("the certificate's key couldn't sign");
        }
        return out;
    }
    // Else a smart card or token, if one holds a certificate from the host's authorities
    if (authorities.isEmpty()) return out;
    return signWithCard(message, authorities, secret);
}

Checked checkCertificate(const QList<QByteArray> &chain, const QByteArray &message, const QByteArray &signature, const QList<QSslCertificate> &trusted)
{
    Checked out;
    if (chain.isEmpty()) {
        out.why = QStringLiteral("no certificate");
        return out;
    }
    describe(chain.first(), out);
    const Crypto &c = crypto();
    const ClearErrors clear;
    if (!c.ok) {
        out.why = QStringLiteral("OpenSSL's libcrypto isn't here to check it");
        return out;
    }
    if (trusted.isEmpty()) {
        out.why = QStringLiteral("the organization names no authority to check it against");
        return out;
    }
    Ptr leaf = x509Of(chain.first());
    if (!leaf) {
        out.why = QStringLiteral("the certificate can't be read");
        return out;
    }
    Ptr store = c.X509_STORE_new();
    QList<Ptr> owned;
    for (const QSslCertificate &t : trusted)
        if (Ptr x = x509Of(t.toDer())) {
            c.X509_STORE_add_cert(store, x);
            owned << x;
        }
    Ptr untrusted = c.OPENSSL_sk_new_null();
    for (qsizetype i = 1; i < chain.size(); ++i)
        if (Ptr x = x509Of(chain[i])) {
            c.OPENSSL_sk_push(untrusted, x);
            owned << x;
        }
    Ptr ctx = c.X509_STORE_CTX_new();
    bool chained = c.X509_STORE_CTX_init(ctx, store, leaf, untrusted) == 1 && c.X509_verify_cert(ctx) == 1;
    if (!chained)
        out.why = QStringLiteral("it isn't from the organization's authority, or has run out (%1)")
                      .arg(QString::fromLatin1(c.X509_verify_cert_error_string(c.X509_STORE_CTX_get_error(ctx))));
    c.X509_STORE_CTX_free(ctx);
    if (chained) {
        Ptr key = c.X509_get_pubkey(leaf);
        out.ok = key && verifyWith(key, message, signature);
        if (key) c.EVP_PKEY_free(key);
        if (!out.ok) out.why = QStringLiteral("its signature doesn't match");
    }
    c.OPENSSL_sk_free(untrusted);
    for (Ptr x : owned) c.X509_free(x);
    c.X509_STORE_free(store);
    c.X509_free(leaf);
    return out;
}
#endif
}
