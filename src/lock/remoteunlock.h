#pragma once
// Zirah Remote's covered screen (src/shell/remotecover.h): someone signs in
// from a paired computer with the right password while this screen is locked,
// and it unlocks for them while its own screens are covered. The shell hands
// that password to this lock screen over a socket of its own
// ($XDG_RUNTIME_DIR/zirah-lock-remote.sock), and it's tried exactly as if it
// had been typed here (PAM "zirah-lock"): no unlock without the password,
// nothing a typed password couldn't do.
//
// Only the protected shell gets in, known by the group it held when it
// connected (trust.hpp, peer_held_group); this lock listens while holding its
// own, and the shell checks that before it sends anything. In order, one
// packet each (src/remote/CONTRACT.md, "Shell ↔ lock screen"):
//   shell: "unlock " and the password
//   lock:  "ok" (PAM said yes; nothing is given back yet), "no", or "busy"
//   shell: "go" (still covered for them: give the session back), else it
//          closes the socket, and nothing is unlocked
//   lock:  "given" once the session is given back, or "no" (it wasn't: lent
//          meanwhile, or the shell went before it was)
#include <QObject>

class LockScreen;
class QSocketNotifier;
class QTimer;

class RemoteUnlock : public QObject
{
    Q_OBJECT
  public:
    explicit RemoteUnlock(LockScreen *lock, QObject *parent = nullptr);
    ~RemoteUnlock() override;
    bool listen();

  private:
    enum class Stage { Asked, Trying, Answered, Going };
    void accept();
    void readable();
    void hangUp();
    bool open() const;

    LockScreen *m_lock;
    int m_fd = -1;
    QByteArray m_path;
    QSocketNotifier *m_notifier = nullptr;
    // The one try at a time
    int m_peer = -1;
    Stage m_stage = Stage::Asked;
    QSocketNotifier *m_peerNotifier = nullptr;
    QTimer *m_wait = nullptr;
};
