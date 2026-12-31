// SPDX-License-Identifier: GPL-3.0-or-later
#include "secondstep.h"

#include "../keyring/totp.h"

#include <openssl/crypto.h>
#include <openssl/rand.h>

#include <QUrl>
#include <QUrlQuery>

namespace secondstep
{
namespace
{
keyring::totp::Params paramsOf(const QByteArray &key)
{
    keyring::totp::Params p;
    p.secret = keyring::SecureBytes(key.constData(), size_t(key.size()));
    p.digits = kDigits;
    p.period = kPeriod;
    return p;
}

// Six ASCII digits, spaces between them allowed ("418 207", as apps show them)
bool sixDigits(const QString &code, char out[kDigits])
{
    int n = 0;
    for (QChar c : code) {
        if (c == u' ') continue;
        if (c < u'0' || c > u'9' || n == kDigits) return false;
        out[n++] = char(c.unicode());
    }
    return n == kDigits;
}
}

QByteArray makeKey()
{
    QByteArray key(kKeyBytes, '\0');
    if (RAND_bytes(reinterpret_cast<unsigned char *>(key.data()), kKeyBytes) != 1) {
        OPENSSL_cleanse(key.data(), size_t(key.size()));
        return {};
    }
    return key;
}

QString typed(const QByteArray &key)
{
    const QString all = keyring::totp::base32Encode(key);
    QString out;
    for (qsizetype i = 0; i < all.size(); i += 4) {
        if (!out.isEmpty()) out += u' ';
        out += all.mid(i, 4);
    }
    return out;
}

QString link(const QByteArray &key, const QString &account, const QString &computer)
{
    keyring::totp::Params p = paramsOf(key);
    p.issuer = QStringLiteral("Zirah");
    p.account = account + u'@' + computer;
    return keyring::totp::toUri(p);
}

QString codeAt(const QByteArray &key, qint64 unixTime) { return keyring::totp::code(paramsOf(key), unixTime); }

qint64 check(const QByteArray &key, const QString &code, qint64 unixTime, qint64 last)
{
    char given[kDigits];
    if (key.size() != kKeyBytes || unixTime < kPeriod || !sixDigits(code, given)) return -1;
    const keyring::totp::Params p = paramsOf(key);
    const qint64 now = unixTime / kPeriod;
    qint64 found = -1;
    // (all three compared, in constant time, whichever matches)
    for (qint64 step = now - 1; step <= now + 1; ++step) {
        QString want = keyring::totp::code(p, step * kPeriod);
        QByteArray w = want.toLatin1();
        const bool same = w.size() == kDigits && CRYPTO_memcmp(w.constData(), given, kDigits) == 0;
        if (same && step > last && found < 0) found = step;
        keyring::wipe(want);
        keyring::wipe(w);
    }
    OPENSSL_cleanse(given, sizeof given);
    return found;
}
}
