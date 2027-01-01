// SPDX-License-Identifier: GPL-3.0-or-later
// zirah-remote-rules: a company's rules for Zirah Remote, signed (remoterules.h;
// CONTRACT.md "Rules"; the help page "Rules for Zirah Remote at work").
//
//   zirah-remote-rules new-key DIR             a new Ed25519 key: DIR/company.key
//                                              (the private key, PEM, 0600: keep
//                                              it off the Zirahs) and DIR/company.pub
//                                              (what each Zirah gets), printed too
//   zirah-remote-rules sign KEY RULES.json     checks RULES.json as a Zirah would,
//                                              then writes RULES.json.sig beside it
//   zirah-remote-rules check RULES.json [PUB]  checks it and its .sig against PUB
//                                              (company.pub beside it, unless said),
//                                              and says what a Zirah would take
//
// Then copy company.pub, rules.json and rules.json.sig to /etc/zirah/remote
// on each Zirah (root's, nobody else may write them). Raise "serial" each
// time: a Zirah takes only a higher one than it took last.
#include "remoterules.h"

#include <openssl/evp.h>
#include <openssl/pem.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QSaveFile>

#include <cstdio>
#include <sys/stat.h>

namespace {
int say(const QString &s, int code = 0)
{
    std::fputs(qPrintable(s + u'\n'), code ? stderr : stdout);
    return code;
}

QByteArray readAll(const QString &path, qint64 most, QString *why)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        *why = QStringLiteral("%1 can’t be read").arg(path);
        return {};
    }
    if (f.size() > most) {
        *why = QStringLiteral("%1 is too big").arg(path);
        return {};
    }
    return f.readAll();
}

bool writeFile(const QString &path, const QByteArray &data, QFileDevice::Permissions perms)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return false;
    f.setPermissions(perms);
    f.write(data);
    return f.commit();
}

int newKey(const QString &dir)
{
    const QString priv = dir + QStringLiteral("/company.key"), pub = dir + QStringLiteral("/company.pub");
    if (QFile::exists(priv) || QFile::exists(pub)) return say(QStringLiteral("%1 has a key already: a new one would leave every Zirah refusing the rules signed with it. Use another folder.").arg(dir), 1);
    const bool made = !QFileInfo::exists(dir);
    if (!QDir().mkpath(dir)) return say(QStringLiteral("%1 can’t be made").arg(dir), 1);
    if (made) ::chmod(QFile::encodeName(dir).constData(), 0700);
    EVP_PKEY *k = EVP_PKEY_Q_keygen(nullptr, nullptr, "ED25519");
    if (!k) return say(QStringLiteral("OpenSSL couldn’t make a key"), 1);
    unsigned char raw[32];
    size_t n = sizeof raw;
    BIO *bio = BIO_new(BIO_s_mem());
    const bool ok = EVP_PKEY_get_raw_public_key(k, raw, &n) == 1 && n == 32 && bio
                 && PEM_write_bio_PrivateKey(bio, k, nullptr, nullptr, 0, nullptr, nullptr) == 1;
    QByteArray pem;
    if (ok) {
        char *d = nullptr;
        const long len = BIO_get_mem_data(bio, &d);
        pem = QByteArray(d, int(len));
    }
    BIO_free(bio);
    EVP_PKEY_free(k);
    if (!ok) return say(QStringLiteral("OpenSSL couldn’t write the key"), 1);
    const QByteArray hex = QByteArray(reinterpret_cast<const char *>(raw), 32).toHex();
    if (!writeFile(priv, pem, QFileDevice::ReadOwner | QFileDevice::WriteOwner))
        return say(QStringLiteral("%1 can’t be written").arg(priv), 1);
    if (!writeFile(pub, hex + '\n', QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther))
        return say(QStringLiteral("%1 can’t be written").arg(pub), 1);
    say(QString::fromLatin1(hex));
    return say(QStringLiteral("Made %1 (keep it safe, off the Zirahs) and %2 (print %3).").arg(priv, pub, remoterules::keyPrint(QByteArray::fromHex(hex))));
}

// What a Zirah would take from it, in a few lines
void tell(const remoterules::File &f)
{
    say(QStringLiteral("Company: %1, serial %2").arg(f.company).arg(f.serial));
    if (f.set.isEmpty()) say(QStringLiteral("It sets no rules."));
    for (const QString &n : f.set) {
        const QJsonValue v = remoterules::valueOf(f.rules, n);
        say(QStringLiteral("  %1: %2").arg(n, v.isBool() ? (v.toBool() ? QStringLiteral("true") : QStringLiteral("false"))
                                             : v.isString() ? (v.toString().isEmpty() ? QStringLiteral("\"\" (off)") : v.toString())
                                                            : QString::number(v.toInteger())));
    }
    if (!f.forget.isEmpty()) say(QStringLiteral("It forgets %1 app keys: %2").arg(f.forget.size()).arg(f.forget.mid(0, 8).join(QStringLiteral(", ")) + (f.forget.size() > 8 ? QStringLiteral("…") : QString())));
    if (!f.unknown.isEmpty()) say(QStringLiteral("A Zirah ignores what it doesn’t know: %1").arg(f.unknown.join(QStringLiteral(", "))));
}

int sign(const QString &keyPath, const QString &rulesPath)
{
    QString why;
    const QByteArray pem = readAll(keyPath, 16384, &why);
    if (!why.isEmpty()) return say(why, 1);
    const QByteArray json = readAll(rulesPath, remoterules::kMostFile + 1, &why);
    if (!why.isEmpty()) return say(why, 1);
    remoterules::File f;
    why = remoterules::parse(json, &f);
    if (!why.isEmpty()) return say(QStringLiteral("%1 isn’t one a Zirah takes: %2").arg(rulesPath, why), 1);
    BIO *bio = BIO_new_mem_buf(pem.constData(), int(pem.size()));
    EVP_PKEY *k = bio ? PEM_read_bio_PrivateKey(bio, nullptr, nullptr, nullptr) : nullptr;
    BIO_free(bio);
    if (!k || EVP_PKEY_get_id(k) != EVP_PKEY_ED25519) {
        EVP_PKEY_free(k);
        return say(QStringLiteral("%1 isn’t an Ed25519 private key (zirah-remote-rules new-key makes one)").arg(keyPath), 1);
    }
    unsigned char sig[64];
    size_t n = sizeof sig;
    EVP_MD_CTX *ctx = EVP_MD_CTX_new();
    const bool ok = ctx && EVP_DigestSignInit(ctx, nullptr, nullptr, nullptr, k) == 1
                 && EVP_DigestSign(ctx, sig, &n, reinterpret_cast<const unsigned char *>(json.constData()), size_t(json.size())) == 1 && n == 64;
    unsigned char raw[32];
    size_t rn = sizeof raw;
    const bool pubOk = EVP_PKEY_get_raw_public_key(k, raw, &rn) == 1 && rn == 32;
    EVP_MD_CTX_free(ctx);
    EVP_PKEY_free(k);
    if (!ok || !pubOk) return say(QStringLiteral("OpenSSL couldn’t sign it"), 1);
    const QString out = rulesPath + QStringLiteral(".sig");
    if (!writeFile(out, QByteArray(reinterpret_cast<const char *>(sig), 64), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadGroup | QFileDevice::ReadOther))
        return say(QStringLiteral("%1 can’t be written").arg(out), 1);
    tell(f);
    return say(QStringLiteral("Signed with the key %1: %2").arg(remoterules::keyPrint(QByteArray(reinterpret_cast<const char *>(raw), 32)), out));
}

int check(const QString &rulesPath, QString pubPath)
{
    if (pubPath.isEmpty()) pubPath = QFileInfo(rulesPath).absolutePath() + QStringLiteral("/company.pub");
    QString why;
    const QByteArray key = readAll(pubPath, 8192, &why);
    if (!why.isEmpty()) return say(why, 1);
    const QByteArray json = readAll(rulesPath, remoterules::kMostFile + 1, &why);
    if (!why.isEmpty()) return say(why, 1);
    QString sigWhy;
    const QByteArray sig = readAll(rulesPath + QStringLiteral(".sig"), 1024, &sigWhy);
    const remoterules::Read r = remoterules::check(key, json, sig, 0, {});
    if (r.state == QLatin1String("bad-key")) return say(QStringLiteral("%1 isn’t a company’s key").arg(pubPath), 1);
    if (r.state == QLatin1String("no-signature")) return say(QStringLiteral("%1.sig isn’t there: zirah-remote-rules sign makes it").arg(rulesPath), 1);
    if (r.state == QLatin1String("bad-signature")) return say(QStringLiteral("A Zirah refuses it: it isn’t signed by the key in %1").arg(pubPath), 1);
    if (r.state == QLatin1String("broken")) return say(QStringLiteral("A Zirah refuses it: %1").arg(r.why), 1);
    tell(r.file);
    return say(QStringLiteral("Signed by %1: a Zirah takes it if its serial is higher than the last it took.").arg(remoterules::keyPrint(r.key)));
}
}   // namespace

int main(int argc, char **argv)
{
    // Everything it makes is its user's alone from the moment it's made: the
    // folder 0700, the private key 0600 (never wider, even for a moment
    // before its permissions are set), the public key made readable after
    // (review L6)
    ::umask(077);
    QCoreApplication app(argc, argv);
    const QStringList a = app.arguments().mid(1);
    const QString what = a.value(0);
    if (what == QLatin1String("new-key") && a.size() == 2) return newKey(a.at(1));
    if (what == QLatin1String("sign") && a.size() == 3) return sign(a.at(1), a.at(2));
    if (what == QLatin1String("check") && (a.size() == 2 || a.size() == 3)) return check(a.at(1), a.value(2));
    return say(QStringLiteral("zirah-remote-rules: a company's rules for Zirah Remote, signed\n"
                              "  zirah-remote-rules new-key DIR            makes DIR/company.key and DIR/company.pub\n"
                              "  zirah-remote-rules sign KEY RULES.json    checks it, writes RULES.json.sig\n"
                              "  zirah-remote-rules check RULES.json [PUB] checks it and its signature\n"
                              "Then copy company.pub, rules.json and rules.json.sig to /etc/zirah/remote on each Zirah."),
               what == QLatin1String("help") || what == QLatin1String("--help") ? 0 : 2);
}
