#include "zirahapi.h"

#include "boxbuses.h"
#include "csvimport.h"
#include "domains.h"
#include "generator.h"
#include "sessioncrypto.h"
#include "totp.h"

#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>

#include <algorithm>
#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

using zirah::keyring::BusSession;

namespace keyring
{
namespace
{
const QString kErr = QStringLiteral("org.zirah.Keyring.Error.");

QString fileNameOf(int fd)
{
    const QString target = QFile::symLinkTarget(QStringLiteral("/proc/self/fd/%1").arg(fd));
    return target.isEmpty() ? QObject::tr("the file") : QFileInfo(target).fileName();
}

QByteArray readFd(int fd, qint64 limit)
{
    QByteArray out;
    char buf[65536];
    ::lseek(fd, 0, SEEK_SET);
    for (;;) {
        const ssize_t n = ::read(fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        out.append(buf, n);
        if (out.size() > limit) return {};
    }
    return out;
}

bool writeFd(int fd, const QByteArray &data)
{
    qsizetype done = 0;
    // Emptied first, or a shorter text would leave the old one's end behind
    if (::ftruncate(fd, 0) != 0) return false;
    ::lseek(fd, 0, SEEK_SET);
    while (done < data.size()) {
        const ssize_t n = ::write(fd, data.constData() + done, size_t(data.size() - done));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        done += n;
    }
    return ::fsync(fd) == 0 || errno == EINVAL;
}

QStringList sitesOf(const QJsonObject &meta)
{
    QStringList out;
    for (const QJsonValue &v : meta.value("sites").toArray()) out.append(v.toString());
    return out;
}

// "Never for this site" covers the host and its subdomains.
bool excluded(const QJsonArray &never, const QString &host)
{
    for (const QJsonValue &v : never) {
        const QString h = v.toString();
        if (!h.isEmpty() && (host == h || host.endsWith('.' + h))) return true;
    }
    return false;
}
}

ZirahApi::ZirahApi(Broker &broker, const QDBusConnection &bus, QObject *parent)
    : QObject(parent), m_broker(broker), m_keyring(broker.keyring()), m_passkeys(broker), m_bus(bus)
{
    qDBusRegisterMetaType<QList<QVariantMap>>();
    m_watcher.setConnection(m_bus);
    m_watcher.setWatchMode(QDBusServiceWatcher::WatchForUnregistration);
    connect(&m_watcher, &QDBusServiceWatcher::serviceUnregistered, this, [this](const QString &name) { callerLeft(name); });
    auto items = [this](const QString &cid) {
        if (cid == Keyring::kPasswords) emit ItemsChanged();
        if (Keyring::isBoxCollection(cid))
            if (const Collection *c = m_keyring.collection(cid); c && c->isMetaOpen()) emit BoxItemsChanged(c->extra.value("box").toString());
    };
    connect(&m_keyring, &Keyring::itemCreated, this, items);
    connect(&m_keyring, &Keyring::itemChanged, this, items);
    connect(&m_keyring, &Keyring::itemDeleted, this, items);
    connect(&m_keyring, &Keyring::collectionChanged, this, items);
    connect(&m_keyring, &Keyring::stateChanged, this, &ZirahApi::StateChanged);
    connect(&m_broker, &Broker::graceChanged, this, &ZirahApi::StateChanged);
}

ZirahApi::~ZirahApi() = default;

bool ZirahApi::registerObject()
{
    return m_bus.registerObject("/org/zirah/Keyring", this, QDBusConnection::ExportAllSlots | QDBusConnection::ExportAllSignals);
}

// ---- helpers ------------------------------------------------------------------------------------------------
ZirahApi::Later ZirahApi::later()
{
    // Every question on screen is for a call answered later: a caller that
    // goes away meanwhile must not leave its card behind (with nobody to
    // answer it, holding up everyone else's for minutes)
    watchCaller();
    setDelayedReply(true);
    return {connection(), message()};
}

void ZirahApi::watchCaller()
{
    const QString name = message().service();
    // (only callers on the session bus, where this object is: a name is that bus's)
    if (name.isEmpty() || connection().name() != m_bus.name() || m_watcher.watchedServices().contains(name)) return;
    m_watcher.addWatchedService(name);
    // A caller that left before the watch began is never reported: ask the
    // bus once, after the watch is set up (it answers in order), whether the
    // name still has its owner. Unique names are never given out again.
    auto *w = new QDBusPendingCallWatcher(m_bus.interface()->asyncCall(QStringLiteral("NameHasOwner"), name), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, name](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<bool> r = *w;
        if (r.isError()) {
            // No answer: its questions are refused (never granted), its sessions kept
            qWarning("zirah-keyring: couldn't ask the bus about %s: %s", qPrintable(name), qPrintable(r.error().message()));
            m_broker.cancelFor(name);
        } else if (!r.value()) {
            callerLeft(name);
        }
    });
}

void ZirahApi::callerLeft(const QString &name)
{
    m_watcher.removeWatchedService(name);
    m_broker.callers().forget(name);
    for (auto it = m_sessions.begin(); it != m_sessions.end();) {
        if (it->owner == name) it = m_sessions.erase(it);
        else ++it;
    }
    // Its cards close and its waits end refused (Broker::cancelFor)
    m_broker.cancelFor(name);
}

Caller ZirahApi::who() { return m_broker.callers().resolve(message().service()); }

void ZirahApi::fail(const QString &name, const QString &text) { sendErrorReply(kErr + name, text); }

std::shared_ptr<BusSession> ZirahApi::session(const QDBusObjectPath &path)
{
    const auto it = m_sessions.constFind(path.path());
    if (it == m_sessions.cend() || it->owner != message().service()) return nullptr;
    return it->crypto;
}

bool ZirahApi::unseal(const QDBusObjectPath &path, const QByteArray &sealed, const QString &method, QJsonObject *out)
{
    const auto s = session(path);
    if (!s) {
        fail("NoSession", tr("No such session: open one first"));
        return false;
    }
    if (sealed.isEmpty()) {
        *out = QJsonObject();
        return true;
    }
    if (!s->open(sealed, "c2s", method, out)) {
        fail("InvalidArgs", tr("The sealed value doesn’t open in this session"));
        return false;
    }
    return true;
}

QByteArray ZirahApi::seal(const std::shared_ptr<BusSession> &s, const QJsonObject &plain, const QString &method)
{
    return s ? s->seal(plain, "s2c", method) : QByteArray();
}

bool ZirahApi::needLogin()
{
    if (m_keyring.isOpen()) return true;
    fail("KeyringLocked", tr("The keyring is locked"));
    return false;
}

bool ZirahApi::needGrace()
{
    if (!needLogin()) return false;
    if (m_broker.hasGrace(who())) return true;
    fail("Locked", tr("Passwords are locked: unlock first"));
    return false;
}

Item *ZirahApi::entry(const QString &id)
{
    Collection *c = m_keyring.collection(Keyring::kPasswords);
    return c && c->isMetaOpen() ? c->item(id) : nullptr;
}

QString ZirahApi::what(const Item &item) const
{
    const QStringList sites = sitesOf(item.meta);
    return sites.isEmpty() ? item.meta.value("title").toString() : sites.first();
}

QHash<QString, QStringList> ZirahApi::passwordGroups() const
{
    QHash<QString, QStringList> groups;
    const Collection *c = m_keyring.collection(Keyring::kPasswords);
    if (!c || !c->isMetaOpen()) return groups;
    for (const Item &it : c->items) {
        const QString check = it.meta.value("pwCheck").toString();
        if (it.meta.value("deleted").toInteger() == 0 && it.meta.value("hasPassword").toBool() && !check.isEmpty())
            groups[check].append(it.id);
    }
    return groups;
}

QVariantMap ZirahApi::itemMap(const Item &it, const QHash<QString, QStringList> &groups) const
{
    const QJsonObject &m = it.meta;
    const qint64 deleted = m.value("deleted").toInteger();
    QVariantMap out{{"id", it.id},
                    {"kind", m.value("kind").toString()},
                    {"title", m.value("title").toString()},
                    {"sites", sitesOf(m)},
                    {"username", m.value("username").toString()},
                    {"hasPassword", m.value("hasPassword").toBool()},
                    {"hasNotes", m.value("hasNotes").toBool()},
                    {"hasCode", m.value("hasCode").toBool()},
                    {"created", m.value("created").toInteger()},
                    {"modified", m.value("modified").toInteger()},
                    {"lastUsed", m.value("lastUsed").toInteger()},
                    {"deleted", deleted},
                    {"strength", m.value("strength").toInt()},
                    {"weak", m.value("weak").toBool()},
                    {"reused", groups.value(m.value("pwCheck").toString()).size() > 1}};
    if (deleted > 0) out.insert("purgeAt", deleted + qint64(Keyring::kDeletedDays) * 86400);
    if (Keyring::isPasskey(it)) {
        // What Passwords shows about a passkey; never the key, nor the ids the site knows it by.
        const QJsonObject pk = m.value("passkey").toObject();
        out.insert("rpId", pk.value("rpId").toString());
        out.insert("userDisplayName", pk.value("userDisplayName").toString());
        out.insert("madeIn", pk.value("madeIn").toString());
        out.insert("alg", pk.value("alg").toInt());
    }
    return out;
}

void ZirahApi::withReask(const QString &purpose, const QString &itemId, std::function<void(const Later &)> then)
{
    const Caller c = who();
    QString w;
    if (const Item *it = entry(itemId)) w = what(*it);
    if (m_keyring.isOpen() && m_broker.hasGrace(c)) {
        // Still reply through Later, so every path answers the same way.
        then(later());
        return;
    }
    const Later l = later();
    m_broker.reask(c, purpose, w, [l, then](bool ok) {
        if (!ok) l.error(kErr + "Cancelled", tr("Not allowed"));
        else then(l);
    });
}

bool ZirahApi::fromFields(const QVariantMap &fields, const QJsonObject &secrets, EntryChanges *e, QString *error)
{
    if (fields.contains("kind")) e->kind = fields.value("kind").toString();
    if (fields.contains("title")) e->title = fields.value("title").toString();
    if (fields.contains("username")) e->username = fields.value("username").toString();
    if (fields.contains("sites")) e->sites = fields.value("sites").toStringList();
    if (secrets.contains("password")) e->password = secrets.value("password").toString();
    if (secrets.contains("notes")) e->notes = secrets.value("notes").toString();
    if (secrets.contains("otpauth")) e->otp = secrets.value("otpauth").toString();
    if (e->kind && *e->kind != "login" && *e->kind != "note" && *e->kind != "code") {
        *error = tr("kind must be login, note or code");
        return false;
    }
    if (e->otp && !e->otp->trimmed().isEmpty()) {
        totp::Params p;
        if (!totp::parse(*e->otp, &p)) {
            *error = tr("That isn’t a verification code setup key");
            return false;
        }
    }
    return true;
}

// ---- sessions and state -------------------------------------------------------------------------------------
QDBusObjectPath ZirahApi::OpenSession(const QByteArray &clientKey, QByteArray &serverKey)
{
    auto s = std::make_shared<BusSession>();
    serverKey = s->start();
    if (serverKey.isEmpty() || !s->finish(clientKey, clientKey, serverKey)) {
        fail("InvalidArgs", tr("Not an X25519 public key"));
        return QDBusObjectPath("/");
    }
    s->path = QStringLiteral("/org/zirah/Keyring/session/%1").arg(m_next++);
    const QString owner = message().service();
    m_sessions.insert(s->path, {owner, s});
    watchCaller();
    return QDBusObjectPath(s->path);
}

void ZirahApi::CloseSession(const QDBusObjectPath &path)
{
    if (session(path)) m_sessions.remove(path.path());
}

// Zirah Passwords' bridge for a Chrome-type browser hands over its connection
// to the browser before each call (zirah-keyring-client's speakFor); the
// keyring reads who is at the other end itself.
void ZirahApi::SpeakFor(const QDBusUnixFileDescriptor &socket)
{
    const QString owner = message().service();
    if (!socket.isValid()) {
        fail("InvalidArgs", tr("No socket"));
        return;
    }
    QString why;
    const bool ok = m_broker.callers().speakFor(owner, socket.fileDescriptor(), &why);
    // Forgotten when the bridge leaves the bus (also after a refusal, which names it "an unknown program")
    watchCaller();
    if (!ok) fail("AccessDenied", why);
}

QVariantMap ZirahApi::GetStatus()
{
    const Caller c = who();
    return {{"exists", m_keyring.exists()},
            {"unlocked", m_keyring.isOpen()},
            {"passwordsUnlocked", m_broker.hasGrace(c)},
            {"graceSeconds", m_broker.graceLeft(c)},
            {"needsOldPassword", m_broker.needsOldPassword()},
            {"canPrompt", m_broker.canPrompt()}};
}

QVariantMap ZirahApi::Counts()
{
    if (!needLogin()) return {};
    const Collection *c = m_keyring.collection(Keyring::kPasswords);
    const auto groups = passwordGroups();
    int all = 0, logins = 0, codes = 0, notes = 0, security = 0, deleted = 0, passkeys = 0;
    if (c)
        for (const Item &it : c->items) {
            const QJsonObject &m = it.meta;
            if (m.value("deleted").toInteger() > 0) { ++deleted; continue; }
            // Passkeys have a group of their own (All is passwords and notes, as on the board).
            if (Keyring::isPasskey(it)) { ++passkeys; continue; }
            ++all;
            if (m.value("kind").toString() == "login") ++logins;
            if (m.value("kind").toString() == "note") ++notes;
            if (m.value("hasCode").toBool()) ++codes;
            if (m.value("hasPassword").toBool() && (m.value("weak").toBool() || groups.value(m.value("pwCheck").toString()).size() > 1))
                ++security;
        }
    return {{"all", all}, {"logins", logins}, {"codes", codes}, {"notes", notes}, {"security", security}, {"deleted", deleted},
            {"passkeys", passkeys}};
}

bool ZirahApi::Unlock(const QString &purpose, const QString &itemId)
{
    withReask(purpose.isEmpty() ? QStringLiteral("open") : purpose, itemId, [](const Later &l) { l.reply({true}); });
    return false;
}

void ZirahApi::Lock() { m_broker.endGrace(); }
void ZirahApi::LockAll() { m_broker.lockAll(); }

// ---- the list --------------------------------------------------------------------------------------------------
QList<QVariantMap> ZirahApi::List(const QString &group, const QString &search)
{
    if (!needGrace()) return {};
    QList<QVariantMap> out;
    const Collection *c = m_keyring.collection(Keyring::kPasswords);
    const auto groups = passwordGroups();
    const QString q = search.trimmed();
    for (const Item &it : c->items) {
        const QVariantMap m = itemMap(it, groups);
        const bool isDeleted = m.value("deleted").toLongLong() > 0;
        if ((group == "deleted") != isDeleted) continue;
        const QString kind = m.value("kind").toString();
        if ((group == "passkeys") != (kind == "passkey") && group != "deleted") continue;
        if (group == "logins" && kind != "login") continue;
        if (group == "notes" && kind != "note") continue;
        if (group == "codes" && !m.value("hasCode").toBool()) continue;
        if (group == "security" && !(m.value("hasPassword").toBool() && (m.value("weak").toBool() || m.value("reused").toBool())))
            continue;
        if (!q.isEmpty()) {
            const QString hay = m.value("title").toString() + " " + m.value("sites").toStringList().join(' ') + " "
                                + m.value("username").toString();
            if (!hay.contains(q, Qt::CaseInsensitive)) continue;
        }
        out.append(m);
    }
    std::sort(out.begin(), out.end(), [&group](const QVariantMap &a, const QVariantMap &b) {
        if (group == "deleted") return a.value("deleted").toLongLong() > b.value("deleted").toLongLong();
        return QString::localeAwareCompare(a.value("title").toString().toLower(), b.value("title").toString().toLower()) < 0;
    });
    return out;
}

QVariantMap ZirahApi::Get(const QString &id)
{
    if (!needGrace()) return {};
    const Item *it = entry(id);
    if (!it) {
        fail("NotFound", tr("No such item"));
        return {};
    }
    return itemMap(*it, passwordGroups());
}

QByteArray ZirahApi::GetSecrets(const QDBusObjectPath &path, const QString &id, const QString &purpose)
{
    auto s = session(path);
    if (!s) { fail("NoSession", tr("No such session: open one first")); return {}; }
    if (!needLogin()) return {};
    if (!entry(id)) { fail("NotFound", tr("No such item")); return {}; }
    // A passkey has no password to show, and its key never leaves the keyring.
    if (Keyring::isPasskey(*entry(id))) { fail("InvalidArgs", tr("A passkey has nothing to show")); return {}; }
    const QString p = QStringList{"show", "copy", "fill", "edit"}.contains(purpose) ? purpose : QStringLiteral("show");
    withReask(p, id, [this, s, id, p](const Later &l) {
        Collection *c = m_keyring.collection(Keyring::kPasswords);
        const Item *it = c ? c->item(id) : nullptr;
        if (!it) { l.error(kErr + "NotFound", tr("No such item")); return; }
        SecureBytes pw, notes, otp;
        if (!c->readSecret(*it, Keyring::kValue, &pw) || !c->readSecret(*it, Keyring::kNotes, &notes)
            || !c->readSecret(*it, Keyring::kOtp, &otp)) {
            l.error(kErr + "Failed", tr("The item doesn’t open"));
            return;
        }
        QJsonObject plain{{"password", QString::fromUtf8(pw.toByteArray())},
                          {"notes", QString::fromUtf8(notes.toByteArray())},
                          {"otpauth", QString::fromUtf8(otp.toByteArray())}};
        const QByteArray sealed = seal(s, plain, "GetSecrets");
        zirah::keyring::wipeJson(plain);
        if (p == "copy" || p == "fill") m_keyring.markUsed(id);
        l.reply({sealed});
    });
    return {};
}

QByteArray ZirahApi::GetCode(const QDBusObjectPath &path, const QString &id)
{
    auto s = session(path);
    if (!s) { fail("NoSession", tr("No such session: open one first")); return {}; }
    if (!needLogin()) return {};
    const Item *it = entry(id);
    if (!it || !it->meta.value("hasCode").toBool()) { fail("NotFound", tr("No verification code for this item")); return {}; }
    withReask("code", id, [this, s, id](const Later &l) {
        Collection *c = m_keyring.collection(Keyring::kPasswords);
        const Item *it = c ? c->item(id) : nullptr;
        SecureBytes uri;
        totp::Params p;
        if (!it || !c->readSecret(*it, Keyring::kOtp, &uri)) { l.error(kErr + "NotFound", tr("No such item")); return; }
        QString text = QString::fromUtf8(uri.toByteArray());
        const bool ok = totp::parse(text, &p);
        wipe(text);
        if (!ok) { l.error(kErr + "Failed", tr("The setup key can’t be read")); return; }
        const qint64 now = m_keyring.now();
        QJsonObject plain{{"code", totp::code(p, now)}, {"secondsLeft", totp::secondsLeft(p, now)}, {"period", p.period}, {"digits", p.digits}};
        l.reply({seal(s, plain, "GetCode")});
        zirah::keyring::wipeJson(plain);
    });
    return {};
}

// ---- changing items -------------------------------------------------------------------------------------------------
QString ZirahApi::Create(const QDBusObjectPath &path, const QVariantMap &fields, const QByteArray &sealedSecrets)
{
    QJsonObject secrets;
    if (!unseal(path, sealedSecrets, "Create", &secrets)) return {};
    EntryChanges e;
    QString why;
    if (!fromFields(fields, secrets, &e, &why)) {
        zirah::keyring::wipeJson(secrets);
        e.wipe();
        fail("InvalidArgs", why);
        return {};
    }
    zirah::keyring::wipeJson(secrets);
    const Caller c = who();
    auto create = [this, c](EntryChanges e, const Later &l) {
        const QString id = m_keyring.addEntry(std::move(e), {{"creator", c.exe}});
        if (id.isEmpty()) l.error(kErr + "Failed", m_keyring.lastError());
        else l.reply({id});
    };
    const Later l = later();
    if (m_keyring.isOpen()) {
        create(std::move(e), l);
    } else {
        // Saving needs only the login keyring open, never the re-ask.
        auto held = std::make_shared<EntryChanges>(std::move(e));
        m_broker.ensureOpen(c, [l, held, create](bool ok) {
            if (!ok) { held->wipe(); l.error(kErr + "Cancelled", tr("The keyring stayed locked")); }
            else create(std::move(*held), l);
        });
    }
    return {};
}

void ZirahApi::Update(const QDBusObjectPath &path, const QString &id, const QVariantMap &fields, const QByteArray &sealedSecrets)
{
    QJsonObject secrets;
    if (!unseal(path, sealedSecrets, "Update", &secrets)) return;
    if (!needLogin()) return;
    if (!entry(id)) { fail("NotFound", tr("No such item")); return; }
    if (Keyring::isPasskey(*entry(id))) { fail("InvalidArgs", tr("Passkeys can’t be edited: make a new one on the site")); return; }
    auto e = std::make_shared<EntryChanges>();
    QString why;
    const bool ok = fromFields(fields, secrets, e.get(), &why);
    zirah::keyring::wipeJson(secrets);
    if (!ok) { e->wipe(); fail("InvalidArgs", why); return; }
    withReask("edit", id, [this, id, e](const Later &l) {
        if (m_keyring.updateEntry(id, std::move(*e))) l.reply({});
        else l.error(kErr + "Failed", m_keyring.lastError());
    });
}

void ZirahApi::Delete(const QString &id)
{
    if (!needLogin()) return;
    if (!entry(id)) { fail("NotFound", tr("No such item")); return; }
    withReask("delete", id, [this, id](const Later &l) {
        if (m_keyring.setDeleted(id, true)) l.reply({});
        else l.error(kErr + "Failed", m_keyring.lastError());
    });
}

void ZirahApi::Restore(const QString &id)
{
    if (!needLogin()) return;
    if (!entry(id)) { fail("NotFound", tr("No such item")); return; }
    withReask("edit", id, [this, id](const Later &l) {
        if (m_keyring.setDeleted(id, false)) l.reply({});
        else l.error(kErr + "Failed", m_keyring.lastError());
    });
}

void ZirahApi::Purge(const QString &id)
{
    if (!needLogin()) return;
    const Item *it = entry(id);
    if (!it || it->meta.value("deleted").toInteger() == 0) { fail("NotFound", tr("Not in Recently Deleted")); return; }
    withReask("delete", id, [this, id](const Later &l) {
        if (m_keyring.purge(id)) l.reply({});
        else l.error(kErr + "Failed", m_keyring.lastError());
    });
}

void ZirahApi::MarkUsed(const QString &id)
{
    if (!needLogin()) return;
    if (!m_keyring.markUsed(id)) fail("NotFound", tr("No such item"));
}

// ---- the browser -----------------------------------------------------------------------------------------------------
QList<QVariantMap> ZirahApi::LoginsFor(const QString &site)
{
    if (!needLogin()) return {};
    const QString host = domains::normalizeHost(site);
    if (host.isEmpty()) { fail("InvalidArgs", tr("Not a site")); return {}; }
    struct Found { QVariantMap map; int rank; qint64 used; };
    QList<Found> found;
    const Collection *c = m_keyring.collection(Keyring::kPasswords);
    for (const Item &it : c->items) {
        if (it.meta.value("deleted").toInteger() > 0 || it.meta.value("kind").toString() != "login") continue;
        domains::Match best = domains::Match::None;
        QString bestSite;
        for (const QString &s : sitesOf(it.meta)) {
            const domains::Match m = domains::match(s, host);
            if (int(m) > int(best)) { best = m; bestSite = s; }
        }
        if (best == domains::Match::None) continue;
        const char *names[] = {"", "related", "subdomain", "exact"};
        const qint64 used = it.meta.value("lastUsed").toInteger();
        found.append({{{"id", it.id}, {"title", it.meta.value("title").toString()}, {"username", it.meta.value("username").toString()},
                       {"lastUsed", used}, {"site", bestSite}, {"match", QString::fromLatin1(names[int(best)])}},
                      int(best), used});
    }
    std::sort(found.begin(), found.end(), [](const Found &a, const Found &b) { return a.rank != b.rank ? a.rank > b.rank : a.used > b.used; });
    QList<QVariantMap> out;
    for (const Found &f : found) out.append(f.map);
    return out;
}

QVariantMap ZirahApi::CheckSave(const QDBusObjectPath &path, const QString &site, const QString &username, const QByteArray &sealedPassword)
{
    QJsonObject secrets;
    if (!unseal(path, sealedPassword, "CheckSave", &secrets)) return {};
    QString password = secrets.value("password").toString();
    zirah::keyring::wipeJson(secrets);
    if (!needLogin()) { wipe(password); return {}; }
    const QString host = domains::normalizeHost(site);
    if (host.isEmpty()) { wipe(password); fail("InvalidArgs", tr("Not a site")); return {}; }
    if (excluded(m_keyring.passwordsSettings().value("neverSave").toArray(), host)) {
        wipe(password);
        return {{"state", "never"}, {"id", QString()}};
    }
    const QString check = m_keyring.passwordCheck(password);
    wipe(password);
    for (const Item &it : m_keyring.collection(Keyring::kPasswords)->items) {
        if (it.meta.value("deleted").toInteger() > 0 || it.meta.value("kind").toString() != "login") continue;
        if (it.meta.value("username").toString().compare(username.trimmed(), Qt::CaseInsensitive) != 0) continue;
        bool sameSite = false;
        for (const QString &s : sitesOf(it.meta)) sameSite = sameSite || domains::match(s, host) != domains::Match::None;
        if (!sameSite) continue;
        const bool same = !check.isEmpty() && crypto::constantTimeEquals(check.toLatin1(), it.meta.value("pwCheck").toString().toLatin1());
        return {{"state", same ? "same" : "update"}, {"id", it.id}};
    }
    return {{"state", "new"}, {"id", QString()}};
}

QVariantMap ZirahApi::SaveLogin(const QDBusObjectPath &path, const QString &site, const QString &username, const QString &title,
                                 const QByteArray &sealedPassword)
{
    QJsonObject secrets;
    if (!unseal(path, sealedPassword, "SaveLogin", &secrets)) return {};
    auto password = std::make_shared<QString>(secrets.value("password").toString());
    zirah::keyring::wipeJson(secrets);
    if (!needLogin()) { wipe(*password); return {}; }
    const QString host = domains::normalizeHost(site);
    if (host.isEmpty() || password->isEmpty()) { wipe(*password); fail("InvalidArgs", tr("A site and a password are needed")); return {}; }
    const QString check = m_keyring.passwordCheck(*password);
    QString existing;
    bool same = false;
    for (const Item &it : m_keyring.collection(Keyring::kPasswords)->items) {
        if (it.meta.value("deleted").toInteger() > 0 || it.meta.value("kind").toString() != "login") continue;
        if (it.meta.value("username").toString().compare(username.trimmed(), Qt::CaseInsensitive) != 0) continue;
        bool sameSite = false;
        for (const QString &s : sitesOf(it.meta)) sameSite = sameSite || domains::match(s, host) != domains::Match::None;
        if (!sameSite) continue;
        existing = it.id;
        same = crypto::constantTimeEquals(check.toLatin1(), it.meta.value("pwCheck").toString().toLatin1());
        break;
    }
    if (!existing.isEmpty() && same) {
        wipe(*password);
        return {{"result", "unchanged"}, {"id", existing}};
    }
    if (existing.isEmpty()) {
        EntryChanges e;
        e.kind = QStringLiteral("login");
        e.title = title.trimmed().isEmpty() ? host : title.trimmed();
        e.sites = QStringList{host};
        e.username = username;
        e.password = *password;
        wipe(*password);
        const QString id = m_keyring.addEntry(std::move(e), {{"creator", who().exe}});
        if (id.isEmpty()) { fail("Failed", m_keyring.lastError()); return {}; }
        return {{"result", "created"}, {"id", id}};
    }
    // Replacing a stored password: the person confirms with the re-ask.
    withReask("update", existing, [this, existing, password](const Later &l) {
        EntryChanges e;
        e.password = *password;
        wipe(*password);
        if (m_keyring.updateEntry(existing, std::move(e))) l.reply({QVariantMap{{"result", "updated"}, {"id", existing}}});
        else l.error(kErr + "Failed", m_keyring.lastError());
    });
    return {};
}

void ZirahApi::NeverSave(const QString &site)
{
    if (!needLogin()) return;
    const QString host = domains::normalizeHost(site);
    if (host.isEmpty()) { fail("InvalidArgs", tr("Not a site")); return; }
    QJsonObject settings = m_keyring.passwordsSettings();
    QJsonArray never = settings.value("neverSave").toArray();
    if (!never.contains(host)) never.append(host);
    settings.insert("neverSave", never);
    if (!m_keyring.setPasswordsSettings(settings)) fail("Failed", m_keyring.lastError());
}

void ZirahApi::AllowSave(const QString &site)
{
    if (!needLogin()) return;
    const QString host = domains::normalizeHost(site);
    QJsonObject settings = m_keyring.passwordsSettings();
    QJsonArray never;
    for (const QJsonValue &v : settings.value("neverSave").toArray())
        if (v.toString() != host) never.append(v);
    settings.insert("neverSave", never);
    if (!m_keyring.setPasswordsSettings(settings)) fail("Failed", m_keyring.lastError());
}

QStringList ZirahApi::NeverSaveList()
{
    if (!needLogin()) return {};
    QStringList out;
    for (const QJsonValue &v : m_keyring.passwordsSettings().value("neverSave").toArray()) out.append(v.toString());
    return out;
}

// ---- generator and audit ---------------------------------------------------------------------------------------------
QByteArray ZirahApi::GeneratePassword(const QDBusObjectPath &path, const QVariantMap &options)
{
    const auto s = session(path);
    if (!s) { fail("NoSession", tr("No such session: open one first")); return {}; }
    QString password = generator::fromOptions(options);
    if (password.isEmpty()) { fail("InvalidArgs", tr("Choose at least one kind of character")); return {}; }
    QJsonObject plain{{"password", password}, {"strength", generator::strength(password).score}};
    wipe(password);
    const QByteArray sealed = seal(s, plain, "GeneratePassword");
    zirah::keyring::wipeJson(plain);
    return sealed;
}

QList<QVariantMap> ZirahApi::Audit()
{
    if (!needGrace()) return {};
    QList<QVariantMap> out;
    const auto groups = passwordGroups();
    for (const Item &it : m_keyring.collection(Keyring::kPasswords)->items) {
        if (it.meta.value("deleted").toInteger() > 0 || !it.meta.value("hasPassword").toBool()) continue;
        QStringList with = groups.value(it.meta.value("pwCheck").toString());
        with.removeAll(it.id);
        out.append({{"id", it.id},
                    {"strength", it.meta.value("strength").toInt()},
                    {"weak", it.meta.value("weak").toBool()},
                    {"reused", !with.isEmpty()},
                    {"reusedWith", with}});
    }
    return out;
}

// ---- moving to a new computer ----------------------------------------------------------------------------------------------
QVariantMap ZirahApi::Export(const QDBusObjectPath &path, const QDBusUnixFileDescriptor &file, const QByteArray &sealedPassphrase)
{
    QJsonObject secrets;
    if (!unseal(path, sealedPassphrase, "Export", &secrets)) return {};
    if (!file.isValid() || (::fcntl(file.fileDescriptor(), F_GETFL) & O_ACCMODE) == O_RDONLY) {
        fail("InvalidArgs", tr("Pass a file opened for writing"));
        return {};
    }
    QString given = secrets.value("passphrase").toString();
    zirah::keyring::wipeJson(secrets);
    const int fd = ::fcntl(file.fileDescriptor(), F_DUPFD_CLOEXEC, 3);
    const Caller c = who();
    const Later l = later();
    auto write = [this, fd, l](const SecureBytes &passphrase) {
        int count = 0;
        const QByteArray data = m_keyring.exportFile(passphrase, &count);
        if (data.isEmpty()) l.error(kErr + "Failed", m_keyring.lastError());
        else if (!writeFd(fd, data)) l.error(kErr + "Failed", tr("The file couldn’t be written"));
        else l.reply({QVariantMap{{"items", count}}});
        ::close(fd);
    };
    if (given.isEmpty()) {
        m_broker.askExportPassphrase(c, fileNameOf(fd), [write, l, fd](SecureBytes passphrase) {
            if (passphrase.isEmpty()) {
                ::close(fd);
                l.error(kErr + "Cancelled", tr("Not exported"));
            } else {
                write(passphrase);
            }
        });
        return {};
    }
    auto pass = std::make_shared<SecureBytes>(SecureBytes::fromUtf8(given));
    m_broker.reask(c, "export", {}, [write, l, fd, pass](bool ok) {
        if (!ok) {
            ::close(fd);
            l.error(kErr + "Cancelled", tr("Not exported"));
        } else {
            write(*pass);
        }
    });
    return {};
}

QVariantMap ZirahApi::Import(const QDBusObjectPath &path, const QDBusUnixFileDescriptor &file, const QByteArray &sealedPassphrase)
{
    QJsonObject secrets;
    if (!unseal(path, sealedPassphrase, "Import", &secrets)) return {};
    if (!file.isValid()) { fail("InvalidArgs", tr("Pass a file opened for reading")); return {}; }
    QString given = secrets.value("passphrase").toString();
    zirah::keyring::wipeJson(secrets);
    const QString name = fileNameOf(file.fileDescriptor());
    auto data = std::make_shared<QByteArray>(readFd(file.fileDescriptor(), 256 * 1024 * 1024));
    if (data->isEmpty() || !data->contains("zirah-keyring-export")) {
        fail("BadFile", tr("This isn’t a Zirah passwords export"));
        return {};
    }
    const Caller c = who();
    const Later l = later();
    auto counts = std::make_shared<QPair<int, int>>(0, 0);
    // Tries a passphrase; "" when it worked, or what to tell the person.
    auto attempt = [this, data, counts](const SecureBytes &passphrase) -> QString {
        const Keyring::Result r = m_keyring.importFile(*data, passphrase, &counts->first, &counts->second);
        if (r == Keyring::Result::Ok) return {};
        if (r == Keyring::Result::WrongPassword) return tr("That passphrase doesn’t open the file.");
        return m_keyring.lastError();
    };
    if (given.isEmpty()) {
        m_broker.askImportPassphrase(c, name, attempt, [l, counts](bool ok) {
            if (!ok) l.error(kErr + "Cancelled", tr("Nothing was imported"));
            else l.reply({QVariantMap{{"added", counts->first}, {"skipped", counts->second}}});
        });
        return {};
    }
    auto pass = std::make_shared<SecureBytes>(SecureBytes::fromUtf8(given));
    m_broker.reask(c, "import", {}, [l, counts, pass, attempt](bool ok) {
        if (!ok) { l.error(kErr + "Cancelled", tr("Nothing was imported")); return; }
        const QString error = attempt(*pass);
        if (error.isEmpty()) l.reply({QVariantMap{{"added", counts->first}, {"skipped", counts->second}}});
        else l.error(kErr + (error.contains("passphrase") ? "BadFile" : "Failed"), error);
    });
    return {};
}

// ---- passkeys ------------------------------------------------------------------------------------------------------------
QList<QVariantMap> ZirahApi::PasskeysFor(const QString &origin, const QString &rpId)
{
    if (!needLogin()) return {};
    QString why;
    const QList<QVariantMap> out = m_passkeys.listFor(origin, rpId, &why);
    if (!why.isEmpty()) fail("BadSite", why);
    return out;
}

QByteArray ZirahApi::PasskeyCreate(const QDBusObjectPath &path, const QByteArray &sealedRequest)
{
    QJsonObject request;
    if (!unseal(path, sealedRequest, "PasskeyCreate", &request)) return {};
    const auto s = session(path);
    const Caller c = who();
    const Later l = later();
    m_passkeys.create(c, request, [this, s, l](const Passkeys::Outcome &o) {
        if (!o.error.isEmpty()) l.error(kErr + o.error, o.message);
        else l.reply({seal(s, o.result, "PasskeyCreate")});
    });
    return {};
}

QByteArray ZirahApi::PasskeyGet(const QDBusObjectPath &path, const QByteArray &sealedRequest)
{
    QJsonObject request;
    if (!unseal(path, sealedRequest, "PasskeyGet", &request)) return {};
    const auto s = session(path);
    const Caller c = who();
    const Later l = later();
    m_passkeys.get(c, request, [this, s, l](const Passkeys::Outcome &o) {
        if (!o.error.isEmpty()) l.error(kErr + o.error, o.message);
        else l.reply({seal(s, o.result, "PasskeyGet")});
    });
    return {};
}

void ZirahApi::PasskeyCancel(const QString &token) { m_passkeys.cancel(who(), token); }

// ---- Lockers boxes' own keyrings (boxbuses.h) -----------------------------------------------------------

bool ZirahApi::fromProgram(const Caller &c, const QString &program)
{
    if (c.zirah && c.exe == program) return true;
    fail("AccessDenied", tr("Only Lockers may do this"));
    return false;
}

bool ZirahApi::OpenBoxBus(const QString &box, const QString &address)
{
    if (!fromProgram(who(), QStringLiteral("/usr/libexec/zirah/zirah-box-doors"))) return false;
    QString why;
    if (!m_boxes || !m_boxes->open(box, address, &why)) {
        fail("Failed", why.isEmpty() ? QStringLiteral("no box keyrings here") : why);
        return false;
    }
    return true;
}

void ZirahApi::CloseBoxBus(const QString &box)
{
    if (!fromProgram(who(), QStringLiteral("/usr/libexec/zirah/zirah-box-doors"))) return;
    if (m_boxes) m_boxes->close(box);
}

QList<QVariantMap> ZirahApi::BoxItems(const QString &box)
{
    if (!fromProgram(who(), QStringLiteral("/usr/bin/zirah-lockers"))) return {};
    if (!m_keyring.isOpen()) {
        fail("IsLocked", tr("The keyring is locked"));
        return {};
    }
    // What's kept, never the secrets: each item's name, when, and which of the box's programs kept it
    QList<QVariantMap> out;
    const Collection *c = m_keyring.collection(Keyring::boxCollectionId(box));
    if (!c || !c->isMetaOpen()) return out;
    for (const Item &it : c->items) {
        if (it.meta.value("deleted").toInteger() > 0) continue;
        QString name, path;
        bool isBox = false;
        const QString program = CallerResolver::containerParts(it.meta.value("creator").toString(), &name, &path, &isBox)
                                    ? QFileInfo(path).fileName()
                                    : QString();
        out.append({{"id", it.id},
                    {"label", it.meta.value("label").toString()},
                    {"program", program},
                    {"created", it.meta.value("created").toInteger()},
                    {"modified", it.meta.value("modified").toInteger()}});
    }
    std::sort(out.begin(), out.end(), [](const QVariantMap &a, const QVariantMap &b) {
        return a.value("modified").toLongLong() > b.value("modified").toLongLong();
    });
    return out;
}

void ZirahApi::EmptyBox(const QString &box)
{
    if (!fromProgram(who(), QStringLiteral("/usr/bin/zirah-lockers"))) return;
    const QString cid = Keyring::boxCollectionId(box);
    const Collection *c = m_keyring.collection(cid);
    if (!c) return;
    if (!c->isMetaOpen()) {
        fail("IsLocked", tr("The keyring is locked"));
        return;
    }
    QStringList ids;
    for (const Item &it : c->items) ids.append(it.id);
    for (const QString &id : ids) m_keyring.removeItem(cid, id);
}

void ZirahApi::ForgetBox(const QString &box)
{
    if (!fromProgram(who(), QStringLiteral("/usr/bin/zirah-lockers"))) return;
    if (m_boxes) m_boxes->close(box);
    const QString cid = Keyring::boxCollectionId(box);
    if (m_keyring.collection(cid) && !m_keyring.deleteCollection(cid)) fail("Failed", m_keyring.lastError());
}

// ---- Travel mode (src/travel/CONTRACT.md) -------------------------------------------------------------

bool ZirahApi::fromTravel(const Caller &c)
{
    if (c.zirah && c.exe == QLatin1String("/usr/libexec/zirah/zirah-travel-engine")) return true;
    fail("AccessDenied", tr("Only Zirah’s travel mode may do this"));
    return false;
}

QVariantMap ZirahApi::TravelOut(const QDBusObjectPath &path, const QDBusUnixFileDescriptor &file, const QByteArray &sealedRequest)
{
    const Caller c = who();
    if (!fromTravel(c)) return {};
    QJsonObject request;
    if (!unseal(path, sealedRequest, "TravelOut", &request)) return {};
    if (!file.isValid() || (::fcntl(file.fileDescriptor(), F_GETFL) & O_ACCMODE) == O_RDONLY) {
        fail("InvalidArgs", tr("Pass a file opened for writing"));
        return {};
    }
    QString given = request.value("passphrase").toString();
    QStringList come;
    for (const QJsonValue &v : request.value("come").toArray()) come << v.toString();
    QList<QMap<QString, QString>> apps;
    for (const QJsonValue &v : request.value("apps").toArray()) {
        QMap<QString, QString> m;
        const QJsonObject o = v.toObject();
        for (auto it = o.begin(); it != o.end(); ++it) m.insert(it.key(), it.value().toString());
        apps << m;
    }
    zirah::keyring::wipeJson(request);
    if (given.isEmpty()) { fail("InvalidArgs", tr("No passphrase")); return {}; }
    auto pass = std::make_shared<SecureBytes>(SecureBytes::fromUtf8(given));
    const int fd = ::fcntl(file.fileDescriptor(), F_DUPFD_CLOEXEC, 3);
    const Later l = later();
    m_broker.reask(c, "travel", {}, [this, l, fd, pass, come, apps](bool ok) {
        if (!ok) {
            l.error(kErr + "Cancelled", tr("The passwords weren’t sealed"));
        } else {
            int home = 0, here = 0;
            const QByteArray data = m_keyring.travelOut(*pass, come, apps, &home, &here);
            if (data.isEmpty()) l.error(kErr + "Failed", m_keyring.lastError());
            else if (!writeFd(fd, data)) l.error(kErr + "Failed", tr("The file couldn’t be written"));
            else l.reply({QVariantMap{{"home", home}, {"here", here}}});
        }
        ::close(fd);
    });
    return {};
}

QVariantMap ZirahApi::TravelForget()
{
    if (!fromTravel(who()) || !needLogin()) return {};
    int removed = 0, kept = 0;
    if (!m_keyring.travelForget(&removed, &kept)) { fail("Failed", m_keyring.lastError()); return {}; }
    emit ItemsChanged();
    return {{"removed", removed}, {"kept", kept}};
}

QVariantMap ZirahApi::TravelBack(const QDBusObjectPath &path, const QDBusUnixFileDescriptor &file, const QByteArray &sealedPassphrase)
{
    const Caller c = who();
    if (!fromTravel(c)) return {};
    QJsonObject secrets;
    if (!unseal(path, sealedPassphrase, "TravelBack", &secrets)) return {};
    if (!file.isValid()) { fail("InvalidArgs", tr("Pass a file opened for reading")); return {}; }
    QString given = secrets.value("passphrase").toString();
    zirah::keyring::wipeJson(secrets);
    auto data = std::make_shared<QByteArray>(readFd(file.fileDescriptor(), 256 * 1024 * 1024));
    if (data->isEmpty() || !data->contains("zirah-keyring-export")) { fail("BadFile", tr("This isn’t a Zirah passwords export")); return {}; }
    auto pass = std::make_shared<SecureBytes>(SecureBytes::fromUtf8(given));
    const Later l = later();
    m_broker.reask(c, "travel-back", {}, [this, l, data, pass](bool ok) {
        if (!ok) { l.error(kErr + "Cancelled", tr("The passwords weren’t put back")); return; }
        int added = 0, skipped = 0;
        const Keyring::Result r = m_keyring.travelBack(*data, *pass, &added, &skipped);
        if (r == Keyring::Result::Ok) {
            emit ItemsChanged();
            l.reply({QVariantMap{{"added", added}, {"skipped", skipped}}});
        } else {
            l.error(kErr + (r == Keyring::Result::Failed ? "Failed" : "BadFile"), m_keyring.lastError());
        }
    });
    return {};
}

QVariantMap ZirahApi::ImportCsv(const QDBusUnixFileDescriptor &file)
{
    if (!file.isValid()) { fail("InvalidArgs", tr("Pass a file opened for reading")); return {}; }
    QByteArray raw = readFd(file.fileDescriptor(), 64 * 1024 * 1024);
    auto result = std::make_shared<csv::Result>(csv::read(raw));
    wipe(raw);
    if (result->layout.isEmpty()) {
        fail("BadFile", tr("This CSV isn’t from a browser or password manager Zirah knows"));
        return {};
    }
    withReask("import", {}, [this, result](const Later &l) {
        int added = 0, skipped = 0;
        const int rejected = result->rejected;
        const QString layout = result->layout;
        if (!m_keyring.importRows(result->rows, &added, &skipped)) {
            l.error(kErr + "Failed", m_keyring.lastError());
            return;
        }
        l.reply({QVariantMap{{"added", added}, {"skipped", skipped}, {"rejected", rejected}, {"layout", layout}}});
    });
    return {};
}
}
