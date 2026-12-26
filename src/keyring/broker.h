#pragma once
// The keyring's rules, and the prompts that enforce them:
//
//   login (and apps' collections)
//     Opened at login with the password PAM hands over; stays open for the
//     session. A program may read an item it created; reading another
//     program's item asks "Allow once / Always allow / Don't allow"
//     ("Always" is remembered in the item, by executable path).
//     Zirah's own items are shared by Zirah's own programs: one saved
//     under an org.zirah.* schema (never org.zirah.Passwords) by a Zirah
//     program may be used by any other, without asking (the desktop's
//     professor card and the Ask window keep one AI history key). Both are
//     told by the check in Caller::zirah, not by a path; an item records
//     whether its creator passed it ("creatorZirah"), and one saved before
//     the keyring recorded that counts by its creator's path.
//   passwords
//     The list is readable while login is open; the secrets only after the
//     person types the login password again (the re-ask). That unwraps the
//     collection's secret key and gives the program that asked five minutes
//     ("grace") without asking again. When no program has grace left, the
//     key is wiped from memory, not just marked locked. The grace is kept
//     per program: Passwords being unlocked doesn't let another program read
//     quietly in the same five minutes. Locking the screen or suspending
//     ends every grace.
//   login password changed elsewhere
//     The keyring stays locked with the password PAM handed over kept in
//     secure memory; when something needs the keyring, the person types the
//     old password once and the keys are wrapped with the new one.
#include "callers.h"
#include "fingerlink.h"
#include "keyring.h"
#include "prompter.h"
#include "secure.h"

#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QTimer>

#include <functional>

namespace keyring
{
class Broker : public QObject
{
    Q_OBJECT

  public:
    using Done = std::function<void(bool ok)>;

    Broker(Keyring &keyring, Prompter &prompter, CallerResolver &callers, QObject *parent = nullptr);
    ~Broker() override;
    Keyring &keyring() { return m_keyring; }
    CallerResolver &callers() { return m_callers; }

    /** Make sure the login keyring is open: unlock, set up, or the old password. */
    void ensureOpen(const Caller &caller, Done done);

    // ---- the re-ask for the passwords collection
    bool hasGrace(const Caller &caller) const;
    int graceLeft(const Caller &caller) const;
    int graceSeconds() const { return m_graceSeconds; }
    /**
     * Ask for the login password again, unless this program has grace.
     * purpose: open, show, copy, fill, edit, update, code, export, import,
     * audit, delete, use. `what` is the site or title the prompt names.
     */
    void reask(const Caller &caller, const QString &purpose, const QString &what, Done done);

    // ---- programs reading each other's secrets (login and app collections)
    /** Its own items, the ones the person allowed it, "Allow once", and Zirah's own items for a Zirah program (above). */
    bool mayRead(const Caller &caller, const QString &cid, const QString &iid) const;
    /** The details of an item `caller` saves that say who saved it: "creator" and "creatorZirah". */
    static void setCreator(QJsonObject &meta, const Caller &caller);
    void askAccess(const Caller &caller, const QString &cid, const QString &iid, Done done);
    /** "Allow once" covers one read. */
    void consumeOnce(const Caller &caller, const QString &cid, const QString &iid);

    // ---- export and import passphrases (asked in our own prompt, never on the bus)
    void askExportPassphrase(const Caller &caller, const QString &fileName, std::function<void(SecureBytes)> done);
    /** `attempt` tries a passphrase and returns "" or the error to show. */
    void askImportPassphrase(const Caller &caller, const QString &fileName, std::function<QString(const SecureBytes &)> attempt,
                             Done done);

    // ---- from PAM (control socket)
    // `fromRoot`: the connection was opened by root, which only PAM's module
    // does (control.h). Only then may a hand-off set up a keyring, say the
    // login password changed, change the keyring's password or bring the
    // finger broker's keys; otherwise it may only open the keyring with its
    // password.
    enum HandoffResult { Opened = 0, Created = 1, Mismatch = 2, Failed = 3 };
    HandoffResult handoffUnlock(SecureBytes password, bool fromRoot);
    /** After a finger login: the login key and the passwords key, from the finger broker's sealed copy. */
    HandoffResult handoffKeys(SecureBytes keys, bool fromRoot);
    HandoffResult handoffChange(SecureBytes oldPassword, SecureBytes newPassword, bool fromRoot);
    bool needsOldPassword() const { return !m_pendingLogin.isEmpty(); }
    /** A desktop is there to show prompts on. */
    bool canPrompt() { return m_prompter.available(); }

    /** The program on that bus name left: its cards close, its waits end refused, its one-time reads go. */
    void cancelFor(const QString &busName);

    // ---- for the passkey sheets (passkeys.cpp), which ask the login password in cards of their own
    Prompter &prompter() { return m_prompter; }
    /**
     * The login password typed in such a card: it opens the passwords'
     * secrets and gives this program its five minutes, exactly as the re-ask
     * does. Returns {} when it worked, or {"error": "…"} to show in the card.
     */
    QJsonObject acceptPassword(const Caller &caller, SecureBytes password);
    /** "Alex Morgan" (the account's full name, else its user name), for "Your login password (Alex Morgan)". */
    static QString personName();

  public slots:
    /** End every program's grace and wipe the passwords key (screen locked, suspend, "Lock"). */
    void endGrace();
    void lockAll();

  public:

  signals:
    void graceChanged();

  private:
    struct Waiting
    {
        Caller caller;
        Done done;
        bool passwords = false;     // came for the passwords: the same typing opens them
        QString purpose, what;
    };
    void showUnlock();
    void finishWaiting(bool ok);
    void grant(const Caller &caller);
    void checkGrace();
    QString reaskTitle(const Caller &caller, const QString &purpose, const QString &what) const;
    QJsonObject passwordCheckResult(Keyring::Result r) const;
    // Fingerprint login (fingerlink.h): after the password, derive the keys
    // the finger broker wants; a finger at Passwords' question
    void afterPassword(SecureBytes password, bool login);
    void offerFinger(int promptId, const Caller &caller);
    void handoffRefused();

    Keyring &m_keyring;
    Prompter &m_prompter;
    CallerResolver &m_callers;
    SecureBytes m_pendingLogin;            // the new login password, while the keyring has the old one
    QHash<QString, qint64> m_grace;        // program → end of grace (ms since epoch)
    QHash<QString, qint64> m_once;         // "bus|cid/iid" → until (ms)
    QTimer m_graceTimer;
    int m_graceSeconds = 300;
    QList<Waiting> m_waiting;              // asked while the keyring was locked
    bool m_unlockShowing = false;
    QElapsedTimer m_uptime;
    bool m_handoffSeen = false;
    int m_handoffRefused = 0;              // wrong passwords handed over by the user's programs (see handoffRefused)
    QTimer m_handoffWait;
    SecureBytes m_passwordsKey;            // for a finger at Passwords' question (locked memory)
    FingerLink *m_finger = nullptr;        // the finger broker, while Passwords' question shows
};
}
