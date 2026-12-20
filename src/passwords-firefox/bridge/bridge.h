#pragma once
// The add-on's requests, checked strictly and answered from the keyring.
// See ../README.md for the message set and the reasons behind each rule.
//
// What the bridge trusts and what it doesn't:
//  - It only ever talks to the add-on (Firefox starts it for allowed_extensions
//    and passes the add-on's id, checked in main.cpp). The add-on takes every
//    site from the browser (the tab's or frame's URL), never from the page.
//  - Still, every message is checked: types, sizes, and the site must be an
//    http(s) origin and nothing else. A login is filled or marked used only
//    when the keyring itself lists it for that site.
//  - Stored passwords leave only in replies to "fill" (and a new password in
//    replies to "generate"). Those replies are written by hand into a buffer
//    that is wiped, not through QJsonObject, which can't be wiped.
//  - Nothing is logged: Firefox shows a host's stderr in its console.
#include "framing.h"
#include "look.h"

#include <keyringclient.h>

#include <QHash>
#include <QJsonObject>
#include <QList>
#include <QObject>
#include <QSet>

#include <functional>

namespace ferrix::passwords
{
class Bridge : public QObject
{
  public:
    static constexpr int kProtocol = 1;
    static constexpr int kMaxPending = 64;

    Bridge(Framing &io, ferrix::keyring::Client &keyring, LookWatcher &look, QObject *parent = nullptr);

    void handle(QByteArray &json);
    void oversized(quint32 length);
    /** shell.json changed: tell the add-on. */
    void lookChanged();

    /** Wipe a string whose buffer may be shared with a copy nobody reads again (see bridge.cpp). */
    static void wipeShared(QString &s);

  private:
    using Done = std::function<void()>;
    using Job = std::function<void(Done done)>;

    // ---- answers
    void ok(qint64 id, const QJsonObject &result = {});
    /** A reply carrying a password: written into a buffer that is wiped afterwards. */
    void okWithSecrets(qint64 id, const QList<QPair<const char *, const QString *>> &fields);
    void fail(qint64 id, const QString &code);
    /** An error before the request was accepted (it was never counted as open). */
    void reject(qint64 id, const QString &code);
    void write(const QJsonObject &message);

    // ---- the keyring's prompt shows one at a time: so does our asking
    void prompting(Job job);
    void runPrompting();

    // ---- the requests
    /** In a Firefox opened just this once: no keyring, only the page in front noted. */
    void once(qint64 id, const QString &type, const QString &origin, bool password);
    void hello(qint64 id);
    void logins(qint64 id, const QString &origin);
    void fill(qint64 id, const QString &origin, const QString &login);
    void markUsed(qint64 id, const QString &origin, const QString &login);
    void checkSave(qint64 id, const QString &origin, const QString &username, QString password);
    void save(qint64 id, const QString &origin, const QString &username, QString password, const QString &title, bool update);
    void neverSave(qint64 id, const QString &origin);
    void generate(qint64 id, int maxLength);
    void unlock(qint64 id);
    void openPasswords(qint64 id);
    void vpn(qint64 id, const QString &token, const QJsonObject &result);
    void passkeys(qint64 id, const QString &origin, const QString &rpId);
    void passkey(qint64 id, const QJsonObject &request, bool creating);
    /** Run `then` with the login when the keyring lists it for origin; fail with notForSite otherwise. */
    void withLogin(qint64 id, const QString &origin, const QString &login,
                   std::function<void(const ferrix::keyring::Login &)> then);

    Framing &m_io;
    ferrix::keyring::Client &m_keyring;
    LookWatcher &m_look;
    const bool m_once;   // FERRIX_ONCE: in a once-locker (src/once)
    QSet<qint64> m_open;   // requests not answered yet
    QList<Job> m_prompts;
    bool m_prompting = false;
};
}
