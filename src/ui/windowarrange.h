#pragma once
// The Arrange card under a Zirah app's own maximize button (WindowButtons.qml,
// CommandList's Window › Arrange…; the board SnapLayoutsA, 31 Dec 2026). The
// frames Zirah draws for other apps open it by themselves (src/decoration);
// an app that draws its own title bar asks the desktop with Zirah's own
// Wayland protocol (src/desktop-plugin/zirah-window-v1.xml), sealed apps too.
// The desktop opens it only for this app's own window, and only while the
// pointer is on the button or just after a key or a click of the person's.
// The card is the shell's: what's on it (the other windows, for Fill the
// rest) never comes back here.
#include <QObject>
#include <QtQml/qqmlregistration.h>

class QQuickItem;
struct wl_display;
struct wl_event_queue;
struct wl_registry;
struct zirah_window_manager_v1;

class WindowArrange : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // On Zirah's desktop (Wayland); not on the Mac, nor another desktop's X11
    Q_PROPERTY(bool available READ available CONSTANT)

  public:
    explicit WindowArrange(QObject *parent = nullptr);
    ~WindowArrange() override;
    bool available() const;

    /** The card under `button` (the box it takes clicks in); false where the desktop can't open it */
    Q_INVOKABLE bool ask(QQuickItem *button);

    // (the registry's, from Wayland)
    static void global(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version);
    static void globalRemove(void *data, wl_registry *registry, uint32_t name);

  private:
    bool connectOnce();
    bool m_tried = false;
    wl_display *m_display = nullptr;
    wl_event_queue *m_queue = nullptr;
    wl_display *m_wrapper = nullptr;
    wl_registry *m_registry = nullptr;
    zirah_window_manager_v1 *m_manager = nullptr;
};
