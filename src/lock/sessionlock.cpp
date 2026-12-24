#include "sessionlock.h"

#include "qwayland-ext-session-lock-v1.h"

#include <QtWaylandClient/private/qwaylanddisplay_p.h>
#include <QtWaylandClient/private/qwaylandscreen_p.h>
#include <QtWaylandClient/private/qwaylandshellintegration_p.h>
#include <QtWaylandClient/private/qwaylandshellsurface_p.h>
#include <QtWaylandClient/private/qwaylandshmbackingstore_p.h>
#include <QtWaylandClient/private/qwaylandwindow_p.h>

#include <QScreen>
#include <QWindow>
#include <QtMath>

#include <memory>
#include <wayland-client-protocol.h>

namespace zirah_lock
{
// The lock itself: "locked" once every output shows a lock surface,
// "finished" when the compositor refuses or ends it
class LockObject : public QtWayland::ext_session_lock_v1
{
  public:
    LockObject(::ext_session_lock_v1 *object, SessionLock *owner) : QtWayland::ext_session_lock_v1(object), m_owner(owner) {}

  protected:
    void ext_session_lock_v1_locked() override
    {
        m_owner->m_locked = true;
        emit m_owner->locked();
    }
    void ext_session_lock_v1_finished() override { emit m_owner->finished(); }

  private:
    SessionLock *m_owner;
};

// One window as the lock surface of its output: sized by the compositor
class LockSurface : public QtWaylandClient::QWaylandShellSurface, public QtWayland::ext_session_lock_surface_v1
{
  public:
    LockSurface(LockObject *lock, QtWaylandClient::QWaylandWindow *window) : QWaylandShellSurface(window)
    {
        QtWaylandClient::QWaylandScreen *screen = window->waylandScreen();
        init(lock->get_lock_surface(window->wlSurface(), screen ? screen->output() : nullptr));
        // Qt commits a new window's surface once at the end of initWindow,
        // before any configure and without a buffer: fine for an ordinary
        // window, a protocol error for a lock surface ("committed with a null
        // buffer", and the compositor drops us, leaving the session locked).
        // So take the first configure now and put a black buffer of that size
        // on the surface: Qt's commit carries it, Qt's own frames replace it.
        m_constructing = true;
        window->display()->forceRoundTrip();
        m_constructing = false;
        if (m_configured) {
            // With fractional scaling (the compositor has a viewporter and
            // fractional-scale-v1, as Wayfire does) Qt draws buffers of any
            // size and lets a viewport fit them; it never sets a buffer scale.
            // But Qt makes that viewport only after this constructor, and the
            // screen's scale already came in the round trip above: Qt, without
            // its viewport yet, set the surface's buffer scale to it rounded up
            // (3 for 2.25) and nothing sets it back. Its 3420x2147 frames for a
            // 1520x954 screen then aren't divisible by 3: a protocol error, the
            // lock screen dropped and the session locked behind Wayfire's crash
            // picture (11 December 2026). So: buffer scale 1 here, and the
            // placeholder at exactly the configured size.
            QtWaylandClient::QWaylandDisplay *display = window->display();
            const bool fractional = display->viewporter() && display->fractionalScaleManager();
            if (fractional && wl_proxy_get_version(reinterpret_cast<wl_proxy *>(window->wlSurface())) >= 3)
                wl_surface_set_buffer_scale(window->wlSurface(), 1);
            const int scale = fractional ? 1 : qMax(1, qCeil(window->scale()));
            m_placeholder.reset(new QtWaylandClient::QWaylandShmBuffer(display, m_pending * scale, QImage::Format_ARGB32, scale));
            m_placeholder->image()->fill(Qt::black);
            wl_surface_attach(window->wlSurface(), m_placeholder->buffer(), 0, 0);
            wl_surface_damage(window->wlSurface(), 0, 0, m_pending.width(), m_pending.height());
            QMetaObject::invokeMethod(this, [this] {
                this->window()->resizeFromApplyConfigure(m_pending);
                this->window()->sendRecursiveExposeEvent();
            }, Qt::QueuedConnection);
        }
    }
    ~LockSurface() override { destroy(); }
    bool isExposed() const override { return m_configured; }
    void applyConfigure() override
    {
        // (Qt calls this between two frames, with its resize lock held: see the configure below)
        window()->resizeFromApplyConfigure(m_pending);
        if (m_unacked) {
            ack_configure(m_serial);
            m_unacked = false;
        }
    }

  protected:
    void ext_session_lock_surface_v1_configure(uint32_t serial, uint32_t width, uint32_t height) override
    {
        m_pending = QSize(int(width), int(height));
        if (!m_configured) {
            ack_configure(serial);
            m_configured = true;
            // (inside the constructor's round trip the window isn't ready yet: see there)
            if (m_constructing) return;
            window()->resizeFromApplyConfigure(m_pending);
            window()->sendRecursiveExposeEvent();
        } else {
            // A later size (the screen's resolution or scale changed) is acked only once the
            // window has it. After an ack every commit must have the acked size, or the
            // compositor ends the lock surface ("committed surface dimensions do not match
            // last acked configure") and the session stays locked behind Wayfire's crash
            // picture. Acked at once, as before, Qt still drew a frame at the old size: a scale
            // change redraws at once, before the new size is applied (24 December 2026). Qt
            // applies it between frames (applyConfigure above), and with fractional scaling
            // the window's viewport takes the new size right then, so from the ack on every
            // commit has it. Of several sizes in a row only the last is acked (the protocol
            // allows that).
            m_serial = serial;
            m_unacked = true;
            window()->applyConfigureWhenPossible();
        }
    }

  private:
    QSize m_pending;
    uint32_t m_serial = 0;
    bool m_configured = false, m_constructing = false, m_unacked = false;
    std::unique_ptr<QtWaylandClient::QWaylandShmBuffer> m_placeholder;   // the first commit's buffer
};

class LockIntegration : public QtWaylandClient::QWaylandShellIntegrationTemplate<LockIntegration>,
                        public QtWayland::ext_session_lock_manager_v1
{
  public:
    LockIntegration() : QWaylandShellIntegrationTemplate<LockIntegration>(1) {}
    ~LockIntegration() override
    {
        if (isInitialized()) QtWayland::ext_session_lock_manager_v1::destroy();
    }
    QtWaylandClient::QWaylandShellSurface *createShellSurface(QtWaylandClient::QWaylandWindow *window) override
    {
        // Never a lock surface without an output: libwayland can't send that
        // request and drops the connection, and the lock with it
        QtWaylandClient::QWaylandScreen *screen = window->waylandScreen();
        if (!m_lock || !screen || !screen->output()) return nullptr;
        return new LockSurface(m_lock, window);
    }
    LockObject *m_lock = nullptr;
};

SessionLock::SessionLock(QObject *parent) : QObject(parent) {}

SessionLock::~SessionLock()
{
    // A lock not given back stays: the session remains locked (the protocol's rule)
}

bool SessionLock::lock(QWindow *first)
{
    if (m_integration) return true;
    first->create();
    auto *ww = dynamic_cast<QtWaylandClient::QWaylandWindow *>(first->handle());
    if (!ww) return false;
    auto *integration = new LockIntegration;
    // The compositor's gate offers the global to zirah-lock alone
    if (!integration->initialize(ww->display())) {
        delete integration;
        return false;
    }
    m_integration = integration;
    m_display = ww->display();
    m_integration->m_lock = new LockObject(m_integration->QtWayland::ext_session_lock_manager_v1::lock(), this);
    return true;
}

bool SessionLock::canCover(QScreen *screen)
{
    // Qt's placeholder screen (while there are no outputs) isn't a QWaylandScreen
    auto *ws = screen ? dynamic_cast<QtWaylandClient::QWaylandScreen *>(screen->handle()) : nullptr;
    return ws && ws->output();
}

bool SessionLock::attach(QWindow *window)
{
    if (!m_integration) return false;
    window->create();
    auto *ww = dynamic_cast<QtWaylandClient::QWaylandWindow *>(window->handle());
    if (!ww) return false;
    ww->setShellIntegration(m_integration);
    return true;
}

void SessionLock::unlock()
{
    if (!m_integration || !m_integration->m_lock) {
        qWarning("zirah-lock: no lock to give back");
        return;
    }
    if (!m_locked) qWarning("zirah-lock: unlocking before the compositor said locked");
    m_integration->m_lock->unlock_and_destroy();
    qInfo("zirah-lock: unlock sent");
    m_integration->m_lock = nullptr;   // (the wrapper object is left: the request above destroyed its proxy)
    m_locked = false;
    // Make sure the compositor has it before this program goes
    if (m_display) m_display->forceRoundTrip();
    qInfo("zirah-lock: unlocked");
}
}
