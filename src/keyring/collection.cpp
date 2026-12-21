#include "collection.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace keyring
{
namespace
{
QString b64(const QByteArray &b) { return QString::fromLatin1(b.toBase64()); }
QByteArray unb64(const QString &s) { return QByteArray::fromBase64(s.toLatin1()); }
QString byName(KeyBy by) { return by == KeyBy::Password ? QStringLiteral("password") : QStringLiteral("login"); }
bool validId(const QString &id)
{
    // Ids end up in D-Bus object paths and file names.
    if (id.isEmpty() || id.size() > 64) return false;
    for (QChar c : id)
        if (!(c.isLetterOrNumber() && c.unicode() < 128) && c != '_') return false;
    return true;
}
}

// ---- associated data ------------------------------------------------------------------
QByteArray Collection::wrapAad(const QString &collection, const QString &which, KeyBy by, const QString &kdf, const QByteArray &pub)
{
    return ("zirah-keyring/1|wrap|" + collection + "|" + which + "|" + byName(by) + "|" + kdf + "|" + b64(pub)).toUtf8();
}
QByteArray Collection::metaAad(const QString &collection, const QString &item)
{
    return ("zirah-keyring/1|meta|" + collection + "|" + item).toUtf8();
}
QByteArray Collection::secretAad(const QString &collection, const QString &item, const QString &field)
{
    return ("zirah-keyring/1|secret|" + collection + "|" + item + "|" + field).toUtf8();
}
QByteArray Collection::indexAad(const QString &collection) { return ("zirah-keyring/1|index|" + collection).toUtf8(); }

// ---- making and reading ---------------------------------------------------------------------
std::unique_ptr<Collection> Collection::create(const QString &id, const QString &label, KeyBy metaBy, KeyBy secretBy,
                                               const crypto::KdfParams *kdf, const SecureBytes *passwordKey,
                                               const SecureBytes *loginKey)
{
    auto c = std::make_unique<Collection>();
    c->id = id;
    c->label = label;
    c->metaBy = metaBy;
    c->secretBy = secretBy;
    if (kdf) c->kdf = *kdf;
    crypto::KeyPair pair = crypto::x25519Generate();
    c->publicKey = pair.publicKey;
    SecureBytes meta = crypto::randomKey(32);
    const SecureBytes *metaKek = metaBy == KeyBy::Password ? passwordKey : loginKey;
    const SecureBytes *secretKek = secretBy == KeyBy::Password ? passwordKey : loginKey;
    if (!metaKek || !secretKek || c->publicKey.size() != 32) return nullptr;
    c->metaKey = std::move(meta);
    c->secretKey = std::move(pair.privateKey);
    c->rewrapMeta(*metaKek);
    c->rewrapSecret(*secretKek);
    if (c->wrappedMeta.isEmpty() || c->wrappedSecret.isEmpty()) return nullptr;
    return c;
}

std::unique_ptr<Collection> Collection::fromJson(const QByteArray &file, QString *error)
{
    QJsonParseError pe;
    const QJsonObject o = QJsonDocument::fromJson(file, &pe).object();
    if (pe.error != QJsonParseError::NoError || o.value("format").toString() != "zirah-keyring") {
        if (error) *error = QStringLiteral("not a Zirah keyring file");
        return nullptr;
    }
    if (o.value("version").toInt() != kVersion) {
        if (error) *error = QStringLiteral("made by a newer Zirah (version %1)").arg(o.value("version").toInt());
        return nullptr;
    }
    auto c = std::make_unique<Collection>();
    c->id = o.value("id").toString();
    c->label = o.value("label").toString();
    if (o.contains("kdf")) {
        c->kdf = crypto::KdfParams::fromJson(o.value("kdf").toObject());
        if (!c->kdf) { if (error) *error = QStringLiteral("unusable Argon2id settings"); return nullptr; }
    }
    c->publicKey = unb64(o.value("publicKey").toString());
    const QJsonObject keys = o.value("keys").toObject();
    const QJsonObject meta = keys.value("meta").toObject(), secret = keys.value("secret").toObject();
    c->metaBy = meta.value("by").toString() == "login" ? KeyBy::Login : KeyBy::Password;
    c->secretBy = secret.value("by").toString() == "login" ? KeyBy::Login : KeyBy::Password;
    c->wrappedMeta = meta.value("data").toString();
    c->wrappedSecret = secret.value("data").toString();
    c->sealedIndex = o.value("index").toString();
    const bool needsKdf = c->metaBy == KeyBy::Password || c->secretBy == KeyBy::Password;
    if (!validId(c->id) || c->publicKey.size() != 32 || c->wrappedMeta.isEmpty() || c->wrappedSecret.isEmpty()
        || c->sealedIndex.isEmpty() || needsKdf != c->kdf.has_value()) {
        if (error) *error = QStringLiteral("damaged keyring file");
        return nullptr;
    }
    for (const QJsonValue &v : o.value("items").toArray()) {
        const QJsonObject io = v.toObject();
        Item it;
        it.id = io.value("id").toString();
        it.sealedMeta = io.value("meta").toString();
        const QJsonObject s = io.value("secrets").toObject();
        for (auto f = s.begin(); f != s.end(); ++f) it.secrets.insert(f.key(), f.value().toString());
        if (!validId(it.id) || it.sealedMeta.isEmpty()) {
            if (error) *error = QStringLiteral("damaged item in keyring file");
            return nullptr;
        }
        c->items.append(it);
    }
    return c;
}

QByteArray Collection::digest() const
{
    // Everything an attacker could swap, drop or roll back item by item:
    // the keys, the public key, and each item with its sealed parts.
    QByteArray d = "zirah-keyring/1\n" + id.toUtf8() + "\n" + publicKey.toBase64() + "\nmeta:" + byName(metaBy).toUtf8() + ":"
                   + wrappedMeta.toLatin1() + "\nsecret:" + byName(secretBy).toUtf8() + ":" + wrappedSecret.toLatin1() + "\nkdf:"
                   + (kdf ? kdf->canonical().toUtf8() : QByteArray()) + "\n";
    QList<const Item *> sorted;
    for (const Item &it : items) sorted.append(&it);
    std::sort(sorted.begin(), sorted.end(), [](const Item *a, const Item *b) { return a->id < b->id; });
    for (const Item *it : sorted) {
        d += "item:" + it->id.toLatin1() + ":" + it->sealedMeta.toLatin1() + "\n";
        for (auto f = it->secrets.cbegin(); f != it->secrets.cend(); ++f)   // QMap: sorted by field
            d += " " + f.key().toUtf8() + ":" + f.value().toLatin1() + "\n";
    }
    return crypto::sha256(d);
}

QByteArray Collection::toJson(QString *error)
{
    if (!isMetaOpen()) {
        if (error) *error = QStringLiteral("the collection is locked");
        return {};
    }
    const QJsonObject index{{"label", label}, {"created", created}, {"modified", modified}, {"extra", extra},
                            {"digest", b64(digest())}};
    sealedIndex = b64(crypto::seal(metaKey, QJsonDocument(index).toJson(QJsonDocument::Compact), indexAad(id)));
    QJsonArray list;
    for (const Item &it : items) {
        QJsonObject s;
        for (auto f = it.secrets.cbegin(); f != it.secrets.cend(); ++f) s.insert(f.key(), f.value());
        list.append(QJsonObject{{"id", it.id}, {"meta", it.sealedMeta}, {"secrets", s}});
    }
    QJsonObject o{{"format", "zirah-keyring"},
                  {"version", kVersion},
                  {"id", id},
                  {"label", label},
                  {"publicKey", b64(publicKey)},
                  {"keys", QJsonObject{{"meta", QJsonObject{{"by", byName(metaBy)}, {"data", wrappedMeta}}},
                                       {"secret", QJsonObject{{"by", byName(secretBy)}, {"data", wrappedSecret}}}}},
                  {"index", sealedIndex},
                  {"items", list}};
    if (kdf) o.insert("kdf", kdf->toJson());
    return QJsonDocument(o).toJson(QJsonDocument::Indented);
}

// ---- keys ---------------------------------------------------------------------------------------
bool Collection::unwrapMeta(const SecureBytes &kek, SecureBytes *out) const
{
    const QString k = metaBy == KeyBy::Password && kdf ? kdf->canonical() : QString();
    return crypto::open(kek, unb64(wrappedMeta), wrapAad(id, "meta", metaBy, k, publicKey), out) && out->size() == 32;
}

bool Collection::unwrapSecret(const SecureBytes &kek, SecureBytes *out) const
{
    const QString k = secretBy == KeyBy::Password && kdf ? kdf->canonical() : QString();
    if (!crypto::open(kek, unb64(wrappedSecret), wrapAad(id, "secret", secretBy, k, publicKey), out) || out->size() != 32)
        return false;
    // The private key must belong to the public key everything is sealed to.
    if (crypto::x25519Public(*out) != publicKey) {
        out->clear();
        return false;
    }
    return true;
}

void Collection::rewrapMeta(const SecureBytes &kek)
{
    const QString k = metaBy == KeyBy::Password && kdf ? kdf->canonical() : QString();
    wrappedMeta = b64(crypto::sealSecure(kek, metaKey, wrapAad(id, "meta", metaBy, k, publicKey)));
}

void Collection::rewrapSecret(const SecureBytes &kek)
{
    const QString k = secretBy == KeyBy::Password && kdf ? kdf->canonical() : QString();
    wrappedSecret = b64(crypto::sealSecure(kek, secretKey, wrapAad(id, "secret", secretBy, k, publicKey)));
}

bool Collection::openMeta(SecureBytes key, QString *error)
{
    auto fail = [&](const QString &why) {
        if (error) *error = why;
        for (Item &it : items) it.meta = QJsonObject();
        return false;
    };
    SecureBytes plain;
    if (!crypto::open(key, unb64(sealedIndex), indexAad(id), &plain)) return fail(QStringLiteral("the index doesn't open"));
    const QJsonObject index = QJsonDocument::fromJson(plain.toByteArray()).object();
    if (!crypto::constantTimeEquals(unb64(index.value("digest").toString()), digest()))
        return fail(QStringLiteral("items were changed, removed or swapped outside the keyring"));
    for (Item &it : items) {
        if (!crypto::open(key, unb64(it.sealedMeta), metaAad(id, it.id), &plain))
            return fail(QStringLiteral("an item's details don't open"));
        it.meta = QJsonDocument::fromJson(plain.toByteArray()).object();
    }
    label = index.value("label").toString(label);
    created = index.value("created").toInteger();
    modified = index.value("modified").toInteger();
    extra = index.value("extra").toObject();
    metaKey = std::move(key);
    return true;
}

bool Collection::openSecret(SecureBytes key)
{
    if (key.size() != 32 || crypto::x25519Public(key) != publicKey) return false;
    secretKey = std::move(key);
    return true;
}

// ---- items ---------------------------------------------------------------------------------------
Item *Collection::item(const QString &itemId)
{
    for (Item &it : items)
        if (it.id == itemId) return &it;
    return nullptr;
}

const Item *Collection::item(const QString &itemId) const
{
    for (const Item &it : items)
        if (it.id == itemId) return &it;
    return nullptr;
}

bool Collection::sealMeta(Item &it) const
{
    if (!isMetaOpen()) return false;
    it.sealedMeta = b64(crypto::seal(metaKey, QJsonDocument(it.meta).toJson(QJsonDocument::Compact), metaAad(id, it.id)));
    return !it.sealedMeta.isEmpty();
}

QString Collection::sealSecret(const QString &itemId, const QString &field, const QByteArray &plain) const
{
    return b64(crypto::sealTo(publicKey, plain, secretAad(id, itemId, field)));
}

bool Collection::readSecret(const Item &it, const QString &field, SecureBytes *out) const
{
    *out = SecureBytes();
    if (!isSecretOpen()) return false;
    const QString sealed = it.secrets.value(field);
    if (sealed.isEmpty()) return true;
    return crypto::openWith(secretKey, unb64(sealed), secretAad(id, it.id, field), out);
}

// ---- files -----------------------------------------------------------------------------------------
bool makePrivateDir(const QString &path)
{
    if (!QDir().mkpath(path)) return false;
    const QByteArray p = QFile::encodeName(path);
    struct stat st;
    if (::lstat(p.constData(), &st) != 0 || !S_ISDIR(st.st_mode) || st.st_uid != ::getuid()) return false;
    return (st.st_mode & 0777) == 0700 || ::chmod(p.constData(), 0700) == 0;
}

bool writeFileAtomically(const QString &path, const QByteArray &data)
{
    const QByteArray dir = QFile::encodeName(QFileInfo(path).path());
    const QByteArray target = QFile::encodeName(path);
    QByteArray tmp = target + ".new-XXXXXX";
    // mkostemp makes the file 0600 from the start.
    const int fd = ::mkostemp(tmp.data(), O_CLOEXEC);
    if (fd < 0) return false;
    qsizetype done = 0;
    bool ok = ::fchmod(fd, 0600) == 0;
    while (ok && done < data.size()) {
        const ssize_t n = ::write(fd, data.constData() + done, size_t(data.size() - done));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) ok = false;
        else done += n;
    }
    ok = ok && ::fsync(fd) == 0;
    ok = ::close(fd) == 0 && ok;
    if (!ok || ::rename(tmp.constData(), target.constData()) != 0) {
        ::unlink(tmp.constData());
        return false;
    }
    // The rename itself must reach the disk too.
    const int dfd = ::open(dir.constData(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (dfd >= 0) {
        ::fsync(dfd);
        ::close(dfd);
    }
    return true;
}
}
