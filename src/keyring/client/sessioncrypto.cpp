#include "sessioncrypto.h"

#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/kdf.h>
#include <openssl/rand.h>

#include <QJsonDocument>

#include <memory>

namespace zirah::keyring
{
namespace
{
constexpr int kKeyLen = 32, kNonceLen = 12, kTagLen = 16;

struct CtxFree { void operator()(EVP_CIPHER_CTX *c) const { EVP_CIPHER_CTX_free(c); } };
struct PkeyCtxFree { void operator()(EVP_PKEY_CTX *c) const { EVP_PKEY_CTX_free(c); } };
struct PkeyFree { void operator()(EVP_PKEY *k) const { EVP_PKEY_free(k); } };
struct KdfFree { void operator()(EVP_KDF *k) const { EVP_KDF_free(k); } };
struct KdfCtxFree { void operator()(EVP_KDF_CTX *k) const { EVP_KDF_CTX_free(k); } };

QByteArray aad(const QString &direction, const QString &method, const QString &path)
{
    return ("zirah-keyring/1|" + direction + "|" + method + "|" + path).toUtf8();
}
}

BusSession::BusSession() = default;
BusSession::~BusSession() { reset(); }

void BusSession::reset()
{
    if (m_key) EVP_PKEY_free(static_cast<EVP_PKEY *>(m_key));
    m_key = nullptr;
    if (m_secret) OPENSSL_secure_clear_free(m_secret, kKeyLen);
    m_secret = nullptr;
    m_ready = false;
    path.clear();
}

QByteArray BusSession::start()
{
    reset();
    std::unique_ptr<EVP_PKEY_CTX, PkeyCtxFree> ctx(EVP_PKEY_CTX_new_from_name(nullptr, "X25519", nullptr));
    EVP_PKEY *key = nullptr;
    if (!ctx || EVP_PKEY_keygen_init(ctx.get()) <= 0 || EVP_PKEY_keygen(ctx.get(), &key) <= 0) return {};
    m_key = key;
    unsigned char pub[32];
    size_t n = sizeof pub;
    if (EVP_PKEY_get_raw_public_key(key, pub, &n) <= 0 || n != 32) return {};
    return QByteArray(reinterpret_cast<const char *>(pub), 32);
}

bool BusSession::finish(const QByteArray &peerPublic, const QByteArray &clientPublic, const QByteArray &serverPublic)
{
    if (!m_key || peerPublic.size() != 32) return false;
    std::unique_ptr<EVP_PKEY, PkeyFree> peer(EVP_PKEY_new_raw_public_key(
        EVP_PKEY_X25519, nullptr, reinterpret_cast<const unsigned char *>(peerPublic.constData()), 32));
    if (!peer) return false;
    std::unique_ptr<EVP_PKEY_CTX, PkeyCtxFree> ctx(EVP_PKEY_CTX_new(static_cast<EVP_PKEY *>(m_key), nullptr));
    auto *shared = static_cast<unsigned char *>(OPENSSL_secure_zalloc(32));
    size_t n = 32;
    bool ok = ctx && shared && EVP_PKEY_derive_init(ctx.get()) > 0 && EVP_PKEY_derive_set_peer(ctx.get(), peer.get()) > 0
              && EVP_PKEY_derive(ctx.get(), shared, &n) > 0 && n == 32;
    // An all-zero result means a low-order public key from the peer.
    if (ok) {
        unsigned char zero[32] = {};
        ok = CRYPTO_memcmp(shared, zero, 32) != 0;
    }
    if (ok) {
        std::unique_ptr<EVP_KDF, KdfFree> kdf(EVP_KDF_fetch(nullptr, "HKDF", nullptr));
        std::unique_ptr<EVP_KDF_CTX, KdfCtxFree> kctx(kdf ? EVP_KDF_CTX_new(kdf.get()) : nullptr);
        QByteArray salt = clientPublic + serverPublic;
        QByteArray info("zirah-keyring/1 bus-session");
        char digest[] = "SHA256";
        OSSL_PARAM params[] = {
            OSSL_PARAM_construct_utf8_string(OSSL_KDF_PARAM_DIGEST, digest, 0),
            OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_KEY, shared, 32),
            OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_SALT, salt.data(), size_t(salt.size())),
            OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_INFO, info.data(), size_t(info.size())),
            OSSL_PARAM_construct_end()};
        m_secret = static_cast<unsigned char *>(OPENSSL_secure_zalloc(kKeyLen));
        ok = kctx && m_secret && EVP_KDF_derive(kctx.get(), m_secret, kKeyLen, params) > 0;
    }
    if (shared) OPENSSL_secure_clear_free(shared, 32);
    // The key pair has done its job.
    EVP_PKEY_free(static_cast<EVP_PKEY *>(m_key));
    m_key = nullptr;
    m_ready = ok;
    return ok;
}

QByteArray BusSession::seal(const QJsonObject &plain, const QString &direction, const QString &method) const
{
    if (!m_ready) return {};
    QByteArray text = QJsonDocument(plain).toJson(QJsonDocument::Compact);
    QByteArray out(kNonceLen + text.size() + kTagLen, Qt::Uninitialized);
    auto *o = reinterpret_cast<unsigned char *>(out.data());
    const QByteArray ad = aad(direction, method, path);
    std::unique_ptr<EVP_CIPHER_CTX, CtxFree> ctx(EVP_CIPHER_CTX_new());
    int n = 0, total = 0;
    bool ok = ctx && RAND_bytes(o, kNonceLen) == 1
              && EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, m_secret, o) == 1
              && EVP_EncryptUpdate(ctx.get(), nullptr, &n, reinterpret_cast<const unsigned char *>(ad.constData()), int(ad.size())) == 1
              && EVP_EncryptUpdate(ctx.get(), o + kNonceLen, &n, reinterpret_cast<const unsigned char *>(text.constData()), int(text.size())) == 1;
    total = n;
    ok = ok && EVP_EncryptFinal_ex(ctx.get(), o + kNonceLen + total, &n) == 1
         && EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, kTagLen, o + kNonceLen + text.size()) == 1;
    OPENSSL_cleanse(text.data(), size_t(text.size()));
    return ok ? out : QByteArray();
}

bool BusSession::open(const QByteArray &sealed, const QString &direction, const QString &method, QJsonObject *plain) const
{
    if (!m_ready || sealed.size() < kNonceLen + kTagLen) return false;
    const auto *in = reinterpret_cast<const unsigned char *>(sealed.constData());
    const int len = int(sealed.size()) - kNonceLen - kTagLen;
    const QByteArray ad = aad(direction, method, path);
    QByteArray text(len, Qt::Uninitialized);
    std::unique_ptr<EVP_CIPHER_CTX, CtxFree> ctx(EVP_CIPHER_CTX_new());
    int n = 0;
    QByteArray tag = sealed.right(kTagLen);
    bool ok = ctx && EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, m_secret, in) == 1
              && EVP_DecryptUpdate(ctx.get(), nullptr, &n, reinterpret_cast<const unsigned char *>(ad.constData()), int(ad.size())) == 1
              && EVP_DecryptUpdate(ctx.get(), reinterpret_cast<unsigned char *>(text.data()), &n, in + kNonceLen, len) == 1
              && EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, kTagLen, tag.data()) == 1
              && EVP_DecryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char *>(text.data()) + n, &n) == 1;
    if (ok) {
        QJsonParseError error;
        const QJsonDocument doc = QJsonDocument::fromJson(text, &error);
        ok = error.error == QJsonParseError::NoError && doc.isObject();
        if (ok) *plain = doc.object();
    }
    OPENSSL_cleanse(text.data(), size_t(text.size()));
    return ok;
}

void wipeJson(QJsonObject &object)
{
    // QJsonObject keeps its strings in a private buffer that can't be reached
    // from outside, so all we can do is drop it early. The decrypted text it
    // was parsed from was wiped in open().
    object = QJsonObject();
}
}
