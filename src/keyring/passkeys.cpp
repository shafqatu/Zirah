#include "passkeys.h"

#include "crypto.h"
#include "passkey.h"

#include <QDate>
#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QLocale>
#include <QRegularExpression>

#include <algorithm>
#include <memory>

namespace keyring
{
namespace
{
QString str(const QJsonObject &o, const char *key) { return o.value(QLatin1String(key)).toString(); }

bool plainText(const QString &s, int max)
{
    if (s.size() > max) return false;
    for (QChar c : s)
        if (c.unicode() < 0x20 || c.unicode() == 0x7F) return false;
    return true;
}

/** A list of credential ids (base64url), each at most 1023 bytes, at most 256 of them. */
bool idList(const QJsonValue &v, QList<QByteArray> *out)
{
    if (v.isUndefined() || v.isNull()) return true;
    if (!v.isArray() || v.toArray().size() > 256) return false;
    for (const QJsonValue &x : v.toArray()) {
        bool ok = false;
        const QByteArray id = passkey::fromB64url(x.toString(), &ok);
        if (!x.isString() || !ok || id.isEmpty() || id.size() > 1023) return false;
        out->append(id);
    }
    return true;
}

SecureBytes takeField(QJsonObject &answer, const char *name)
{
    QString s = answer.value(QLatin1String(name)).toString();
    answer.remove(QLatin1String(name));
    return SecureBytes::fromUtf8(s);
}

// Site tiles as in Passwords and the add-on: a letter on a colour from the name.
QString tileColor(const QString &name)
{
    static const char *const palette[] = {"#2563EB", "#7C3AED", "#0F766E", "#DB2777", "#B45309", "#475569", "#0891B2", "#65A30D"};
    uint h = 0;
    for (QChar ch : name) h = (h * 31 + ch.unicode()) & 0xffff;
    return QString::fromLatin1(palette[h % 8]);
}

QString letterOf(const QString &title)
{
    for (QChar c : title)
        if (c.isLetterOrNumber()) return QString(c).toUpper();
    return QStringLiteral("·");
}

QString usedText(qint64 lastUsed)
{
    if (lastUsed <= 0) return QObject::tr("Not used yet");
    const QDate d = QDateTime::fromSecsSinceEpoch(lastUsed).date();
    const qint64 days = d.daysTo(QDate::currentDate());
    if (days <= 0) return QObject::tr("Used today");
    if (days == 1) return QObject::tr("Used yesterday");
    return QObject::tr("Used %1").arg(QLocale().toString(d, QStringLiteral("d MMMM")));
}

QString madeText(qint64 created)
{
    const QDate d = QDateTime::fromSecsSinceEpoch(created).date();
    return QLocale().toString(d, d.year() == QDate::currentDate().year() ? QStringLiteral("d MMMM") : QStringLiteral("d MMMM yyyy"));
}
}

struct Passkeys::Request
{
    QString origin, topOrigin, rpId, rpName, userName, userDisplayName, token, mediation, picked;
    bool crossOrigin = false;
    QByteArray challenge, userId;
    QList<QByteArray> exclude, allow;
};

Passkeys::Passkeys(Broker &broker, QObject *parent) : QObject(parent), m_broker(broker), m_keyring(broker.keyring()) {}

// ---- reading a request ------------------------------------------------------------------------------
bool Passkeys::parse(const QJsonObject &in, bool creating, Request *r, Outcome *bad) const
{
    auto no = [bad](const QString &code, const QString &text) {
        *bad = {code, text, {}};
        return false;
    };
    r->origin = str(in, "origin");
    r->crossOrigin = in.value("crossOrigin").toBool();
    r->topOrigin = r->crossOrigin ? str(in, "topOrigin") : QString();
    QString why;
    if (!passkey::checkSite(r->origin, str(in, "rpId"), &r->rpId, &why)) return no(QStringLiteral("BadSite"), why);
    // A frame may use passkeys only inside a page of its own site.
    if (r->crossOrigin && !passkey::sameSite(r->origin, r->topOrigin))
        return no(QStringLiteral("BadSite"), QStringLiteral("a frame from another site"));
    bool ok = false;
    r->challenge = passkey::fromB64url(str(in, "challenge"), &ok);
    if (!ok || r->challenge.isEmpty() || r->challenge.size() > 1024) return no(QStringLiteral("InvalidArgs"), QStringLiteral("bad challenge"));
    r->token = str(in, "token");
    static const QRegularExpression token(QStringLiteral("^[A-Za-z0-9]{8,64}$"));
    if (!r->token.isEmpty() && !token.match(r->token).hasMatch()) return no(QStringLiteral("InvalidArgs"), QStringLiteral("bad token"));
    if (creating) {
        r->rpName = str(in, "rpName").trimmed();
        r->userName = str(in, "userName").trimmed();
        r->userDisplayName = str(in, "userDisplayName").trimmed();
        if (!plainText(r->rpName, 256) || !plainText(r->userName, 256) || !plainText(r->userDisplayName, 256))
            return no(QStringLiteral("InvalidArgs"), QStringLiteral("bad names"));
        r->userId = passkey::fromB64url(str(in, "userId"), &ok);
        if (!ok || r->userId.isEmpty() || r->userId.size() > 64) return no(QStringLiteral("InvalidArgs"), QStringLiteral("bad user id"));
        const QJsonValue algs = in.value("algs");
        if (!algs.isUndefined()) {
            if (!algs.isArray() || algs.toArray().size() > 32) return no(QStringLiteral("InvalidArgs"), QStringLiteral("bad algorithms"));
            // An empty list means ES256 and RS256 (the spec's default).
            bool es256 = algs.toArray().isEmpty();
            for (const QJsonValue &a : algs.toArray()) es256 = es256 || a.toInt(0) == passkey::kEs256;
            if (!es256) return no(QStringLiteral("NotSupported"), QStringLiteral("the site doesn't take ES256 keys"));
        }
        if (!idList(in.value("exclude"), &r->exclude)) return no(QStringLiteral("InvalidArgs"), QStringLiteral("bad exclude list"));
    } else {
        if (!idList(in.value("allow"), &r->allow)) return no(QStringLiteral("InvalidArgs"), QStringLiteral("bad allow list"));
        r->mediation = str(in, "mediation");
        r->picked = str(in, "picked");
        if (!r->picked.isEmpty()) {
            passkey::fromB64url(r->picked, &ok);
            if (!ok) return no(QStringLiteral("InvalidArgs"), QStringLiteral("bad pick"));
        }
        // Without a pick, a conditional request has nothing to show here (the fill list shows it).
        if (r->mediation == QLatin1String("conditional") && r->picked.isEmpty())
            return no(QStringLiteral("InvalidArgs"), QStringLiteral("a conditional request needs a pick"));
    }
    return true;
}

QList<const Item *> Passkeys::passkeysFor(const QString &rpId) const
{
    QList<const Item *> out;
    const Collection *c = m_keyring.collection(Keyring::kPasswords);
    if (!c || !c->isMetaOpen()) return out;
    for (const Item &it : c->items)
        if (Keyring::isPasskey(it) && it.meta.value("deleted").toInteger() == 0
            && it.meta.value("passkey").toObject().value("rpId").toString() == rpId)
            out.append(&it);
    // The one used last first.
    std::stable_sort(out.begin(), out.end(), [](const Item *a, const Item *b) {
        return a->meta.value("lastUsed").toInteger() > b->meta.value("lastUsed").toInteger();
    });
    return out;
}

QList<QVariantMap> Passkeys::listFor(const QString &origin, const QString &rpId, QString *error)
{
    QString rp;
    if (!passkey::checkSite(origin, rpId, &rp, error)) return {};
    QList<QVariantMap> out;
    for (const Item *it : passkeysFor(rp)) {
        const QJsonObject pk = it->meta.value("passkey").toObject();
        out.append({{"id", pk.value("credentialId").toString()},
                    {"title", it->meta.value("title").toString()},
                    {"username", it->meta.value("username").toString()},
                    {"displayName", pk.value("userDisplayName").toString()},
                    {"lastUsed", it->meta.value("lastUsed").toInteger()}});
    }
    return out;
}

// ---- the sheets (the daemon writes every word; the prompt lays them out) ---------------------------------
QString Passkeys::useBrowserText(const Caller &caller, const QString &action) const
{
    if (caller.speaksFor.isEmpty()) return tr("Use Firefox’s own security key sign-in");
    if (action == QLatin1String("phone")) return tr("Use %1’s own sign-in with a phone").arg(caller.app);
    return tr("Use %1’s own security key sign-in").arg(caller.app);
}

QString Passkeys::detailFor(const Caller &caller) const
{
    // In a box, or not the file it shows
    if (const QString other = CallerResolver::askedByOther(caller); !other.isEmpty()) return other;
    if (caller.exe.isEmpty()) return tr("Asked by a program Zirah couldn’t identify");
    if (caller.speaksFor.startsWith(QLatin1String("flatpak:")))
        return tr("Asked by %1 from the Zirah Store (%2), through the Zirah Passwords extension").arg(caller.app, caller.speaksFor.mid(8));
    if (!caller.storeApp().isEmpty()) return tr("Asked by %1 from the Zirah Store (%2)").arg(caller.app, caller.storeApp());
    if (caller.via == QLatin1String("zirah-passwords-bridge")) return tr("Asked by %1, through the Zirah Passwords add-on").arg(caller.app);
    if (!caller.via.isEmpty()) return tr("Asked by %1, started by %2").arg(caller.exe, caller.app);
    return tr("Asked by %1").arg(caller.exe);
}

QJsonObject Passkeys::saveCard(const Caller &caller, const Request &r, const QString &replaces) const
{
    const QString who = !r.userName.isEmpty() ? r.userName : (!r.userDisplayName.isEmpty() ? r.userDisplayName : tr("your account"));
    const QString siteName = r.rpName.isEmpty() ? r.rpId : r.rpName;
    QJsonObject card{{"kind", "passkeySave"},
                     {"icon", "passkey"},
                     {"app", caller.app},
                     {"title", tr("Save a passkey for %1?").arg(r.rpId)},
                     {"message", tr("%1 wants a passkey for %2.").arg(siteName, who)},
                     {"site", r.rpId},
                     {"letter", letterOf(siteName)},
                     {"tint", tileColor(siteName)},
                     {"siteLabel", tr("keeps a lock")},
                     {"pairLabel", tr("a new key pair")},
                     {"hereLabel", tr("keeps the key, here")},
                     {"lines", QJsonArray{QJsonObject{{"icon", "lock"}, {"text", tr("The site keeps only a lock. The key stays here, in Zirah Passwords.")}},
                                          QJsonObject{{"icon", "globe"}, {"text", tr("No phone and no cloud: nothing is copied anywhere.")}}}},
                     {"fields", QJsonArray{"password"}},
                     {"labels", QJsonObject{{"password", tr("Your login password (%1)").arg(Broker::personName())}}},
                     {"primary", tr("Save passkey")},
                     {"other", tr("Other ways…")},
                     {"detail", detailFor(caller)}};
    if (!replaces.isEmpty()) card.insert("note", replaces);
    return card;
}

QJsonObject Passkeys::accountsCard(const Caller &caller, const Request &r, const QList<const Item *> &items, const QString &selected,
                                   bool needPassword) const
{
    QJsonArray accounts;
    for (const Item *it : items) {
        const QJsonObject pk = it->meta.value("passkey").toObject();
        const QString id = pk.value("credentialId").toString();
        QString user = it->meta.value("username").toString();
        if (user.isEmpty()) user = pk.value("userDisplayName").toString();
        if (user.isEmpty()) user = tr("(no user name)");
        const QString title = it->meta.value("title").toString();
        accounts.append(QJsonObject{{"id", id},
                                    {"user", user},
                                    {"sub", tr("Passkey · %1").arg(usedText(it->meta.value("lastUsed").toInteger()))},
                                    {"letter", letterOf(title)},
                                    {"tint", tileColor(title)},
                                    {"selected", id == selected}});
    }
    QJsonObject card{{"kind", "passkeySignin"},
                     {"icon", "passkey"},
                     {"app", caller.app},
                     {"title", tr("Sign in to %1").arg(r.rpId)},
                     {"message", items.size() > 1 ? tr("With a passkey from Zirah Passwords. Pick the account:")
                                                  : tr("With your passkey from Zirah Passwords.")},
                     {"site", r.rpId},
                     {"accounts", accounts},
                     {"fields", needPassword ? QJsonArray{"password"} : QJsonArray{}},
                     {"labels", QJsonObject{{"password", tr("Your login password (%1)").arg(Broker::personName())}}},
                     {"primary", tr("Sign in")},
                     {"other", tr("Other ways…")},
                     {"detail", detailFor(caller)}};
    if (!needPassword)
        card.insert("graceNote", tr("You typed your login password in the last 5 minutes, so it isn’t asked again yet."));
    return card;
}

QJsonObject Passkeys::otherCard(const Caller &caller, const Request &r, bool creating, bool noPasskey) const
{
    QJsonArray ways;
    // Firefox ESR, or a Chrome-type browser from the Zirah Store (whose own
    // sign-in also does phones: they hand it back the same way as security keys)
    const bool chromeType = !caller.speaksFor.isEmpty();
    QString keyText = creating ? tr("Make the passkey on a security key instead. Firefox asks the key itself.")
                               : tr("Plug it in and touch it. Firefox asks the key itself, as today.");
    if (chromeType)
        keyText = creating ? tr("Make the passkey on a security key instead. %1 asks the key itself.").arg(caller.app)
                           : tr("Plug it in and touch it. %1 asks the key itself, as it does without Zirah.").arg(caller.app);
    ways.append(QJsonObject{{"id", "usekey"},
                            {"title", tr("Security key")},
                            {"text", keyText},
                            {"chip", tr("Works")}, {"tone", "ok"}, {"icon", "usb"}, {"tint", "#0F766E"},
                            {"button", tr("Use a security key")}, {"enabled", true}});
    if (chromeType)
        ways.append(QJsonObject{{"id", "phone"},
                                {"title", tr("Phone or tablet")},
                                {"text", tr("%1 shows a QR code to scan with your phone. Both need Bluetooth on.").arg(caller.app)},
                                {"chip", tr("Needs Bluetooth")}, {"tone", "ok"}, {"icon", "phone"}, {"tint", "#64748B"},
                                {"button", tr("Use a phone")}, {"enabled", true}});
    else
        ways.append(QJsonObject{{"id", "phone"},
                                {"title", tr("Phone or tablet")},
                                {"text", tr("Signing in with a phone’s QR code doesn’t work in Firefox on Linux yet.")},
                                {"chip", tr("Not yet")}, {"tone", "none"}, {"icon", "phone"}, {"tint", "#64748B"},
                                {"button", tr("Not available")}, {"enabled", false}});
    if (!creating)
        ways.append(QJsonObject{{"id", "usepassword"},
                                {"title", tr("Password")},
                                {"text", tr("If the site still has one, Zirah Passwords fills it.")},
                                {"chip", tr("Works")}, {"tone", "ok"}, {"icon", "key"}, {"tint", tileColor(r.rpName.isEmpty() ? r.rpId : r.rpName)},
                                {"button", tr("Use the password")}, {"enabled", true}});
    QString title = creating ? tr("Other ways to make a passkey") : tr("Other ways to sign in");
    if (noPasskey) title = tr("No passkey for %1 on this computer").arg(r.rpId);
    return {{"kind", "passkeyOther"},
            {"icon", "passkey"},
            {"app", caller.app},
            {"title", title},
            {"message", creating ? tr("For %1, when you’d rather keep it somewhere else").arg(r.rpId)
                                 : tr("For %1, when the passkey isn’t on this computer").arg(r.rpId)},
            {"site", r.rpId},
            {"ways", ways},
            {"back", noPasskey ? QString() : tr("Back")},
            {"detail", detailFor(caller)}};
}

// ---- making and using a passkey ---------------------------------------------------------------------------
Passkeys::Outcome Passkeys::makePasskey(const Caller &caller, const Request &r, const QString &replaces)
{
    passkey::KeyPair kp;
    if (!passkey::generate(&kp)) return {QStringLiteral("Failed"), tr("The key pair couldn’t be made: %1").arg(crypto::lastError()), {}};
    const QByteArray credentialId = crypto::randomBytes(16);
    const QJsonObject pk{{"rpId", r.rpId},
                         {"rpName", r.rpName},
                         {"credentialId", passkey::b64url(credentialId)},
                         {"userHandle", passkey::b64url(r.userId)},
                         {"userDisplayName", r.userDisplayName},
                         {"alg", passkey::kEs256},
                         {"publicKey", passkey::b64url(kp.spki)},
                         {"origin", r.origin},
                         {"madeIn", caller.app},
                         {"discoverable", true}};
    const QJsonObject meta{{"title", r.rpName.isEmpty() ? r.rpId : r.rpName},
                           {"sites", QJsonArray{r.rpId}},
                           {"username", r.userName.isEmpty() ? r.userDisplayName : r.userName},
                           {"creator", caller.exe},
                           {"passkey", pk}};
    const QString id = m_keyring.addPasskey(meta, kp.privateKey);
    if (id.isEmpty()) return {QStringLiteral("Failed"), tr("The passkey couldn’t be saved: %1").arg(m_keyring.lastError()), {}};
    // One passkey per account on a site: the new one replaces the old (into Recently deleted).
    if (!replaces.isEmpty()) m_keyring.setDeleted(replaces, true);
    const QByteArray auth = passkey::authenticatorData(r.rpId, passkey::kUserPresent | passkey::kUserVerified | passkey::kAttested, 0,
                                                       passkey::attestedCredential(credentialId, kp.cose));
    const QByteArray client = passkey::clientData(QStringLiteral("webauthn.create"), r.challenge, r.origin, r.crossOrigin, r.topOrigin);
    return {{}, {}, QJsonObject{{"credentialId", passkey::b64url(credentialId)},
                                {"clientDataJSON", passkey::b64url(client)},
                                {"attestationObject", passkey::b64url(passkey::attestationNone(auth))},
                                {"authenticatorData", passkey::b64url(auth)},
                                {"publicKey", passkey::b64url(kp.spki)},
                                {"alg", passkey::kEs256},
                                {"userName", meta.value("username").toString()}}};
}

Passkeys::Outcome Passkeys::signWith(const Request &r, const QString &itemId)
{
    Collection *c = m_keyring.collection(Keyring::kPasswords);
    const Item *it = c ? c->item(itemId) : nullptr;
    if (!it || !Keyring::isPasskey(*it) || it->meta.value("deleted").toInteger() > 0) return {QStringLiteral("NotFound"), tr("No such passkey"), {}};
    const QJsonObject pk = it->meta.value("passkey").toObject();
    if (pk.value("rpId").toString() != r.rpId) return {QStringLiteral("BadSite"), tr("That passkey is for another site"), {}};
    SecureBytes key;
    if (!c->isSecretOpen() || !c->readSecret(*it, Keyring::kPasskey, &key) || key.isEmpty())
        return {QStringLiteral("Failed"), tr("The passkey doesn’t open"), {}};
    // The signature counter is always 0, as Apple's and Google's passkeys have it: a passkey moved with
    // the locked export (and perhaps still used where it came from) is never taken for a clone.
    const QByteArray auth = passkey::authenticatorData(r.rpId, passkey::kUserPresent | passkey::kUserVerified, 0);
    const QByteArray client = passkey::clientData(QStringLiteral("webauthn.get"), r.challenge, r.origin, r.crossOrigin, r.topOrigin);
    const QByteArray signature = passkey::sign(key, auth + crypto::sha256(client));
    key.clear();
    if (signature.isEmpty()) return {QStringLiteral("Failed"), tr("The passkey couldn’t sign: %1").arg(crypto::lastError()), {}};
    m_keyring.passkeyUsed(itemId);
    return {{}, {}, QJsonObject{{"credentialId", pk.value("credentialId").toString()},
                                {"clientDataJSON", passkey::b64url(client)},
                                {"authenticatorData", passkey::b64url(auth)},
                                {"signature", passkey::b64url(signature)},
                                {"userHandle", pk.value("userHandle").toString()},
                                {"userName", it->meta.value("username").toString()}}};
}

// ---- the requests ------------------------------------------------------------------------------------------
void Passkeys::track(const Caller &caller, const QString &token, int promptId)
{
    if (!token.isEmpty()) m_open.insert(token, {caller.busName, promptId});
}

void Passkeys::untrack(const QString &token)
{
    if (!token.isEmpty()) m_open.remove(token);
}

void Passkeys::cancel(const Caller &caller, const QString &token)
{
    const auto it = m_open.constFind(token);
    if (it != m_open.cend()) {
        if (it->first == caller.busName) m_broker.prompter().cancel(it->second);
        return;
    }
    // Asked to cancel before its sheet showed (the keyring was still opening).
    if (m_cancelled.size() > 256) m_cancelled.clear();
    m_cancelled.insert(caller.busName + u'|' + token);
}

void Passkeys::create(const Caller &caller, const QJsonObject &request, Reply reply)
{
    auto r = std::make_shared<Request>();
    Outcome bad;
    if (!parse(request, true, r.get(), &bad)) {
        reply(bad);
        return;
    }
    m_broker.ensureOpen(caller, [this, caller, r, reply](bool open) {
        if (!open) {
            reply({QStringLiteral("Cancelled"), tr("The keyring stayed locked"), {}});
            return;
        }
        if (m_cancelled.remove(caller.busName + u'|' + r->token)) {
            reply({QStringLiteral("Cancelled"), tr("Not saved"), {}});
            return;
        }
        QString replaces, replacesNote;
        bool excluded = false;
        for (const Item *it : passkeysFor(r->rpId)) {
            const QJsonObject pk = it->meta.value("passkey").toObject();
            if (r->exclude.contains(passkey::fromB64url(pk.value("credentialId").toString()))) excluded = true;
            if (pk.value("userHandle").toString() == passkey::b64url(r->userId)) {
                replaces = it->id;
                replacesNote = tr("This replaces the passkey for %1 you saved on %2.")
                                   .arg(it->meta.value("username").toString(), madeText(it->meta.value("created").toInteger()));
            }
        }
        if (excluded) {
            // The site already knows this computer's passkey for the account: say so,
            // and only then tell the site (so a page can't quietly ask which accounts are here).
            const QJsonObject card{{"kind", "passkeyExists"},
                                   {"icon", "passkey"},
                                   {"app", caller.app},
                                   {"title", tr("You already have a passkey for %1").arg(r->rpId)},
                                   {"message", tr("Zirah Passwords keeps one for this account already: sign in with it. To make a new "
                                                  "one, delete the old one in Passwords first.")},
                                   {"choices", QJsonArray{QJsonObject{{"action", "ok"}, {"label", tr("OK")}, {"primary", true}}}},
                                   {"detail", detailFor(caller)}};
            const int id = m_broker.prompter().ask(card, caller.busName, [](QJsonObject &) { return QJsonObject{{"done", true}}; },
                                                   [this, r, reply](bool) {
                                                       untrack(r->token);
                                                       reply({QStringLiteral("Exists"), tr("A passkey for this account is already here"), {}});
                                                   });
            track(caller, r->token, id);
            return;
        }
        const QJsonObject save = saveCard(caller, *r, replacesNote);
        auto outcome = std::make_shared<Outcome>(Outcome{QStringLiteral("Cancelled"), tr("Not saved"), {}});
        auto other = std::make_shared<bool>(false);
        Prompter::Handler handler = [this, caller, r, save, replaces, outcome, other](QJsonObject &a) -> QJsonObject {
            const QString action = a.value("action").toString();
            if (action == "other") {
                *other = true;
                return {{"show", otherCard(caller, *r, true, false)}};
            }
            if (action == "back") {
                *other = false;
                return {{"show", save}};
            }
            if (action == "usekey" || (action == "phone" && !caller.speaksFor.isEmpty())) {
                *outcome = {QStringLiteral("UseBrowser"), useBrowserText(caller, action), {}};
                return {{"done", true}};
            }
            if (action != "submit" || *other) return {{"show", *other ? otherCard(caller, *r, true, false) : save}};
            SecureBytes password = takeField(a, "password");
            if (password.isEmpty()) return {{"error", tr("Type your login password.")}};
            // Saving always asks, even within the five minutes: a new passkey is a new way in.
            const QJsonObject error = m_broker.acceptPassword(caller, std::move(password));
            if (!error.isEmpty()) return error;
            *outcome = makePasskey(caller, *r, replaces);
            if (!outcome->error.isEmpty()) return {{"error", outcome->message}};
            return {{"done", true}};
        };
        const int id = m_broker.prompter().ask(save, caller.busName, handler, [this, r, outcome, reply](bool) {
            untrack(r->token);
            reply(*outcome);
        });
        track(caller, r->token, id);
    });
}

void Passkeys::get(const Caller &caller, const QJsonObject &request, Reply reply)
{
    auto r = std::make_shared<Request>();
    Outcome bad;
    if (!parse(request, false, r.get(), &bad)) {
        reply(bad);
        return;
    }
    m_broker.ensureOpen(caller, [this, caller, r, reply](bool open) {
        if (!open) {
            reply({QStringLiteral("Cancelled"), tr("The keyring stayed locked"), {}});
            return;
        }
        if (m_cancelled.remove(caller.busName + u'|' + r->token)) {
            reply({QStringLiteral("Cancelled"), tr("Not signed in"), {}});
            return;
        }
        // Which of ours the site will take.
        QList<const Item *> items;
        for (const Item *it : passkeysFor(r->rpId)) {
            const QByteArray id = passkey::fromB64url(it->meta.value("passkey").toObject().value("credentialId").toString());
            if (r->allow.isEmpty() || r->allow.contains(id)) items.append(it);
        }
        auto itemOf = [this, r](const QString &credentialId) -> QString {
            for (const Item *it : passkeysFor(r->rpId))
                if (it->meta.value("passkey").toObject().value("credentialId").toString() == credentialId) return it->id;
            return {};
        };
        if (!r->picked.isEmpty()) {
            bool listed = false;
            for (const Item *it : items) listed = listed || it->meta.value("passkey").toObject().value("credentialId").toString() == r->picked;
            if (!listed) {
                reply({QStringLiteral("NotFound"), tr("No such passkey for this site"), {}});
                return;
            }
            // Picked in the fill list within the five minutes: that pick was the yes.
            if (m_broker.hasGrace(caller)) {
                reply(signWith(*r, itemOf(r->picked)));
                return;
            }
        }
        // The site named credentials that aren't here (a security key's): Firefox's own code, without a word from us.
        if (items.isEmpty() && !r->allow.isEmpty()) {
            reply({QStringLiteral("NotFound"), tr("None of the site’s passkeys is here"), {}});
            return;
        }
        auto outcome = std::make_shared<Outcome>(Outcome{QStringLiteral("Cancelled"), tr("Not signed in"), {}});
        const bool none = items.isEmpty();
        auto shownWithPassword = std::make_shared<bool>(!m_broker.hasGrace(caller));
        auto other = std::make_shared<bool>(none);
        const QString first = r->picked.isEmpty() && !none ? items.first()->meta.value("passkey").toObject().value("credentialId").toString()
                                                           : r->picked;
        auto signinCard = [this, caller, r, first, shownWithPassword]() {
            QList<const Item *> now;
            for (const Item *it : passkeysFor(r->rpId)) {
                const QByteArray id = passkey::fromB64url(it->meta.value("passkey").toObject().value("credentialId").toString());
                if (r->allow.isEmpty() || r->allow.contains(id)) now.append(it);
            }
            return accountsCard(caller, *r, now, first, *shownWithPassword);
        };
        Prompter::Handler handler = [this, caller, r, outcome, shownWithPassword, other, none, signinCard, itemOf](QJsonObject &a) -> QJsonObject {
            const QString action = a.value("action").toString();
            if (action == "other") {
                *other = true;
                return {{"show", otherCard(caller, *r, false, none)}};
            }
            if (action == "back" && !none) {
                *other = false;
                return {{"show", signinCard()}};
            }
            if (action == "usekey" || action == "usepassword" || (action == "phone" && !caller.speaksFor.isEmpty())) {
                *outcome = action == "usepassword" ? Outcome{QStringLiteral("UsePassword"), tr("Sign in with the site’s password"), {}}
                                                   : Outcome{QStringLiteral("UseBrowser"), useBrowserText(caller, action), {}};
                return {{"done", true}};
            }
            if (action != "submit" || *other) return {{"show", *other ? otherCard(caller, *r, false, none) : signinCard()}};
            const QString itemId = itemOf(a.value("account").toString());
            if (itemId.isEmpty()) return {{"error", tr("Pick an account.")}};
            if (!m_broker.hasGrace(caller)) {
                if (!*shownWithPassword) {
                    // The five minutes ran out while the sheet was up.
                    *shownWithPassword = true;
                    QJsonObject card = signinCard();
                    return {{"show", card}};
                }
                SecureBytes password = takeField(a, "password");
                if (password.isEmpty()) return {{"error", tr("Type your login password.")}};
                const QJsonObject error = m_broker.acceptPassword(caller, std::move(password));
                if (!error.isEmpty()) return error;
            }
            *outcome = signWith(*r, itemId);
            if (!outcome->error.isEmpty()) return {{"error", outcome->message}};
            return {{"done", true}};
        };
        const QJsonObject card = none ? otherCard(caller, *r, false, true) : signinCard();
        const int id = m_broker.prompter().ask(card, caller.busName, handler, [this, r, outcome, reply](bool) {
            untrack(r->token);
            reply(*outcome);
        });
        track(caller, r->token, id);
    });
}
}
