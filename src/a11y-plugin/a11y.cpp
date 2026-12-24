// Zirah's accessibility plugin for Wayfire ("zirah-a11y"): sticky, slow and
// bounce keys (Control Panel › Accessibility › Typing help), and the key
// monitor a screen reader needs on Wayland. Wayfire has neither. The shell
// switches the keys on and off over IPC (wayfire/set-config-options,
// [zirah-a11y]) and is the only program that can call the methods below
// (src/capture/ipc-server.cpp gives other programs none of them).
//
// Only real keyboards are changed. Virtual keyboards (Fcitx typing for an
// on-screen keyboard, remote desktop) pass untouched.
//
// STICKY KEYS (sticky = true)
//   A modifier (Shift, Ctrl, Alt, Super, AltGr) pressed and let go on its own
//   latches: the next key, or the next mouse click, gets it, then it lets go.
//   Tapped again it locks (stays until tapped a third time). Both are xkb
//   latched modifiers (wlr_keyboard_notify_modifiers), so apps and Wayfire's
//   own shortcuts see them (wlr_keyboard_get_modifiers counts latched ones but
//   not locked ones, which is why a lock is kept as a latch that isn't let
//   go). The modifier keys' own events are not handed on while sticky keys
//   are on: otherwise Super tapped alone would open the launcher (Wayfire's
//   modifier-only binding fires on its release). Their state still reaches
//   apps through the modifiers event, so holding Ctrl and pressing C works as
//   ever.
// SLOW KEYS (slow = true, slow_delay ms)
//   A key that isn't a modifier counts only once it has been held slow_delay.
//   Its press is held back (not given to xkb either: update_state = false)
//   and handed on when the time is up, through wlr_keyboard_notify_key on the
//   same keyboard (its keycode taken out of keyboard->keycodes first, or
//   wlroots would drop it as a repeated press). Let go sooner, it never
//   happened: press and release are both dropped.
// BOUNCE KEYS (bounce = true, bounce_delay ms)
//   A key that isn't a modifier, pressed again within bounce_delay of being
//   let go, is dropped with its release (each release starts the time again).
// FROM THE KEYBOARD (keyboard_shortcut = true)
//   Shift tapped five times in a row (each within 3 s of the last) or held
//   8 s on its own sends an "ask" event; the shell asks before turning
//   sticky or slow keys on (or off). Nothing changes here by itself.
//
// IPC
//   zirah-a11y/watch      events on this client: {"event":"zirah-a11y",
//                          "kind":"mods","latched":[names],"locked":[names]}
//                          whenever sticky keys change, and {"kind":"ask",
//                          "what":"sticky"|"slow","on":bool}. Replies with
//                          the state now.
//   zirah-a11y/state      the state now: {"latched","locked","sticky","slow","bounce"}
//   zirah-a11y/key-monitor   the screen reader's key monitor, the same as
//                          GNOME Mutter 48's org.freedesktop.a11y.KeyboardMonitor
//                          (src/backends/meta-a11y-manager.c and
//                          native/meta-seat-impl.c), one per {client, "id"}
//                          (the shell's D-Bus bridge uses the caller's bus
//                          name as "id"). Fields, each optional (left out =
//                          unchanged): "watch" (WatchKeyboard/UnwatchKeyboard),
//                          "grab_all" (GrabKeyboard/UngrabKeyboard),
//                          "modifiers": [keysym] and "grabs": [[keysym, mods]]
//                          (SetKeyGrabs, both replaced together), "remove":
//                          true drops it. Dropped too when the client goes.
//     Events, to the client that set the monitor, for each monitor that
//     wants the key: {"event":"zirah-a11y-key","id":id,"released":bool,
//     "state":mods,"keysym":keysym,"unichar":u32,"keycode":xkb keycode}.
//     "state" is xkb's effective modifier mask before the key (the X11 bits:
//     Shift 1, Lock 2, Control 4, Mod1/Alt 8, Mod2/NumLock 16, Mod4/Super 64),
//     "keysym" and "unichar" are xkb's for the key in that state, "keycode"
//     is the evdev code + 8. No events for key repeats (Wayland apps repeat
//     keys themselves).
//     A monitor wants a key when: "watch" is on; or "grab_all" is on; or the
//     key is one of its "modifiers" or one of them is held down (grabbed);
//     or [keysym, state] equals one of its "grabs" exactly.
//     A key is consumed (not handed to Wayfire, its shortcuts or apps) when
//     a monitor grabs it as above, except "watch"; its release goes the same
//     way as its press. A grabbed modifier key ("modifiers", e.g. Insert or
//     Caps Lock) pressed alone is consumed and doesn't reach xkb, so Caps
//     Lock doesn't toggle; pressed a second time within the keyboard's repeat
//     delay of that first press (input/kb_repeat_delay), that second press
//     and its release go through as normal (Caps Lock toggles).
//     "taps": [keysym] (voice typing's "Ctrl twice", docs/design.md "Voice
//     typing") asks for one event only, never the keys themselves: a key of
//     the list (either Ctrl: Control_L and _R count as one) pressed alone
//     and let go, then pressed alone again within 400 ms of being let go,
//     with no other key or button in between. {"event":"zirah-a11y-tap",
//     "id":id,"kind":K}: K "double" when the second press is let go within
//     400 ms; "hold" once the second press has been held 300 ms; "release"
//     when that held key is let go, or another key or button is pressed while
//     it is held. Ctrl+C, Ctrl+V and Ctrl+click never make one (a key or a
//     click comes between). The taps are not consumed: apps see Ctrl as ever.
//   zirah-a11y/refocus    the window with the keyboard loses it for a moment
//                          and gets it back (an input grab of 60 ms, as a
//                          click away and back would). The shell asks after
//                          Fcitx started again: Wayfire hands the new input
//                          method the text box (text-input enter), but the
//                          app's text box didn't take keys until it was
//                          focused afresh (smoke test, 4 Dec 2026). Nothing
//                          happens when no app window has the keyboard.
//   zirah-a11y/pointer    where the pointer is now, {"x","y"} in the layout's
//                          points: voice typing's card goes beside it
//                          (src/shell/voicetyping.cpp)
#include <wayfire/core.hpp>
#include <wayfire/input-device.hpp>
#include <wayfire/plugin.hpp>
#include <wayfire/seat.hpp>
#include <wayfire/option-wrapper.hpp>
#include <wayfire/signal-definitions.hpp>
#include <wayfire/util.hpp>
#include <wayfire/util/log.hpp>
#include <wayfire/nonstd/wlroots-full.hpp>
#include <wayfire/plugins/common/shared-core-data.hpp>
#include <wayfire/plugins/ipc/ipc-method-repository.hpp>
#include <wayfire/plugins/common/input-grab.hpp>
#include <wayfire/view.hpp>

#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace zirah_a11y
{
namespace
{
// The modifiers sticky keys handles, as WLR_MODIFIER_* bits, and their names
// for the top bar
struct mod_name_t
{
    uint32_t bit;
    const char *name;
};
const mod_name_t mod_names[] = {
    {WLR_MODIFIER_SHIFT, "Shift"},
    {WLR_MODIFIER_CTRL, "Ctrl"},
    {WLR_MODIFIER_ALT, "Alt"},
    {WLR_MODIFIER_LOGO, "Super"},
    {WLR_MODIFIER_MOD5, "AltGr"},
};

uint32_t mod_index_bit(uint32_t wlr_bit)
{
    for (uint32_t i = 0; i < WLR_MODIFIER_COUNT; i++)
    {
        if (wlr_bit == (1u << i))
        {
            return i;
        }
    }

    return 0;
}

nlohmann::json names_of(uint32_t mods)
{
    auto out = nlohmann::json::array();
    for (const auto& m : mod_names)
    {
        if (mods & m.bit)
        {
            out.push_back(m.name);
        }
    }

    return out;
}

// The modifier a key is (as Wayfire's keyboard_t::mod_from_key), or 0
uint32_t modifier_of(wlr_keyboard *kbd, uint32_t keycode)
{
    if (!kbd->xkb_state)
    {
        return 0;
    }

    const xkb_keysym_t *syms;
    const int n = xkb_state_key_get_syms(kbd->xkb_state, keycode + 8, &syms);
    for (int i = 0; i < n; i++)
    {
        switch (syms[i])
        {
          case XKB_KEY_Shift_L:
          case XKB_KEY_Shift_R:
            return WLR_MODIFIER_SHIFT;
          case XKB_KEY_Control_L:
          case XKB_KEY_Control_R:
            return WLR_MODIFIER_CTRL;
          case XKB_KEY_Alt_L:
          case XKB_KEY_Alt_R:
          case XKB_KEY_Meta_L:
          case XKB_KEY_Meta_R:
            return WLR_MODIFIER_ALT;
          case XKB_KEY_Super_L:
          case XKB_KEY_Super_R:
            return WLR_MODIFIER_LOGO;
          case XKB_KEY_ISO_Level3_Shift:
            return WLR_MODIFIER_MOD5;
          default:
            break;
        }
    }

    return 0;
}

bool is_shift(wlr_keyboard *kbd, uint32_t keycode)
{
    return modifier_of(kbd, keycode) == WLR_MODIFIER_SHIFT;
}

void remove_keycode(wlr_keyboard *kbd, uint32_t keycode)
{
    for (size_t i = 0; i < kbd->num_keycodes; i++)
    {
        if (kbd->keycodes[i] == keycode)
        {
            kbd->keycodes[i] = kbd->keycodes[kbd->num_keycodes - 1];
            kbd->num_keycodes--;
            return;
        }
    }
}

uint32_t now_ms()
{
    return static_cast<uint32_t>(wf::get_current_time());
}
}

class plugin_t : public wf::plugin_interface_t
{
    wf::option_wrapper_t<bool> sticky{"zirah-a11y/sticky"};
    wf::option_wrapper_t<bool> slow{"zirah-a11y/slow"};
    wf::option_wrapper_t<int> slow_delay{"zirah-a11y/slow_delay"};
    wf::option_wrapper_t<bool> bounce{"zirah-a11y/bounce"};
    wf::option_wrapper_t<int> bounce_delay{"zirah-a11y/bounce_delay"};
    wf::option_wrapper_t<bool> keyboard_shortcut{"zirah-a11y/keyboard_shortcut"};
    wf::option_wrapper_t<int> repeat_delay{"input/kb_repeat_delay"};

    wf::shared_data::ref_ptr_t<wf::ipc::method_repository_t> ipc;
    std::set<wf::ipc::client_interface_t*> watchers;

    // ---- sticky keys
    uint32_t latched = 0;        // WLR_MODIFIER_* let go after the next key
    uint32_t locked  = 0;        // and kept until tapped again
    uint32_t tap_mod = 0;        // a modifier pressed on its own, so far
    bool key_since_latch = false;
    wlr_keyboard *last_kbd = nullptr;

    // ---- slow and bounce keys
    struct pending_t
    {
        wlr_keyboard *kbd;
        uint32_t keycode;
        uint32_t since;
        wf::wl_timer<false> timer;
    };
    std::map<uint32_t, std::unique_ptr<pending_t>> pending;   // keycode → press held back
    std::vector<std::unique_ptr<pending_t>> spent;            // handed on, freed when idle
    wf::wl_idle_call cleanup;
    std::set<uint32_t> dropped;                               // keycodes whose release is dropped too
    std::map<uint32_t, uint32_t> last_release;                // keycode → when it was let go
    bool injecting = false;

    // ---- Shift five times, Shift held 8 s
    int shift_taps = 0;
    uint32_t last_shift_tap = 0;
    wf::wl_timer<false> shift_hold;

    // ---- the key monitor (Mutter's KeyboardMonitor)
    struct monitor_t
    {
        wf::ipc::client_interface_t *client;
        std::string id;
        bool watch    = false;
        bool grab_all = false;
        std::vector<uint32_t> modifiers;
        std::vector<std::pair<uint32_t, uint32_t>> grabs;
        std::vector<uint32_t> taps;
    };
    std::vector<monitor_t> monitors;
    std::set<uint32_t> grabbed_keypresses;   // keysyms pressed and consumed
    std::set<uint32_t> pressed_modifiers;    // grabbed modifiers let through (second press)
    uint32_t last_keysym = 0;
    uint32_t last_keysym_time = 0;
    bool saw_first_release = false;

    // ---- taps (a key of a monitor's "taps", pressed twice on its own)
    enum class tap_t { idle, first_down, first_up, second_down, held };
    tap_t tap_state  = tap_t::idle;
    uint32_t tap_sym = 0;      // the key (Control_L for either Ctrl)
    uint32_t tap_at  = 0;      // when it was last pressed or let go
    wf::wl_timer<false> tap_hold;

  public:
    void init() override
    {
        wf::get_core().connect(&on_key);
        wf::get_core().connect(&on_button);
        wf::get_core().connect(&on_device_removed);
        ipc->register_method("zirah-a11y/watch", ipc_watch);
        ipc->register_method("zirah-a11y/state", ipc_state);
        ipc->register_method("zirah-a11y/key-monitor", ipc_key_monitor);
        ipc->register_method("zirah-a11y/refocus", ipc_refocus);
        ipc->register_method("zirah-a11y/pointer", ipc_pointer);
        ipc->connect(&on_client_disconnected);
        sticky.set_callback([this]
        {
            if (!sticky)
            {
                latched = locked = 0;
                tap_mod = 0;
                apply_mods(last_kbd);
            }
        });
        slow.set_callback([this] { if (!slow) { pending.clear(); } });
    }

    void fini() override
    {
        ipc->unregister_method("zirah-a11y/watch");
        ipc->unregister_method("zirah-a11y/state");
        ipc->unregister_method("zirah-a11y/key-monitor");
        ipc->unregister_method("zirah-a11y/refocus");
        ipc->unregister_method("zirah-a11y/pointer");
        refocus_timer.disconnect();
        tap_hold.disconnect();
        if (refocus_grab)
        {
            refocus_grab->ungrab_input();
            refocus_grab.reset();
        }

        pending.clear();
        if (latched || locked)
        {
            latched = locked = 0;
            apply_mods(last_kbd);
        }
    }

  private:
    // ---- events to the shell -------------------------------------------------

    nlohmann::json state_json() const
    {
        return {{"latched", names_of(latched & ~locked)}, {"locked", names_of(locked)},
            {"sticky", (bool)sticky}, {"slow", (bool)slow}, {"bounce", (bool)bounce}};
    }

    void tell(nlohmann::json ev)
    {
        ev["event"] = "zirah-a11y";
        for (auto client : watchers)
        {
            client->send_json(ev);
        }
    }

    // ---- sticky keys ---------------------------------------------------------

    // Our modifiers as the keyboard's latched mask; anything else latched by
    // the keymap itself is kept
    void apply_mods(wlr_keyboard *kbd)
    {
        if (kbd && kbd->xkb_state)
        {
            xkb_mod_mask_t ours = 0, all = 0;
            for (const auto& m : mod_names)
            {
                const xkb_mod_index_t idx = kbd->mod_indexes[mod_index_bit(m.bit)];
                if (idx == XKB_MOD_INVALID)
                {
                    continue;
                }

                all |= 1u << idx;
                if ((latched | locked) & m.bit)
                {
                    ours |= 1u << idx;
                }
            }

            const xkb_mod_mask_t lat = (kbd->modifiers.latched & ~all) | ours;
            wlr_keyboard_notify_modifiers(kbd, kbd->modifiers.depressed, lat, kbd->modifiers.locked,
                kbd->modifiers.group);
        }

        tell({{"kind", "mods"}, {"latched", names_of(latched & ~locked)}, {"locked", names_of(locked)}});
    }

    void tap(wlr_keyboard *kbd, uint32_t mod)
    {
        if (locked & mod)
        {
            locked &= ~mod;
            latched &= ~mod;
        } else if (latched & mod)
        {
            locked |= mod;
        } else
        {
            latched |= mod;
        }

        key_since_latch = false;
        apply_mods(kbd);
    }

    // After a key or a click: latches let go, locks stay
    void used(wlr_keyboard *kbd)
    {
        if (latched & ~locked)
        {
            latched = locked;
            apply_mods(kbd);
        }
    }

    // ---- Shift five times, held 8 s ------------------------------------------

    void shift_event(bool pressed, bool alone)
    {
        if (!keyboard_shortcut)
        {
            return;
        }

        if (pressed)
        {
            if (!alone)
            {
                return;
            }

            shift_hold.set_timeout(8000, [this]
            {
                shift_taps = 0;
                tell({{"kind", "ask"}, {"what", "slow"}, {"on", (bool)slow}});
            });
            return;
        }

        shift_hold.disconnect();
        if (!alone)
        {
            shift_taps = 0;
            return;
        }

        const uint32_t now = now_ms();
        shift_taps = (shift_taps > 0) && (now - last_shift_tap <= 3000) ? shift_taps + 1 : 1;
        last_shift_tap = now;
        if (shift_taps >= 5)
        {
            shift_taps = 0;
            tell({{"kind", "ask"}, {"what", "sticky"}, {"on", (bool)sticky}});
        }
    }

    // ---- the key monitor -----------------------------------------------------

    bool grabbed_modifier(uint32_t keysym) const
    {
        for (const auto& m : monitors)
        {
            if (std::find(m.modifiers.begin(), m.modifiers.end(), keysym) != m.modifiers.end())
            {
                return true;
            }
        }

        return false;
    }

    bool should_grab(const monitor_t& m, uint32_t keysym, uint32_t state) const
    {
        if (m.grab_all)
        {
            return true;
        }

        for (uint32_t mod : m.modifiers)
        {
            if ((keysym == mod) || grabbed_keypresses.count(mod))
            {
                return true;
            }
        }

        for (const auto& [sym, mods] : m.grabs)
        {
            if ((keysym == sym) && (state == mods))
            {
                return true;
            }
        }

        return false;
    }

    // Mutter's is_a11y_modifier_first_click: true for a grabbed modifier's
    // first press and release, false once it is pressed again in time
    bool first_click(uint32_t keysym, uint32_t time, bool press)
    {
        const bool same = keysym == last_keysym;
        const bool soon = time - last_keysym_time < (uint32_t)std::max(1, (int)repeat_delay);
        last_keysym = keysym;
        last_keysym_time = time;
        if (!grabbed_modifier(keysym))
        {
            return false;
        }

        if (!press && pressed_modifiers.count(keysym))
        {
            pressed_modifiers.erase(keysym);
            return false;
        }

        if (same && soon)
        {
            if (press && saw_first_release)
            {
                saw_first_release = false;
                pressed_modifiers.insert(keysym);
                return false;
            }

            saw_first_release = true;
            return true;
        }

        saw_first_release = false;
        return true;
    }

    // Tells the monitors; true when the key is consumed
    bool monitor_key(wlr_keyboard *kbd, wlr_keyboard_key_event *ev)
    {
        if (monitors.empty() || !kbd->xkb_state)
        {
            return false;
        }

        const bool released = ev->state == WL_KEYBOARD_KEY_STATE_RELEASED;
        const xkb_keycode_t kc = ev->keycode + 8;
        const uint32_t keysym  = xkb_state_key_get_one_sym(kbd->xkb_state, kc);
        const uint32_t unichar = xkb_state_key_get_utf32(kbd->xkb_state, kc);
        const uint32_t state   = xkb_state_serialize_mods(kbd->xkb_state, XKB_STATE_MODS_EFFECTIVE);
        const bool ignorable   = first_click(keysym, ev->time_msec, !released);
        if (ignorable)
        {
            // Not to xkb either: a first Caps Lock press doesn't toggle it
            ev->update_state = false;
        }

        for (const auto& m : monitors)
        {
            if (m.watch || should_grab(m, keysym, state))
            {
                m.client->send_json({{"event", "zirah-a11y-key"}, {"id", m.id}, {"released", released},
                    {"state", state}, {"keysym", keysym}, {"unichar", unichar}, {"keycode", kc}});
            }
        }

        if (grabbed_modifier(keysym) && !ignorable)
        {
            return false;
        }

        bool grabbed = false;
        if (released)
        {
            if (grabbed_keypresses.erase(keysym))
            {
                grabbed = true;
            }
        } else
        {
            grabbed = grabbed_keypresses.count(keysym) > 0;
            for (const auto& m : monitors)
            {
                if (should_grab(m, keysym, state))
                {
                    grabbed_keypresses.insert(keysym);
                    grabbed = true;
                }
            }
        }

        return grabbed;
    }

    // ---- taps ----------------------------------------------------------------

    static uint32_t tap_family(uint32_t keysym)
    {
        switch (keysym)
        {
          case XKB_KEY_Control_R:
            return XKB_KEY_Control_L;
          case XKB_KEY_Shift_R:
            return XKB_KEY_Shift_L;
          case XKB_KEY_Alt_R:
            return XKB_KEY_Alt_L;
          case XKB_KEY_Super_R:
            return XKB_KEY_Super_L;
          default:
            return keysym;
        }
    }

    bool tap_wanted(uint32_t family) const
    {
        for (const auto& m : monitors)
        {
            for (uint32_t t : m.taps)
            {
                if (tap_family(t) == family)
                {
                    return true;
                }
            }
        }

        return false;
    }

    void tap_send(const char *kind)
    {
        for (const auto& m : monitors)
        {
            for (uint32_t t : m.taps)
            {
                if (tap_family(t) == tap_sym)
                {
                    m.client->send_json({{"event", "zirah-a11y-tap"}, {"id", m.id}, {"kind", kind}});
                    break;
                }
            }
        }
    }

    // Anything else happened: no tap now. A held one is let go.
    void tap_reset()
    {
        tap_hold.disconnect();
        if (tap_state == tap_t::held)
        {
            tap_send("release");
        }

        tap_state = tap_t::idle;
    }

    void watch_taps(wlr_keyboard *kbd, wlr_keyboard_key_event *ev)
    {
        if ((tap_state == tap_t::idle) &&
            std::none_of(monitors.begin(), monitors.end(), [] (const monitor_t& m) { return !m.taps.empty(); }))
        {
            return;
        }

        if (!kbd->xkb_state)
        {
            return;
        }

        constexpr uint32_t tap_ms  = 400;
        constexpr uint32_t hold_ms = 300;
        const bool press = ev->state == WL_KEYBOARD_KEY_STATE_PRESSED;
        const uint32_t family = tap_family(xkb_state_key_get_one_sym(kbd->xkb_state, ev->keycode + 8));
        if (!tap_wanted(family))
        {
            if (press)
            {
                tap_reset();
            }

            return;
        }

        if (press)
        {
            // On its own: the keyboard's list of keys down holds only this one
            const bool alone = std::all_of(kbd->keycodes, kbd->keycodes + kbd->num_keycodes,
                [&] (uint32_t k) { return k == ev->keycode; });
            if (!alone)
            {
                return tap_reset();
            }

            if ((tap_state == tap_t::first_up) && (family == tap_sym) && (ev->time_msec - tap_at <= tap_ms))
            {
                tap_state = tap_t::second_down;
                tap_at    = ev->time_msec;
                tap_hold.set_timeout(hold_ms, [this]
                {
                    if (tap_state == tap_t::second_down)
                    {
                        tap_state = tap_t::held;
                        tap_send("hold");
                    }
                });
                return;
            }

            tap_reset();
            tap_state = tap_t::first_down;
            tap_sym   = family;
            tap_at    = ev->time_msec;
            return;
        }

        if (family != tap_sym)
        {
            return tap_reset();
        }

        if ((tap_state == tap_t::first_down) && (ev->time_msec - tap_at <= tap_ms))
        {
            tap_state = tap_t::first_up;
            tap_at    = ev->time_msec;
        } else if (tap_state == tap_t::second_down)
        {
            tap_hold.disconnect();
            tap_state = tap_t::idle;
            tap_send("double");
        } else
        {
            tap_reset();
        }
    }

    // ---- slow keys -----------------------------------------------------------

    void accept_slow(uint32_t keycode)
    {
        auto it = pending.find(keycode);
        if (it == pending.end())
        {
            return;
        }

        wlr_keyboard *kbd = it->second->kbd;
        // Called from this one's own timer: freed later, not under its feet
        spent.push_back(std::move(it->second));
        pending.erase(it);
        if (!cleanup.is_connected())
        {
            cleanup.run_once([this] { spent.clear(); });
        }

        // Still pressed (a release would have dropped it): hand the press on
        remove_keycode(kbd, keycode);
        wlr_keyboard_key_event ev{};
        ev.time_msec    = now_ms();
        ev.keycode      = keycode;
        ev.update_state = true;
        ev.state = WL_KEYBOARD_KEY_STATE_PRESSED;
        injecting = true;
        wlr_keyboard_notify_key(kbd, &ev);
        injecting = false;
    }

    // ---- every key -----------------------------------------------------------

    wf::signal::connection_t<wf::input_event_signal<wlr_keyboard_key_event>> on_key =
        [this] (wf::input_event_signal<wlr_keyboard_key_event> *sig)
    {
        if (!sig->device || (sig->device->type != WLR_INPUT_DEVICE_KEYBOARD) ||
            wlr_input_device_get_virtual_keyboard(sig->device))
        {
            return;
        }

        if (sig->mode == wf::input_event_processing_mode_t::IGNORE)
        {
            return;
        }

        auto ev  = sig->event;
        auto kbd = wlr_keyboard_from_input_device(sig->device);
        last_kbd = kbd;
        const bool press = ev->state == WL_KEYBOARD_KEY_STATE_PRESSED;
        const uint32_t mod = modifier_of(kbd, ev->keycode);
        auto drop = [&] ()
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            ev->update_state = false;
        };

        // Voice typing's taps (only told, never taken); every real key counts,
        // even one slow or bounce keys hold back
        if (!injecting)
        {
            watch_taps(kbd, ev);
        }

        if (!injecting && !mod)
        {
            // Bounce keys: the same key again too soon
            if (press && bounce && last_release.count(ev->keycode) &&
                (ev->time_msec - last_release[ev->keycode] < (uint32_t)std::max(0, (int)bounce_delay)))
            {
                dropped.insert(ev->keycode);
                return drop();
            }

            if (!press && dropped.erase(ev->keycode))
            {
                last_release[ev->keycode] = ev->time_msec;
                return drop();
            }

            // Slow keys: held long enough, or not at all
            if (press && slow)
            {
                auto p = std::make_unique<pending_t>();
                p->kbd     = kbd;
                p->keycode = ev->keycode;
                p->since   = ev->time_msec;
                const uint32_t keycode = ev->keycode;
                p->timer.set_timeout(std::max(50, (int)slow_delay), [this, keycode] { accept_slow(keycode); });
                pending[keycode] = std::move(p);
                tap_mod = 0;
                return drop();
            }

            if (!press && pending.erase(ev->keycode))
            {
                last_release[ev->keycode] = ev->time_msec;
                return drop();
            }

            if (!press)
            {
                last_release[ev->keycode] = ev->time_msec;
            }
        }

        // The screen reader's keys
        if (monitor_key(kbd, ev))
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            return;
        }

        // Shift five times / held: whether it was pressed on its own (the
        // keyboard's list of keys down has this one in it on a press)
        const bool alone = std::all_of(kbd->keycodes, kbd->keycodes + kbd->num_keycodes,
            [&] (uint32_t k) { return k == ev->keycode; });
        if (mod == WLR_MODIFIER_SHIFT)
        {
            if (press)
            {
                shift_alone = alone;
                shift_event(true, alone);
            } else
            {
                shift_event(false, shift_alone);
                shift_alone = false;
            }
        } else if (press)
        {
            shift_taps = 0;
            shift_alone = false;
            shift_hold.disconnect();
        }

        if (!sticky)
        {
            return;
        }

        // Sticky keys
        if (mod)
        {
            if (press)
            {
                tap_mod = alone ? mod : 0;
            } else if (tap_mod == mod)
            {
                tap_mod = 0;
                tap(kbd, mod);
            }

            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            return;
        }

        tap_mod = 0;
        if (!press)
        {
            used(kbd);
        }
    };

    bool shift_alone = false;

    // A click uses up latched modifiers too (Shift, then click)
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_button_event>> on_button =
        [this] (wf::input_event_signal<wlr_pointer_button_event> *sig)
    {
        tap_mod = 0;
        if ((tap_state != tap_t::idle) && (sig->event->state == WL_POINTER_BUTTON_STATE_PRESSED))
        {
            tap_reset();
        }

        if (sticky && (sig->event->state == WL_POINTER_BUTTON_STATE_RELEASED))
        {
            used(last_kbd);
        }
    };

    wf::signal::connection_t<wf::input_device_removed_signal> on_device_removed =
        [this] (wf::input_device_removed_signal *sig)
    {
        auto dev = sig->device->get_wlr_handle();
        if (dev->type != WLR_INPUT_DEVICE_KEYBOARD)
        {
            return;
        }

        auto kbd = wlr_keyboard_from_input_device(dev);
        for (auto it = pending.begin(); it != pending.end();)
        {
            it = it->second->kbd == kbd ? pending.erase(it) : std::next(it);
        }

        if (last_kbd == kbd)
        {
            last_kbd = nullptr;
        }
    };

    // ---- IPC -----------------------------------------------------------------

    wf::ipc::method_callback_full ipc_watch =
        [this] (nlohmann::json, wf::ipc::client_interface_t *client) -> nlohmann::json
    {
        if (client)
        {
            watchers.insert(client);
        }

        auto out = state_json();
        out["result"] = "ok";
        return out;
    };

    wf::ipc::method_callback ipc_state = [this] (nlohmann::json) -> nlohmann::json
    {
        auto out = state_json();
        out["result"] = "ok";
        return out;
    };

    // Focus taken away and given back (see "zirah-a11y/refocus" above)
    std::unique_ptr<wf::input_grab_t> refocus_grab;
    wf::wl_timer<false> refocus_timer;
    wf::ipc::method_callback ipc_pointer = [] (nlohmann::json) -> nlohmann::json
    {
        const wf::pointf_t at = wf::get_core().get_cursor_position();
        nlohmann::json out = wf::ipc::json_ok();
        out["x"] = int(at.x);
        out["y"] = int(at.y);
        return out;
    };

    wf::ipc::method_callback ipc_refocus = [this] (nlohmann::json) -> nlohmann::json
    {
        auto *output = wf::get_core().seat->get_active_output();
        if (!output || refocus_grab || !wf::node_to_view(wf::get_core().seat->get_active_node()))
        {
            return wf::ipc::json_ok();
        }

        refocus_grab = std::make_unique<wf::input_grab_t>("zirah-a11y-refocus", output);
        refocus_grab->grab_input(wf::scene::layer::OVERLAY);
        refocus_timer.set_timeout(60, [this]
        {
            if (refocus_grab)
            {
                refocus_grab->ungrab_input();
                refocus_grab.reset();
            }
        });
        return wf::ipc::json_ok();
    };

    wf::ipc::method_callback_full ipc_key_monitor =
        [this] (nlohmann::json data, wf::ipc::client_interface_t *client) -> nlohmann::json
    {
        if (!client)
        {
            return wf::ipc::json_error("the key monitor is for IPC clients");
        }

        WFJSON_OPTIONAL_FIELD(data, "id", string);
        WFJSON_OPTIONAL_FIELD(data, "watch", boolean);
        WFJSON_OPTIONAL_FIELD(data, "grab_all", boolean);
        WFJSON_OPTIONAL_FIELD(data, "remove", boolean);
        WFJSON_OPTIONAL_FIELD(data, "modifiers", array);
        WFJSON_OPTIONAL_FIELD(data, "grabs", array);
        WFJSON_OPTIONAL_FIELD(data, "taps", array);
        const std::string id = data.value("id", "");
        auto it = std::find_if(monitors.begin(), monitors.end(),
            [&] (const monitor_t& m) { return (m.client == client) && (m.id == id); });
        if (data.value("remove", false))
        {
            if (it != monitors.end())
            {
                monitors.erase(it);
            }

            return wf::ipc::json_ok();
        }

        monitor_t m;
        if (it != monitors.end())
        {
            m = *it;
        }

        m.client = client;
        m.id     = id;
        if (data.count("watch"))
        {
            m.watch = data["watch"];
        }

        if (data.count("grab_all"))
        {
            m.grab_all = data["grab_all"];
        }

        if (data.count("taps"))
        {
            m.taps.clear();
            for (const auto& v : data["taps"])
            {
                if (v.is_number_unsigned())
                {
                    m.taps.push_back(v);
                }
            }
        }

        if (data.count("modifiers") || data.count("grabs"))
        {
            m.modifiers.clear();
            m.grabs.clear();
            for (const auto& v : data.value("modifiers", nlohmann::json::array()))
            {
                if (v.is_number_unsigned())
                {
                    m.modifiers.push_back(v);
                }
            }

            for (const auto& v : data.value("grabs", nlohmann::json::array()))
            {
                if (v.is_array() && (v.size() == 2) && v[0].is_number_unsigned() && v[1].is_number_unsigned())
                {
                    m.grabs.push_back({v[0], v[1]});
                }
            }
        }

        if (it != monitors.end())
        {
            *it = m;
        } else
        {
            monitors.push_back(m);
        }

        return wf::ipc::json_ok();
    };

    wf::signal::connection_t<wf::ipc::client_disconnected_signal> on_client_disconnected =
        [this] (wf::ipc::client_disconnected_signal *ev)
    {
        watchers.erase(ev->client);
        monitors.erase(std::remove_if(monitors.begin(), monitors.end(),
            [&] (const monitor_t& m) { return m.client == ev->client; }), monitors.end());
    };
};
}

DECLARE_WAYFIRE_PLUGIN(zirah_a11y::plugin_t);
