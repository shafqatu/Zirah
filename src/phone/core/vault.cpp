#include "vault.h"

#include <QFile>
#include <QSaveFile>

#include <sodium.h>

namespace phone
{
namespace
{
constexpr char kMagic[] = "FXPH1";
constexpr int kMagicLen = 5;
constexpr qsizetype kMaxFile = 256 * 1024 * 1024;
}

Vault::Vault()
{
    if (sodium_init() < 0) qWarning("zirah-phone: libsodium didn't start");
}

Vault::~Vault() { forget(); }

void Vault::forget()
{
    if (m_key) sodium_free(m_key);
    m_key = nullptr;
}

void Vault::setKey(QByteArray &key)
{
    forget();
    if (key.size() != crypto_aead_xchacha20poly1305_ietf_KEYBYTES) { wipe(key); return; }
    m_key = static_cast<unsigned char *>(sodium_malloc(crypto_aead_xchacha20poly1305_ietf_KEYBYTES));
    if (!m_key) { wipe(key); return; }
    memcpy(m_key, key.constData(), crypto_aead_xchacha20poly1305_ietf_KEYBYTES);
    sodium_mprotect_readonly(m_key);
    wipe(key);
}

QByteArray Vault::seal(const QByteArray &plain) const
{
    if (!m_key) return {};
    QByteArray out(kMagicLen + crypto_aead_xchacha20poly1305_ietf_NPUBBYTES + plain.size() + crypto_aead_xchacha20poly1305_ietf_ABYTES, Qt::Uninitialized);
    auto *o = reinterpret_cast<unsigned char *>(out.data());
    memcpy(o, kMagic, kMagicLen);
    unsigned char *nonce = o + kMagicLen;
    randombytes_buf(nonce, crypto_aead_xchacha20poly1305_ietf_NPUBBYTES);
    unsigned long long clen = 0;
    // The magic is the associated data: a file of another kind doesn't open
    crypto_aead_xchacha20poly1305_ietf_encrypt(nonce + crypto_aead_xchacha20poly1305_ietf_NPUBBYTES, &clen,
                                               reinterpret_cast<const unsigned char *>(plain.constData()), quint64(plain.size()),
                                               o, kMagicLen, nullptr, nonce, m_key);
    out.resize(kMagicLen + crypto_aead_xchacha20poly1305_ietf_NPUBBYTES + qsizetype(clen));
    return out;
}

bool Vault::open(const QByteArray &sealed, QByteArray *plain) const
{
    if (!m_key) return false;
    const qsizetype head = kMagicLen + crypto_aead_xchacha20poly1305_ietf_NPUBBYTES;
    if (sealed.size() < head + qsizetype(crypto_aead_xchacha20poly1305_ietf_ABYTES) || !sealed.startsWith(QByteArray(kMagic, kMagicLen))) return false;
    const auto *s = reinterpret_cast<const unsigned char *>(sealed.constData());
    QByteArray out(sealed.size() - head, Qt::Uninitialized);
    unsigned long long mlen = 0;
    if (crypto_aead_xchacha20poly1305_ietf_decrypt(reinterpret_cast<unsigned char *>(out.data()), &mlen, nullptr, s + head,
                                                   quint64(sealed.size() - head), s, kMagicLen, s + kMagicLen, m_key) != 0) {
        wipe(out);
        return false;
    }
    out.resize(qsizetype(mlen));
    *plain = out;
    return true;
}

bool Vault::writeFile(const QString &path, const QByteArray &plain) const
{
    const QByteArray sealed = seal(plain);
    if (sealed.isEmpty()) return false;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    f.write(sealed);
    return f.commit();
}

bool Vault::readFile(const QString &path, QByteArray *plain) const
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.size() > kMaxFile) return false;
    return open(f.readAll(), plain);
}

QByteArray Vault::newKey()
{
    QByteArray k(crypto_aead_xchacha20poly1305_ietf_KEYBYTES, Qt::Uninitialized);
    randombytes_buf(k.data(), size_t(k.size()));
    return k;
}

void Vault::wipe(QByteArray &b)
{
    if (!b.isEmpty() && !b.isDetached()) { b.clear(); return; }
    if (!b.isEmpty()) sodium_memzero(b.data(), size_t(b.size()));
    b.clear();
}
}
