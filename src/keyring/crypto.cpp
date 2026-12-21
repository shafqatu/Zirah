#include "crypto.h"
#include "testhooks.h"

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/kdf.h>
#include <openssl/rand.h>

#include <QJsonValue>

#include <cstring>
#include <memory>

namespace keyring::crypto
{
namespace
{
constexpr int kNonce = 12, kTag = 16, kKey = 32, kBlock = 32;
constexpr char kVersion = 1;

struct CipherCtxFree { void operator()(EVP_CIPHER_CTX *c) const { EVP_CIPHER_CTX_free(c); } };
struct PkeyFree { void operator()(EVP_PKEY *k) const { EVP_PKEY_free(k); } };
struct PkeyCtxFree { void operator()(EVP_PKEY_CTX *c) const { EVP_PKEY_CTX_free(c); } };
struct KdfFree { void operator()(EVP_KDF *k) const { EVP_KDF_free(k); } };
struct KdfCtxFree { void operator()(EVP_KDF_CTX *k) const { EVP_KDF_CTX_free(k); } };
struct BnFree { void operator()(BIGNUM *b) const { BN_clear_free(b); } };
struct BnCtxFree { void operator()(BN_CTX *c) const { BN_CTX_free(c); } };
using CipherCtx = std::unique_ptr<EVP_CIPHER_CTX, CipherCtxFree>;
using Pkey = std::unique_ptr<EVP_PKEY, PkeyFree>;
using Bn = std::unique_ptr<BIGNUM, BnFree>;

const unsigned char *u(const QByteArray &b) { return reinterpret_cast<const unsigned char *>(b.constData()); }

std::optional<KdfParams> s_kdfOverride;

// length (4 bytes, big-endian) ‖ data ‖ zeros to a multiple of 32
SecureBytes padded(const unsigned char *data, size_t size)
{
    const size_t total = ((size + 4 + kBlock - 1) / kBlock) * kBlock;
    SecureBytes out(total);
    if (out.size() != total) return {};
    out.data()[0] = uchar(size >> 24);
    out.data()[1] = uchar(size >> 16);
    out.data()[2] = uchar(size >> 8);
    out.data()[3] = uchar(size);
    if (size) std::memcpy(out.data() + 4, data, size);
    return out;
}

bool unpad(SecureBytes *buf)
{
    if (buf->size() < 4 || buf->size() % kBlock) return false;
    const unsigned char *d = buf->data();
    const size_t size = (size_t(d[0]) << 24) | (size_t(d[1]) << 16) | (size_t(d[2]) << 8) | size_t(d[3]);
    if (size > buf->size() - 4) return false;
    std::memmove(buf->data(), buf->data() + 4, size);
    buf->truncate(size);
    return true;
}

// nonce ‖ ciphertext ‖ tag, appended to `out`
bool gcmSeal(const unsigned char *key, const SecureBytes &plain, const QByteArray &aad, QByteArray *out)
{
    const qsizetype start = out->size();
    out->resize(start + kNonce + qsizetype(plain.size()) + kTag);
    auto *o = reinterpret_cast<unsigned char *>(out->data()) + start;
    CipherCtx ctx(EVP_CIPHER_CTX_new());
    int n = 0, done = 0;
    if (!ctx || RAND_bytes(o, kNonce) != 1 || EVP_EncryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, key, o) != 1)
        return false;
    if (!aad.isEmpty() && EVP_EncryptUpdate(ctx.get(), nullptr, &n, u(aad), int(aad.size())) != 1) return false;
    if (plain.size() && EVP_EncryptUpdate(ctx.get(), o + kNonce, &n, plain.data(), int(plain.size())) != 1) return false;
    done = n;
    if (EVP_EncryptFinal_ex(ctx.get(), o + kNonce + done, &n) != 1) return false;
    return EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_GET_TAG, kTag, o + kNonce + plain.size()) == 1;
}

bool gcmOpen(const unsigned char *key, const unsigned char *in, size_t size, const QByteArray &aad, SecureBytes *plain)
{
    if (size < size_t(kNonce + kTag)) return false;
    const size_t len = size - kNonce - kTag;
    SecureBytes out(len ? len : 1);
    CipherCtx ctx(EVP_CIPHER_CTX_new());
    int n = 0;
    unsigned char tag[kTag];
    std::memcpy(tag, in + kNonce + len, kTag);
    if (!ctx || EVP_DecryptInit_ex(ctx.get(), EVP_aes_256_gcm(), nullptr, key, in) != 1) return false;
    if (!aad.isEmpty() && EVP_DecryptUpdate(ctx.get(), nullptr, &n, u(aad), int(aad.size())) != 1) return false;
    if (len && EVP_DecryptUpdate(ctx.get(), out.data(), &n, in + kNonce, int(len)) != 1) return false;
    if (EVP_CIPHER_CTX_ctrl(ctx.get(), EVP_CTRL_GCM_SET_TAG, kTag, tag) != 1) return false;
    if (EVP_DecryptFinal_ex(ctx.get(), out.data() + n, &n) != 1) return false;
    out.truncate(len);
    *plain = std::move(out);
    return true;
}

Pkey x25519Private(const SecureBytes &priv)
{
    if (priv.size() != 32) return {};
    return Pkey(EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, nullptr, priv.data(), 32));
}

SecureBytes x25519Shared(EVP_PKEY *ours, const QByteArray &theirPublic)
{
    if (theirPublic.size() != 32) return {};
    Pkey peer(EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, nullptr, u(theirPublic), 32));
    std::unique_ptr<EVP_PKEY_CTX, PkeyCtxFree> ctx(EVP_PKEY_CTX_new(ours, nullptr));
    SecureBytes shared(32);
    size_t n = 32;
    if (!peer || !ctx || EVP_PKEY_derive_init(ctx.get()) <= 0 || EVP_PKEY_derive_set_peer(ctx.get(), peer.get()) <= 0
        || EVP_PKEY_derive(ctx.get(), shared.data(), &n) <= 0 || n != 32)
        return {};
    // An all-zero secret comes from a low-order point: refuse it.
    unsigned char zero[32] = {};
    if (CRYPTO_memcmp(shared.data(), zero, 32) == 0) return {};
    return shared;
}

SecureBytes sealKey(const SecureBytes &shared, const QByteArray &ephemeral, const QByteArray &recipient)
{
    return hkdfSha256(shared, ephemeral + recipient, QByteArray("zirah-keyring/1 seal"), kKey);
}

BIGNUM *prime1024()
{
    // RFC 2409's Second Oakley Group, the "ietf1024" of the Secret Service spec.
    static BIGNUM *p = BN_get_rfc2409_prime_1024(nullptr);
    return p;
}
}

// ---- randomness --------------------------------------------------------------------
QByteArray randomBytes(int count)
{
    QByteArray out(count, Qt::Uninitialized);
    if (RAND_bytes(reinterpret_cast<unsigned char *>(out.data()), count) != 1) qFatal("zirah-keyring: no randomness");
    return out;
}

SecureBytes randomKey(int count)
{
    SecureBytes out(static_cast<size_t>(count));
    if (out.size() != size_t(count) || RAND_priv_bytes(out.data(), count) != 1) qFatal("zirah-keyring: no randomness");
    return out;
}

QString randomId(int count) { return QString::fromLatin1(randomBytes(count).toHex()); }

// ---- Argon2id ----------------------------------------------------------------------------
QString KdfParams::canonical() const
{
    return QStringLiteral("argon2id,t=%1,m=%2,p=%3,salt=%4").arg(t).arg(m).arg(p).arg(QString::fromLatin1(salt.toBase64()));
}

QJsonObject KdfParams::toJson() const
{
    return {{"alg", "argon2id"}, {"t", qint64(t)}, {"m", qint64(m)}, {"p", qint64(p)}, {"salt", QString::fromLatin1(salt.toBase64())}};
}

std::optional<KdfParams> KdfParams::fromJson(const QJsonObject &json)
{
    if (json.value("alg").toString() != "argon2id") return std::nullopt;
    KdfParams k;
    k.t = quint32(json.value("t").toInteger());
    k.m = quint32(json.value("m").toInteger());
    k.p = quint32(json.value("p").toInteger());
    k.salt = QByteArray::fromBase64(json.value("salt").toString().toLatin1());
    if (!kdfSane(k)) return std::nullopt;
    return k;
}

bool kdfSane(const KdfParams &k)
{
    return k.t >= 1 && k.t <= 16 && k.p >= 1 && k.p <= 16 && k.m >= 8 * k.p && k.m <= 2u * 1024 * 1024
           && k.salt.size() >= 16 && k.salt.size() <= 64;
}

void overrideDefaultKdfForTests(const KdfParams *params);   // declared in tests only
void overrideDefaultKdfForTests(const KdfParams *params)
{
    if (params) s_kdfOverride = *params;
    else s_kdfOverride.reset();
}

KdfParams defaultKdf()
{
    KdfParams k;
    if (s_kdfOverride) k = *s_kdfOverride;
    else if (keyringTestMode() && qEnvironmentVariable("ZIRAH_KEYRING_KDF") == "fast")
        k.t = 1, k.m = 1024, k.p = 1;
    k.salt = randomBytes(16);
    return k;
}

KdfParams exportKdf()
{
    KdfParams k;
    k.t = 4;
    k.m = 262144;
    k.p = 4;
    if (keyringTestMode() && qEnvironmentVariable("ZIRAH_KEYRING_KDF") == "fast")
        k.t = 1, k.m = 1024, k.p = 1;
    k.salt = randomBytes(16);
    return k;
}

SecureBytes argon2idFull(const QByteArray &password, const QByteArray &salt, const QByteArray &secret, const QByteArray &ad,
                         quint32 t, quint32 m, quint32 p, int outLen)
{
    std::unique_ptr<EVP_KDF, KdfFree> kdf(EVP_KDF_fetch(nullptr, "ARGON2ID", nullptr));
    std::unique_ptr<EVP_KDF_CTX, KdfCtxFree> ctx(kdf ? EVP_KDF_CTX_new(kdf.get()) : nullptr);
    if (!ctx) return {};
    // OpenSSL wants a pointer even for an empty password.
    static char empty = 0;
    OSSL_PARAM params[8];
    int i = 0;
    params[i++] = OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_PASSWORD, password.isEmpty() ? &empty : const_cast<char *>(password.constData()),
                                                    size_t(password.size()));
    params[i++] = OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_SALT, const_cast<char *>(salt.constData()), size_t(salt.size()));
    params[i++] = OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ITER, &t);
    params[i++] = OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_MEMCOST, &m);
    params[i++] = OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_LANES, &p);
    if (!secret.isEmpty())
        params[i++] = OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_SECRET, const_cast<char *>(secret.constData()), size_t(secret.size()));
    if (!ad.isEmpty())
        params[i++] = OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_ARGON2_AD, const_cast<char *>(ad.constData()), size_t(ad.size()));
    params[i] = OSSL_PARAM_construct_end();
    SecureBytes out(static_cast<size_t>(outLen));
    if (EVP_KDF_derive(ctx.get(), out.data(), size_t(outLen), params) <= 0) return {};
    return out;
}

SecureBytes argon2id(const SecureBytes &password, const KdfParams &k, int outLen)
{
    if (!kdfSane(k)) return {};
    // The password is copied into a QByteArray view only for the parameter
    // list; OpenSSL copies it into its own secure context and wipes that.
    std::unique_ptr<EVP_KDF, KdfFree> kdf(EVP_KDF_fetch(nullptr, "ARGON2ID", nullptr));
    std::unique_ptr<EVP_KDF_CTX, KdfCtxFree> ctx(kdf ? EVP_KDF_CTX_new(kdf.get()) : nullptr);
    if (!ctx) return {};
    static char empty = 0;
    quint32 t = k.t, m = k.m, p = k.p;
    OSSL_PARAM params[] = {
        OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_PASSWORD,
                                          password.isEmpty() ? &empty : const_cast<char *>(password.chars()), password.size()),
        OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_SALT, const_cast<char *>(k.salt.constData()), size_t(k.salt.size())),
        OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ITER, &t),
        OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_MEMCOST, &m),
        OSSL_PARAM_construct_uint32(OSSL_KDF_PARAM_ARGON2_LANES, &p),
        OSSL_PARAM_construct_end()};
    SecureBytes out(static_cast<size_t>(outLen));
    if (EVP_KDF_derive(ctx.get(), out.data(), size_t(outLen), params) <= 0) return {};
    return out;
}

// ---- GCM seals --------------------------------------------------------------------------------
QByteArray seal(const SecureBytes &key, const QByteArray &plain, const QByteArray &aad)
{
    return sealSecure(key, SecureBytes(plain.constData(), size_t(plain.size())), aad);
}

QByteArray sealSecure(const SecureBytes &key, const SecureBytes &plain, const QByteArray &aad)
{
    if (key.size() != kKey) return {};
    const SecureBytes p = padded(plain.data(), plain.size());
    QByteArray out(1, kVersion);
    if (p.isEmpty() || !gcmSeal(key.data(), p, aad, &out)) return {};
    return out;
}

bool open(const SecureBytes &key, const QByteArray &sealed, const QByteArray &aad, SecureBytes *plain)
{
    *plain = SecureBytes();
    if (key.size() != kKey || sealed.size() < 1 + kNonce + kTag || sealed.at(0) != kVersion) return false;
    SecureBytes out;
    if (!gcmOpen(key.data(), u(sealed) + 1, size_t(sealed.size() - 1), aad, &out) || !unpad(&out)) return false;
    *plain = std::move(out);
    return true;
}

// ---- X25519 ------------------------------------------------------------------------------------
KeyPair x25519Generate()
{
    KeyPair pair;
    pair.privateKey = randomKey(32);
    pair.publicKey = x25519Public(pair.privateKey);
    return pair;
}

QByteArray x25519Public(const SecureBytes &privateKey)
{
    Pkey key = x25519Private(privateKey);
    unsigned char pub[32];
    size_t n = sizeof pub;
    if (!key || EVP_PKEY_get_raw_public_key(key.get(), pub, &n) <= 0 || n != 32) return {};
    return QByteArray(reinterpret_cast<const char *>(pub), 32);
}

QByteArray sealTo(const QByteArray &recipientPublic, const QByteArray &plain, const QByteArray &aad)
{
    if (recipientPublic.size() != 32) return {};
    const KeyPair eph = x25519Generate();
    Pkey ephKey = x25519Private(eph.privateKey);
    if (!ephKey) return {};
    const SecureBytes shared = x25519Shared(ephKey.get(), recipientPublic);
    if (shared.isEmpty()) return {};
    const SecureBytes key = sealKey(shared, eph.publicKey, recipientPublic);
    const SecureBytes p = padded(u(plain), size_t(plain.size()));
    QByteArray out(1, kVersion);
    out += eph.publicKey;
    if (key.isEmpty() || p.isEmpty() || !gcmSeal(key.data(), p, aad, &out)) return {};
    return out;
}

bool openWith(const SecureBytes &privateKey, const QByteArray &sealed, const QByteArray &aad, SecureBytes *plain)
{
    *plain = SecureBytes();
    if (sealed.size() < 1 + 32 + kNonce + kTag || sealed.at(0) != kVersion) return false;
    Pkey key = x25519Private(privateKey);
    if (!key) return false;
    const QByteArray eph = sealed.mid(1, 32);
    const SecureBytes shared = x25519Shared(key.get(), eph);
    if (shared.isEmpty()) return false;
    const SecureBytes k = sealKey(shared, eph, x25519Public(privateKey));
    SecureBytes out;
    if (k.isEmpty() || !gcmOpen(k.data(), u(sealed) + 33, size_t(sealed.size() - 33), aad, &out) || !unpad(&out)) return false;
    *plain = std::move(out);
    return true;
}

// ---- hashes ------------------------------------------------------------------------------------------
QByteArray sha256(const QByteArray &data)
{
    unsigned char md[32];
    unsigned int n = 0;
    if (EVP_Digest(data.constData(), size_t(data.size()), md, &n, EVP_sha256(), nullptr) != 1) return {};
    return QByteArray(reinterpret_cast<const char *>(md), int(n));
}

QByteArray hmacSha256(const SecureBytes &key, const QByteArray &data)
{
    unsigned char md[32];
    size_t n = sizeof md;
    char digest[] = "SHA256";
    OSSL_PARAM params[] = {OSSL_PARAM_construct_utf8_string("digest", digest, 0), OSSL_PARAM_construct_end()};
    if (EVP_Q_mac(nullptr, "HMAC", nullptr, nullptr, params, key.data(), key.size(), u(data), size_t(data.size()), md, sizeof md, &n)
        == nullptr)
        return {};
    return QByteArray(reinterpret_cast<const char *>(md), int(n));
}

SecureBytes hkdfSha256(const SecureBytes &ikm, const QByteArray &salt, const QByteArray &info, int outLen)
{
    std::unique_ptr<EVP_KDF, KdfFree> kdf(EVP_KDF_fetch(nullptr, "HKDF", nullptr));
    std::unique_ptr<EVP_KDF_CTX, KdfCtxFree> ctx(kdf ? EVP_KDF_CTX_new(kdf.get()) : nullptr);
    if (!ctx || ikm.isEmpty()) return {};
    char digest[] = "SHA256";
    OSSL_PARAM params[5];
    int i = 0;
    params[i++] = OSSL_PARAM_construct_utf8_string(OSSL_KDF_PARAM_DIGEST, digest, 0);
    params[i++] = OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_KEY, const_cast<unsigned char *>(ikm.data()), ikm.size());
    if (!salt.isEmpty())
        params[i++] = OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_SALT, const_cast<char *>(salt.constData()), size_t(salt.size()));
    if (!info.isEmpty())
        params[i++] = OSSL_PARAM_construct_octet_string(OSSL_KDF_PARAM_INFO, const_cast<char *>(info.constData()), size_t(info.size()));
    params[i] = OSSL_PARAM_construct_end();
    SecureBytes out(static_cast<size_t>(outLen));
    if (EVP_KDF_derive(ctx.get(), out.data(), size_t(outLen), params) <= 0) return {};
    return out;
}

bool constantTimeEquals(const QByteArray &a, const QByteArray &b)
{
    return a.size() == b.size() && (a.isEmpty() || CRYPTO_memcmp(a.constData(), b.constData(), size_t(a.size())) == 0);
}

// ---- Secret Service DH -----------------------------------------------------------------------------------
namespace
{
// A 256-bit exponent: plenty for a 1024-bit group, and fast.
bool dhKeyPair(BN_CTX *ctx, Bn *priv, QByteArray *pub)
{
    priv->reset(BN_secure_new());
    Bn g(BN_new()), y(BN_new());
    if (!*priv || !g || !y || !BN_set_word(g.get(), 2) || !BN_priv_rand_ex(priv->get(), 256, BN_RAND_TOP_ONE, BN_RAND_BOTTOM_ANY, 0, ctx))
        return false;
    BN_set_flags(priv->get(), BN_FLG_CONSTTIME);
    if (!BN_mod_exp_mont_consttime(y.get(), g.get(), priv->get(), prime1024(), ctx, nullptr)) return false;
    pub->resize(BN_num_bytes(y.get()));
    BN_bn2bin(y.get(), reinterpret_cast<unsigned char *>(pub->data()));
    return true;
}

SecureBytes dhShared(BN_CTX *ctx, const BIGNUM *priv, const QByteArray &peerPublic)
{
    BIGNUM *p = prime1024();
    Bn peer(BN_bin2bn(u(peerPublic), int(peerPublic.size()), nullptr)), pMinus1(BN_dup(p)), k(BN_secure_new());
    if (!peer || !pMinus1 || !k || !BN_sub_word(pMinus1.get(), 1)) return {};
    // 1 < peer < p − 1, or the "shared" value is predictable.
    if (BN_cmp(peer.get(), BN_value_one()) <= 0 || BN_cmp(peer.get(), pMinus1.get()) >= 0) return {};
    if (!BN_mod_exp_mont_consttime(k.get(), peer.get(), priv, p, ctx, nullptr)) return {};
    SecureBytes secret(128);
    if (BN_bn2binpad(k.get(), secret.data(), 128) != 128) return {};
    return hkdfSha256(secret, {}, {}, 16);
}
}

bool dhServer(const QByteArray &clientPublic, QByteArray *serverPublic, SecureBytes *aesKey)
{
    std::unique_ptr<BN_CTX, BnCtxFree> ctx(BN_CTX_secure_new());
    Bn priv;
    if (!ctx || clientPublic.isEmpty() || clientPublic.size() > 128 || !dhKeyPair(ctx.get(), &priv, serverPublic)) return false;
    *aesKey = dhShared(ctx.get(), priv.get(), clientPublic);
    return aesKey->size() == 16;
}

DhClient dhClientStart()
{
    DhClient c;
    std::unique_ptr<BN_CTX, BnCtxFree> ctx(BN_CTX_secure_new());
    Bn priv;
    if (!ctx || !dhKeyPair(ctx.get(), &priv, &c.publicValue)) return {};
    c.privateValue = SecureBytes(size_t(BN_num_bytes(priv.get())));
    BN_bn2bin(priv.get(), c.privateValue.data());
    return c;
}

SecureBytes dhClientFinish(const DhClient &client, const QByteArray &serverPublic)
{
    std::unique_ptr<BN_CTX, BnCtxFree> ctx(BN_CTX_secure_new());
    Bn priv(BN_secure_new());
    if (!ctx || !priv || !BN_bin2bn(client.privateValue.data(), int(client.privateValue.size()), priv.get())) return {};
    BN_set_flags(priv.get(), BN_FLG_CONSTTIME);
    return dhShared(ctx.get(), priv.get(), serverPublic);
}

QByteArray aes128CbcEncrypt(const SecureBytes &key, const QByteArray &plain, QByteArray *iv)
{
    if (key.size() != 16) return {};
    *iv = randomBytes(16);
    QByteArray out(plain.size() + 16, Qt::Uninitialized);
    CipherCtx ctx(EVP_CIPHER_CTX_new());
    int n = 0, total = 0;
    if (!ctx || EVP_EncryptInit_ex(ctx.get(), EVP_aes_128_cbc(), nullptr, key.data(), u(*iv)) != 1
        || EVP_EncryptUpdate(ctx.get(), reinterpret_cast<unsigned char *>(out.data()), &n, u(plain), int(plain.size())) != 1)
        return {};
    total = n;
    if (EVP_EncryptFinal_ex(ctx.get(), reinterpret_cast<unsigned char *>(out.data()) + total, &n) != 1) return {};
    out.truncate(total + n);
    return out;
}

bool aes128CbcDecrypt(const SecureBytes &key, const QByteArray &iv, const QByteArray &cipher, SecureBytes *plain)
{
    if (key.size() != 16 || iv.size() != 16 || cipher.isEmpty() || cipher.size() % 16) return false;
    SecureBytes out(size_t(cipher.size()) + 16);
    CipherCtx ctx(EVP_CIPHER_CTX_new());
    int n = 0, total = 0;
    if (!ctx || EVP_DecryptInit_ex(ctx.get(), EVP_aes_128_cbc(), nullptr, key.data(), u(iv)) != 1
        || EVP_DecryptUpdate(ctx.get(), out.data(), &n, u(cipher), int(cipher.size())) != 1)
        return false;
    total = n;
    if (EVP_DecryptFinal_ex(ctx.get(), out.data() + total, &n) != 1) return false;
    out.truncate(size_t(total + n));
    *plain = std::move(out);
    return true;
}

QString lastError()
{
    unsigned long e = 0, last = 0;
    while ((e = ERR_get_error()) != 0) last = e;
    if (!last) return {};
    char buf[256];
    ERR_error_string_n(last, buf, sizeof buf);
    return QString::fromLatin1(buf);
}
}
