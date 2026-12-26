#include "broker.h"
#include "testhooks.h"

#include <QDateTime>
#include <QTimer>
#include <QJsonArray>

#include <algorithm>
#include <cstring>
#include <memory>
#include <pwd.h>
#include <unistd.h>

namespace keyring
{
namespace
{
qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

QString askedBy(const Caller &c)
{
    // In a box, or not the file it shows
    if (const QString other = CallerResolver::askedByOther(c); !other.isEmpty()) return other;
    if (c.exe.isEmpty()) return QObject::tr("Asked by a program Zirah couldn’t identify");
    // A Chrome-type browser from the Zirah Store, through Zirah Passwords' extension and bridge
    if (c.speaksFor.startsWith(QLatin1String("flatpak:")))
        return QObject::tr("Asked by %1 from the Zirah Store (%2), through the Zirah Passwords extension").arg(c.app, c.speaksFor.mid(8));
    if (!c.storeApp().isEmpty()) return QObject::tr("Asked by %1 from the Zirah Store (%2)").arg(c.app, c.storeApp());
    if (!c.via.isEmpty()) return QObject::tr("Asked by %1, started by %2").arg(c.exe, c.app);
    return QObject::tr("Asked by %1").arg(c.exe);
}

QJsonObject card(const QString &kind, const QString &title, const QString &message, const Caller &c, const QStringList &fields,
                 const QString &primary)
{
    return {{"kind", kind},  {"title", title},           {"message", message},   {"detail", askedBy(c)},
            {"app", c.app},  {"fields", QJsonArray::fromStringList(fields)}, {"primary", primary}};
}

SecureBytes takeField(QJsonObject &answer, const char *name)
{
    QString s = answer.value(QLatin1String(name)).toString();
    answer.remove(QLatin1String(name));
    return SecureBytes::fromUtf8(s);
}
}

Broker::Broker(Keyring &keyring, Prompter &prompter, CallerResolver &callers, QObject *parent)
    : QObject(parent), m_keyring(keyring), m_prompter(prompter), m_callers(callers)
{
    m_uptime.start();
    const int test = qEnvironmentVariableIntValue("ZIRAH_KEYRING_GRACE_SECONDS");
    if (keyringTestMode() && test > 0) m_graceSeconds = test;
    m_graceTimer.setSingleShot(true);
    connect(&m_graceTimer, &QTimer::timeout, this, &Broker::checkGrace);
    m_handoffWait.setSingleShot(true);
    connect(&m_handoffWait, &QTimer::timeout, this, [this] { showUnlock(); });
}

Broker::~Broker() = default;

// ---- opening the login keyring -----------------------------------------------------------------
void Broker::ensureOpen(const Caller &caller, Done done)
{
    if (m_keyring.isOpen()) {
        done(true);
        return;
    }
    m_waiting.append({caller, std::move(done)});
    showUnlock();
}

void Broker::showUnlock()
{
    if (m_unlockShowing || m_waiting.isEmpty()) return;
    // At login the daemon can be started by an app a moment before PAM's
    // hand-off arrives: wait a few seconds for it rather than ask.
    const qint64 sinceStart = m_uptime.elapsed();
    if (!m_handoffSeen && sinceStart < 15000 && !m_handoffWait.isActive()
        && !keyringTestMode()) {
        m_handoffWait.start(int(qMin<qint64>(8000, 15000 - sinceStart)));
        return;
    }
    if (m_handoffWait.isActive()) return;
    m_unlockShowing = true;

    const Waiting &first = m_waiting.constFirst();
    const Caller c = first.caller;
    auto mode = std::make_shared<QString>();
    QJsonObject show;
    if (!m_keyring.exists()) {
        *mode = "create";
        show = card("create", tr("Set up your keyring"),
                    tr("%1 wants to keep a password. Type your login password: your keyring is locked with it and opens when you log in.")
                        .arg(c.app),
                    c, {"password", "repeat"}, tr("Set Up"));
    } else if (!m_pendingLogin.isEmpty()) {
        *mode = "old";
        show = card("oldpassword", tr("Your login password was changed"),
                    tr("Type the password you used before. Your keyring opens with it once, and from then on with your new login password."),
                    c, {"password"}, tr("Open"));
        show.insert("secondary", tr("Start a New Keyring…"));
        show.insert("labels", QJsonObject{{"password", tr("Previous password")}});
    } else {
        *mode = "unlock";
        if (first.passwords)
            show = card("unlock", reaskTitle(c, first.purpose, first.what),
                        tr("Type your login password to unlock your passwords."), c, {"password"}, tr("Unlock"));
        else
            show = card("unlock", tr("Type your login password to unlock your passwords"),
                        tr("%1 wants to use your keyring, which is locked.").arg(c.app), c, {"password"}, tr("Unlock"));
        show.insert("secondary", tr("I Don’t Know It…"));
    }

    Prompter::Handler handler = [this, mode](QJsonObject &a) -> QJsonObject {
        const QString action = a.value("action").toString();
        const Caller c = m_waiting.isEmpty() ? Caller() : m_waiting.constFirst().caller;
        if (action == "reset") {
            if (*mode == "old") {
                *mode = "resetConfirm";
                QJsonObject s = card("reset", tr("Start a new keyring?"),
                                     tr("Your saved passwords are set aside, still locked with your previous password, in case you "
                                        "remember it. The new keyring opens with your login password."),
                                     c, {}, tr("Start New Keyring"));
                s.insert("danger", true);
                return {{"show", s}};
            }
            *mode = "resetNew";
            QJsonObject s = card("reset", tr("Start a new keyring?"),
                                 tr("Your saved passwords are set aside, still locked with the password you don’t know. Type your "
                                    "login password for the new keyring."),
                                 c, {"password", "repeat"}, tr("Start New Keyring"));
            s.insert("danger", true);
            return {{"show", s}};
        }
        SecureBytes pw = takeField(a, "password"), repeat = takeField(a, "repeat");
        bool opened = false;
        if (*mode == "create" || *mode == "resetNew") {
            if (pw.isEmpty()) return {{"error", tr("Type your login password.")}};
            if (!pw.equals(repeat)) return {{"error", tr("The two passwords don’t match.")}};
            const bool ok = *mode == "create" ? m_keyring.create(pw) == Keyring::Result::Created : m_keyring.reset(pw);
            if (!ok) return {{"error", tr("The keyring couldn’t be saved: %1").arg(m_keyring.lastError())}};
            opened = true;
        } else if (*mode == "resetConfirm") {
            if (!m_keyring.reset(m_pendingLogin)) return {{"error", tr("The keyring couldn’t be saved: %1").arg(m_keyring.lastError())}};
            pw = m_pendingLogin.copy();
            m_pendingLogin.clear();
            opened = true;
        } else if (*mode == "old") {
            if (pw.equals(m_pendingLogin))
                return {{"error", tr("That’s your new password. Type the one you used before you changed it.")}};
            const Keyring::Result r = m_keyring.changePassword(pw, m_pendingLogin);
            if (r != Keyring::Result::Ok) return passwordCheckResult(r);
            pw = m_pendingLogin.copy();
            m_pendingLogin.clear();
            if (m_keyring.unlock(pw) != Keyring::Result::Ok) return {{"error", m_keyring.lastError()}};
            opened = true;
        } else {
            const Keyring::Result r = m_keyring.unlock(pw);
            if (r != Keyring::Result::Ok) return passwordCheckResult(r);
            opened = true;
        }
        // Programs that came for the passwords get their grace from the same typing.
        bool wantsPasswords = false;
        for (const Waiting &w : std::as_const(m_waiting)) wantsPasswords = wantsPasswords || w.passwords;
        if (opened && wantsPasswords && m_keyring.openPasswords(pw) == Keyring::Result::Ok)
            for (const Waiting &w : std::as_const(m_waiting))
                if (w.passwords) grant(w.caller);
        return {{"done", true}};
    };
    m_prompter.ask(show, c.busName, handler, [this, owner = c.busName](bool) {
        m_unlockShowing = false;
        // Closed because the program it was for left (cancelFor took that
        // one's waits away): the others still waiting are asked on a card
        // of their own, rather than refused for it
        const bool ownerLeft = std::none_of(m_waiting.cbegin(), m_waiting.cend(),
                                            [&owner](const Waiting &w) { return w.caller.busName == owner; });
        if (!m_keyring.isOpen() && ownerLeft && !m_waiting.isEmpty()) {
            showUnlock();
            return;
        }
        finishWaiting(m_keyring.isOpen());
    });
}

QJsonObject Broker::passwordCheckResult(Keyring::Result r) const
{
    if (r == Keyring::Result::WrongPassword) return {{"error", tr("That isn’t the password your keyring is locked with.")}};
    if (r == Keyring::Result::Damaged)
        return {{"error", tr("Your keyring’s files were changed outside Zirah and can’t be trusted: %1").arg(m_keyring.lastError())}};
    return {{"error", tr("The keyring couldn’t be opened: %1").arg(m_keyring.lastError())}};
}

void Broker::finishWaiting(bool ok)
{
    const QList<Waiting> waiting = std::move(m_waiting);
    m_waiting.clear();
    for (const Waiting &w : waiting) w.done(ok);
}

// ---- the re-ask -------------------------------------------------------------------------------------------
bool Broker::hasGrace(const Caller &caller) const
{
    return m_keyring.isPasswordsOpen() && m_grace.value(caller.key()) > nowMs();
}

int Broker::graceLeft(const Caller &caller) const
{
    if (!hasGrace(caller)) return 0;
    return int((m_grace.value(caller.key()) - nowMs() + 999) / 1000);
}

void Broker::grant(const Caller &caller)
{
    m_grace.insert(caller.key(), nowMs() + qint64(m_graceSeconds) * 1000);
    checkGrace();
    emit graceChanged();
}

void Broker::checkGrace()
{
    const qint64 now = nowMs();
    qint64 next = 0;
    for (auto it = m_grace.begin(); it != m_grace.end();) {
        if (it.value() <= now) it = m_grace.erase(it);
        else {
            next = next ? qMin(next, it.value()) : it.value();
            ++it;
        }
    }
    if (m_grace.isEmpty()) {
        // Nobody may read the passwords now: the key goes, not just a flag.
        if (m_keyring.isPasswordsOpen()) {
            m_keyring.closePasswords();
            emit graceChanged();
        }
        return;
    }
    m_graceTimer.start(int(qMax<qint64>(50, next - now)));
}

void Broker::endGrace()
{
    m_grace.clear();
    m_once.clear();
    m_graceTimer.stop();
    m_keyring.closePasswords();
    emit graceChanged();
}

QString Broker::reaskTitle(const Caller &c, const QString &purpose, const QString &what) const
{
    const QString app = c.app;
    if (what.isEmpty() || purpose == "open" || purpose == "export" || purpose == "import" || purpose == "audit") {
        if (purpose == "export") return tr("%1 wants to export your passwords").arg(app);
        if (purpose == "import") return tr("%1 wants to import passwords").arg(app);
        if (purpose == "audit") return tr("%1 wants to check your passwords’ security").arg(app);
        if (purpose == "travel") return tr("%1 wants to seal the passwords that stay at home").arg(app);
        if (purpose == "travel-back") return tr("%1 wants to put your passwords back").arg(app);
        if (purpose == "open") return tr("%1 wants to show your passwords").arg(app);
        return tr("%1 wants to use your passwords").arg(app);
    }
    if (purpose == "show") return tr("%1 wants to show your password for %2").arg(app, what);
    if (purpose == "copy") return tr("%1 wants to copy your password for %2").arg(app, what);
    if (purpose == "fill") return tr("%1 wants to fill your password for %2").arg(app, what);
    if (purpose == "edit") return tr("%1 wants to edit your password for %2").arg(app, what);
    if (purpose == "update") return tr("%1 wants to update your password for %2").arg(app, what);
    if (purpose == "code") return tr("%1 wants to show your verification code for %2").arg(app, what);
    if (purpose == "delete") return tr("%1 wants to delete your password for %2").arg(app, what);
    return tr("%1 wants to use your password for %2").arg(app, what);
}

void Broker::reask(const Caller &caller, const QString &purpose, const QString &what, Done done)
{
    if (m_keyring.isOpen() && hasGrace(caller)) {
        done(true);
        return;
    }
    if (!m_keyring.isOpen()) {
        // One prompt does both: the login keyring and this program's grace.
        Waiting w{caller, [this, caller, purpose, what, done](bool ok) {
                      if (!ok) done(false);
                      else if (hasGrace(caller)) done(true);
                      else reask(caller, purpose, what, done);   // opened by PAM meanwhile: now the re-ask
                  },
                  true, purpose, what};
        m_waiting.append(std::move(w));
        showUnlock();
        return;
    }
    auto mode = std::make_shared<QString>("reask");
    QJsonObject show = card("reask", reaskTitle(caller, purpose, what),
                            m_graceSeconds < 120
                                ? tr("Type your login password to allow this. %1 won’t ask again for a minute.").arg(caller.app)
                                : tr("Type your login password to allow this. %1 won’t ask again for %2 minutes.")
                                      .arg(caller.app, QString::number(m_graceSeconds / 60)),
                            caller, {"password"}, tr("Allow"));
    show.insert("icon", "key");
    Prompter::Handler handler = [this, caller, mode](QJsonObject &a) -> QJsonObject {
        SecureBytes pw = takeField(a, "password");
        if (*mode == "old") {
            // The login password changed while the keyring was open.
            if (pw.equals(m_pendingLogin)) return {{"error", tr("That’s your new password. Type the one you used before.")}};
            const Keyring::Result r = m_keyring.changePassword(pw, m_pendingLogin);
            if (r != Keyring::Result::Ok) return passwordCheckResult(r);
            pw = m_pendingLogin.copy();
            m_pendingLogin.clear();
        }
        const Keyring::Result r = m_keyring.openPasswords(pw);
        if (r == Keyring::Result::WrongPassword && !m_pendingLogin.isEmpty() && pw.equals(m_pendingLogin)) {
            *mode = "old";
            QJsonObject s = card("oldpassword", tr("Your login password was changed"),
                                 tr("Your passwords are still locked with your previous login password. Type it once; from then on "
                                    "they open with your new one."),
                                 caller, {"password"}, tr("Open"));
            s.insert("labels", QJsonObject{{"password", tr("Previous password")}});
            return {{"show", s}};
        }
        if (r != Keyring::Result::Ok) return passwordCheckResult(r);
        if (m_finger) m_finger->stop();
        // A finger may answer next time: keep the key the password makes, if the broker wants it
        if (m_passwordsKey.isEmpty()) afterPassword(pw.copy(), false);
        grant(caller);
        return {{"done", true}};
    };
    show.insert("finger", !m_passwordsKey.isEmpty());
    m_prompter.ask(show, caller.busName, handler,
                   [this, caller, done](bool) {
                       if (m_finger) m_finger->stop();
                       done(hasGrace(caller));
                   },
                   [this, caller](int id) { offerFinger(id, caller); });
}

// ---- app access -------------------------------------------------------------------------------------
bool Broker::mayRead(const Caller &caller, const QString &cid, const QString &iid) const
{
    const Collection *c = m_keyring.collection(cid);
    const Item *it = c ? c->item(iid) : nullptr;
    if (!it || !c->isMetaOpen()) return false;
    if (cid == Keyring::kPasswords) return hasGrace(caller) && it->meta.value("deleted").toInteger() == 0;
    if (!c->isSecretOpen()) return false;
    if (m_once.value(caller.busName + "|" + cid + "/" + iid) > nowMs()) return true;
    if (!caller.known()) return false;
    const QString creator = it->meta.value("creator").toString();
    if (creator == caller.exe || it->meta.value("allowed").toArray().contains(caller.exe)) return true;
    // Zirah's own items, for Zirah's own programs (broker.h). Not Passwords' (above).
    if (!caller.zirah || !CallerResolver::isZirahPath(creator)) return false;
    const QString schema = it->meta.value("attributes").toObject().value("xdg:schema").toString();
    if (!schema.startsWith(QLatin1String("org.zirah.")) || schema.size() <= 11 || schema == QLatin1String("org.zirah.Passwords"))
        return false;
    // Saved since items record it: whether the creator passed the same check.
    // Saved before (the Ask window's history key in 0.9.0): by the creator's path.
    const QJsonValue checked = it->meta.value("creatorZirah");
    return checked.isUndefined() || checked.toBool();
}

void Broker::setCreator(QJsonObject &meta, const Caller &caller)
{
    meta.insert("creator", caller.exe);
    meta.insert("creatorZirah", caller.zirah);
}

void Broker::consumeOnce(const Caller &caller, const QString &cid, const QString &iid)
{
    m_once.remove(caller.busName + "|" + cid + "/" + iid);
}

void Broker::askAccess(const Caller &caller, const QString &cid, const QString &iid, Done done)
{
    const Collection *c = m_keyring.collection(cid);
    const Item *it = c ? c->item(iid) : nullptr;
    if (!it) {
        done(false);
        return;
    }
    QString creator = m_callers.nameOf(it->meta.value("creator").toString());
    if (creator.isEmpty()) creator = tr("another program");
    QJsonObject show = card("access", tr("Allow %1 to use a password saved by %2?").arg(caller.app, creator),
                            it->meta.value("label").toString(), caller, {}, QString());
    QJsonArray choices{QJsonObject{{"action", "deny"}, {"label", tr("Don’t Allow")}},
                       QJsonObject{{"action", "once"}, {"label", tr("Allow Once")}}};
    // "Always" is remembered by the program's path, so only for a program we could identify.
    if (caller.known()) choices.append(QJsonObject{{"action", "always"}, {"label", tr("Always Allow")}, {"primary", true}});
    show.insert("choices", choices);
    show.insert("icon", "app");
    auto allowed = std::make_shared<bool>(false);
    Prompter::Handler handler = [this, caller, cid, iid, allowed](QJsonObject &a) -> QJsonObject {
        const QString action = a.value("action").toString();
        if (action == "once") {
            m_once.insert(caller.busName + "|" + cid + "/" + iid, nowMs() + 60 * 1000);
            *allowed = true;
        } else if (action == "always" && caller.known()) {
            const Collection *c = m_keyring.collection(cid);
            const Item *it = c ? c->item(iid) : nullptr;
            if (it) {
                QJsonObject meta = it->meta;
                QJsonArray list = meta.value("allowed").toArray();
                if (!list.contains(caller.exe)) list.append(caller.exe);
                meta.insert("allowed", list);
                *allowed = m_keyring.setItemMeta(cid, iid, meta);
            }
        }
        return {{"done", true}};
    };
    m_prompter.ask(show, caller.busName, handler, [allowed, done](bool) { done(*allowed); });
}

// ---- export / import passphrases -----------------------------------------------------------------------
void Broker::askExportPassphrase(const Caller &caller, const QString &fileName, std::function<void(SecureBytes)> done)
{
    ensureOpen(caller, [this, caller, fileName, done](bool ok) {
        if (!ok) { done({}); return; }
        const bool needsLogin = !hasGrace(caller);
        QStringList fields{"passphrase", "repeat"};
        if (needsLogin) fields.prepend("password");
        QJsonObject show = card("export", reaskTitle(caller, "export", {}),
                                tr("Everything in your keyring is saved to “%1”, encrypted with a passphrase you choose. You’ll need "
                                   "it to import the file on your new computer; without it nobody can read the file.")
                                    .arg(fileName),
                                caller, fields, tr("Export"));
        show.insert("icon", "export");
        auto result = std::make_shared<SecureBytes>();
        Prompter::Handler handler = [this, caller, needsLogin, result](QJsonObject &a) -> QJsonObject {
            SecureBytes pw = takeField(a, "password"), pass = takeField(a, "passphrase"), repeat = takeField(a, "repeat");
            if (needsLogin && !hasGrace(caller)) {
                const Keyring::Result r = m_keyring.openPasswords(pw);
                if (r != Keyring::Result::Ok) return passwordCheckResult(r);
                grant(caller);
            }
            if (pass.size() < 8) return {{"error", tr("Choose a passphrase of at least 8 characters.")}};
            if (!pass.equals(repeat)) return {{"error", tr("The two passphrases don’t match.")}};
            *result = std::move(pass);
            return {{"done", true}};
        };
        m_prompter.ask(show, caller.busName, handler, [result, done](bool) { done(std::move(*result)); });
    });
}

void Broker::askImportPassphrase(const Caller &caller, const QString &fileName, std::function<QString(const SecureBytes &)> attempt,
                                 Done done)
{
    ensureOpen(caller, [this, caller, fileName, attempt, done](bool ok) {
        if (!ok) { done(false); return; }
        const bool needsLogin = !hasGrace(caller);
        QStringList fields{"passphrase"};
        if (needsLogin) fields.prepend("password");
        QJsonObject show = card("import", reaskTitle(caller, "import", {}),
                                tr("Type the passphrase “%1” was exported with.").arg(fileName), caller, fields, tr("Import"));
        show.insert("icon", "import");
        auto imported = std::make_shared<bool>(false);
        Prompter::Handler handler = [this, caller, needsLogin, attempt, imported](QJsonObject &a) -> QJsonObject {
            SecureBytes pw = takeField(a, "password"), pass = takeField(a, "passphrase");
            if (needsLogin && !hasGrace(caller)) {
                const Keyring::Result r = m_keyring.openPasswords(pw);
                if (r != Keyring::Result::Ok) return passwordCheckResult(r);
                grant(caller);
            }
            const QString error = attempt(pass);
            if (!error.isEmpty()) return {{"error", error}};
            *imported = true;
            return {{"done", true}};
        };
        m_prompter.ask(show, caller.busName, handler, [imported, done](bool) { done(*imported); });
    });
}

// ---- PAM's hand-off ---------------------------------------------------------------------------------------
// The control socket is this user's, so anything the user runs can reach it
// and say it's PAM. What only a login may do is done only on a connection
// root opened (control.h): setting up a keyring, keeping a login password that
// doesn't open it as the new one (the next "type the one you used before"
// would otherwise lock the keyring with a password someone made up), changing
// the keyring's password, opening it with the finger broker's keys. The
// user's programs may open it with its password, as `zirah-keyring --unlock`
// does: whoever knows the password could read the files anyway.
//
// Their wrong passwords are counted: after five, theirs aren't heard until the
// next login (each try is a slow Argon2id check, and guessing has no place
// here). PAM's are never refused, nor held up by anyone else's.
namespace
{
constexpr int kMaxRefused = 5;
}

void Broker::handoffRefused()
{
    if (++m_handoffRefused == kMaxRefused)
        qWarning("zirah-keyring: five wrong passwords handed over by programs; no more are taken until the next login");
}

Broker::HandoffResult Broker::handoffUnlock(SecureBytes password, bool fromRoot)
{
    bool waited = false;
    if (fromRoot) {
        // The login's: what a daemon an app started first waits for (showUnlock)
        m_handoffSeen = true;
        m_handoffRefused = 0;
        waited = m_handoffWait.isActive();
        m_handoffWait.stop();
    }
    HandoffResult result = Failed;
    if (password.isEmpty()) {
        result = Failed;   // no password (autologin, empty password): stay as we are
    } else if (!fromRoot && m_handoffRefused >= kMaxRefused) {
        result = Failed;
    } else if (!m_keyring.exists()) {
        // Only at a login: otherwise the keyring is set up when an app first needs it (asked on screen)
        if (fromRoot) {
            result = m_keyring.create(password) == Keyring::Result::Created ? Created : Failed;
            if (result == Failed) qWarning("zirah-keyring: the keyring couldn't be set up: %s", qPrintable(m_keyring.lastError()));
        }
    } else {
        const Keyring::Result r = m_keyring.unlock(password);
        if (r == Keyring::Result::Ok) {
            result = Opened;
            // The login password opens it: nothing changed elsewhere. (A
            // program's password that opens it is the old one, if any.)
            if (fromRoot) m_pendingLogin.clear();
        } else if (r == Keyring::Result::WrongPassword) {
            // Changed elsewhere: keep the new one until the old one is typed.
            // Only a login's: anyone else's wrong password is just wrong.
            if (fromRoot) m_pendingLogin = std::move(password);
            else handoffRefused();
            result = Mismatch;
        } else {
            qWarning("zirah-keyring: the password handed over couldn't be used: %s", qPrintable(m_keyring.lastError()));
        }
    }
    // Fingerprint login: the keys a finger may use later (after this answer)
    if ((result == Opened || result == Created) && !password.isEmpty()) afterPassword(password.copy(), fromRoot);
    if (m_keyring.isOpen()) finishWaiting(true);
    else if (waited) showUnlock();
    return result;
}

Broker::HandoffResult Broker::handoffKeys(SecureBytes keys, bool fromRoot)
{
    // Only PAM has the finger broker's keys to give
    if (!fromRoot) {
        keys.clear();
        return Failed;
    }
    m_handoffSeen = true;
    m_handoffRefused = 0;
    const bool waited = m_handoffWait.isActive();
    m_handoffWait.stop();
    HandoffResult result = Failed;
    // login key ‖ passwords key, 32 bytes each (fingerlink.h)
    if (keys.size() == 64 && m_keyring.exists()) {
        SecureBytes login(keys.data(), 32), passwords(keys.data() + 32, 32);
        if (m_keyring.unlockWithKey(login) == Keyring::Result::Ok) {
            result = Opened;
            m_passwordsKey = std::move(passwords);
        }
    }
    keys.clear();
    if (result == Failed) qWarning("zirah-keyring: the keys from a finger login didn't open the keyring; it asks when needed");
    if (m_keyring.isOpen()) finishWaiting(true);
    else if (waited) showUnlock();
    return result;
}

void Broker::afterPassword(SecureBytes password, bool login)
{
    auto pw = std::make_shared<SecureBytes>(std::move(password));
    // Ask the finger broker which keys it wants; derive only those (Argon2id)
    QTimer::singleShot(0, this, [this, pw, login] {
        FingerLink::wants(this, [this, pw, login](bool wantLogin, bool wantPasswords) {
            if (wantPasswords || (login && wantLogin)) {
                SecureBytes passwordsKey = m_keyring.passwordsKey(*pw);
                if (login && wantLogin) {
                    SecureBytes loginKey = m_keyring.loginKey(*pw);
                    if (loginKey.size() == 32 && passwordsKey.size() == 32) {
                        SecureBytes both(64);
                        std::memcpy(both.data(), loginKey.data(), 32);
                        std::memcpy(both.data() + 32, passwordsKey.data(), 32);
                        FingerLink::keep(std::move(both));
                    }
                }
                if (wantPasswords && passwordsKey.size() == 32) m_passwordsKey = std::move(passwordsKey);
            }
            pw->clear();
        });
    });
}

// A finger at Passwords' question: the broker checks it with fprintd; on its
// word the passwords key kept since the password opens the secrets
void Broker::offerFinger(int promptId, const Caller &caller)
{
    if (m_passwordsKey.isEmpty()) return;
    if (!m_finger) m_finger = new FingerLink(this);
    m_finger->disconnect(this);
    const struct passwd *pw = ::getpwuid(::getuid());
    if (!pw) return;
    connect(m_finger, &FingerLink::offered, this, [this, promptId](bool ok, const QString &reason) {
        m_prompter.notify(promptId, {{"type", "finger"}, {"state", ok ? "waiting" : "off"}, {"reason", reason}});
    });
    connect(m_finger, &FingerLink::state, this, [this, promptId, caller](const QString &state, int tries, const QString &reason) {
        m_prompter.notify(promptId, {{"type", "finger"}, {"state", state}, {"tries", tries}, {"reason", reason}});
        if (state != QLatin1String("matched")) return;
        m_finger->result([this, promptId, caller](bool match) {
            if (!match) return;
            if (m_keyring.openPasswordsWithKey(m_passwordsKey) != Keyring::Result::Ok) {
                // The key no longer fits (the password changed): the password then
                m_passwordsKey.clear();
                m_prompter.notify(promptId, {{"type", "finger"}, {"state", "off"}, {"reason", "password-changed"}});
                return;
            }
            grant(caller);
            m_prompter.complete(promptId);
        });
    });
    m_finger->offer(QString::fromLocal8Bit(pw->pw_name));
}

Broker::HandoffResult Broker::handoffChange(SecureBytes oldPassword, SecureBytes newPassword, bool fromRoot)
{
    // passwd's word only: its PAM stack checked the old password and changed
    // the login's before this module ran
    if (!fromRoot) return Failed;
    m_handoffSeen = true;
    const Keyring::Result r = m_keyring.changePassword(oldPassword, newPassword);
    if (r == Keyring::Result::Ok) {
        m_pendingLogin.clear();
        return Opened;
    }
    if (r == Keyring::Result::WrongPassword && m_keyring.exists()) {
        // The keyring still has an older password (changed elsewhere before):
        // as after such a login, the new one is kept until the old one is typed
        m_pendingLogin = std::move(newPassword);
        return Mismatch;
    }
    return Failed;
}

QJsonObject Broker::acceptPassword(const Caller &caller, SecureBytes password)
{
    if (!m_keyring.isOpen()) return {{"error", tr("The keyring is locked.")}};
    const Keyring::Result r = m_keyring.openPasswords(password);
    if (r == Keyring::Result::WrongPassword && !m_pendingLogin.isEmpty() && password.equals(m_pendingLogin))
        return {{"error", tr("Your passwords are still locked with your previous login password. Open Passwords once to move "
                             "them to your new one.")}};
    if (r != Keyring::Result::Ok) return passwordCheckResult(r);
    grant(caller);
    return {};
}

QString Broker::personName()
{
    const struct passwd *pw = ::getpwuid(::getuid());
    if (!pw) return {};
    const QString full = QString::fromLocal8Bit(pw->pw_gecos).section(u',', 0, 0).trimmed();
    return full.isEmpty() ? QString::fromLocal8Bit(pw->pw_name) : full;
}

void Broker::cancelFor(const QString &busName)
{
    // A program that left: its waits for the unlock end refused (they never
    // share in a password typed for someone else), and its cards close
    QList<Waiting> gone;
    for (auto it = m_waiting.begin(); it != m_waiting.end();) {
        if (it->caller.busName == busName) {
            gone.append(std::move(*it));
            it = m_waiting.erase(it);
        } else {
            ++it;
        }
    }
    m_prompter.cancelOwner(busName);
    for (const Waiting &w : std::as_const(gone)) w.done(false);
    for (auto it = m_once.begin(); it != m_once.end();) {
        if (it.key().startsWith(busName + "|")) it = m_once.erase(it);
        else ++it;
    }
}

void Broker::lockAll()
{
    m_passwordsKey.clear();
    if (m_finger) m_finger->stop();
    m_grace.clear();
    m_once.clear();
    m_graceTimer.stop();
    m_keyring.lock();
    emit graceChanged();
}
}
