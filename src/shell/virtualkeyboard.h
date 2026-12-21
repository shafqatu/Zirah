#pragma once
// The shell's virtual keyboard (typing.h): a Wayland connection of its own,
// apart from Qt's, with zwp_virtual_keyboard_v1 on the first seat. The
// compositor's gate (src/capture/gate.cpp) offers that global to
// /usr/bin/zirah-shell, remote desktop and Fcitx only.
//
// Keys are sent with a US keymap of its own (xkbcommon, evdev rules): Ctrl+V
// and the on-screen keyboard's keys outside text boxes. Text boxes get typing
// through Fcitx instead, so this never needs other letters.
#include <QObject>
#include <QStringList>

struct wl_display;
struct wl_registry;
struct wl_seat;
struct zwp_virtual_keyboard_manager_v1;
struct zwp_virtual_keyboard_v1;
struct xkb_context;
struct xkb_keymap;
class QSocketNotifier;

class VirtualKeyboard : public QObject
{
    Q_OBJECT
public:
    explicit VirtualKeyboard(QObject *parent = nullptr);
    ~VirtualKeyboard() override;

    /** Connected and the compositor gave the shell a virtual keyboard. */
    bool ready() const { return m_keyboard != nullptr; }

    /** "ctrl+v", "ctrl+shift+v", "Return", "a", "shift+Tab": modifiers
        (ctrl, shift, alt, super) and one xkb key name, pressed and let go. */
    bool press(const QString &combo);

    // For the registry listener (C callbacks)
    void onGlobal(wl_registry *registry, uint32_t name, const char *interface, uint32_t version);

private:
    void connectToCompositor();
    void dispatch();
    bool sendKeymap();
    bool findKey(uint32_t keysym, uint32_t *evdev, bool *shift) const;

    wl_display *m_display = nullptr;
    wl_registry *m_registry = nullptr;
    wl_seat *m_seat = nullptr;
    zwp_virtual_keyboard_manager_v1 *m_manager = nullptr;
    zwp_virtual_keyboard_v1 *m_keyboard = nullptr;
    QSocketNotifier *m_notifier = nullptr;
    xkb_context *m_xkb = nullptr;
    xkb_keymap *m_keymap = nullptr;
    uint32_t m_shift = 0, m_ctrl = 0, m_alt = 0, m_super = 0;   // modifier masks
};
