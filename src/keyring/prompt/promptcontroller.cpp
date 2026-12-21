#include "promptcontroller.h"

#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSocketNotifier>

#include <openssl/crypto.h>

#include <cerrno>
#include <sys/socket.h>
#include <unistd.h>

namespace
{
PromptController *s_instance = nullptr;

void wipeString(QString &s)
{
    if (s.isEmpty()) return;
    OPENSSL_cleanse(s.data(), size_t(s.size()) * sizeof(QChar));
    s.clear();
}
}

PromptController::PromptController(int fd, const QString &demo, QObject *parent) : QObject(parent), m_fd(fd), m_demo(demo)
{
    s_instance = this;
    if (!m_demo.isEmpty()) {
        loadDemo(m_demo);
        return;
    }
    if (m_fd < 0) return;
    m_notifier = new QSocketNotifier(qintptr(m_fd), QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &PromptController::onReadable);
}

PromptController::~PromptController()
{
    if (m_fd >= 0) ::close(m_fd);
    if (s_instance == this) s_instance = nullptr;
}

PromptController *PromptController::create(QQmlEngine *, QJSEngine *engine)
{
    engine->setObjectOwnership(s_instance, QJSEngine::CppOwnership);
    return s_instance;
}

void PromptController::onReadable()
{
    QByteArray buf(64 * 1024, Qt::Uninitialized);
    ssize_t n;
    do n = ::recv(m_fd, buf.data(), size_t(buf.size()), 0); while (n < 0 && errno == EINTR);
    if (n <= 0) {
        // The daemon closed the prompt (or went away).
        QCoreApplication::quit();
        return;
    }
    buf.truncate(n);
    const QVariantMap msg = QJsonDocument::fromJson(buf).object().toVariantMap();
    const QString type = msg.value("type").toString();
    if (type == "show") {
        const bool first = m_card.isEmpty();
        m_card = msg;
        m_error.clear();
        setBusy(false);
        emit changed();
        emit errorChanged();
        emit clearFields();
        if (first) emit shown();
        // The card says whether a finger may work here; the daemon then says how it goes
        const QString f = msg.value("finger").toBool() ? QStringLiteral("waiting") : QString();
        if (first || f.isEmpty()) { m_finger = f; m_fingerTries = 0; emit fingerChanged(); }
    } else if (type == "finger") {
        const QString state = msg.value("state").toString();
        m_finger = state == "off" || state == "stopped" ? QString() : state;
        m_fingerTries = msg.value("tries").toInt();
        emit fingerChanged();
    } else if (type == "result") {
        if (msg.value("done").toBool()) {
            QCoreApplication::quit();
            return;
        }
        m_error = msg.value("error").toString();
        setBusy(false);
        emit errorChanged();
        emit clearFields();
    }
}

void PromptController::send(QVariantMap answer)
{
    answer.insert("type", "answer");
    QByteArray data = QJsonDocument(QJsonObject::fromVariantMap(answer)).toJson(QJsonDocument::Compact);
    if (m_fd >= 0)
        while (::send(m_fd, data.constData(), size_t(data.size()), MSG_NOSIGNAL) < 0 && errno == EINTR) {}
    OPENSSL_cleanse(data.data(), size_t(data.size()));
}

void PromptController::setBusy(bool b)
{
    if (m_busy == b) return;
    m_busy = b;
    emit busyChanged();
}

void PromptController::submit(const QVariantMap &values)
{
    if (m_busy) return;
    QVariantMap answer{{"action", "submit"}};
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        QString v = it.value().toString();
        answer.insert(it.key(), v);
        wipeString(v);
    }
    if (!m_demo.isEmpty()) {
        m_error = tr("That isn’t the password your keyring is locked with.");
        emit errorChanged();
        emit clearFields();
        return;
    }
    setBusy(true);   // Argon2id takes a moment
    send(answer);
}

void PromptController::choose(const QString &action)
{
    if (m_busy) return;
    if (!m_demo.isEmpty()) {
        // The passkey sheets' own steps, for trying them out
        if (action == "other") loadDemo(QStringLiteral("passkey-other"));
        else if (action == "back") loadDemo(QStringLiteral("passkey-signin"));
        else {
            QCoreApplication::quit();
            return;
        }
        emit changed();
        emit errorChanged();
        emit clearFields();
        return;
    }
    send({{"action", action}});
}

void PromptController::cancel()
{
    if (!m_demo.isEmpty() || m_fd < 0) {
        QCoreApplication::quit();
        return;
    }
    send({{"action", "cancel"}});
}

void PromptController::loadPasskeyDemo(const QString &kind, QVariantMap &c)
{
    // The made-up site and account of the design board
    const QString detail = tr("Asked by Firefox ESR, through the Zirah Passwords add-on");
    const QVariantMap labels{{"password", tr("Your login password (Alex Morgan)")}};
    c.insert("detail", detail);
    c.insert("icon", "passkey");
    c.insert("site", "fieldnote.example");
    if (kind == "passkey-save") {
        c.insert("kind", "passkeySave");
        c.insert("title", tr("Save a passkey for fieldnote.example?"));
        c.insert("message", tr("Fieldnote Roastery wants a passkey for alex@example.com."));
        c.insert("letter", "F");
        c.insert("tint", "#B45309");
        c.insert("siteLabel", tr("keeps a lock"));
        c.insert("pairLabel", tr("a new key pair"));
        c.insert("hereLabel", tr("keeps the key, here"));
        c.insert("lines", QVariantList{QVariantMap{{"icon", "lock"}, {"text", tr("The site keeps only a lock. The key stays here, in Zirah Passwords.")}},
                                       QVariantMap{{"icon", "globe"}, {"text", tr("No phone and no cloud: nothing is copied anywhere.")}}});
        c.insert("fields", QStringList{"password"});
        c.insert("labels", labels);
        c.insert("primary", tr("Save passkey"));
        c.insert("other", tr("Other ways…"));
    } else if (kind == "passkey-signin" || kind == "passkey-signin-grace") {
        const bool grace = kind.endsWith("grace");
        c.insert("kind", "passkeySignin");
        c.insert("title", tr("Sign in to fieldnote.example"));
        c.insert("message", tr("With a passkey from Zirah Passwords. Pick the account:"));
        c.insert("accounts", QVariantList{
            QVariantMap{{"id", "a1"}, {"user", "alex@example.com"}, {"sub", tr("Passkey · Used yesterday")}, {"letter", "F"}, {"tint", "#B45309"}, {"selected", true}},
            QVariantMap{{"id", "a2"}, {"user", "orders@example.com"}, {"sub", tr("Passkey · Used 12 November")}, {"letter", "F"}, {"tint", "#B45309"}, {"selected", false}}});
        c.insert("fields", grace ? QStringList{} : QStringList{"password"});
        c.insert("labels", labels);
        if (grace) c.insert("graceNote", tr("You typed your login password in the last 5 minutes, so it isn’t asked again yet."));
        c.insert("primary", tr("Sign in"));
        c.insert("other", tr("Other ways…"));
    } else if (kind == "passkey-exists") {
        c.insert("kind", "passkeyExists");
        c.insert("title", tr("You already have a passkey for fieldnote.example"));
        c.insert("message", tr("Zirah Passwords keeps one for this account already: sign in with it. To make a new one, delete the old one in Passwords first."));
        c.insert("choices", QVariantList{QVariantMap{{"action", "ok"}, {"label", tr("OK")}, {"primary", true}}});
    } else {   // passkey-other
        c.insert("kind", "passkeyOther");
        c.insert("title", tr("Other ways to sign in"));
        c.insert("message", tr("For fieldnote.example, when the passkey isn’t on this computer"));
        c.insert("back", tr("Back"));
        c.insert("ways", QVariantList{
            QVariantMap{{"id", "usekey"}, {"title", tr("Security key")}, {"text", tr("Plug it in and touch it. Firefox asks the key itself, as today.")},
                        {"chip", tr("Works")}, {"tone", "ok"}, {"icon", "usb"}, {"tint", "#0F766E"}, {"button", tr("Use a security key")}, {"enabled", true}},
            QVariantMap{{"id", "phone"}, {"title", tr("Phone or tablet")}, {"text", tr("Signing in with a phone’s QR code doesn’t work in Firefox on Linux yet.")},
                        {"chip", tr("Not yet")}, {"tone", "none"}, {"icon", "phone"}, {"tint", "#64748B"}, {"button", tr("Not available")}, {"enabled", false}},
            QVariantMap{{"id", "usepassword"}, {"title", tr("Password")}, {"text", tr("If the site still has one, Zirah Passwords fills it.")},
                        {"chip", tr("Works")}, {"tone", "ok"}, {"icon", "key"}, {"tint", "#B45309"}, {"button", tr("Use the password")}, {"enabled", true}}});
    }
}

void PromptController::loadDemo(const QString &spec)
{
    // Sample cards for snapshots: the same words the daemon sends.
    const QString kind = spec.section(':', 0, 0);
    const QString asked = tr("Asked by /usr/lib/firefox-esr/firefox-esr");
    QVariantMap c{{"kind", kind}, {"app", "Firefox ESR"}, {"detail", asked}};
    if (kind == "unlock") {
        c.insert("title", tr("Type your login password to unlock your passwords"));
        c.insert("message", tr("Mail wants to use your keyring, which is locked."));
        c.insert("detail", tr("Asked by /usr/bin/zirah-mail"));
        c.insert("fields", QStringList{"password"});
        c.insert("primary", tr("Unlock"));
        c.insert("secondary", tr("I Don’t Know It…"));
    } else if (kind == "create") {
        c.insert("title", tr("Set up your keyring"));
        c.insert("message", tr("Mail wants to keep a password. Type your login password: your keyring is locked with it and opens when you log in."));
        c.insert("detail", tr("Asked by /usr/bin/zirah-mail"));
        c.insert("fields", QStringList{"password", "repeat"});
        c.insert("primary", tr("Set Up"));
    } else if (kind == "reask") {
        c.insert("title", tr("Firefox ESR wants to fill your password for github.com"));
        c.insert("message", tr("Type your login password to allow this. Firefox ESR won’t ask again for 5 minutes."));
        c.insert("detail", tr("Asked by /usr/libexec/zirah/zirah-passwords-bridge, started by Firefox ESR"));
        c.insert("fields", QStringList{"password"});
        c.insert("primary", tr("Allow"));
        c.insert("icon", "key");
    } else if (kind == "access") {
        c.insert("title", tr("Allow Evolution to use a password saved by Mail?"));
        c.insert("message", tr("Zirah Mail: me@example.com password"));
        c.insert("detail", tr("Asked by /usr/bin/evolution"));
        c.insert("icon", "app");
        c.insert("choices", QVariantList{QVariantMap{{"action", "deny"}, {"label", tr("Don’t Allow")}},
                                         QVariantMap{{"action", "once"}, {"label", tr("Allow Once")}},
                                         QVariantMap{{"action", "always"}, {"label", tr("Always Allow")}, {"primary", true}}});
    } else if (kind == "oldpassword") {
        c.insert("title", tr("Your login password was changed"));
        c.insert("message", tr("Type the password you used before. Your keyring opens with it once, and from then on with your new login password."));
        c.insert("detail", tr("Asked by /usr/bin/zirah-mail"));
        c.insert("fields", QStringList{"password"});
        c.insert("labels", QVariantMap{{"password", tr("Previous password")}});
        c.insert("primary", tr("Open"));
        c.insert("secondary", tr("Start a New Keyring…"));
    } else if (kind == "export") {
        c.insert("title", tr("Passwords wants to export your passwords"));
        c.insert("message", tr("Everything in your keyring is saved to “Passwords 2026-11-30.zirahkeys”, encrypted with a passphrase you choose. You’ll need it to import the file on your new computer; without it nobody can read the file."));
        c.insert("detail", tr("Asked by /usr/bin/zirah-passwords"));
        c.insert("fields", QStringList{"password", "passphrase", "repeat"});
        c.insert("primary", tr("Export"));
        c.insert("icon", "export");
    } else if (kind == "import") {
        c.insert("title", tr("Passwords wants to import passwords"));
        c.insert("message", tr("Type the passphrase “Passwords 2026-11-30.zirahkeys” was exported with."));
        c.insert("detail", tr("Asked by /usr/bin/zirah-passwords"));
        c.insert("fields", QStringList{"passphrase"});
        c.insert("primary", tr("Import"));
        c.insert("icon", "import");
    } else if (kind.startsWith("passkey")) {
        loadPasskeyDemo(kind, c);
    } else {   // reset
        c.insert("kind", "reset");
        c.insert("title", tr("Start a new keyring?"));
        c.insert("message", tr("Your saved passwords are set aside, still locked with your previous password, in case you remember it. The new keyring opens with your login password."));
        c.insert("detail", tr("Asked by /usr/bin/zirah-mail"));
        c.insert("primary", tr("Start New Keyring"));
        c.insert("danger", true);
    }
    // "reask:finger[:missed]": Passwords' question with a finger (canvas board Fingerprints, step Passwords)
    if (spec.section(':', 1, 1) == "finger") {
        c.insert("finger", true);
        c.insert("title", tr("Show the password for harbourbank.example?"));
        c.insert("message", tr("Touch the reader, or type your login password. Then Passwords and Firefox don’t ask again for 5 minutes."));
        c.insert("detail", tr("Asked by Zirah Passwords"));
        c.insert("app", "Passwords");
        c.insert("primary", tr("Show"));
        m_finger = spec.section(':', 2, 2).isEmpty() ? QStringLiteral("waiting") : spec.section(':', 2, 2);
        m_fingerTries = m_finger == "missed" ? 1 : 0;
    }
    m_card = c;
    m_error.clear();
    if (spec.endsWith(":error")) m_error = tr("That isn’t the password your keyring is locked with.");
}
