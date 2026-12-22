#include "virtualkeyboard.h"

#include "virtual-keyboard-unstable-v1-client-protocol.h"

#include <QDateTime>
#include <QDebug>
#include <QSocketNotifier>
#include <algorithm>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>

namespace {
void global(void *data, wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
    static_cast<VirtualKeyboard *>(data)->onGlobal(registry, name, interface, version);
}
void globalRemove(void *, wl_registry *, uint32_t) {}
const wl_registry_listener registryListener = {global, globalRemove};

uint32_t nowMs()
{
    return uint32_t(QDateTime::currentMSecsSinceEpoch() & 0xffffffff);
}
}   // namespace

VirtualKeyboard::VirtualKeyboard(QObject *parent) : QObject(parent)
{
    connectToCompositor();
}

VirtualKeyboard::~VirtualKeyboard()
{
    delete m_notifier;
    if (m_keyboard) zwp_virtual_keyboard_v1_destroy(m_keyboard);
    if (m_manager) zwp_virtual_keyboard_manager_v1_destroy(m_manager);
    if (m_seat) wl_seat_destroy(m_seat);
    if (m_registry) wl_registry_destroy(m_registry);
    if (m_display) wl_display_disconnect(m_display);
    if (m_keymap) xkb_keymap_unref(m_keymap);
    if (m_xkb) xkb_context_unref(m_xkb);
}

void VirtualKeyboard::onGlobal(wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
    if (!strcmp(interface, wl_seat_interface.name) && !m_seat)
        m_seat = static_cast<wl_seat *>(wl_registry_bind(registry, name, &wl_seat_interface, std::min(version, 5u)));
    else if (!strcmp(interface, zwp_virtual_keyboard_manager_v1_interface.name))
        m_manager = static_cast<zwp_virtual_keyboard_manager_v1 *>(
            wl_registry_bind(registry, name, &zwp_virtual_keyboard_manager_v1_interface, 1));
}

void VirtualKeyboard::connectToCompositor()
{
    // A connection of its own (WAYLAND_DISPLAY, as Qt's): the gate checks
    // this one like any other, by the program at its other end
    m_display = wl_display_connect(nullptr);
    if (!m_display) {
        qWarning() << "zirah-shell: virtual keyboard: no Wayland display";
        return;
    }
    m_registry = wl_display_get_registry(m_display);
    wl_registry_add_listener(m_registry, &registryListener, this);
    wl_display_roundtrip(m_display);
    if (!m_seat || !m_manager) {
        qWarning() << "zirah-shell: virtual keyboard: the compositor didn't offer one (zirah-capture's gate)";
        return;
    }
    m_keyboard = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(m_manager, m_seat);
    if (!sendKeymap()) {
        zwp_virtual_keyboard_v1_destroy(m_keyboard);
        m_keyboard = nullptr;
        return;
    }
    wl_display_roundtrip(m_display);
    // Nothing comes back but errors; read them so the connection keeps flowing
    m_notifier = new QSocketNotifier(wl_display_get_fd(m_display), QSocketNotifier::Read, this);
    connect(m_notifier, &QSocketNotifier::activated, this, &VirtualKeyboard::dispatch);
}

void VirtualKeyboard::dispatch()
{
    if (wl_display_dispatch(m_display) < 0) {
        qWarning() << "zirah-shell: virtual keyboard: the connection broke";
        m_notifier->setEnabled(false);
        if (m_keyboard) zwp_virtual_keyboard_v1_destroy(m_keyboard);
        m_keyboard = nullptr;
    }
}

bool VirtualKeyboard::sendKeymap()
{
    m_xkb = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!m_xkb) return false;
    const xkb_rule_names names = {"evdev", "pc105", "us", "", ""};
    m_keymap = xkb_keymap_new_from_names(m_xkb, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (!m_keymap) return false;
    char *text = xkb_keymap_get_as_string(m_keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
    if (!text) return false;
    const size_t size = strlen(text) + 1;
    const int fd = memfd_create("zirah-shell-keymap", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    bool ok = fd >= 0 && ftruncate(fd, off_t(size)) == 0;
    for (size_t done = 0; ok && done < size;) {
        const ssize_t n = write(fd, text + done, size - done);
        ok = n > 0;
        done += ok ? size_t(n) : 0;
    }
    free(text);
    if (ok) {
        fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
        zwp_virtual_keyboard_v1_keymap(m_keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, uint32_t(size));
    }
    if (fd >= 0) close(fd);
    const auto mask = [this](const char *name) {
        const xkb_mod_index_t i = xkb_keymap_mod_get_index(m_keymap, name);
        return i == XKB_MOD_INVALID ? 0u : (1u << i);
    };
    m_shift = mask(XKB_MOD_NAME_SHIFT);
    m_ctrl = mask(XKB_MOD_NAME_CTRL);
    m_alt = mask(XKB_MOD_NAME_ALT);
    m_super = mask(XKB_MOD_NAME_LOGO);
    return ok;
}

bool VirtualKeyboard::findKey(uint32_t keysym, uint32_t *evdev, bool *shift) const
{
    const xkb_keycode_t min = xkb_keymap_min_keycode(m_keymap), max = xkb_keymap_max_keycode(m_keymap);
    for (int level = 0; level < 2; ++level) {
        for (xkb_keycode_t code = min; code <= max; ++code) {
            const xkb_keysym_t *syms = nullptr;
            const int n = xkb_keymap_key_get_syms_by_level(m_keymap, code, 0, level, &syms);
            for (int i = 0; i < n; ++i) {
                if (syms[i] == keysym) {
                    *evdev = code - 8;
                    *shift = level == 1;
                    return true;
                }
            }
        }
    }
    return false;
}

bool VirtualKeyboard::press(const QString &combo)
{
    if (!m_keyboard) return false;
    uint32_t mods = 0;
    QString keyName;
    const QStringList parts = combo.split(QLatin1Char('+'));
    for (int i = 0; i < parts.size(); ++i) {
        const QString p = parts.at(i).trimmed();
        const QString low = p.toLower();
        const bool last = i == parts.size() - 1;
        if (!last && (low == QLatin1String("ctrl") || low == QLatin1String("control"))) mods |= m_ctrl;
        else if (!last && low == QLatin1String("shift")) mods |= m_shift;
        else if (!last && low == QLatin1String("alt")) mods |= m_alt;
        else if (!last && (low == QLatin1String("super") || low == QLatin1String("logo"))) mods |= m_super;
        else keyName = p.isEmpty() && last ? QStringLiteral("plus") : p;
    }
    if (keyName.isEmpty()) return false;
    xkb_keysym_t sym = xkb_keysym_from_name(keyName.toUtf8().constData(), XKB_KEYSYM_NO_FLAGS);
    if (sym == XKB_KEY_NoSymbol) sym = xkb_keysym_from_name(keyName.toUtf8().constData(), XKB_KEYSYM_CASE_INSENSITIVE);
    if (sym == XKB_KEY_NoSymbol && keyName.size() == 1) sym = xkb_utf32_to_keysym(keyName.at(0).unicode());
    uint32_t code = 0;
    bool shift = false;
    if (sym == XKB_KEY_NoSymbol || !findKey(sym, &code, &shift)) {
        qWarning() << "zirah-shell: virtual keyboard: no key for" << combo;
        return false;
    }
    if (shift) mods |= m_shift;
    // The modifier keys are pressed too, as on a real keyboard: when Fcitx
    // holds the keyboard (typing Urdu, Arabic…), it follows Ctrl only from its
    // key, and the modifiers alone left Ctrl+A to type ا (QEMU, 21 Dec 2026)
    QList<uint32_t> held;
    for (const auto &[bit, sym] : {std::pair{m_ctrl, XKB_KEY_Control_L}, std::pair{m_shift, XKB_KEY_Shift_L},
                                   std::pair{m_alt, XKB_KEY_Alt_L}, std::pair{m_super, XKB_KEY_Super_L}}) {
        uint32_t c = 0;
        bool s = false;
        if ((mods & bit) && findKey(sym, &c, &s)) held << c;
    }
    uint32_t t = nowMs();
    for (uint32_t c : std::as_const(held)) zwp_virtual_keyboard_v1_key(m_keyboard, t++, c, WL_KEYBOARD_KEY_STATE_PRESSED);
    if (mods) zwp_virtual_keyboard_v1_modifiers(m_keyboard, mods, 0, 0, 0);
    zwp_virtual_keyboard_v1_key(m_keyboard, t++, code, WL_KEYBOARD_KEY_STATE_PRESSED);
    zwp_virtual_keyboard_v1_key(m_keyboard, t++, code, WL_KEYBOARD_KEY_STATE_RELEASED);
    for (auto c = held.crbegin(); c != held.crend(); ++c) zwp_virtual_keyboard_v1_key(m_keyboard, t++, *c, WL_KEYBOARD_KEY_STATE_RELEASED);
    if (mods) zwp_virtual_keyboard_v1_modifiers(m_keyboard, 0, 0, 0, 0);
    wl_display_flush(m_display);
    return true;
}
