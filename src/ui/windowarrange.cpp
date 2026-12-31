#include "windowarrange.h"

#include <QQuickItem>
#include <QQuickWindow>
#include <cmath>

#ifdef ZIRAH_UI_WAYLAND
#include "zirah-window-v1-client-protocol.h"

#include <QGuiApplication>
#include <qpa/qplatformwindow_p.h>
#include <wayland-client.h>

static const wl_registry_listener registryListener = {&WindowArrange::global, &WindowArrange::globalRemove};
#endif

WindowArrange::WindowArrange(QObject *parent) : QObject(parent) {}

bool WindowArrange::available() const
{
#ifdef ZIRAH_UI_WAYLAND
    return QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
#else
    return false;
#endif
}

WindowArrange::~WindowArrange()
{
#ifdef ZIRAH_UI_WAYLAND
    if (m_manager) zirah_window_manager_v1_destroy(m_manager);
    if (m_registry) wl_registry_destroy(m_registry);
    if (m_wrapper) wl_proxy_wrapper_destroy(m_wrapper);
    if (m_queue) wl_event_queue_destroy(m_queue);
#endif
}

void WindowArrange::global(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t)
{
#ifdef ZIRAH_UI_WAYLAND
    auto *self = static_cast<WindowArrange *>(data);
    if (qstrcmp(interface, zirah_window_manager_v1_interface.name) == 0 && !self->m_manager)
        self->m_manager = static_cast<zirah_window_manager_v1 *>(wl_registry_bind(registry, name, &zirah_window_manager_v1_interface, 1));
#else
    Q_UNUSED(data) Q_UNUSED(registry) Q_UNUSED(name) Q_UNUSED(interface)
#endif
}

void WindowArrange::globalRemove(void *, wl_registry *, uint32_t) {}

// The desktop's global, looked for the first time an app asks (most never do)
bool WindowArrange::connectOnce()
{
#ifdef ZIRAH_UI_WAYLAND
    if (m_tried) return m_manager != nullptr;
    m_tried = true;
    auto *app = qGuiApp ? qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>() : nullptr;
    m_display = app ? app->display() : nullptr;
    if (!m_display) return false;
    // Our own queue: our requests never run Qt's event handlers, nor Qt ours
    m_queue = wl_display_create_queue(m_display);
    m_wrapper = static_cast<wl_display *>(wl_proxy_create_wrapper(m_display));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy *>(m_wrapper), m_queue);
    m_registry = wl_display_get_registry(m_wrapper);
    wl_registry_add_listener(m_registry, &registryListener, this);
    wl_display_roundtrip_queue(m_display, m_queue);
    return m_manager != nullptr;
#else
    return false;
#endif
}

bool WindowArrange::ask(QQuickItem *button)
{
#ifdef ZIRAH_UI_WAYLAND
    QQuickWindow *window = button ? button->window() : nullptr;
    if (!window || !connectOnce()) return false;
    auto *wl = window->nativeInterface<QNativeInterface::Private::QWaylandWindow>();
    wl_surface *surface = wl ? wl->surface() : nullptr;
    auto *app = qGuiApp->nativeInterface<QNativeInterface::QWaylandApplication>();
    wl_seat *seat = app ? (app->lastInputSeat() ? app->lastInputSeat() : app->seat()) : nullptr;
    if (!surface || !seat) return false;
    // Its box in the window (a window turned round for a language read from
    // the right is mirrored: both corners, whichever way)
    const QPointF a = button->mapToScene(QPointF(0, 0));
    const QPointF b = button->mapToScene(QPointF(button->width(), button->height()));
    const int x = int(std::floor(std::min(a.x(), b.x()))), y = int(std::floor(std::min(a.y(), b.y())));
    const int w = int(std::ceil(std::abs(b.x() - a.x()))), h = int(std::ceil(std::abs(b.y() - a.y())));
    zirah_window_v1 *one = zirah_window_manager_v1_get_window(m_manager, surface);
    zirah_window_v1_show_arrange(one, seat, app->lastInputSerial(), x, y, w, h);
    zirah_window_v1_destroy(one);
    wl_display_flush(m_display);
    return true;
#else
    Q_UNUSED(button)
    return false;
#endif
}
