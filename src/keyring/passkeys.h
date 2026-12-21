#pragma once
// Passkeys in the keyring: saving one for a site, signing in with one, and
// the Zirah-drawn sheets that ask (they are cards of zirah-keyring-prompt,
// a process of its own, like every other keyring question).
//
// The rules:
//   - The site is the browser's, never the page's: the caller (the Firefox
//     add-on's bridge) passes the origin Firefox reported for the frame; the
//     RP ID is checked against it here (passkey::checkSite) and the client
//     data the site verifies is built here from that origin.
//   - The private key is made, kept and used only here. Nothing returns it.
//   - Saving always asks for the login password (the person's rule).
//   - Signing in follows the passwords' rule: the login password, then not
//     again for five minutes for that program (the broker's grace). The sheet
//     still shows, to pick the account and press Sign in, except when the
//     person already picked the passkey in Firefox's fill list.
//   - The signature counter is always 0 (the user's choice, as Apple and Google
//     do), so a copy moved with the locked export is never refused as a clone.
//   - "Other ways…" hands the request back (UseBrowser: Firefox's own WebAuthn
//     for security keys; UsePassword: the site's password).
#include "broker.h"
#include "callers.h"
#include "secure.h"

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QVariantMap>

#include <functional>

namespace keyring
{
class Passkeys : public QObject
{
    Q_OBJECT

  public:
    /** error: "" or the org.zirah.Keyring.Error suffix (Cancelled, UseBrowser…); result: what the add-on needs. */
    struct Outcome
    {
        QString error, message;
        QJsonObject result;
    };
    using Reply = std::function<void(const Outcome &)>;

    explicit Passkeys(Broker &broker, QObject *parent = nullptr);

    /** The passkeys a page from `origin` may use for `rpId` ("" = its own host): no secrets, no prompt. */
    QList<QVariantMap> listFor(const QString &origin, const QString &rpId, QString *error);
    /** navigator.credentials.create(): the Save sheet, then a new key pair. */
    void create(const Caller &caller, const QJsonObject &request, Reply reply);
    /** navigator.credentials.get(): the Sign in sheet (or none, see above), then a signature. */
    void get(const Caller &caller, const QJsonObject &request, Reply reply);
    /** The page gave up (AbortSignal, closed tab): close its sheet. */
    void cancel(const Caller &caller, const QString &token);

  private:
    struct Request;
    bool parse(const QJsonObject &in, bool creating, Request *r, Outcome *bad) const;
    QList<const Item *> passkeysFor(const QString &rpId) const;
    QJsonObject accountsCard(const Caller &caller, const Request &r, const QList<const Item *> &items, const QString &selected,
                             bool needPassword) const;
    QJsonObject saveCard(const Caller &caller, const Request &r, const QString &replaces) const;
    QJsonObject otherCard(const Caller &caller, const Request &r, bool creating, bool noPasskey) const;
    QString detailFor(const Caller &caller) const;
    /** "Use Firefox’s own security key sign-in", or the Chrome-type browser's, for a key or a phone */
    QString useBrowserText(const Caller &caller, const QString &action) const;
    Outcome signWith(const Request &r, const QString &itemId);
    Outcome makePasskey(const Caller &caller, const Request &r, const QString &replaces);
    void track(const Caller &caller, const QString &token, int promptId);
    void untrack(const QString &token);

    Broker &m_broker;
    Keyring &m_keyring;
    QHash<QString, QPair<QString, int>> m_open;   // token → (bus name, prompt id)
    QSet<QString> m_cancelled;                     // tokens cancelled before their sheet showed
};
}
