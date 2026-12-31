// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The finger broker: "password or finger", and every rule about where and when
// a finger counts, in one place. The screens only draw the ring; a finger
// counts only when fprintd tells this service it matched (fingers.h).
//
// Who asks:
//   - pam_zirah_finger (src/securityd/pam), one PAM step in greetd's,
//     polkit's and the lock screen's stacks, over /run/zirah-finger/pam.sock;
//   - the keyring, for Passwords' question, over the same socket;
//   - Control Panel › Users and Hardware, on the system bus
//     (org.zirah.Security.Fingers1 at /org/zirah/Security/Fingers).
// The place is worked out from who is connected (SO_PEERCRED and the
// program's file), never taken from what the caller says:
//   login      greetd (root)
//   admin      polkit-agent-helper-1 (root) started by the shell of a local,
//              active session
//   lock       zirah-lock-auth started by zirah-lock, as the person
//   passwords  zirah-keyring, as the person
//
// The rules (Standard; at Strict only the lock screen):
//   - never the disk at start-up (no Zirah runs then) and never the first
//     login after a start: everything here is kept in memory only, so after
//     a start, or a restart of this service, the password comes first;
//   - the password again after 48 hours without it (boot time, so suspend
//     counts and the clock can't be turned back), 5 misses in a row
//     anywhere, and any change to someone's fingers, the reader, their
//     password or the level;
//   - 3 tries per question;
//   - not while the lid is closed (the reader is under it), not while
//     someone watches or controls the screen from another computer, never
//     SSH, never for adding or removing fingers or turning a place on (the
//     password-only window below);
//   - each person's own places (lock screen, logging in, administrator
//     questions, Passwords) and the computer's switch.
//
// The keyring's sealed copy: after the first password login the keyring
// hands this service its two keys (derived from the password with Argon2id,
// never the password); they're kept sealed (AES-256-GCM with a key made at
// start) in locked, never-dumped memory, and handed back only to greetd's PAM
// step after a finger there matched, which passes them to the person's
// own keyring the way the password is passed (src/keyring/pam/handoff.h).
// Wiped at shutdown, after 48 hours, 5 misses, or any of the changes above.
#include "quickmethod.h"

#include <QByteArray>
#include <QDBusContext>
#include <QDBusMessage>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QLocalServer>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QTimer>

#include <functional>
#include <sys/types.h>

class FingerMethod;
class QLocalSocket;

class FingerBroker : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Security.Fingers1")

public:
    using LevelFn = std::function<QString()>;
    // remote: someone sees this screen from another computer now (Zirah Remote, remote.h)
    using RemoteFn = std::function<bool()>;
    explicit FingerBroker(LevelFn level, RemoteFn remote, QObject *parent = nullptr);
    // Travel mode's lock: passwords only for this person, sign-in and lock screen too
    std::function<bool(uint)> rests;
    ~FingerBroker() override;
    bool start();
    /** The level changed (Service::SetLevel): the password comes first again for everyone. */
    void levelChanged();

    static constexpr int kTries = 3, kMissesInRow = 5, kMaxFingers = 5;
    static constexpr qint64 kPasswordHours = 48;

public slots:
    // ---- Control Panel (the caller's own, unless said otherwise)
    /** Everything Users and Hardware show (JSON). */
    QString Status();
    /** Administrators: everyone's fingers and when they were last used (JSON array). */
    QString People();
    /** The last 30 days: the caller's own, an administrator's everyone's (JSON array). */
    QString Log();
    /** A place on or off: lock, login, admin, passwords. Turning one on asks the password. */
    void SetPlace(const QString &place, bool on);
    /** The computer's switch (administrator's password). Off wipes everything kept. */
    void SetComputer(bool on);
    /** Add a finger after the password; returns a token whose Enroll signals follow. */
    QString FingerEnroll(const QString &finger, const QString &name);
    void FingerEnrollStop(const QString &token);
    void FingerRename(const QString &finger, const QString &name);
    /** One finger, or "" for all of them (the password, never a finger). */
    void FingerRemove(const QString &finger);
    /** An administrator removes someone else's fingers (never adds them). */
    void FingerRemoveOf(const QString &user);
    /** Check one of your own fingers without signing in or counting a miss; State signals follow. */
    QString Test();
    void TestStop(const QString &token);
    /** The person's password on the shell's card, never a finger: fingers work again after a different reader or a start. */
    void UsePassword();

signals:
    /** A finger's progress, for the screen showing it: waiting, retry, missed, matched, password, stopped. */
    void State(const QString &token, const QString &state, const QString &json);
    /** Adding a finger: touch, retry, done, failed. */
    void Enroll(const QString &token, const QString &state, const QString &json);
    void Changed();

private:
    struct Peer {
        pid_t pid = 0;
        uid_t uid = uid_t(-1);
        QString exe, place;      // place "" when it may not ask
    };
    struct Person {
        qint64 lastPassword = 0;     // boot-time seconds of the last trusted password; 0 = not since the start
        QString why;                 // why the password comes first again ("" = the start)
        qint64 passwordLoginAt = 0;  // the last password login (the keyring may hand its copy over then)
        int misses = 0;              // in a row, anywhere
        bool resting = false;        // 5 misses: until the password
        QString hardware;            // the reader at the last password
        QByteArray copy;             // the keyring's keys, sealed; empty = none
        QByteArray shadow;           // SHA-256 of the password's line in /etc/shadow
    };
    struct Check {
        QString token, user, place, state, ticket;
        uid_t uid = uid_t(-1);
        pid_t pid = 0;
        QPointer<QLocalSocket> socket;   // the PAM step or the keyring; null for Test
        int tries = 0;
        qint64 created = 0, matchedAt = 0, startedMs = 0;
        bool released = false, ended = false;
    };
    struct Conn {
        Peer peer;
        QByteArray buffer;
        QString token;           // its check
        QString passwordUser;    // "PASSED" was already said
    };

    // the socket
    void accept();
    void readable(QLocalSocket *s);
    bool handleLine(QLocalSocket *s, Conn &c, const QByteArray &line);
    void send(QLocalSocket *s, const QByteArray &line, const QByteArray &payload = {});
    Peer identify(QLocalSocket *s) const;

    // the rules
    QString why(const QString &user, uid_t uid, const QString &place);
    QString startCheck(const QString &user, uid_t uid, const QString &place, QLocalSocket *socket, pid_t pid);
    void runNext();
    void endCheck(Check &c, const QString &state, const QString &reason = {});
    Check *find(const QString &token);
    Check *active();
    void emitState(const Check &c, const QString &state, const QJsonObject &extra = {});
    void passwordUsed(const QString &user, uid_t uid, const QString &place);
    void forget(const QString &user, const QString &why);      // the password comes first again
    void forgetAll(const QString &why);
    void wipe(Person &p);
    void checkShadow();
    void tick();
    bool remoteViewing() const;
    bool lidClosed() const;
    bool admin(uid_t uid) const;

    // sealing the keyring's copy
    QByteArray seal(const QByteArray &plain);
    QByteArray unseal(const QByteArray &sealed);

    // the files: the computer's switch, each person's fingers and places, the log
    QJsonObject record(const QString &user) const;
    void saveRecord(const QString &user, const QJsonObject &r);
    bool placeOn(const QString &user, const QString &place) const;
    void log(const QString &user, const QString &place, const QString &how, const QString &note = {});
    QJsonArray readLog() const;

    // the bus
    // The caller's uid, or kNoCaller when the bus can't say (never 0 then)
    static constexpr uid_t kNoCaller = uid_t(-1);
    uid_t callerUid() const;
    QString callerUser() const;
    /** polkit first; then `then`, and the reply (with `reply`'s values, for a method that returns one). */
    void authorize(const QString &action, bool passwordOnly, std::function<void()> then, const QVariantList &reply = {});

    LevelFn m_level;
    RemoteFn m_remote;
    FingerMethod *m_finger = nullptr;
    QuickMethod *m_method = nullptr;      // the one kind there is today
    QLocalServer m_server;
    QHash<QLocalSocket *, Conn> m_conns;
    QList<Check> m_checks;                // newest last; the newest open one has the reader
    QString m_running;                    // the check the method is working on
    QHash<QString, Person> m_people;      // by user name, memory only
    bool m_on = true;
    QString m_lastHardware;               // the reader as last seen
    bool m_hardwareSeen = false;
    QSet<uid_t> m_checkingPassword;       // a lock screen's password being checked, per person
    int m_passwordOnly = 0;               // polkit questions this service asked that a finger mustn't answer
    unsigned char *m_key = nullptr;       // the sealing key (locked memory)
    QTimer m_tick;
    QString m_enrollToken, m_enrollUser, m_enrollFinger, m_enrollName;
};
