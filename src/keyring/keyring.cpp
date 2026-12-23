#include "keyring.h"

#include "domains.h"
#include "generator.h"
#include "totp.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSet>

#include <algorithm>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

namespace keyring
{
namespace
{
QString b64(const QByteArray &b) { return QString::fromLatin1(b.toBase64()); }
QByteArray unb64(const QString &s) { return QByteArray::fromBase64(s.toLatin1()); }

// Writers (this daemon, and the PAM helper when it changes the password with
// no daemon running) take turns on the folder's lock file.
class DirLock
{
  public:
    explicit DirLock(const QString &dir)
    {
        m_fd = ::open(QFile::encodeName(dir + "/.lock").constData(), O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (m_fd >= 0) ::flock(m_fd, LOCK_EX);
    }
    ~DirLock()
    {
        if (m_fd >= 0) ::close(m_fd);   // closing releases the lock
    }

  private:
    int m_fd = -1;
};

QString canonicalJson(const QJsonObject &o) { return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)); }
}

void EntryChanges::wipe()
{
    for (std::optional<QString> *s : {&password, &notes, &otp})
        if (*s) keyring::wipe(**s);
}

Keyring::Keyring(const QString &dir, QObject *parent) : QObject(parent), m_dir(dir) {}

Keyring::~Keyring() { qDeleteAll(m_cols); }

QString Keyring::defaultDir(const QString &home)
{
    const QString h = home.isEmpty() ? QDir::homePath() : home;
    return h + "/.local/share/zirah/keyring";
}

qint64 Keyring::now() const { return m_clock ? m_clock() : QDateTime::currentSecsSinceEpoch(); }

Keyring::Result Keyring::fail(Result r, const QString &why)
{
    m_error = why;
    return r;
}

bool Keyring::isOpen() const
{
    const Collection *login = m_cols.value(kLogin);
    return login && login->isMetaOpen() && login->isSecretOpen();
}

bool Keyring::isPasswordsOpen() const
{
    const Collection *p = m_cols.value(kPasswords);
    return isOpen() && p && p->isSecretOpen();
}

// ---- files --------------------------------------------------------------------------------
bool Keyring::load()
{
    qDeleteAll(m_cols);
    m_cols.clear();
    m_aliases.clear();
    if (!QFileInfo::exists(m_dir)) return true;
    DirLock lock(m_dir);
    const QDir d(m_dir);
    for (const QString &name : d.entryList({"*.keyring"}, QDir::Files)) {
        QFile f(d.filePath(name));
        if (!f.open(QIODevice::ReadOnly)) continue;
        QString why;
        std::unique_ptr<Collection> c = Collection::fromJson(f.read(64 * 1024 * 1024), &why);
        if (!c || c->id + ".keyring" != name) {
            qWarning("zirah-keyring: skipping %s: %s", qPrintable(name), qPrintable(why.isEmpty() ? "its id doesn't match" : why));
            continue;
        }
        // The name in a line of its own: which argument is worked out first is the
        // compiler's choice, and on x86-64 the release came before c->id was read
        const QString id = c->id;
        m_cols.insert(id, c.release());
    }
    QFile a(d.filePath("aliases.json"));
    if (a.open(QIODevice::ReadOnly)) {
        const QJsonObject o = QJsonDocument::fromJson(a.read(64 * 1024)).object();
        for (auto it = o.begin(); it != o.end(); ++it)
            if (m_cols.contains(it.value().toString()) && it.value().toString() != kPasswords)
                m_aliases.insert(it.key(), it.value().toString());
    }
    emit stateChanged();
    return true;
}

bool Keyring::save(Collection *c, bool scrub)
{
    if (!makePrivateDir(m_dir)) { m_error = QStringLiteral("can't make %1").arg(m_dir); return false; }
    DirLock lock(m_dir);
    QString why;
    const QByteArray data = c->toJson(&why);
    const QByteArray path = QFile::encodeName(m_dir + "/" + c->id + ".keyring");
    const int old = scrub ? ::open(path.constData(), O_WRONLY | O_NOFOLLOW | O_CLOEXEC) : -1;
    const auto closeOld = qScopeGuard([old] { if (old >= 0) ::close(old); });
    if (data.isEmpty() || !writeFileAtomically(m_dir + "/" + c->id + ".keyring", data)) {
        m_error = why.isEmpty() ? QStringLiteral("can't write %1").arg(c->id) : why;
        qWarning("zirah-keyring: saving %s failed: %s", qPrintable(c->id), qPrintable(m_error));
        return false;
    }
    if (old >= 0) {
        // The replaced file has no name any more: its blocks get random bytes before they're given back
        struct stat st;
        if (::fstat(old, &st) == 0 && st.st_nlink == 0) {
            QByteArray noise(64 * 1024, Qt::Uninitialized);
            for (off_t at = 0; at < st.st_size;) {
                QRandomGenerator::system()->fillRange(reinterpret_cast<quint32 *>(noise.data()), noise.size() / 4);
                const ssize_t n = ::pwrite(old, noise.constData(), size_t(std::min<qint64>(noise.size(), st.st_size - at)), at);
                if (n <= 0) break;
                at += n;
            }
            ::fdatasync(old);
        }
    }
    return true;
}

bool Keyring::saveAliases()
{
    QJsonObject o;
    for (auto it = m_aliases.cbegin(); it != m_aliases.cend(); ++it) o.insert(it.key(), it.value());
    DirLock lock(m_dir);
    return writeFileAtomically(m_dir + "/aliases.json", QJsonDocument(o).toJson());
}

// ---- opening and closing ---------------------------------------------------------------------
Keyring::Result Keyring::create(const SecureBytes &password)
{
    if (exists()) return fail(Result::Failed, QStringLiteral("a keyring is already there"));
    if (!makePrivateDir(m_dir)) return fail(Result::Failed, QStringLiteral("can't make %1").arg(m_dir));
    // Each password-wrapped key gets its own salt, so the two derivations are independent.
    const crypto::KdfParams loginKdf = crypto::defaultKdf(), passwordsKdf = crypto::defaultKdf();
    const SecureBytes loginKek = crypto::argon2id(password, loginKdf);
    const SecureBytes passwordsKek = crypto::argon2id(password, passwordsKdf);
    if (loginKek.isEmpty() || passwordsKek.isEmpty()) return fail(Result::Failed, QStringLiteral("Argon2id failed: ") + crypto::lastError());
    std::unique_ptr<Collection> login = Collection::create(kLogin, tr("Login"), KeyBy::Password, KeyBy::Password, &loginKdf,
                                                           &loginKek, nullptr);
    if (!login) return fail(Result::Failed, QStringLiteral("couldn't make keys"));
    std::unique_ptr<Collection> pw = Collection::create(kPasswords, tr("Passwords"), KeyBy::Login, KeyBy::Password, &passwordsKdf,
                                                        &passwordsKek, &login->metaKey);
    if (!pw) return fail(Result::Failed, QStringLiteral("couldn't make keys"));
    login->created = login->modified = pw->created = pw->modified = now();
    pw->closeSecret();
    if (!save(login.get()) || !save(pw.get())) return Result::Failed;
    m_cols.insert(kLogin, login.release());
    m_cols.insert(kPasswords, pw.release());
    m_aliases.insert("default", kLogin);
    saveAliases();
    emit collectionCreated(kLogin);
    emit collectionCreated(kPasswords);
    emit stateChanged();
    return Result::Created;
}

bool Keyring::openOthers(const SecureBytes &loginMeta)
{
    bool ok = true;
    for (Collection *c : std::as_const(m_cols)) {
        if (c->id == kLogin) continue;
        SecureBytes meta, secret;
        QString why;
        if (c->metaBy != KeyBy::Login || !c->unwrapMeta(loginMeta, &meta) || !c->openMeta(std::move(meta), &why)) {
            qWarning("zirah-keyring: collection %s doesn't open: %s", qPrintable(c->id), qPrintable(why));
            ok = false;
            continue;
        }
        if (c->secretBy == KeyBy::Login && (!c->unwrapSecret(loginMeta, &secret) || !c->openSecret(std::move(secret)))) {
            qWarning("zirah-keyring: collection %s's secret key doesn't open", qPrintable(c->id));
            ok = false;
        }
    }
    return ok;
}

Keyring::Result Keyring::unlock(const SecureBytes &password)
{
    Collection *login = m_cols.value(kLogin);
    if (!login) return fail(Result::Failed, QStringLiteral("no keyring yet"));
    if (isOpen()) {
        // Already open: just say whether this password is the keyring's.
        SecureBytes meta;
        const SecureBytes kek = crypto::argon2id(password, *login->kdf);
        return login->unwrapMeta(kek, &meta) ? Result::Ok : fail(Result::WrongPassword, QStringLiteral("wrong password"));
    }
    const SecureBytes kek = crypto::argon2id(password, *login->kdf);
    SecureBytes meta, secret;
    if (kek.isEmpty()) return fail(Result::Failed, QStringLiteral("Argon2id failed: ") + crypto::lastError());
    if (!login->unwrapMeta(kek, &meta) || !login->unwrapSecret(kek, &secret))
        return fail(Result::WrongPassword, QStringLiteral("wrong password"));
    QString why;
    if (!login->openMeta(std::move(meta), &why)) return fail(Result::Damaged, why);
    login->openSecret(std::move(secret));
    if (!openOthers(login->metaKey)) m_error = QStringLiteral("some collections didn't open");
    upgradeKdf(password);
    purgeExpired();
    emit stateChanged();
    return Result::Ok;
}

bool Keyring::upgradeKdf(const SecureBytes &password)
{
    // Stored settings are kept until the next time we have the password:
    // then keys made with weaker settings are wrapped again with today's.
    const crypto::KdfParams want = crypto::defaultKdf();
    Collection *login = m_cols.value(kLogin), *pw = m_cols.value(kPasswords);
    bool changed = false;
    if (login && login->kdf && !login->kdf->atLeast(want)) {
        login->kdf = want;
        const SecureBytes kek = crypto::argon2id(password, want);
        login->rewrapMeta(kek);
        login->rewrapSecret(kek);
        changed = save(login);
    }
    if (pw && pw->kdf && !pw->kdf->atLeast(want) && pw->isMetaOpen()) {
        SecureBytes secret;
        if (pw->unwrapSecret(crypto::argon2id(password, *pw->kdf), &secret)) {
            const bool wasOpen = pw->isSecretOpen();
            pw->secretKey = std::move(secret);
            pw->kdf = crypto::defaultKdf();
            pw->rewrapSecret(crypto::argon2id(password, *pw->kdf));
            changed = save(pw) || changed;
            if (!wasOpen) pw->closeSecret();
        }
    }
    return changed;
}

Keyring::Result Keyring::openPasswords(const SecureBytes &password)
{
    Collection *pw = m_cols.value(kPasswords);
    if (!isOpen() || !pw || !pw->kdf) return fail(Result::Failed, QStringLiteral("the keyring is locked"));
    SecureBytes secret;
    if (!pw->unwrapSecret(crypto::argon2id(password, *pw->kdf), &secret))
        return fail(Result::WrongPassword, QStringLiteral("wrong password"));
    if (!pw->isSecretOpen()) {
        pw->openSecret(std::move(secret));
        emit stateChanged();
    }
    return Result::Ok;
}

SecureBytes Keyring::loginKey(const SecureBytes &password) const
{
    const Collection *login = m_cols.value(kLogin);
    return login && login->kdf ? crypto::argon2id(password, *login->kdf) : SecureBytes();
}

SecureBytes Keyring::passwordsKey(const SecureBytes &password) const
{
    const Collection *pw = m_cols.value(kPasswords);
    return pw && pw->kdf ? crypto::argon2id(password, *pw->kdf) : SecureBytes();
}

Keyring::Result Keyring::unlockWithKey(const SecureBytes &key)
{
    Collection *login = m_cols.value(kLogin);
    if (!login || key.isEmpty()) return fail(Result::Failed, QStringLiteral("no keyring yet"));
    if (isOpen()) {
        SecureBytes meta;
        return login->unwrapMeta(key, &meta) ? Result::Ok : fail(Result::WrongPassword, QStringLiteral("wrong key"));
    }
    SecureBytes meta, secret;
    if (!login->unwrapMeta(key, &meta) || !login->unwrapSecret(key, &secret))
        return fail(Result::WrongPassword, QStringLiteral("wrong key"));
    QString why;
    if (!login->openMeta(std::move(meta), &why)) return fail(Result::Damaged, why);
    login->openSecret(std::move(secret));
    if (!openOthers(login->metaKey)) m_error = QStringLiteral("some collections didn't open");
    purgeExpired();
    emit stateChanged();
    return Result::Ok;
}

Keyring::Result Keyring::openPasswordsWithKey(const SecureBytes &key)
{
    Collection *pw = m_cols.value(kPasswords);
    if (!isOpen() || !pw || !pw->kdf || key.isEmpty()) return fail(Result::Failed, QStringLiteral("the keyring is locked"));
    SecureBytes secret;
    if (!pw->unwrapSecret(key, &secret)) return fail(Result::WrongPassword, QStringLiteral("wrong key"));
    if (!pw->isSecretOpen()) {
        pw->openSecret(std::move(secret));
        emit stateChanged();
    }
    return Result::Ok;
}

void Keyring::closePasswords()
{
    Collection *pw = m_cols.value(kPasswords);
    if (pw && pw->isSecretOpen()) {
        pw->closeSecret();
        emit stateChanged();
    }
}

void Keyring::lock()
{
    // Reading the files again drops every key and every decrypted detail.
    load();
}

Keyring::Result Keyring::changePassword(const SecureBytes &oldPassword, const SecureBytes &newPassword)
{
    Collection *login = m_cols.value(kLogin), *pw = m_cols.value(kPasswords);
    if (!login || !login->kdf) return fail(Result::Failed, QStringLiteral("no keyring yet"));
    const bool wasOpen = isOpen(), pwWasOpen = isPasswordsOpen();
    SecureBytes meta, secret, pwSecret;
    const SecureBytes oldKek = crypto::argon2id(oldPassword, *login->kdf);
    if (!login->unwrapMeta(oldKek, &meta) || !login->unwrapSecret(oldKek, &secret)) {
        // Perhaps the keyring already has the new password.
        SecureBytes check;
        if (login->unwrapMeta(crypto::argon2id(newPassword, *login->kdf), &check)) return Result::Ok;
        return fail(Result::WrongPassword, QStringLiteral("the old password doesn't open the keyring"));
    }
    if (!wasOpen) {
        QString why;
        if (!login->openMeta(meta.copy(), &why)) return fail(Result::Damaged, why);
        login->openSecret(secret.copy());
        openOthers(login->metaKey);
    }
    if (pw && pw->kdf && pw->isMetaOpen() && !pw->unwrapSecret(crypto::argon2id(oldPassword, *pw->kdf), &pwSecret))
        qWarning("zirah-keyring: the passwords collection didn't open with the old password; it keeps its own");

    login->kdf = crypto::defaultKdf();
    const SecureBytes newKek = crypto::argon2id(newPassword, *login->kdf);
    login->rewrapMeta(newKek);
    login->rewrapSecret(newKek);
    bool ok = save(login);
    if (ok && pw && !pwSecret.isEmpty()) {
        pw->secretKey = std::move(pwSecret);
        pw->kdf = crypto::defaultKdf();
        pw->rewrapSecret(crypto::argon2id(newPassword, *pw->kdf));
        ok = save(pw);
        if (!pwWasOpen) pw->closeSecret();
    }
    if (!wasOpen) lock();
    emit stateChanged();
    return ok ? Result::Ok : Result::Failed;
}

bool Keyring::reset(const SecureBytes &password, QString *keptIn)
{
    const QString aside = m_dir + "/old-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
    if (!makePrivateDir(aside)) return false;
    {
        DirLock lock(m_dir);
        const QDir d(m_dir);
        for (const QString &name : d.entryList({"*.keyring", "aliases.json"}, QDir::Files))
            if (!QFile::rename(d.filePath(name), aside + "/" + name)) return false;
    }
    if (keptIn) *keptIn = aside;
    for (const QString &id : m_cols.keys()) emit collectionDeleted(id);
    load();
    return create(password) == Result::Created;
}

// ---- collections -------------------------------------------------------------------------------
QStringList Keyring::collectionIds() const
{
    QStringList ids = m_cols.keys();
    std::sort(ids.begin(), ids.end(), [](const QString &a, const QString &b) {
        auto rank = [](const QString &s) { return s == kLogin ? 0 : s == kPasswords ? 1 : 2; };
        return rank(a) != rank(b) ? rank(a) < rank(b) : a < b;
    });
    // Before the first login the two built-in collections still exist, locked.
    if (!ids.contains(kLogin)) ids.prepend(kLogin);
    if (!ids.contains(kPasswords)) ids.insert(1, kPasswords);
    return ids;
}

Collection *Keyring::collection(const QString &id) const { return m_cols.value(id); }

QString Keyring::createCollection(const QString &label)
{
    Collection *login = m_cols.value(kLogin);
    if (!isOpen()) return {};
    QString id;
    do id = "c" + crypto::randomId(6); while (m_cols.contains(id));
    std::unique_ptr<Collection> c = Collection::create(id, label, KeyBy::Login, KeyBy::Login, nullptr, nullptr, &login->metaKey);
    if (!c) return {};
    c->created = c->modified = now();
    if (!save(c.get())) return {};
    m_cols.insert(id, c.release());
    emit collectionCreated(id);
    return id;
}

QString Keyring::boxCollectionId(const QString &box)
{
    return QStringLiteral("box_") + QString::fromLatin1(crypto::sha256(("zirah-box-keyring|" + box).toUtf8()).toHex().left(16));
}

QString Keyring::openBoxCollection(const QString &box)
{
    static const QRegularExpression plain(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.-]{0,100}$"));
    if (!plain.match(box).hasMatch()) return {};
    const QString id = boxCollectionId(box);
    if (Collection *have = m_cols.value(id)) return have->isMetaOpen() ? id : QString();
    Collection *login = m_cols.value(kLogin);
    if (!isOpen() || !login) return {};
    std::unique_ptr<Collection> c = Collection::create(id, box, KeyBy::Login, KeyBy::Login, nullptr, nullptr, &login->metaKey);
    if (!c) return {};
    c->created = c->modified = now();
    c->extra = QJsonObject{{"box", box}};
    if (!save(c.get())) return {};
    m_cols.insert(id, c.release());
    emit collectionCreated(id);
    return id;
}

bool Keyring::deleteCollection(const QString &id)
{
    // The two built-in collections stay; apps can delete their own.
    if (id == kLogin || id == kPasswords || !m_cols.contains(id)) return false;
    {
        // flock() locks belong to the open file: a second DirLock in this
        // process would wait for this one forever, so release it first.
        DirLock lock(m_dir);
        if (!QFile::remove(m_dir + "/" + id + ".keyring")) return false;
    }
    delete m_cols.take(id);
    for (const QString &a : aliasesOf(id)) m_aliases.remove(a);
    saveAliases();
    emit collectionDeleted(id);
    return true;
}

QString Keyring::aliasTarget(const QString &alias) const
{
    const QString t = m_aliases.value(alias);
    if (!t.isEmpty()) return t;
    return alias == "default" || alias == kLogin ? kLogin : (alias == kPasswords ? kPasswords : QString());
}

bool Keyring::setAlias(const QString &alias, const QString &id)
{
    if (alias.isEmpty() || alias == kPasswords || alias == kLogin) return false;
    if (id.isEmpty()) m_aliases.remove(alias);
    else if (id == kPasswords || !m_cols.contains(id)) return false;   // passwords has stricter rules
    else m_aliases.insert(alias, id);
    return saveAliases();
}

QStringList Keyring::aliasesOf(const QString &id) const
{
    QStringList out;
    for (auto it = m_aliases.cbegin(); it != m_aliases.cend(); ++it)
        if (it.value() == id) out.append(it.key());
    if (id == kLogin && !out.contains("default") && !m_aliases.contains("default")) out.append("default");
    return out;
}

bool Keyring::setCollectionLabel(const QString &id, const QString &label)
{
    Collection *c = m_cols.value(id);
    if (!c || !c->isMetaOpen()) return false;
    c->label = label;
    c->modified = now();
    if (!save(c)) return false;
    emit collectionChanged(id);
    return true;
}

// ---- items -----------------------------------------------------------------------------------------
QString Keyring::insertItem(Collection *c, QJsonObject meta, const QMap<QString, QByteArray> &secrets)
{
    Item it;
    do it.id = crypto::randomId(8); while (c->item(it.id));
    const qint64 t = now();
    if (!meta.contains("created")) meta.insert("created", t);
    if (!meta.contains("modified")) meta.insert("modified", t);
    it.meta = meta;
    for (auto s = secrets.cbegin(); s != secrets.cend(); ++s) it.secrets.insert(s.key(), c->sealSecret(it.id, s.key(), s.value()));
    if (!c->sealMeta(it)) return {};
    c->items.append(it);
    c->modified = t;
    return it.id;
}

QString Keyring::addItem(const QString &cid, QJsonObject meta, const QByteArray &secret)
{
    Collection *c = m_cols.value(cid);
    if (!c || !c->isMetaOpen()) return {};
    const QString id = insertItem(c, meta, {{kValue, secret}});
    if (id.isEmpty() || !save(c)) {
        if (!id.isEmpty()) c->items.removeIf([&](const Item &i) { return i.id == id; });
        return {};
    }
    emit itemCreated(cid, id);
    return id;
}

bool Keyring::setItemMeta(const QString &cid, const QString &iid, const QJsonObject &meta)
{
    Collection *c = m_cols.value(cid);
    Item *it = c ? c->item(iid) : nullptr;
    if (!it || !c->isMetaOpen()) return false;
    // A passkey's details are what the site checks against: only the keyring changes them.
    if (cid == kPasswords && isPasskey(*it)) return false;
    it->meta = meta;
    it->meta.insert("modified", now());
    if (!c->sealMeta(*it) || !save(c)) return false;
    emit itemChanged(cid, iid);
    return true;
}

bool Keyring::setItemSecret(const QString &cid, const QString &iid, const QByteArray &secret)
{
    Collection *c = m_cols.value(cid);
    Item *it = c ? c->item(iid) : nullptr;
    if (!it || !c->isMetaOpen()) return false;
    if (cid == kPasswords && isPasskey(*it)) return false;
    it->secrets.insert(kValue, c->sealSecret(iid, kValue, secret));
    it->meta.insert("modified", now());
    if (cid == kPasswords) {
        EntryChanges ch;
        ch.password = QString::fromUtf8(secret);
        applyEntry(c, *it, ch, false);
        ch.wipe();
    }
    if (!c->sealMeta(*it) || !save(c)) return false;
    emit itemChanged(cid, iid);
    return true;
}

bool Keyring::readSecret(const QString &cid, const QString &iid, const QString &field, SecureBytes *out) const
{
    const Collection *c = m_cols.value(cid);
    const Item *it = c ? c->item(iid) : nullptr;
    return it && c->readSecret(*it, field, out);
}

bool Keyring::removeItem(const QString &cid, const QString &iid)
{
    Collection *c = m_cols.value(cid);
    if (!c || !c->isMetaOpen() || !c->item(iid)) return false;
    c->items.removeIf([&](const Item &i) { return i.id == iid; });
    c->modified = now();
    if (!save(c)) return false;
    emit itemDeleted(cid, iid);
    return true;
}

// ---- Passwords entries ------------------------------------------------------------------------------
QJsonObject Keyring::entryAttributes(const QJsonObject &meta)
{
    QJsonObject a = meta.value("attributes").toObject();
    a.insert("xdg:schema", "org.zirah.Passwords");
    a.insert("kind", meta.value("kind").toString());
    a.insert("title", meta.value("title").toString());
    const QString site = meta.value("sites").toArray().at(0).toString();
    if (!site.isEmpty()) a.insert("site", site);
    else a.remove("site");
    const QString user = meta.value("username").toString();
    if (!user.isEmpty()) a.insert("username", user);
    else a.remove("username");
    return a;
}

QString Keyring::passwordCheck(const QString &password) const
{
    const Collection *pw = m_cols.value(kPasswords);
    if (!pw || !pw->isMetaOpen() || password.isEmpty()) return {};
    const SecureBytes key = crypto::hkdfSha256(pw->metaKey, {}, QByteArray("zirah-keyring/1 password-check"), 32);
    return b64(crypto::hmacSha256(key, password.toUtf8()));
}

bool Keyring::applyEntry(Collection *c, Item &item, EntryChanges &ch, bool creating)
{
    QJsonObject &m = item.meta;
    if (ch.kind) {
        if (*ch.kind != "login" && *ch.kind != "note" && *ch.kind != "code") return false;
        m.insert("kind", *ch.kind);
    }
    if (ch.sites) {
        QJsonArray sites;
        for (const QString &s : *ch.sites) {
            const QString host = domains::normalizeHost(s);
            if (!host.isEmpty() && !sites.contains(host)) sites.append(host);
        }
        m.insert("sites", sites);
    }
    if (ch.username) m.insert("username", ch.username->trimmed());
    if (ch.title) m.insert("title", ch.title->trimmed());
    if (ch.password) {
        const generator::Strength s = generator::strength(*ch.password);
        m.insert("hasPassword", !ch.password->isEmpty());
        m.insert("strength", s.score);
        m.insert("weak", !ch.password->isEmpty() && s.weak);
        m.insert("pwCheck", passwordCheck(*ch.password));
        item.secrets.insert(kValue, c->sealSecret(item.id, kValue, ch.password->toUtf8()));
    }
    if (ch.notes) {
        m.insert("hasNotes", !ch.notes->isEmpty());
        item.secrets.insert(kNotes, c->sealSecret(item.id, kNotes, ch.notes->toUtf8()));
    }
    if (ch.otp) {
        QString uri;
        if (!ch.otp->trimmed().isEmpty()) {
            totp::Params p;
            if (!totp::parse(*ch.otp, &p)) return false;
            uri = totp::toUri(p);
            m.insert("code", QJsonObject{{"digits", p.digits}, {"period", p.period}, {"algorithm", p.algorithm}, {"issuer", p.issuer}});
        } else {
            m.remove("code");
        }
        m.insert("hasCode", !uri.isEmpty());
        item.secrets.insert(kOtp, c->sealSecret(item.id, kOtp, uri.toUtf8()));
        wipe(uri);
    }
    if (creating) {
        // Every entry has all three secret fields, so the file doesn't show
        // which ones have notes or a code.
        for (const QString &f : {kValue, kNotes, kOtp})
            if (!item.secrets.contains(f)) item.secrets.insert(f, c->sealSecret(item.id, f, QByteArray()));
        for (const char *k : {"hasPassword", "hasNotes", "hasCode", "weak"})
            if (!m.contains(QLatin1String(k))) m.insert(QLatin1String(k), false);
        if (!m.contains("lastUsed")) m.insert("lastUsed", 0);
        if (!m.contains("deleted")) m.insert("deleted", 0);
    }
    if (m.value("title").toString().isEmpty()) m.insert("title", m.value("sites").toArray().at(0).toString(tr("Untitled")));
    m.insert("label", m.value("title").toString());
    m.insert("contentType", "text/plain");
    m.insert("attributes", entryAttributes(m));
    return true;
}

QString Keyring::addEntry(EntryChanges ch, const QJsonObject &extraMeta)
{
    Collection *c = m_cols.value(kPasswords);
    if (!c || !c->isMetaOpen()) { ch.wipe(); return {}; }
    if (!ch.kind) ch.kind = QStringLiteral("login");
    Item it;
    do it.id = crypto::randomId(8); while (c->item(it.id));
    it.meta = extraMeta;
    const qint64 t = now();
    if (!it.meta.contains("created")) it.meta.insert("created", t);
    it.meta.insert("modified", t);
    const bool ok = applyEntry(c, it, ch, true);
    ch.wipe();
    if (!ok || !c->sealMeta(it)) { m_error = QStringLiteral("not a usable entry"); return {}; }
    c->items.append(it);
    c->modified = t;
    if (!save(c)) {
        c->items.removeLast();
        return {};
    }
    emit itemCreated(kPasswords, it.id);
    return it.id;
}

bool Keyring::updateEntry(const QString &iid, EntryChanges ch)
{
    Collection *c = m_cols.value(kPasswords);
    Item *it = c ? c->item(iid) : nullptr;
    if (!it || !c->isMetaOpen() || isPasskey(*it)) { ch.wipe(); return false; }
    Item copy = *it;
    const bool ok = applyEntry(c, copy, ch, false);
    ch.wipe();
    if (!ok) { m_error = QStringLiteral("not a usable entry"); return false; }
    copy.meta.insert("modified", now());
    if (!c->sealMeta(copy)) return false;
    const Item before = *it;
    *it = copy;
    if (!save(c)) {
        *it = before;
        return false;
    }
    emit itemChanged(kPasswords, iid);
    return true;
}

bool Keyring::markUsed(const QString &iid)
{
    Collection *c = m_cols.value(kPasswords);
    Item *it = c ? c->item(iid) : nullptr;
    if (!it || !c->isMetaOpen()) return false;
    it->meta.insert("lastUsed", now());
    if (!c->sealMeta(*it) || !save(c)) return false;
    emit itemChanged(kPasswords, iid);
    return true;
}

bool Keyring::setDeleted(const QString &iid, bool deleted)
{
    Collection *c = m_cols.value(kPasswords);
    Item *it = c ? c->item(iid) : nullptr;
    if (!it || !c->isMetaOpen()) return false;
    it->meta.insert("deleted", deleted ? now() : 0);
    if (!c->sealMeta(*it) || !save(c)) return false;
    emit itemChanged(kPasswords, iid);
    return true;
}

bool Keyring::purge(const QString &iid)
{
    Collection *c = m_cols.value(kPasswords);
    const Item *it = c ? c->item(iid) : nullptr;
    if (!it || it->meta.value("deleted").toInteger() == 0) return false;
    return removeItem(kPasswords, iid);
}

int Keyring::purgeExpired()
{
    Collection *c = m_cols.value(kPasswords);
    if (!c || !c->isMetaOpen()) return 0;
    const qint64 limit = now() - qint64(kDeletedDays) * 86400;
    QStringList gone;
    for (const Item &it : std::as_const(c->items)) {
        const qint64 d = it.meta.value("deleted").toInteger();
        if (d > 0 && d <= limit) gone.append(it.id);
    }
    if (gone.isEmpty()) return 0;
    c->items.removeIf([&](const Item &i) { return gone.contains(i.id); });
    if (!save(c)) return 0;
    for (const QString &id : gone) emit itemDeleted(kPasswords, id);
    return int(gone.size());
}

// ---- passkeys -----------------------------------------------------------------------------------------
QString Keyring::addPasskey(QJsonObject meta, const SecureBytes &privateKey)
{
    Collection *c = m_cols.value(kPasswords);
    if (!c || !c->isMetaOpen()) { m_error = QStringLiteral("the keyring is locked"); return {}; }
    if (privateKey.isEmpty() || !meta.value("passkey").isObject()) { m_error = QStringLiteral("not a passkey"); return {}; }
    Item it;
    do it.id = crypto::randomId(8); while (c->item(it.id));
    const qint64 t = now();
    meta.insert("kind", "passkey");
    if (!meta.contains("created")) meta.insert("created", t);
    meta.insert("modified", t);
    if (!meta.contains("lastUsed")) meta.insert("lastUsed", 0);
    meta.insert("deleted", 0);
    for (const char *k : {"hasPassword", "hasNotes", "hasCode", "weak"}) meta.insert(QLatin1String(k), false);
    meta.insert("strength", 0);
    if (meta.value("title").toString().isEmpty()) meta.insert("title", meta.value("sites").toArray().at(0).toString(tr("Untitled")));
    meta.insert("label", meta.value("title").toString());
    meta.insert("contentType", "application/octet-stream");
    meta.insert("attributes", entryAttributes(meta));
    it.meta = meta;
    // The three fields every entry has (the file shouldn't tell them apart by those), and the key.
    for (const QString &f : {kValue, kNotes, kOtp}) it.secrets.insert(f, c->sealSecret(it.id, f, QByteArray()));
    QByteArray der = privateKey.toByteArray();
    it.secrets.insert(kPasskey, c->sealSecret(it.id, kPasskey, der));
    wipe(der);
    if (!c->sealMeta(it)) { m_error = QStringLiteral("not a usable entry"); return {}; }
    c->items.append(it);
    c->modified = t;
    if (!save(c)) {
        c->items.removeLast();
        return {};
    }
    emit itemCreated(kPasswords, it.id);
    return it.id;
}

bool Keyring::passkeyUsed(const QString &iid)
{
    Collection *c = m_cols.value(kPasswords);
    Item *it = c ? c->item(iid) : nullptr;
    if (!it || !c->isMetaOpen() || !isPasskey(*it)) return false;
    QJsonObject pk = it->meta.value("passkey").toObject();
    // Counters are always 0 (as synced passkeys' are): one kept by an older version, or an import, goes.
    pk.remove("signCount");
    it->meta.insert("passkey", pk);
    it->meta.insert("lastUsed", now());
    if (!c->sealMeta(*it) || !save(c)) return false;
    emit itemChanged(kPasswords, iid);
    return true;
}

QJsonObject Keyring::passwordsSettings() const
{
    const Collection *c = m_cols.value(kPasswords);
    return c && c->isMetaOpen() ? c->extra : QJsonObject();
}

bool Keyring::setPasswordsSettings(const QJsonObject &settings)
{
    Collection *c = m_cols.value(kPasswords);
    if (!c || !c->isMetaOpen()) return false;
    c->extra = settings;
    return save(c);
}

// ---- export and import ----------------------------------------------------------------------------
QByteArray Keyring::fingerprint(const Collection *c, const Item &item) const
{
    // What makes two items "the same": for entries the credential itself
    // (kind, sites, username and the three secrets, not the title); for app
    // secrets the attributes and the value.
    QByteArray d;
    if (c->id == kPasswords && isPasskey(item)) {
        // A passkey is its credential: the site, the id the site knows it by, and the key.
        const QJsonObject pk = item.meta.value("passkey").toObject();
        SecureBytes key;
        c->readSecret(item, kPasskey, &key);
        d = "passkey\n" + pk.value("rpId").toString().toUtf8() + "\n" + pk.value("credentialId").toString().toUtf8() + "\n"
            + crypto::sha256(key.toByteArray()).toHex() + "\n";
    } else if (c->id == kPasswords) {
        QStringList sites;
        for (const QJsonValue &v : item.meta.value("sites").toArray()) sites.append(v.toString());
        sites.sort();
        d = "entry\n" + item.meta.value("kind").toString().toUtf8() + "\n" + sites.join(',').toUtf8() + "\n"
            + item.meta.value("username").toString().toUtf8() + "\n";
        for (const QString &f : {kValue, kNotes, kOtp}) {
            SecureBytes s;
            c->readSecret(item, f, &s);
            d += crypto::sha256(s.toByteArray()).toHex() + "\n";
        }
    } else {
        SecureBytes s;
        c->readSecret(item, kValue, &s);
        d = "secret\n" + canonicalJson(item.meta.value("attributes").toObject()).toUtf8() + "\n" + crypto::sha256(s.toByteArray()).toHex();
    }
    return crypto::sha256(d);
}

QByteArray Keyring::exportFile(const SecureBytes &passphrase, int *count, const Take &take)
{
    if (!isPasswordsOpen()) { m_error = QStringLiteral("the passwords are locked"); return {}; }
    int n = 0;
    QJsonArray cols;
    for (const QString &id : collectionIds()) {
        const Collection *c = m_cols.value(id);
        // (a box's own keyring stays with the box)
        if (!c || !c->isMetaOpen() || !c->isSecretOpen() || isBoxCollection(id)) continue;
        QJsonArray items;
        for (const Item &it : c->items) {
            if (take ? !take(*c, it) : it.meta.value("deleted").toInteger() > 0) continue;   // Recently deleted stays behind
            QJsonObject secrets;
            for (auto f = it.secrets.cbegin(); f != it.secrets.cend(); ++f) {
                SecureBytes s;
                if (!c->readSecret(it, f.key(), &s)) { m_error = QStringLiteral("an item doesn't open"); return {}; }
                QByteArray plain = s.toByteArray();
                secrets.insert(f.key(), b64(plain));
                wipe(plain);
            }
            items.append(QJsonObject{{"meta", it.meta}, {"secrets", secrets}});
            ++n;
        }
        cols.append(QJsonObject{{"id", c->id}, {"label", c->label}, {"created", c->created}, {"modified", c->modified},
                                {"aliases", QJsonArray::fromStringList(aliasesOf(c->id))}, {"settings", c->extra}, {"items", items}});
    }
    QByteArray plain = QJsonDocument(QJsonObject{{"format", "zirah-keyring-export-data"}, {"version", 1},
                                                 {"exported", now()}, {"collections", cols}})
                           .toJson(QJsonDocument::Compact);
    const crypto::KdfParams kdf = crypto::exportKdf();
    const SecureBytes key = crypto::argon2id(passphrase, kdf);
    const QByteArray sealed = crypto::seal(key, plain, ("zirah-keyring-export/1|" + kdf.canonical()).toUtf8());
    wipe(plain);
    if (key.isEmpty() || sealed.isEmpty()) { m_error = QStringLiteral("encryption failed"); return {}; }
    if (count) *count = n;
    return QJsonDocument(QJsonObject{{"format", "zirah-keyring-export"}, {"version", 1}, {"kdf", kdf.toJson()}, {"data", b64(sealed)}})
        .toJson(QJsonDocument::Indented);
}

Keyring::Result Keyring::importFile(const QByteArray &file, const SecureBytes &passphrase, int *added, int *skipped, bool keepDeleted)
{
    if (!isPasswordsOpen()) return fail(Result::Failed, QStringLiteral("the passwords are locked"));
    const QJsonObject envelope = QJsonDocument::fromJson(file).object();
    if (envelope.value("format").toString() != "zirah-keyring-export")
        return fail(Result::Damaged, QStringLiteral("This isn't a Zirah passwords export."));
    if (envelope.value("version").toInt() != 1)
        return fail(Result::Damaged, QStringLiteral("This export was made by a newer Zirah."));
    const std::optional<crypto::KdfParams> kdf = crypto::KdfParams::fromJson(envelope.value("kdf").toObject());
    if (!kdf) return fail(Result::Damaged, QStringLiteral("This export is damaged."));
    SecureBytes plain;
    if (!crypto::open(crypto::argon2id(passphrase, *kdf), unb64(envelope.value("data").toString()),
                      ("zirah-keyring-export/1|" + kdf->canonical()).toUtf8(), &plain))
        return fail(Result::WrongPassword, QStringLiteral("wrong passphrase, or the file was changed"));
    QByteArray text = plain.toByteArray();
    const QJsonObject data = QJsonDocument::fromJson(text).object();
    wipe(text);
    if (data.value("format").toString() != "zirah-keyring-export-data") return fail(Result::Damaged, QStringLiteral("damaged export"));

    int a = 0, s = 0;
    QSet<Collection *> touched;
    for (const QJsonValue &cv : data.value("collections").toArray()) {
        const QJsonObject co = cv.toObject();
        const QString srcId = co.value("id").toString();
        Collection *target = nullptr;
        if (srcId == kLogin || srcId == kPasswords) {
            target = m_cols.value(srcId);
        } else {
            for (Collection *c : std::as_const(m_cols))
                if (c->id != kLogin && c->id != kPasswords && !isBoxCollection(c->id) && c->label == co.value("label").toString()) target = c;
            if (!target) {
                const QString id = createCollection(co.value("label").toString());
                target = m_cols.value(id);
                for (const QJsonValue &al : co.value("aliases").toArray())
                    if (aliasTarget(al.toString()).isEmpty()) setAlias(al.toString(), id);
            }
        }
        if (!target || !target->isMetaOpen() || !target->isSecretOpen()) continue;
        if (target->id == kPasswords) {
            // Merge the sites never to save.
            QJsonObject settings = target->extra;
            QJsonArray never = settings.value("neverSave").toArray();
            for (const QJsonValue &v : co.value("settings").toObject().value("neverSave").toArray())
                if (!never.contains(v)) never.append(v);
            settings.insert("neverSave", never);
            target->extra = settings;
        }
        QSet<QByteArray> have;
        for (const Item &it : std::as_const(target->items))
            if (keepDeleted || it.meta.value("deleted").toInteger() == 0) have.insert(fingerprint(target, it));
        for (const QJsonValue &iv : co.value("items").toArray()) {
            const QJsonObject io = iv.toObject();
            QMap<QString, QByteArray> secrets;
            const QJsonObject so = io.value("secrets").toObject();
            for (auto f = so.begin(); f != so.end(); ++f) secrets.insert(f.key(), unb64(f.value().toString()));
            QJsonObject meta = io.value("meta").toObject();
            if (!keepDeleted) meta.insert("deleted", 0);
            // Fingerprint through a throwaway item sealed the same way.
            const QString id = insertItem(target, meta, secrets);
            Item *added = target->item(id);
            const QByteArray fp = added ? fingerprint(target, *added) : QByteArray();
            for (QByteArray &v : secrets) wipe(v);
            if (!added || have.contains(fp)) {
                target->items.removeIf([&](const Item &i) { return i.id == id; });
                ++s;
                continue;
            }
            if (target->id == kPasswords && meta.contains("pwCheck")) {
                // The fingerprint key belongs to the collection: compute it again here.
                SecureBytes pwd;
                target->readSecret(*added, kValue, &pwd);
                added->meta.insert("pwCheck", passwordCheck(QString::fromUtf8(pwd.toByteArray())));
                target->sealMeta(*added);
            }
            have.insert(fp);
            touched.insert(target);
            ++a;
            emit itemCreated(target->id, id);
        }
    }
    bool ok = true;
    for (Collection *c : std::as_const(touched)) ok = save(c) && ok;
    if (added) *added = a;
    if (skipped) *skipped = s;
    return ok ? Result::Ok : Result::Failed;
}

// ---- Travel mode ------------------------------------------------------------------------------------

namespace
{
// An item's secrets as they're sealed here: another password in it, another digest. (Being used only changes its details.)
QString sealedDigest(const Item &item)
{
    QByteArray d;
    for (auto it = item.secrets.cbegin(); it != item.secrets.cend(); ++it) d += it.key().toUtf8() + '\n' + it.value().toUtf8() + '\n';
    return QString::fromLatin1(crypto::sha256(d).toHex());
}
}

QByteArray Keyring::travelOut(const SecureBytes &passphrase, const QStringList &come, const QList<QMap<QString, QString>> &apps, int *home, int *here)
{
    Collection *passwords = m_cols.value(kPasswords);
    if (!passwords || !isPasswordsOpen()) { m_error = QStringLiteral("the passwords are locked"); return {}; }
    int stays = 0, comes = 0;
    const bool all = come.contains(QLatin1String("*"));      // none stays home
    auto take = [&](const Collection &c, const Item &it) {
        if (c.id == kPasswords) {
            const bool along = all || come.contains(it.id);
            if (it.meta.value("deleted").toInteger() == 0) ++(along ? comes : stays);
            return !along;
        }
        if (c.id != kLogin) return false;
        const QJsonObject a = it.meta.value("attributes").toObject();
        return std::any_of(apps.cbegin(), apps.cend(), [&](const QMap<QString, QString> &want) {
            if (want.isEmpty()) return false;
            for (auto w = want.cbegin(); w != want.cend(); ++w) if (a.value(w.key()).toString() != w.value()) return false;
            return true;
        });
    };
    int count = 0;
    const QByteArray out = exportFile(passphrase, &count, take);
    if (out.isEmpty()) return {};
    const int s = stays, c = comes;
    QJsonObject handed;
    for (const QString &id : {kLogin, kPasswords}) {
        QJsonObject items;
        if (const Collection *col = m_cols.value(id))
            for (const Item &it : col->items) if (take(*col, it)) items.insert(it.id, sealedDigest(it));
        handed.insert(id, items);
    }
    passwords->extra.insert("travel", QJsonObject{{"handed", handed}, {"home", s}, {"here", c}});
    if (!save(passwords)) return {};
    if (home) *home = s;
    if (here) *here = c;
    return out;
}

bool Keyring::travelForget(int *removed, int *kept)
{
    int gone = 0, stay = 0;
    Collection *passwords = m_cols.value(kPasswords);
    if (!passwords || !passwords->isMetaOpen()) { m_error = QStringLiteral("the keyring is locked"); return false; }
    QJsonObject travel = passwords->extra.value("travel").toObject();
    const QJsonObject handed = travel.value("handed").toObject();
    // The passwords last: their index has the note of what was handed over
    for (const QString &id : {kLogin, kPasswords}) {
        Collection *c = m_cols.value(id);
        const QJsonObject items = handed.value(id).toObject();
        if (!c || !c->isMetaOpen()) { m_error = QStringLiteral("the keyring is locked"); return false; }
        QStringList ids;
        for (const Item &it : std::as_const(c->items)) {
            if (!items.contains(it.id)) continue;
            if (sealedDigest(it) == items.value(it.id).toString()) ids << it.id;
            else ++stay;                                  // saved again since: that one isn't in the store
        }
        if (id == kPasswords) {
            travel.remove("handed");
            passwords->extra.insert("travel", travel);
        }
        if (ids.isEmpty() && id != kPasswords) continue;
        c->items.removeIf([&](const Item &i) { return ids.contains(i.id); });
        c->modified = now();
        if (!save(c, true)) return false;
        gone += int(ids.size());
        for (const QString &i : std::as_const(ids)) emit itemDeleted(id, i);
    }
    if (removed) *removed = gone;
    if (kept) *kept = stay;
    return true;
}

Keyring::Result Keyring::travelBack(const QByteArray &file, const SecureBytes &passphrase, int *added, int *skipped)
{
    const Result r = importFile(file, passphrase, added, skipped, true);
    if (r != Result::Ok) return r;
    if (Collection *c = m_cols.value(kPasswords); c && c->extra.contains("travel")) {
        c->extra.remove("travel");
        if (!save(c)) return Result::Failed;
    }
    return Result::Ok;
}


bool Keyring::importRows(QList<csv::Row> &rows, int *added, int *skipped)
{
    Collection *c = m_cols.value(kPasswords);
    if (!isPasswordsOpen() || !c) { m_error = QStringLiteral("the passwords are locked"); return false; }
    QSet<QByteArray> have;
    for (const Item &it : std::as_const(c->items))
        if (it.meta.value("deleted").toInteger() == 0) have.insert(fingerprint(c, it));
    int a = 0, s = 0;
    for (csv::Row &row : rows) {
        Item it;
        do it.id = crypto::randomId(8); while (c->item(it.id));
        it.meta.insert("created", row.created ? row.created : now());
        it.meta.insert("modified", now());
        it.meta.insert("lastUsed", row.lastUsed);
        EntryChanges ch;
        ch.kind = row.kind;
        ch.title = row.title;
        ch.sites = row.sites;
        ch.username = row.username;
        ch.password = row.password;
        ch.notes = row.notes;
        ch.otp = row.otp;
        bool ok = applyEntry(c, it, ch, true);
        if (!ok && !row.otp.isEmpty()) {
            // An unreadable code setup key shouldn't cost the whole login.
            ch.otp = QString();
            ok = applyEntry(c, it, ch, true);
        }
        ch.wipe();
        row.wipe();
        if (!ok || !c->sealMeta(it)) { ++s; continue; }
        const QByteArray fp = fingerprint(c, it);
        if (have.contains(fp)) { ++s; continue; }
        have.insert(fp);
        c->items.append(it);
        ++a;
    }
    rows.clear();
    if (a > 0 && !save(c)) return false;
    if (a > 0) emit collectionChanged(kPasswords);
    if (added) *added = a;
    if (skipped) *skipped = s;
    return true;
}
}
