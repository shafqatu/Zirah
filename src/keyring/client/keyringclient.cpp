#include "keyringclient.h"

#include "sessioncrypto.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QFile>
#include <QJsonArray>
#include <QJsonObject>

#include <openssl/crypto.h>

#include <fcntl.h>
#include <unistd.h>

namespace zirah::keyring
{
namespace
{
const QString kService = QStringLiteral("org.zirah.Keyring");
const QString kPath = QStringLiteral("/org/zirah/Keyring");
const QString kInterface = QStringLiteral("org.zirah.Keyring");
constexpr int kPromptTimeout = 200 * 1000;   // the prompt itself gives up after 180 s
constexpr int kTimeout = 25 * 1000;

void wipeString(QString &s)
{
    if (s.isEmpty()) return;
    OPENSSL_cleanse(s.data(), size_t(s.size()) * sizeof(QChar));
    s.clear();
}

QDateTime fromUnix(qint64 seconds) { return seconds > 0 ? QDateTime::fromSecsSinceEpoch(seconds) : QDateTime(); }

QList<QVariantMap> mapList(const QVariant &v) { return qdbus_cast<QList<QVariantMap>>(v); }
QVariantMap map(const QVariant &v) { return qdbus_cast<QVariantMap>(v); }

QString groupName(Group g)
{
    switch (g) {
    case Group::All: return QStringLiteral("all");
    case Group::Logins: return QStringLiteral("logins");
    case Group::Codes: return QStringLiteral("codes");
    case Group::Notes: return QStringLiteral("notes");
    case Group::Security: return QStringLiteral("security");
    case Group::Deleted: return QStringLiteral("deleted");
    case Group::Passkeys: return QStringLiteral("passkeys");
    }
    return QStringLiteral("all");
}

QJsonObject toJson(SecretChanges &s)
{
    QJsonObject o;
    if (s.password) o.insert("password", *s.password);
    if (s.notes) o.insert("notes", *s.notes);
    if (s.otpauth) o.insert("otpauth", *s.otpauth);
    s.wipe();
    return o;
}
}

bool Error::locked() const
{
    return name == "org.zirah.Keyring.Error.Locked" || name == "org.zirah.Keyring.Error.KeyringLocked";
}

bool Error::cancelled() const { return name == "org.zirah.Keyring.Error.Cancelled"; }

Entry Entry::fromMap(const QVariantMap &m)
{
    Entry e;
    e.id = m.value("id").toString();
    e.kind = m.value("kind").toString();
    e.title = m.value("title").toString();
    e.username = m.value("username").toString();
    e.sites = m.value("sites").toStringList();
    e.hasPassword = m.value("hasPassword").toBool();
    e.hasNotes = m.value("hasNotes").toBool();
    e.hasCode = m.value("hasCode").toBool();
    e.strength = m.value("strength").toInt();
    e.weak = m.value("weak").toBool();
    e.reused = m.value("reused").toBool();
    e.created = fromUnix(m.value("created").toLongLong());
    e.modified = fromUnix(m.value("modified").toLongLong());
    e.lastUsed = fromUnix(m.value("lastUsed").toLongLong());
    e.deleted = fromUnix(m.value("deleted").toLongLong());
    e.purgeAt = fromUnix(m.value("purgeAt").toLongLong());
    e.rpId = m.value("rpId").toString();
    e.userDisplayName = m.value("userDisplayName").toString();
    e.madeIn = m.value("madeIn").toString();
    return e;
}

void Secrets::wipe()
{
    wipeString(password);
    wipeString(notes);
    wipeString(otpauth);
}

void SecretChanges::wipe()
{
    for (std::optional<QString> *s : {&password, &notes, &otpauth})
        if (*s) wipeString(**s);
}

struct Client::Private
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    BusSession session;
    bool opening = false;
    QList<std::function<void(Error)>> waiting;   // for the session being opened
    QDBusUnixFileDescriptor speaker;             // speakFor's connection
};

Client::Client(QObject *parent) : QObject(parent), d(std::make_unique<Private>())
{
    qDBusRegisterMetaType<QList<QVariantMap>>();
    d->bus.connect(kService, kPath, kInterface, "ItemsChanged", this, SIGNAL(itemsChanged()));
    d->bus.connect(kService, kPath, kInterface, "StateChanged", this, SIGNAL(stateChanged()));
}

Client::~Client() = default;

bool Client::isAvailable() const
{
    if (!d->bus.isConnected()) return false;
    if (d->bus.interface()->isServiceRegistered(kService)) return true;
    const QDBusReply<QStringList> names = d->bus.interface()->activatableServiceNames();
    return names.isValid() && names.value().contains(kService);
}

void Client::speakFor(int socketFd)
{
    d->speaker = QDBusUnixFileDescriptor(socketFd);
}

// ---- plumbing ------------------------------------------------------------------------------------------------------
void Client::call(const QString &method, const QVariantList &args, bool mayPrompt, Reply reply)
{
    if (d->speaker.isValid()) {
        // Just before the call itself, on the same connection, so it arrives
        // first (and again after a restart of the keyring, which forgets it).
        // A refusal makes the call that follows "an unknown program"'s.
        QDBusMessage speak = QDBusMessage::createMethodCall(kService, kPath, kInterface, QStringLiteral("SpeakFor"));
        speak.setArguments({QVariant::fromValue(d->speaker)});
        d->bus.asyncCall(speak, kTimeout);
    }
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    m.setArguments(args);
    auto *watcher = new QDBusPendingCallWatcher(d->bus.asyncCall(m, mayPrompt ? kPromptTimeout : kTimeout), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this, [watcher, reply] {
        watcher->deleteLater();
        const QDBusMessage r = watcher->reply();
        if (r.type() == QDBusMessage::ErrorMessage) reply(r, {r.errorName(), r.errorMessage()});
        else reply(r, {});
    });
}

void Client::withSession(std::function<void(Error)> then)
{
    if (d->session.isReady()) {
        then({});
        return;
    }
    d->waiting.append(std::move(then));
    if (d->opening) return;
    d->opening = true;
    const QByteArray mine = d->session.start();
    call("OpenSession", {mine}, false, [this, mine](const QDBusMessage &r, Error e) {
        d->opening = false;
        if (e.ok() && r.arguments().size() == 2) {
            const QString path = qdbus_cast<QDBusObjectPath>(r.arguments().at(0)).path();
            const QByteArray theirs = r.arguments().at(1).toByteArray();
            if (d->session.finish(theirs, mine, theirs)) d->session.path = path;
            else e = {"org.zirah.Keyring.Error.NoSession", tr("The session couldn’t be set up")};
        }
        const auto waiting = std::move(d->waiting);
        d->waiting.clear();
        for (const auto &w : waiting) w(e);
    });
}

void Client::callWithSession(const QString &method, std::function<QVariantList(const QString &)> args, bool mayPrompt, Reply reply,
                             bool retried)
{
    withSession([this, method, args, mayPrompt, reply, retried](Error e) {
        if (!e.ok()) {
            reply(QDBusMessage(), e);
            return;
        }
        call(method, args(d->session.path), mayPrompt, [this, method, args, mayPrompt, reply, retried](const QDBusMessage &r, Error e) {
            // The daemon restarted (it forgets sessions): open a new one, once.
            if (e.name == "org.zirah.Keyring.Error.NoSession" && !retried) {
                d->session.reset();
                callWithSession(method, args, mayPrompt, reply, true);
                return;
            }
            reply(r, e);
        });
    });
}

QByteArray Client::sealed(const QJsonObject &plain, const QString &method) const { return d->session.seal(plain, "c2s", method); }

bool Client::openSealed(const QByteArray &sealedValue, const QString &method, QJsonObject *out) const
{
    return d->session.open(sealedValue, "s2c", method, out);
}

static QVariant first(const QDBusMessage &r) { return r.arguments().isEmpty() ? QVariant() : r.arguments().constFirst(); }

// ---- state ----------------------------------------------------------------------------------------------------------
void Client::status(Callback<Status> done)
{
    call("GetStatus", {}, false, [done](const QDBusMessage &r, Error e) {
        const QVariantMap m = map(first(r));
        Status s;
        s.exists = m.value("exists").toBool();
        s.unlocked = m.value("unlocked").toBool();
        s.passwordsUnlocked = m.value("passwordsUnlocked").toBool();
        s.needsOldPassword = m.value("needsOldPassword").toBool();
        s.canPrompt = m.value("canPrompt").toBool();
        s.graceSeconds = m.value("graceSeconds").toInt();
        done(s, e);
    });
}

void Client::counts(Callback<Counts> done)
{
    call("Counts", {}, false, [done](const QDBusMessage &r, Error e) {
        const QVariantMap m = map(first(r));
        Counts c;
        c.all = m.value("all").toInt();
        c.logins = m.value("logins").toInt();
        c.codes = m.value("codes").toInt();
        c.notes = m.value("notes").toInt();
        c.security = m.value("security").toInt();
        c.deleted = m.value("deleted").toInt();
        c.passkeys = m.value("passkeys").toInt();
        done(c, e);
    });
}

void Client::unlock(const QString &purpose, const QString &itemId, Callback<bool> done)
{
    call("Unlock", {purpose, itemId}, true, [done](const QDBusMessage &r, Error e) { done(e.ok() && first(r).toBool(), e); });
}

void Client::lock() { call("Lock", {}, false, [](const QDBusMessage &, Error) {}); }
void Client::lockAll() { call("LockAll", {}, false, [](const QDBusMessage &, Error) {}); }

// ---- items ---------------------------------------------------------------------------------------------------------------
void Client::list(Group group, const QString &search, Callback<QList<Entry>> done)
{
    call("List", {groupName(group), search}, false, [done](const QDBusMessage &r, Error e) {
        QList<Entry> out;
        for (const QVariantMap &m : mapList(first(r))) out.append(Entry::fromMap(m));
        done(out, e);
    });
}

void Client::get(const QString &id, Callback<Entry> done)
{
    call("Get", {id}, false, [done](const QDBusMessage &r, Error e) { done(Entry::fromMap(map(first(r))), e); });
}

void Client::secrets(const QString &id, const QString &purpose, Callback<Secrets> done)
{
    callWithSession(
        "GetSecrets", [id, purpose](const QString &s) { return QVariantList{QVariant::fromValue(QDBusObjectPath(s)), id, purpose}; },
        true, [this, done](const QDBusMessage &r, Error e) {
            Secrets s;
            QJsonObject o;
            if (e.ok() && !openSealed(first(r).toByteArray(), "GetSecrets", &o))
                e = {"org.zirah.Keyring.Error.Failed", tr("The reply couldn’t be opened")};
            s.password = o.value("password").toString();
            s.notes = o.value("notes").toString();
            s.otpauth = o.value("otpauth").toString();
            wipeJson(o);
            done(s, e);
        });
}

void Client::code(const QString &id, Callback<Code> done)
{
    callWithSession(
        "GetCode", [id](const QString &s) { return QVariantList{QVariant::fromValue(QDBusObjectPath(s)), id}; }, true,
        [this, done](const QDBusMessage &r, Error e) {
            Code c;
            QJsonObject o;
            if (e.ok() && !openSealed(first(r).toByteArray(), "GetCode", &o))
                e = {"org.zirah.Keyring.Error.Failed", tr("The reply couldn’t be opened")};
            c.code = o.value("code").toString();
            c.secondsLeft = o.value("secondsLeft").toInt();
            c.period = o.value("period").toInt(30);
            c.digits = o.value("digits").toInt(6);
            wipeJson(o);
            done(c, e);
        });
}

void Client::create(const QVariantMap &fields, SecretChanges secrets, Callback<QString> done)
{
    auto plain = std::make_shared<QJsonObject>(toJson(secrets));
    callWithSession(
        "Create",
        [this, fields, plain](const QString &s) {
            return QVariantList{QVariant::fromValue(QDBusObjectPath(s)), fields, sealed(*plain, "Create")};
        },
        true, [done, plain](const QDBusMessage &r, Error e) {
            wipeJson(*plain);
            done(first(r).toString(), e);
        });
}

void Client::update(const QString &id, const QVariantMap &fields, SecretChanges secrets, Done done)
{
    auto plain = std::make_shared<QJsonObject>(toJson(secrets));
    callWithSession(
        "Update",
        [this, id, fields, plain](const QString &s) {
            return QVariantList{QVariant::fromValue(QDBusObjectPath(s)), id, fields, plain->isEmpty() ? QByteArray() : sealed(*plain, "Update")};
        },
        true, [done, plain](const QDBusMessage &, Error e) {
            wipeJson(*plain);
            done(e);
        });
}

void Client::remove(const QString &id, Done done) { call("Delete", {id}, true, [done](const QDBusMessage &, Error e) { done(e); }); }
void Client::restore(const QString &id, Done done) { call("Restore", {id}, true, [done](const QDBusMessage &, Error e) { done(e); }); }
void Client::purge(const QString &id, Done done) { call("Purge", {id}, true, [done](const QDBusMessage &, Error e) { done(e); }); }
void Client::markUsed(const QString &id) { call("MarkUsed", {id}, false, [](const QDBusMessage &, Error) {}); }

// ---- the browser ------------------------------------------------------------------------------------------------------------
void Client::loginsFor(const QString &site, Callback<QList<Login>> done)
{
    call("LoginsFor", {site}, false, [done](const QDBusMessage &r, Error e) {
        QList<Login> out;
        for (const QVariantMap &m : mapList(first(r)))
            out.append({m.value("id").toString(), m.value("title").toString(), m.value("username").toString(), m.value("site").toString(),
                        m.value("match").toString(), fromUnix(m.value("lastUsed").toLongLong())});
        done(out, e);
    });
}

void Client::checkSave(const QString &site, const QString &username, QString password, Callback<SaveCheck> done)
{
    auto plain = std::make_shared<QJsonObject>(QJsonObject{{"password", password}});
    wipeString(password);
    callWithSession(
        "CheckSave",
        [this, site, username, plain](const QString &s) {
            return QVariantList{QVariant::fromValue(QDBusObjectPath(s)), site, username, sealed(*plain, "CheckSave")};
        },
        false, [done, plain](const QDBusMessage &r, Error e) {
            wipeJson(*plain);
            const QVariantMap m = map(first(r));
            done({m.value("state").toString(), m.value("id").toString()}, e);
        });
}

void Client::saveLogin(const QString &site, const QString &username, QString password, const QString &title, Callback<SaveResult> done)
{
    auto plain = std::make_shared<QJsonObject>(QJsonObject{{"password", password}});
    wipeString(password);
    callWithSession(
        "SaveLogin",
        [this, site, username, title, plain](const QString &s) {
            return QVariantList{QVariant::fromValue(QDBusObjectPath(s)), site, username, title, sealed(*plain, "SaveLogin")};
        },
        true, [done, plain](const QDBusMessage &r, Error e) {
            wipeJson(*plain);
            const QVariantMap m = map(first(r));
            done({m.value("result").toString(), m.value("id").toString()}, e);
        });
}

void Client::neverSave(const QString &site, Done done) { call("NeverSave", {site}, false, [done](const QDBusMessage &, Error e) { done(e); }); }
void Client::allowSave(const QString &site, Done done) { call("AllowSave", {site}, false, [done](const QDBusMessage &, Error e) { done(e); }); }
void Client::neverSaveList(Callback<QStringList> done)
{
    call("NeverSaveList", {}, false, [done](const QDBusMessage &r, Error e) { done(first(r).toStringList(), e); });
}

// ---- tools ---------------------------------------------------------------------------------------------------------------------
void Client::generate(const GeneratorOptions &o, Callback<QString> done)
{
    const QVariantMap options{{"style", o.strong ? "strong" : "custom"}, {"length", o.length}, {"lower", o.lower}, {"upper", o.upper},
                              {"digits", o.digits}, {"symbols", o.symbols}, {"exclude", o.exclude}};
    callWithSession(
        "GeneratePassword", [options](const QString &s) { return QVariantList{QVariant::fromValue(QDBusObjectPath(s)), options}; }, false,
        [this, done](const QDBusMessage &r, Error e) {
            QJsonObject o;
            if (e.ok() && !openSealed(first(r).toByteArray(), "GeneratePassword", &o))
                e = {"org.zirah.Keyring.Error.Failed", tr("The reply couldn’t be opened")};
            const QString password = o.value("password").toString();
            wipeJson(o);
            done(password, e);
        });
}

void Client::audit(Callback<QList<AuditResult>> done)
{
    call("Audit", {}, false, [done](const QDBusMessage &r, Error e) {
        QList<AuditResult> out;
        for (const QVariantMap &m : mapList(first(r)))
            out.append({m.value("id").toString(), m.value("strength").toInt(), m.value("weak").toBool(), m.value("reused").toBool(),
                        m.value("reusedWith").toStringList()});
        done(out, e);
    });
}

void Client::exportTo(const QString &path, Callback<int> done) { exportTo(path, QString(), std::move(done)); }

void Client::exportTo(const QString &path, QString passphrase, Callback<int> done)
{
    // The file is ours to open; the daemon only writes through the descriptor.
    const int fd = ::open(QFile::encodeName(path).constData(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) {
        wipeString(passphrase);
        done(0, {"org.zirah.Keyring.Error.Failed", tr("Can’t write %1").arg(path)});
        return;
    }
    QDBusUnixFileDescriptor file(fd);
    ::close(fd);
    auto plain = std::make_shared<QJsonObject>();
    if (!passphrase.isEmpty()) plain->insert("passphrase", passphrase);
    wipeString(passphrase);
    callWithSession(
        "Export",
        [this, file, plain](const QString &s) {
            return QVariantList{QVariant::fromValue(QDBusObjectPath(s)), QVariant::fromValue(file),
                                plain->isEmpty() ? QByteArray() : sealed(*plain, "Export")};
        },
        true, [done, plain, path](const QDBusMessage &r, Error e) {
            wipeJson(*plain);
            if (!e.ok()) QFile::remove(path);   // nothing half-written left behind
            done(map(first(r)).value("items").toInt(), e);
        });
}

void Client::importFrom(const QString &path, Callback<ImportResult> done) { importFrom(path, QString(), std::move(done)); }

void Client::importFrom(const QString &path, QString passphrase, Callback<ImportResult> done)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        wipeString(passphrase);
        done({}, {"org.zirah.Keyring.Error.Failed", tr("Can’t read %1").arg(path)});
        return;
    }
    QDBusUnixFileDescriptor file(fd);
    ::close(fd);
    auto plain = std::make_shared<QJsonObject>();
    if (!passphrase.isEmpty()) plain->insert("passphrase", passphrase);
    wipeString(passphrase);
    callWithSession(
        "Import",
        [this, file, plain](const QString &s) {
            return QVariantList{QVariant::fromValue(QDBusObjectPath(s)), QVariant::fromValue(file),
                                plain->isEmpty() ? QByteArray() : sealed(*plain, "Import")};
        },
        true, [done, plain](const QDBusMessage &r, Error e) {
            wipeJson(*plain);
            const QVariantMap m = map(first(r));
            ImportResult res;
            res.added = m.value("added").toInt();
            res.skipped = m.value("skipped").toInt();
            done(res, e);
        });
}

void Client::travelOut(const QString &path, QString passphrase, const QStringList &come, const QList<QMap<QString, QString>> &apps, Callback<TravelCounts> done)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        wipeString(passphrase);
        done({}, {"org.zirah.Keyring.Error.Failed", tr("Can’t write %1").arg(path)});
        return;
    }
    QDBusUnixFileDescriptor file(fd);
    ::close(fd);
    QJsonArray list;
    for (const QMap<QString, QString> &m : apps) {
        QJsonObject o;
        for (auto it = m.cbegin(); it != m.cend(); ++it) o.insert(it.key(), it.value());
        list.append(o);
    }
    auto plain = std::make_shared<QJsonObject>(QJsonObject{{"passphrase", passphrase}, {"come", QJsonArray::fromStringList(come)}, {"apps", list}});
    wipeString(passphrase);
    callWithSession(
        "TravelOut",
        [this, file, plain](const QString &s) {
            return QVariantList{QVariant::fromValue(QDBusObjectPath(s)), QVariant::fromValue(file), sealed(*plain, "TravelOut")};
        },
        true, [done, plain, path](const QDBusMessage &r, Error e) {
            wipeJson(*plain);
            if (!e.ok()) QFile::remove(path);
            const QVariantMap m = map(first(r));
            done({m.value("home").toInt(), m.value("here").toInt()}, e);
        });
}

void Client::travelForget(Callback<int> done)
{
    call("TravelForget", {}, false, [done](const QDBusMessage &r, Error e) { done(map(first(r)).value("removed").toInt(), e); });
}

void Client::travelBack(const QString &path, QString passphrase, Callback<ImportResult> done)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        wipeString(passphrase);
        done({}, {"org.zirah.Keyring.Error.Failed", tr("Can’t read %1").arg(path)});
        return;
    }
    QDBusUnixFileDescriptor file(fd);
    ::close(fd);
    auto plain = std::make_shared<QJsonObject>(QJsonObject{{"passphrase", passphrase}});
    wipeString(passphrase);
    callWithSession(
        "TravelBack",
        [this, file, plain](const QString &s) {
            return QVariantList{QVariant::fromValue(QDBusObjectPath(s)), QVariant::fromValue(file), sealed(*plain, "TravelBack")};
        },
        true, [done, plain](const QDBusMessage &r, Error e) {
            wipeJson(*plain);
            const QVariantMap m = map(first(r));
            ImportResult res;
            res.added = m.value("added").toInt();
            res.skipped = m.value("skipped").toInt();
            done(res, e);
        });
}

void Client::importCsv(const QString &path, Callback<ImportResult> done)
{
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        done({}, {"org.zirah.Keyring.Error.Failed", tr("Can’t read %1").arg(path)});
        return;
    }
    QDBusUnixFileDescriptor file(fd);
    ::close(fd);
    call("ImportCsv", {QVariant::fromValue(file)}, true, [done](const QDBusMessage &r, Error e) {
        const QVariantMap m = map(first(r));
        ImportResult res;
        res.added = m.value("added").toInt();
        res.skipped = m.value("skipped").toInt();
        res.rejected = m.value("rejected").toInt();
        res.layout = m.value("layout").toString();
        done(res, e);
    });
}

// ---- passkeys ---------------------------------------------------------------------------------------------------------------
void Client::passkeysFor(const QString &origin, const QString &rpId, Callback<QList<PasskeyListing>> done)
{
    call("PasskeysFor", {origin, rpId}, false, [done](const QDBusMessage &r, Error e) {
        QList<PasskeyListing> out;
        for (const QVariantMap &m : mapList(first(r)))
            out.append({m.value("id").toString(), m.value("title").toString(), m.value("username").toString(),
                        m.value("displayName").toString(), fromUnix(m.value("lastUsed").toLongLong())});
        done(out, e);
    });
}

void Client::passkeyCreate(const QJsonObject &request, Callback<QJsonObject> done)
{
    callWithSession(
        "PasskeyCreate",
        [this, request](const QString &s) { return QVariantList{QVariant::fromValue(QDBusObjectPath(s)), sealed(request, "PasskeyCreate")}; },
        true, [this, done](const QDBusMessage &r, Error e) {
            QJsonObject o;
            if (e.ok() && !openSealed(first(r).toByteArray(), "PasskeyCreate", &o))
                e = {"org.zirah.Keyring.Error.Failed", tr("The reply couldn’t be opened")};
            done(o, e);
        });
}

void Client::passkeyGet(const QJsonObject &request, Callback<QJsonObject> done)
{
    callWithSession(
        "PasskeyGet",
        [this, request](const QString &s) { return QVariantList{QVariant::fromValue(QDBusObjectPath(s)), sealed(request, "PasskeyGet")}; },
        true, [this, done](const QDBusMessage &r, Error e) {
            QJsonObject o;
            if (e.ok() && !openSealed(first(r).toByteArray(), "PasskeyGet", &o))
                e = {"org.zirah.Keyring.Error.Failed", tr("The reply couldn’t be opened")};
            done(o, e);
        });
}

void Client::passkeyCancel(const QString &token)
{
    call("PasskeyCancel", {token}, false, [](const QDBusMessage &, Error) {});
}
}
