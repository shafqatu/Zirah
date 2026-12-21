#pragma once
// The compositor's session lock (ext-session-lock-v1) for Qt windows. Qt has
// no public API for it, so this is a small QtWaylandClient shell integration,
// the same way layer-shell-qt puts windows on the layer shell: each lock
// screen's window gets a lock surface on its output instead of a toplevel.
//
// While the lock is held the compositor shows only the lock surfaces and
// sends input only to them. If this program crashes or is killed, the
// session stays locked (the protocol's rule; Wayfire keeps the outputs
// inhibited), and another zirah-lock can take over.
#include <QObject>
#include <QSize>

class QScreen;
class QWindow;
namespace QtWaylandClient { class QWaylandDisplay; }

namespace zirah_lock
{
class LockIntegration;

class SessionLock : public QObject
{
    Q_OBJECT

  public:
    explicit SessionLock(QObject *parent = nullptr);
    ~SessionLock() override;
    /** Ask the compositor for the lock; false when it isn't offered to this program. */
    bool lock(QWindow *first);
    /** Make this window (not shown yet) a lock surface on its screen. */
    bool attach(QWindow *window);
    /** A real output: not Qt's stand-in while the compositor has none (a lock surface needs one). */
    static bool canCover(QScreen *screen);
    /** Unlock and let go: only after the person proved who they are. */
    void unlock();
    bool isLocked() const { return m_locked; }

  signals:
    /** Every screen is covered: the session is locked. */
    void locked();
    /** The compositor refused (another lock is held) or ended the lock. */
    void finished();

  private:
    friend class LockObject;
    LockIntegration *m_integration = nullptr;
    QtWaylandClient::QWaylandDisplay *m_display = nullptr;
    bool m_locked = false;
};
}
