#include "inhibit.h"
#include "dbustypes.h"
#include "requests.h"

#include "idle-inhibit-unstable-v1-client-protocol.h"

#include <QDBusConnection>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QGuiApplication>
#include <QPointer>
#include <wayland-client.h>

namespace portal
{
static const wl_registry_listener registryListener = {&InhibitPortal::global, &InhibitPortal::globalRemove};

// One app's hold, at the request path xdg-desktop-portal gave: it ends when
// the portal closes the request (the app let go, or quit)
class InhibitHold : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.impl.portal.Request")

  public:
    InhibitHold(InhibitPortal *portal, const QString &path, uint flags, const QString &who, const QString &why)
        : QObject(portal), m_portal(portal), m_path(path), m_flags(flags)
    {
        if (m_flags & 4) m_sleep = takeLock(QStringLiteral("sleep"), who, why);
        if (m_flags & 8) {
            m_idle = takeLock(QStringLiteral("idle"), who, why);
            m_portal->holdIdle(true);
        }
        if (m_flags & 4) ++m_portal->m_sleepHolds;
        m_exported = m_portal->m_ctx->portal.bus.registerObject(m_path, this, QDBusConnection::ExportAllSlots);
        if (!m_exported) qWarning("xdg-desktop-portal-zirah-apps: can't export inhibit request %s", qPrintable(m_path));
    }
    ~InhibitHold() override { release(); }

  public slots:
    void Close()
    {
        release();
        deleteLater();
    }

  private:
    static QDBusUnixFileDescriptor takeLock(const QString &what, const QString &who, const QString &why)
    {
        QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.login1"), QStringLiteral("/org/freedesktop/login1"),
                                                        QStringLiteral("org.freedesktop.login1.Manager"), QStringLiteral("Inhibit"));
        m << what << who << (why.isEmpty() ? QStringLiteral("Asked through the portal") : why) << QStringLiteral("block");
        const QDBusReply<QDBusUnixFileDescriptor> r = QDBusConnection::systemBus().call(m, QDBus::Block, 3000);
        if (r.isValid() && r.value().isValid()) return r.value();
        qWarning("xdg-desktop-portal-zirah-apps: no %s lock for %s: %s", qPrintable(what), qPrintable(who),
                 r.isValid() ? "no file descriptor" : qPrintable(r.error().message()));
        return {};
    }
    void release()
    {
        if (m_released) return;
        m_released = true;
        m_sleep = QDBusUnixFileDescriptor();   // closing the descriptor ends logind's lock
        m_idle = QDBusUnixFileDescriptor();
        if (m_flags & 8) m_portal->holdIdle(false);
        if (m_flags & 4) --m_portal->m_sleepHolds;
        if (m_exported) {
            m_portal->m_ctx->portal.bus.unregisterObject(m_path);
            m_exported = false;
        }
    }
    InhibitPortal *m_portal;
    QString m_path;
    uint m_flags;
    QDBusUnixFileDescriptor m_sleep, m_idle;
    bool m_exported = false;
    bool m_released = false;
};

InhibitPortal::InhibitPortal(AppsContext *ctx, QObject *parent) : QObject(parent), m_ctx(ctx)
{
    auto *app = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
    m_display = app ? app->display() : nullptr;
    if (!m_display) return;
    // Our own queue: our requests never run Qt's event handlers, nor Qt ours
    m_queue = wl_display_create_queue(m_display);
    m_wrapper = static_cast<wl_display *>(wl_proxy_create_wrapper(m_display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_wrapper), m_queue);
    m_registry = wl_display_get_registry(m_wrapper);
    wl_registry_add_listener(m_registry, &registryListener, this);
    wl_display_roundtrip_queue(m_display, m_queue);
}

InhibitPortal::~InhibitPortal()
{
    if (m_inhibitor) zwp_idle_inhibitor_v1_destroy(static_cast<zwp_idle_inhibitor_v1 *>(m_inhibitor));
    if (m_surface) wl_surface_destroy(m_surface);
    if (m_manager) zwp_idle_inhibit_manager_v1_destroy(m_manager);
    if (m_compositor) wl_compositor_destroy(m_compositor);
    if (m_registry) wl_registry_destroy(m_registry);
    if (m_wrapper) wl_proxy_wrapper_destroy(m_wrapper);
    if (m_queue) wl_event_queue_destroy(m_queue);
}

void InhibitPortal::global(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t)
{
    auto *self = static_cast<InhibitPortal *>(data);
    if (qstrcmp(interface, zwp_idle_inhibit_manager_v1_interface.name) == 0 && !self->m_manager)
        self->m_manager = static_cast<zwp_idle_inhibit_manager_v1 *>(wl_registry_bind(registry, name, &zwp_idle_inhibit_manager_v1_interface, 1));
    else if (qstrcmp(interface, wl_compositor_interface.name) == 0 && !self->m_compositor)
        self->m_compositor = static_cast<wl_compositor *>(wl_registry_bind(registry, name, &wl_compositor_interface, 1));
}

void InhibitPortal::globalRemove(void *, wl_registry *, uint32_t) {}

void InhibitPortal::holdIdle(bool on)
{
    m_idleHolds += on ? 1 : -1;
    if (!m_display || !m_manager || !m_compositor) return;
    if (m_idleHolds > 0 && !m_inhibitor) {
        // A surface of our own that is never shown: Wayfire counts inhibitors,
        // not windows, so the screen stays on while any app holds on
        if (!m_surface) m_surface = wl_compositor_create_surface(m_compositor);
        m_inhibitor = zwp_idle_inhibit_manager_v1_create_inhibitor(m_manager, m_surface);
        wl_display_flush(m_display);
    } else if (m_idleHolds <= 0 && m_inhibitor) {
        zwp_idle_inhibitor_v1_destroy(static_cast<zwp_idle_inhibitor_v1 *>(m_inhibitor));
        m_inhibitor = nullptr;
        m_idleHolds = 0;
        wl_display_flush(m_display);
    }
}

QVariantMap InhibitPortal::holds() const
{
    return {{QStringLiteral("sleep"), m_sleepHolds}, {QStringLiteral("idle"), m_idleHolds}, {QStringLiteral("wayland"), m_inhibitor != nullptr}};
}

void InhibitPortal::inhibit(const QDBusMessage &call, const QString &handle, const QString &appId, uint flags, const QVariantMap &options)
{
    if (!acceptNow(m_ctx->portal, call)) return;
    const QString who = appName(appId);
    new InhibitHold(this, handle, flags, who.isEmpty() ? QStringLiteral("An app") : who, options.value(QStringLiteral("reason")).toString());
}

uint InhibitPortal::createMonitor(const QDBusMessage &call, const QString &, const QString &sessionHandle, const QString &appId)
{
    if (!acceptNow(m_ctx->portal, call)) return Failed;
    auto *session = new Session(m_ctx->portal.bus, sessionHandle, appId, this);
    if (!session->exported()) {
        session->deleteLater();
        return Failed;
    }
    // Running; Zirah doesn't ask apps before logging out, so it stays so
    const QDBusObjectPath path(sessionHandle);
    QMetaObject::invokeMethod(this, [this, path] {
        emit stateChanged(path, {{QStringLiteral("screensaver-active"), false}, {QStringLiteral("session-state"), 1u}});
    }, Qt::QueuedConnection);
    return Success;
}
}

#include "inhibit.moc"
