#pragma once
// Keys from the app (Zirah Remote, src/remote/CONTRACT.md): it sends where a
// key is on the keyboard, as a Linux key code, not what it types; this
// computer's own layout (Control Panel › Keyboard, which the shell passes)
// says what each one types here.
#include <cstdint>
#include <string>

struct xkb_context;
struct xkb_keymap;
struct xkb_state;

namespace zrd
{
class Keys
{
public:
    Keys();
    ~Keys();
    Keys(const Keys &) = delete;
    Keys &operator=(const Keys &) = delete;

    // The layout and variant as XKB names them ("us", "de" + "nodeadkeys"), and XKB options
    // ("numpad:mac": the keypad types digits with Num Lock off, as a Mac's); false: not known
    // (and the one it had, if any, stays)
    bool load(const std::string &layout, const std::string &variant, const std::string &options);
    // The one it has now ("us" when what it was asked for wasn't known at the start)
    const std::string &layout() const { return m_layout; }
    const std::string &variant() const { return m_variant; }
    const std::string &options() const { return m_options; }
    std::string keymapText() const;   // for the virtual keyboard

    // A key went down or up: the modifiers that are now down, latched, locked, and the group
    struct Mods { uint32_t depressed = 0, latched = 0, locked = 0, group = 0; };
    Mods press(uint32_t evdev, bool down);
    Mods mods() const;
    // Turn off every modifier (the app went away with Shift held)
    void reset();

private:
    xkb_context *m_ctx = nullptr;
    xkb_keymap *m_map = nullptr;
    xkb_state *m_state = nullptr;
    std::string m_layout, m_variant, m_options;
};
}
