#include "bridge.h"
#include "imageversion.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrl>

#include <openssl/crypto.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

#ifndef FERRIX_PASSWORDS_APP
#define FERRIX_PASSWORDS_APP "/usr/bin/ferrix-passwords"
#endif
// The version the add-on is told: read from os-release, not compiled in
// (imageversion.h); "0" where there is none
static QString versionForAddOn()
{
    const QString v = ferrixImageVersion();
    return v.isEmpty() ? QStringLiteral("0") : v;
}

using namespace ferrix::keyring;

namespace ferrix::passwords
{
namespace
{
// ---- what a request may hold --------------------------------------------------------------------
enum class Kind { Origin, Login, Username, Password, Title, Length, RpId, B64, B64List, Algs, Bool, Mediation, Token, WebSignIn };
struct Field
{
    const char *name;
    Kind kind;
    bool required;
};

const QHash<QString, QList<Field>> &requestTypes()
{
    static const Field origin{"origin", Kind::Origin, true};
    static const Field login{"login", Kind::Login, true};
    static const Field username{"username", Kind::Username, true};
    static const Field password{"password", Kind::Password, true};
    static const QHash<QString, QList<Field>> types{
        {"hello", {}},
        {"theme", {}},
        {"logins", {origin}},
        {"fill", {origin, login}},
        {"markUsed", {origin, login}},
        {"checkSave", {origin, username, password}},
        {"save", {origin, username, password, {"title", Kind::Title, false}}},
        {"update", {origin, username, password}},
        {"neverSave", {origin}},
        {"generate", {{"maxLength", Kind::Length, false}}},
        {"unlock", {}},
        {"openPasswords", {}},
        // Passkeys: binary values are base64url; the keyring checks the site again and builds what is signed.
        {"passkeys", {origin, {"rpId", Kind::RpId, false}}},
        {"passkeyCreate", {origin, {"crossOrigin", Kind::Bool, false}, {"topOrigin", Kind::Origin, false}, {"rpId", Kind::RpId, false},
                           {"rpName", Kind::Title, false}, {"userId", Kind::B64, true}, {"userName", Kind::Title, false},
                           {"userDisplayName", Kind::Title, false}, {"challenge", Kind::B64, true}, {"algs", Kind::Algs, false},
                           {"exclude", Kind::B64List, false}, {"token", Kind::Token, false}}},
        {"passkeyGet", {origin, {"crossOrigin", Kind::Bool, false}, {"topOrigin", Kind::Origin, false}, {"rpId", Kind::RpId, false},
                        {"challenge", Kind::B64, true}, {"allow", Kind::B64List, false}, {"mediation", Kind::Mediation, false},
                        {"picked", Kind::B64, false}, {"token", Kind::Token, false}}},
        {"passkeyCancel", {{"token", Kind::Token, true}}},
        // Signing in to a VPN on its own web page (src/securityd/vpn.cpp): by the sign-in's
        // token, what to look for on which site, and what was found there
        {"vpnWatch", {{"token", Kind::Token, true}}},
        {"vpnResult", {{"token", Kind::Token, true}, {"result", Kind::WebSignIn, true}}},
        // A Firefox opened just this once (src/once): whether the page in front has a password field
        {"page", {origin, {"password", Kind::Bool, true}}},
    };
    return types;
}

bool hasControl(const QString &s, bool allowAll)
{
    for (QChar c : s) {
        if (c.unicode() == 0) return true;
        if (!allowAll && (c.unicode() < 0x20 || c.unicode() == 0x7F)) return true;
    }
    return false;
}

/** An http(s) origin as the browser writes it ("https://host[:port]"), nothing else. */
bool validOrigin(const QString &s)
{
    static const QRegularExpression shape(QStringLiteral("^https?://[^/?#@\\s\\\\]+$"));
    if (s.size() > 2048 || !shape.match(s).hasMatch()) return false;
    const QUrl url(s, QUrl::StrictMode);
    return url.isValid() && !url.host().isEmpty() && url.userInfo().isEmpty() && (url.path().isEmpty() || url.path() == "/")
           && !url.hasQuery() && !url.hasFragment();
}

bool validField(const Field &f, const QJsonValue &v)
{
    static const QRegularExpression loginId(QStringLiteral("^[A-Za-z0-9_]{1,128}$"));
    switch (f.kind) {
    case Kind::Origin: return v.isString() && validOrigin(v.toString());
    case Kind::Login: return v.isString() && loginId.match(v.toString()).hasMatch();
    case Kind::Username: return v.isString() && v.toString().size() <= 512 && !hasControl(v.toString(), false);
    case Kind::Password: return v.isString() && !v.toString().isEmpty() && v.toString().size() <= 1024 && !hasControl(v.toString(), true);
    case Kind::Title: return v.isString() && v.toString().size() <= 256 && !hasControl(v.toString(), false);
    case Kind::Length: {
        if (!v.isDouble()) return false;
        const double d = v.toDouble();
        return std::floor(d) == d && d >= 4 && d <= 128;
    }
    case Kind::RpId: return v.isString() && v.toString().size() <= 253 && !hasControl(v.toString(), false);
    case Kind::B64: {
        static const QRegularExpression b64(QStringLiteral("^[A-Za-z0-9_-]{1,2048}$"));
        return v.isString() && b64.match(v.toString()).hasMatch();
    }
    case Kind::B64List: {
        static const QRegularExpression b64(QStringLiteral("^[A-Za-z0-9_-]{1,1400}$"));
        if (!v.isArray() || v.toArray().size() > 64) return false;
        for (const QJsonValue &x : v.toArray())
            if (!x.isString() || !b64.match(x.toString()).hasMatch()) return false;
        return true;
    }
    case Kind::Algs: {
        if (!v.isArray() || v.toArray().size() > 32) return false;
        for (const QJsonValue &x : v.toArray()) {
            const double d = x.toDouble(0.5);
            if (!x.isDouble() || std::floor(d) != d || d < -65536 || d > 65536) return false;
        }
        return true;
    }
    case Kind::Bool: return v.isBool();
    case Kind::Mediation: return v.isString() && QStringList{"modal", "conditional"}.contains(v.toString());
    case Kind::Token: {
        static const QRegularExpression token(QStringLiteral("^[A-Za-z0-9]{8,64}$"));
        return v.isString() && token.match(v.toString()).hasMatch();
    }
    case Kind::WebSignIn: {
        // {url, cookies: {name: value}, headers: {name: value}, page, loaded, old: [name]}
        if (!v.isObject()) return false;
        const QJsonObject o = v.toObject();
        for (auto it = o.begin(); it != o.end(); ++it) {
            if (it.key() == "url" || it.key() == "page") {
                if (!it->isString() || it->toString().size() > 32768) return false;
            } else if (it.key() == "cookies" || it.key() == "headers") {
                if (!it->isObject() || it->toObject().size() > 32) return false;
                const QJsonObject values = it->toObject();
                for (auto x = values.begin(); x != values.end(); ++x)
                    if (x.key().size() > 256 || !x->isString() || x->toString().size() > 16384 || hasControl(x->toString(), false)) return false;
            } else if (it.key() == "loaded") {
                if (!it->isBool()) return false;
            } else if (it.key() == "old") {
                if (!it->isArray() || it->toArray().size() > 32) return false;
                const QJsonArray names = it->toArray();
                for (const QJsonValue &n : names) if (!n.isString() || n.toString().size() > 256) return false;
            } else return false;
        }
        return true;
    }
    }
    return false;
}

/** A request id: a whole number from 1 to 2^53 − 1 (what JavaScript counts exactly). */
qint64 requestId(const QJsonValue &v)
{
    if (!v.isDouble()) return 0;
    const double d = v.toDouble();
    if (std::floor(d) != d || d < 1 || d > 9007199254740991.0) return 0;
    return qint64(d);
}

QString codeOf(const Error &e)
{
    if (e.locked()) return QStringLiteral("locked");
    if (e.cancelled()) return QStringLiteral("cancelled");
    if (e.name.endsWith(".NotFound")) return QStringLiteral("notFound");
    if (e.name.endsWith(".InvalidArgs")) return QStringLiteral("invalid");
    // Passkeys: why the keyring didn't sign, so the add-on can hand the request back to Firefox
    if (e.name.endsWith(".BadSite")) return QStringLiteral("badSite");
    if (e.name.endsWith(".NotSupported")) return QStringLiteral("notSupported");
    if (e.name.endsWith(".Exists")) return QStringLiteral("exists");
    if (e.name.endsWith(".UseBrowser")) return QStringLiteral("useBrowser");
    if (e.name.endsWith(".UsePassword")) return QStringLiteral("usePassword");
    // No keyring on the bus, or it didn't answer.
    if (e.name.startsWith("org.freedesktop.DBus.Error.")) return QStringLiteral("unavailable");
    return QStringLiteral("failed");
}

void appendJsonString(QByteArray &out, const QString &s)
{
    QByteArray utf8 = s.toUtf8();
    out.append('"');
    for (const char c : std::as_const(utf8)) {
        const auto b = static_cast<unsigned char>(c);
        if (b == '"') out.append("\\\"");
        else if (b == '\\') out.append("\\\\");
        else if (b < 0x20) {
            char esc[8];
            std::snprintf(esc, sizeof esc, "\\u%04x", unsigned(b));
            out.append(esc);
        } else out.append(c);
    }
    out.append('"');
    if (!utf8.isEmpty()) OPENSSL_cleanse(utf8.data(), size_t(utf8.size()));
}
}

void Bridge::wipeShared(QString &s)
{
    // The keyring client hands secrets over by value, so our copy shares its
    // buffer with the client's, which is destroyed (not read) after the
    // callback. QString::data() would detach and wipe a fresh copy, leaving
    // the shared one behind: write through constData() instead.
    if (!s.isEmpty()) OPENSSL_cleanse(const_cast<QChar *>(s.constData()), size_t(s.size()) * sizeof(QChar));
    s.clear();
}

Bridge::Bridge(Framing &io, Client &keyring, LookWatcher &look, QObject *parent)
    : QObject(parent), m_io(io), m_keyring(keyring), m_look(look), m_once(qEnvironmentVariableIsSet("FERRIX_ONCE"))
{
}

// A Firefox opened just this once, in a locker of its own (src/once/CONTRACT.md):
// the keyring isn't in there, and nothing is filled or saved, which is often
// the warning a person needs. Only the page in front and whether it asks for
// a password are noted, in the locker's own home, for the once-window's chip.
void Bridge::once(qint64 id, const QString &type, const QString &origin, bool password)
{
    if (type == "hello") {
        ok(id, {{"protocol", kProtocol}, {"version", versionForAddOn()}, {"once", true}, {"look", m_look.look().toJson()}});
    } else if (type == "theme") {
        ok(id, {{"look", m_look.look().toJson()}});
    } else if (type == "logins") {
        ok(id, {{"logins", QJsonArray()}});
    } else if (type == "passkeys") {
        ok(id, {{"passkeys", QJsonArray()}});
    } else if (type == "page") {
        QSaveFile f(QDir::homePath() + QStringLiteral("/.ferrix-once-page.json"));
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(QJsonObject{{"host", QUrl(origin).host()}, {"password", password}}).toJson(QJsonDocument::Compact));
            f.commit();
        }
        ok(id);
    } else {
        m_open.remove(id);
        reject(id, QStringLiteral("unavailable"));
    }
}

// ---- answers ----------------------------------------------------------------------------------------------
void Bridge::write(const QJsonObject &message)
{
    QByteArray json = QJsonDocument(message).toJson(QJsonDocument::Compact);
    m_io.send(json);
}

void Bridge::ok(qint64 id, const QJsonObject &result)
{
    m_open.remove(id);
    QJsonObject m = result;
    m.insert("v", kProtocol);
    m.insert("id", id);
    m.insert("ok", true);
    write(m);
}

void Bridge::okWithSecrets(qint64 id, const QList<QPair<const char *, const QString *>> &fields)
{
    m_open.remove(id);
    // Big enough for the worst case (6 bytes per escaped character), so the
    // buffer never grows and leaves a copy behind.
    qsizetype size = 64;
    for (const auto &f : fields) size += qsizetype(std::strlen(f.first)) + 8 + f.second->size() * 6;
    QByteArray out;
    out.reserve(size);
    out.append("{\"v\":").append(QByteArray::number(kProtocol)).append(",\"id\":").append(QByteArray::number(id)).append(",\"ok\":true");
    for (const auto &f : fields) {
        out.append(",\"").append(f.first).append("\":");
        appendJsonString(out, *f.second);
    }
    out.append('}');
    m_io.send(out);
    OPENSSL_cleanse(out.data(), size_t(out.size()));
}

void Bridge::fail(qint64 id, const QString &code)
{
    m_open.remove(id);
    reject(id, code);
}

void Bridge::reject(qint64 id, const QString &code)
{
    write({{"v", kProtocol}, {"id", id}, {"ok", false}, {"error", code}});
}

void Bridge::lookChanged() { write({{"v", kProtocol}, {"event", "theme"}, {"look", m_look.look().toJson()}}); }

void Bridge::oversized(quint32) { reject(0, QStringLiteral("tooLarge")); }

// ---- one prompt at a time -----------------------------------------------------------------------------
// Two fills in a row should show one prompt: the second waits for the first
// answer and then finds the grace it gave.
void Bridge::prompting(Job job)
{
    m_prompts.append(std::move(job));
    runPrompting();
}

void Bridge::runPrompting()
{
    if (m_prompting || m_prompts.isEmpty()) return;
    m_prompting = true;
    const Job job = m_prompts.takeFirst();
    auto once = std::make_shared<bool>(false);
    job([this, once] {
        if (*once) return;
        *once = true;
        m_prompting = false;
        QMetaObject::invokeMethod(this, [this] { runPrompting(); }, Qt::QueuedConnection);
    });
}

// ---- reading a request --------------------------------------------------------------------------------
void Bridge::handle(QByteArray &json)
{
    QJsonParseError error{};
    QJsonDocument doc = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError || !doc.isObject()) {
        reject(0, QStringLiteral("badRequest"));
        return;
    }
    QJsonObject o = doc.object();
    doc = QJsonDocument();
    const qint64 id = requestId(o.value("id"));
    if (id == 0) {
        reject(0, QStringLiteral("badRequest"));
        return;
    }
    const QJsonValue v = o.value("v");
    if (!v.isDouble() || v.toDouble() != kProtocol) {
        reject(id, QStringLiteral("badVersion"));
        return;
    }
    const QJsonValue typeValue = o.value("type");
    if (!typeValue.isString()) {
        reject(id, QStringLiteral("badRequest"));
        return;
    }
    const QString type = typeValue.toString();
    const auto &types = requestTypes();
    const auto spec = types.constFind(type);
    if (spec == types.constEnd()) {
        reject(id, QStringLiteral("unknownType"));
        return;
    }
    // Every key must be expected, and every expected value well-formed.
    bool valid = true;
    for (auto it = o.constBegin(); it != o.constEnd() && valid; ++it) {
        const QString key = it.key();
        if (key == "v" || key == "id" || key == "type") continue;
        const auto f = std::find_if(spec->cbegin(), spec->cend(), [&key](const Field &f) { return key == QLatin1String(f.name); });
        valid = f != spec->cend() && validField(*f, it.value());
    }
    for (const Field &f : *spec)
        if (f.required && !o.contains(QLatin1String(f.name))) valid = false;
    if (!valid) {
        reject(id, QStringLiteral("badRequest"));
        return;
    }
    if (m_open.contains(id)) {
        reject(id, QStringLiteral("badRequest"));   // that id is still being answered
        return;
    }
    if (m_open.size() >= kMaxPending) {
        reject(id, QStringLiteral("busy"));
        return;
    }
    m_open.insert(id);

    const QString origin = o.value("origin").toString();
    const QString login = o.value("login").toString();
    const QString username = o.value("username").toString();
    QString password = o.value("password").toString();
    const QString title = o.value("title").toString();
    const int maxLength = o.value("maxLength").toInt(0);
    if (m_once || type == "page") {
        if (m_once) once(id, type, origin, o.value("password").toBool());
        else ok(id);
        wipeShared(password);
        return;
    }
    if (type.startsWith("passkey")) {
        // Nothing secret in these: the request goes to the keyring as it came (checked above).
        o.remove("v");
        o.remove("id");
        o.remove("type");
        if (type == "passkeys") passkeys(id, origin, o.value("rpId").toString());
        else if (type == "passkeyCreate") passkey(id, o, true);
        else if (type == "passkeyGet") passkey(id, o, false);
        else if (type == "passkeyCancel") {
            m_keyring.passkeyCancel(o.value("token").toString());
            ok(id);
        }
        return;
    }
    if (type == "vpnWatch" || type == "vpnResult") {
        vpn(id, o.value("token").toString(), type == "vpnResult" ? o.value("result").toObject() : QJsonObject());
        return;
    }
    o = QJsonObject();   // drop the parsed copy (with any password) as early as possible

    if (type == "hello") hello(id);
    else if (type == "theme") ok(id, {{"look", m_look.look().toJson()}});
    else if (type == "logins") logins(id, origin);
    else if (type == "fill") fill(id, origin, login);
    else if (type == "markUsed") markUsed(id, origin, login);
    else if (type == "checkSave") checkSave(id, origin, username, std::move(password));
    else if (type == "save") save(id, origin, username, std::move(password), title, false);
    else if (type == "update") save(id, origin, username, std::move(password), title, true);
    else if (type == "neverSave") neverSave(id, origin);
    else if (type == "generate") generate(id, maxLength);
    else if (type == "unlock") unlock(id);
    else if (type == "openPasswords") openPasswords(id);
    wipeShared(password);
}

// ---- the requests -------------------------------------------------------------------------------------
void Bridge::hello(qint64 id)
{
    m_keyring.status([this, id](Status s, Error e) {
        const QJsonObject keyring{{"available", e.ok()}, {"exists", s.exists}, {"unlocked", s.unlocked}, {"canPrompt", s.canPrompt}};
        ok(id, {{"protocol", kProtocol}, {"version", versionForAddOn()}, {"keyring", keyring}, {"look", m_look.look().toJson()}});
    });
}

void Bridge::logins(qint64 id, const QString &origin)
{
    m_keyring.loginsFor(origin, [this, id](QList<Login> list, Error e) {
        if (!e.ok()) {
            fail(id, codeOf(e));
            return;
        }
        QJsonArray out;
        for (const Login &l : std::as_const(list)) {
            if (out.size() >= 100) break;
            out.append(QJsonObject{{"id", l.id},
                                   {"username", l.username.left(512)},
                                   {"title", l.title.left(256)},
                                   {"site", l.site.left(256)},
                                   {"match", l.match},
                                   {"lastUsed", l.lastUsed.isValid() ? l.lastUsed.toSecsSinceEpoch() : qint64(0)}});
        }
        ok(id, {{"logins", out}});
    });
}

void Bridge::withLogin(qint64 id, const QString &origin, const QString &login, std::function<void(const Login &)> then)
{
    // The keyring decides what belongs to the site (one registrable domain),
    // so a login for another site is never filled, whatever the add-on asks.
    m_keyring.loginsFor(origin, [this, id, login, then](QList<Login> list, Error e) {
        if (!e.ok()) {
            fail(id, codeOf(e));
            return;
        }
        for (const Login &l : std::as_const(list))
            if (l.id == login) {
                then(l);
                return;
            }
        fail(id, QStringLiteral("notForSite"));
    });
}

void Bridge::fill(qint64 id, const QString &origin, const QString &login)
{
    withLogin(id, origin, login, [this, id](const Login &l) {
        const QString loginId = l.id, username = l.username;
        prompting([this, id, loginId, username](Done done) {
            // The keyring asks for the login password itself unless Firefox
            // has its five minutes of grace.
            m_keyring.secrets(loginId, QStringLiteral("fill"), [this, id, username, done](Secrets s, Error e) {
                if (!e.ok()) fail(id, codeOf(e));
                else okWithSecrets(id, {{"username", &username}, {"password", &s.password}});
                wipeShared(s.password);
                wipeShared(s.notes);
                wipeShared(s.otpauth);
                done();
            });
        });
    });
}

void Bridge::markUsed(qint64 id, const QString &origin, const QString &login)
{
    withLogin(id, origin, login, [this, id](const Login &l) {
        m_keyring.markUsed(l.id);
        ok(id);
    });
}

void Bridge::checkSave(qint64 id, const QString &origin, const QString &username, QString password)
{
    m_keyring.checkSave(origin, username, std::move(password), [this, id](SaveCheck c, Error e) {
        if (!e.ok()) {
            fail(id, codeOf(e));
            return;
        }
        if (!QStringList{"new", "update", "same", "never"}.contains(c.state)) {
            fail(id, QStringLiteral("failed"));
            return;
        }
        QJsonObject r{{"state", c.state}};
        if ((c.state == "same" || c.state == "update") && !c.id.isEmpty()) r.insert("login", c.id);
        ok(id, r);
    });
}

void Bridge::save(qint64 id, const QString &origin, const QString &username, QString password, const QString &title, bool update)
{
    // Check first, so "save" never replaces a password and "update" never
    // makes a new login: what happens is what the panel said.
    auto pw = std::make_shared<QString>(std::move(password));
    m_keyring.checkSave(origin, username, QString(*pw), [this, id, origin, username, title, update, pw](SaveCheck c, Error e) {
        if (!e.ok()) {
            wipeShared(*pw);
            fail(id, codeOf(e));
            return;
        }
        if (c.state == "same") {
            wipeShared(*pw);
            ok(id, {{"result", "unchanged"}, {"login", c.id}});
            return;
        }
        if (c.state != (update ? QLatin1String("update") : QLatin1String("new"))) {
            wipeShared(*pw);
            fail(id, QStringLiteral("stale"));
            return;
        }
        const Job job = [this, id, origin, username, title, pw](Done done) {
            m_keyring.saveLogin(origin, username, QString(*pw), title, [this, id, pw, done](SaveResult r, Error e) {
                wipeShared(*pw);
                if (!e.ok()) fail(id, codeOf(e));
                else ok(id, {{"result", r.result}, {"login", r.id}});
                done();
            });
        };
        // Replacing a stored password goes through the keyring's prompt.
        if (update) prompting(job);
        else job([] {});
    });
}

void Bridge::neverSave(qint64 id, const QString &origin)
{
    m_keyring.neverSave(origin, [this, id](Error e) {
        if (!e.ok()) fail(id, codeOf(e));
        else ok(id);
    });
}

void Bridge::generate(qint64 id, int maxLength)
{
    // The keyring's strong style is 20 characters; a field that takes fewer
    // gets letters and digits of the length it allows.
    GeneratorOptions o;
    if (maxLength > 0 && maxLength < 20) {
        o.strong = false;
        o.length = maxLength;
        o.symbols = false;
    }
    m_keyring.generate(o, [this, id](QString password, Error e) {
        if (!e.ok() || password.isEmpty()) fail(id, e.ok() ? QStringLiteral("failed") : codeOf(e));
        else okWithSecrets(id, {{"password", &password}});
        wipeShared(password);
    });
}

void Bridge::unlock(qint64 id)
{
    prompting([this, id](Done done) {
        m_keyring.unlock(QStringLiteral("fill"), QString(), [this, id, done](bool allowed, Error e) {
            if (!e.ok()) fail(id, codeOf(e));
            else ok(id, {{"allowed", allowed}});
            done();
        });
    });
}

// ---- passkeys --------------------------------------------------------------------------------------
void Bridge::passkeys(qint64 id, const QString &origin, const QString &rpId)
{
    m_keyring.passkeysFor(origin, rpId, [this, id](QList<PasskeyListing> list, Error e) {
        if (!e.ok()) {
            fail(id, codeOf(e));
            return;
        }
        QJsonArray out;
        for (const PasskeyListing &p : std::as_const(list)) {
            if (out.size() >= 50) break;
            out.append(QJsonObject{{"id", p.id},
                                   {"username", p.username.left(512)},
                                   {"title", p.title.left(256)},
                                   {"displayName", p.displayName.left(256)},
                                   {"lastUsed", p.lastUsed.isValid() ? p.lastUsed.toSecsSinceEpoch() : qint64(0)}});
        }
        ok(id, {{"passkeys", out}});
    });
}

void Bridge::passkey(qint64 id, const QJsonObject &request, bool creating)
{
    // One sheet at a time, as for the password prompts: the keyring asks, the person answers.
    prompting([this, id, request, creating](Done done) {
        auto answer = [this, id, done](QJsonObject result, Error e) {
            if (!e.ok()) fail(id, codeOf(e));
            else ok(id, {{"credential", result}});
            done();
        };
        if (creating) m_keyring.passkeyCreate(request, answer);
        else m_keyring.passkeyGet(request, answer);
    });
}

// Signing in to a VPN in this browser: Ferrix's security service says what the
// add-on may look for, and gets what it found. Nothing of it is kept here.
void Bridge::vpn(qint64 id, const QString &token, const QJsonObject &result)
{
    const bool watch = result.isEmpty();
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.ferrix.Security"), QStringLiteral("/org/ferrix/Security"), QStringLiteral("org.ferrix.Security1"),
                                                    watch ? QStringLiteral("VpnWebWatch") : QStringLiteral("VpnWebResult"));
    m << token;
    if (!watch) m << QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, id, watch](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        if (w->isError()) {
            fail(id, QStringLiteral("unavailable"));
            return;
        }
        const QJsonObject o = watch ? QJsonDocument::fromJson(QDBusPendingReply<QString>(*w).value().toUtf8()).object() : QJsonObject();
        if (watch && o.isEmpty()) fail(id, QStringLiteral("notFound"));
        else ok(id, o);
    });
}

void Bridge::openPasswords(qint64 id)
{
    const QString app = QStringLiteral(FERRIX_PASSWORDS_APP);
    if (!QFileInfo(app).isExecutable()) {
        fail(id, QStringLiteral("unavailable"));
        return;
    }
    // As the shell starts apps: a transient user service, so Passwords isn't
    // Firefox's child and gets the session's environment, not Firefox's. Its
    // output goes nowhere: our stdout belongs to Firefox's messages.
    auto start = [app](const QString &program, const QStringList &args) {
        auto *p = new QProcess;
        p->setProgram(program);
        p->setArguments(args);
        p->setStandardInputFile(QProcess::nullDevice());
        p->setStandardOutputFile(QProcess::nullDevice());
        p->setStandardErrorFile(QProcess::nullDevice());
        return p;
    };
    const QString systemdRun = QStandardPaths::findExecutable("systemd-run");
    if (systemdRun.isEmpty()) {
        QProcess *p = start(app, {});
        p->startDetached();
        delete p;
        ok(id);
        return;
    }
    const QString unit = QStringLiteral("app-ferrix-passwords-%1").arg(QRandomGenerator::global()->bounded(100000, 999999));
    QProcess *p = start(systemdRun, {"--user", "--quiet", "--collect", "--unit=" + unit, "--slice=app.slice", "--", app});
    p->setParent(this);
    connect(p, &QProcess::finished, this, [p, start, app](int code, QProcess::ExitStatus status) {
        if (status != QProcess::NormalExit || code != 0) {
            QProcess *direct = start(app, {});
            direct->startDetached();
            delete direct;
        }
        p->deleteLater();
    });
    p->start();
    ok(id);
}
}
