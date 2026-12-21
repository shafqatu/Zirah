#pragma once
// The keyring's link to the finger broker in zirah-securityd
// (/run/zirah-finger/pam.sock; src/securityd/fingerbroker.h).
//
//   - After a password login the keyring derives its two keys (Argon2id, the
//     login and the passwords collection's) and, when a finger may log this
//     person in, hands a copy to the broker (KEEP), which keeps it sealed in
//     locked memory until shutdown, 48 hours, 5 misses or any change. A
//     finger login brings it back through PAM ('K' on the control socket),
//     never through this link: the broker gives keys only to greetd.
//   - Passwords' question: the passwords key stays in the keyring's locked
//     memory while logged in, and a finger opens it only when the broker
//     says fprintd matched (OFFER, STATE…, RESULT).
// The broker works out that this is the keyring from the kernel (the
// program's file and uid), not from anything said here.
#include "secure.h"

#include <QObject>
#include <QPointer>
#include <QString>

#include <functional>

class QLocalSocket;

namespace keyring
{
class FingerLink : public QObject
{
    Q_OBJECT

  public:
    explicit FingerLink(QObject *parent = nullptr);
    ~FingerLink() override;

    /** Which keys the broker wants now: login (a finger may log in), passwords (a finger may answer Passwords). */
    static void wants(QObject *context, std::function<void(bool login, bool passwords)> done);
    /** Hand the copy over (login key ‖ passwords key); fire and forget. */
    static void keep(SecureBytes keys);

    /** Start a finger for Passwords' question; offered() follows, then state() lines. */
    void offer(const QString &user);
    /** After state "matched": ask the broker for its word. */
    void result(std::function<void(bool match)> done);
    void stop();
    bool active() const { return m_socket != nullptr; }

  signals:
    void offered(bool ok, const QString &reason);
    /** waiting, retry, missed, matched, password, stopped */
    void state(const QString &state, int tries, const QString &reason);

  private:
    void readable();
    QLocalSocket *m_socket = nullptr;
    QByteArray m_buffer;
    bool m_waitOffer = false;
    std::function<void(bool)> m_result;
};
}
