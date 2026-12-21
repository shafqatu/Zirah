// SPDX-License-Identifier: GPL-3.0-or-later
#include "hand.hpp"
#include "rules.hpp"

#include <wayfire/core.hpp>
#include <wayfire/nonstd/wlroots-full.hpp>
#include <wayfire/output-layout.hpp>
#include <wayfire/output.hpp>
#include <wayfire/plugins/common/shared-core-data.hpp>
#include <wayfire/plugins/ipc/ipc-method-repository.hpp>
#include <wayfire/seat.hpp>
#include <wayfire/signal-definitions.hpp>
#include <wayfire/util.hpp>
#include <wayfire/util/log.hpp>

#include <algorithm>
#include <cmath>
#include <linux/input-event-codes.h>
#include <map>
#include <set>

extern "C" {
#include <wlr/backend/headless.h>
#include <wlr/backend/multi.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/interfaces/wlr_pointer.h>
}

#include <xkbcommon/xkbcommon.h>

namespace zirah_capture
{
namespace
{
constexpr int max_seconds = 600;

const wlr_pointer_impl pointer_impl = {"zirah-friend"};
const wlr_keyboard_impl keyboard_impl = {"zirah-friend", nullptr};

bool is_mod(int code, int left, int right)
{
    return (code == left) || (code == right);
}

// One character of UTF-8; 0: it isn't exactly one
uint32_t character(const std::string& s)
{
    uint32_t c = 0;
    size_t n   = 0;
    const auto b = [&] (size_t i) { return static_cast<unsigned char>(s[i]); };
    if (s.empty())
    {
        return 0;
    }

    if (b(0) < 0x80)
    {
        c = b(0), n = 1;
    } else if ((b(0) >> 5) == 6)
    {
        c = b(0) & 0x1f, n = 2;
    } else if ((b(0) >> 4) == 14)
    {
        c = b(0) & 0x0f, n = 3;
    } else if ((b(0) >> 3) == 30)
    {
        c = b(0) & 0x07, n = 4;
    }

    if (!n || (s.size() != n))
    {
        return 0;
    }

    for (size_t i = 1; i < n; i++)
    {
        if ((b(i) & 0xc0) != 0x80)
        {
            return 0;
        }

        c = (c << 6) | (b(i) & 0x3f);
    }

    return c;
}
}

struct friend_hand_t::impl
{
    eyes_t eyes;
    wf::shared_data::ref_ptr_t<wf::ipc::method_repository_t> ipc;
    std::set<wf::ipc::client_interface_t*> watchers;

    // What's shared
    std::string output;
    uint32_t view = 0;

    // The friend's devices, only while they may
    struct devices_t
    {
        wlr_backend *backend = nullptr;
        wlr_pointer pointer;
        wlr_keyboard keyboard;
        std::set<uint32_t> buttons, keys;
        std::map<int, uint32_t> sent;   // the friend's key → the key here
        std::set<int> held;             // the friend's own modifier keys
        zirah_friend::shake_t shake;
    };
    std::unique_ptr<devices_t> hand;
    wf::wl_timer<false> deadline;

    // --- Where -------------------------------------------------------------

    bool area(wf::geometry_t& box)
    {
        if (view)
        {
            auto v = eyes.view(view);
            if (!v || !v->is_mapped())
            {
                return false;
            }

            box = eyes.frame(v);
            return box.width > 0 && box.height > 0;
        }

        for (auto o : wf::get_core().output_layout->get_outputs())
        {
            if (!output.empty() && (o->to_string() == output))
            {
                box = o->get_layout_geometry();
                return true;
            }
        }

        return false;
    }

    nlohmann::json describe()
    {
        wf::geometry_t box;
        if (!area(box))
        {
            return {{"result", "ok"}, {"gone", true}};
        }

        nlohmann::json covered = nlohmann::json::array();
        for (const auto& c : eyes.covered_boxes())
        {
            auto i = wf::geometry_intersection(box, c);
            if ((i.width <= 0) || (i.height <= 0) || (covered.size() >= 8))
            {
                continue;
            }

            covered.push_back({double(i.x - box.x) / box.width, double(i.y - box.y) / box.height,
                double(i.width) / box.width, double(i.height) / box.height});
        }

        return {{"result", "ok"}, {"x", box.x}, {"y", box.y}, {"w", box.width}, {"h", box.height},
            {"covered", covered}, {"locked", eyes.locked()}, {"gone", false}};
    }

    // --- May this go there? --------------------------------------------------

    bool may_reach(wayfire_view at)
    {
        if (!at)
        {
            return !view;   // the desktop itself; with one window shared, nothing else
        }

        const std::string id = at->get_app_id();
        if (!zirah_friend::reachable(id, eyes.covered(id)))
        {
            return false;
        }

        if (view)
        {
            auto shared = eyes.view(view);
            if (!shared)
            {
                return false;
            }

            // The window, its menus and its dialogs; not what lies over it
            return (at == shared) || (at->get_client() && (at->get_client() == shared->get_client()) &&
                (id.empty() || (id == shared->get_app_id())));
        }

        return true;
    }

    wayfire_view key_focus()
    {
        auto focused = wf::get_core().get_current_seat()->keyboard_state.focused_surface;
        return focused && focused->resource ? wf::wl_surface_to_wayfire_view(focused->resource) : nullptr;
    }

    // --- The devices ---------------------------------------------------------

    void start(int seconds)
    {
        auto& core = wf::get_core();
        if (!hand)
        {
            hand = std::make_unique<devices_t>();
            hand->backend = wlr_headless_backend_create(core.ev_loop);
            if (!hand->backend)
            {
                hand.reset();
                return;
            }

            wlr_multi_backend_add(core.backend, hand->backend);
            wlr_pointer_init(&hand->pointer, &pointer_impl, "zirah-friend-pointer");
            wlr_keyboard_init(&hand->keyboard, &keyboard_impl, "zirah-friend-keyboard");
            wl_signal_emit_mutable(&hand->backend->events.new_input, &hand->pointer.base);
            wl_signal_emit_mutable(&hand->backend->events.new_input, &hand->keyboard.base);
            wlr_backend_start(hand->backend);
            core.connect(&on_motion);
            core.connect(&on_motion_absolute);
            core.connect(&on_button);
            LOGI("zirah-friend: a friend may use the mouse and keys for ", seconds, " s");
        }

        deadline.set_timeout(std::clamp(seconds, 1, max_seconds) * 1000, [this] { over("time"); });
    }

    void stop()
    {
        deadline.disconnect();
        on_motion.disconnect();
        on_motion_absolute.disconnect();
        on_button.disconnect();
        if (!hand)
        {
            return;
        }

        // Nothing stays pressed
        for (auto b : std::set<uint32_t>(hand->buttons))
        {
            button(b, false);
        }

        for (auto k : std::set<uint32_t>(hand->keys))
        {
            press(k, false);
        }

        wlr_pointer_finish(&hand->pointer);
        wlr_keyboard_finish(&hand->keyboard);
        wlr_multi_backend_remove(wf::get_core().backend, hand->backend);
        wlr_backend_destroy(hand->backend);
        hand.reset();
        LOGI("zirah-friend: the mouse and keys are the person's alone again");
    }

    wf::wl_idle_call idle_over;
    void over(const std::string& why)
    {
        // (not from inside one of the signals that led here)
        idle_over.run_once([this, why]
        {
            if (!hand)
            {
                return;
            }

            stop();
            for (auto client : watchers)
            {
                client->send_json({{"event", "zirah-friend/over"}, {"why", why}});
            }
        });
    }

    void button(uint32_t code, bool on)
    {
        wlr_pointer_button_event ev{};
        ev.pointer   = &hand->pointer;
        ev.button    = code;
        ev.state     = on ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED;
        ev.time_msec = wf::get_current_time();
        if (on)
        {
            hand->buttons.insert(code);
        } else
        {
            hand->buttons.erase(code);
        }

        wl_signal_emit_mutable(&hand->pointer.events.button, &ev);
        wl_signal_emit_mutable(&hand->pointer.events.frame, &hand->pointer);
    }

    void press(uint32_t code, bool on)
    {
        if (on == bool(hand->keys.count(code)))
        {
            return;
        }

        wlr_keyboard_key_event ev{};
        ev.keycode = code;
        ev.state   = on ? WL_KEYBOARD_KEY_STATE_PRESSED : WL_KEYBOARD_KEY_STATE_RELEASED;
        ev.update_state = true;
        ev.time_msec    = wf::get_current_time();
        if (on)
        {
            hand->keys.insert(code);
        } else
        {
            hand->keys.erase(code);
        }

        wlr_keyboard_notify_key(&hand->keyboard, &ev);
    }

    // The key that types this character with the person's keyboard layout:
    // its code, and whether Shift and AltGr go with it
    bool key_for(uint32_t wanted, uint32_t& code, bool& shift, bool& altgr)
    {
        auto keymap = hand->keyboard.keymap;
        auto state  = hand->keyboard.xkb_state;
        if (!keymap || !state)
        {
            return false;
        }

        const xkb_keysym_t sym = xkb_utf32_to_keysym(wanted);
        const auto layout = xkb_state_serialize_layout(state, XKB_STATE_LAYOUT_EFFECTIVE);
        for (int level = 0; level < 4; level++)
        {
            for (xkb_keycode_t k = xkb_keymap_min_keycode(keymap); k <= xkb_keymap_max_keycode(keymap); k++)
            {
                if ((k < 9) || (k > 8 + 248) || !zirah_friend::key_allowed(k - 8, false, false))
                {
                    continue;
                }

                const xkb_keysym_t *syms = nullptr;
                const int n = xkb_keymap_key_get_syms_by_level(keymap, k, layout, level, &syms);
                if ((n == 1) && (syms[0] == sym))
                {
                    code  = k - 8;
                    shift = level & 1;
                    altgr = level & 2;
                    return true;
                }
            }
        }

        return false;
    }

    void key(int code, bool on, const std::string& text)
    {
        const bool mod_shift = is_mod(code, KEY_LEFTSHIFT, KEY_RIGHTSHIFT), mod_ctrl = is_mod(code, KEY_LEFTCTRL, KEY_RIGHTCTRL),
            mod_alt = code == KEY_LEFTALT, mod_altgr = code == KEY_RIGHTALT;
        const auto held = [this] (int a, int b) { return hand->held.count(a) || hand->held.count(b); };
        if (!on)
        {
            hand->held.erase(code);
            auto it = hand->sent.find(code);
            if (it != hand->sent.end())
            {
                press(it->second, false);
                hand->sent.erase(it);
            }

            return;
        }

        const bool ctrl = held(KEY_LEFTCTRL, KEY_RIGHTCTRL), alt = held(KEY_LEFTALT, KEY_LEFTALT);
        if (!zirah_friend::key_allowed(code, ctrl, alt) || !may_reach_keys())
        {
            return;
        }

        if (mod_shift || mod_ctrl || mod_alt || mod_altgr)
        {
            hand->held.insert(code);
        }

        uint32_t here = code;
        bool shift = false, altgr = false;
        const uint32_t wanted = character(text);
        if (wanted && (wanted != ' ') && !ctrl && !alt && key_for(wanted, here, shift, altgr))
        {
            const bool has_shift = held(KEY_LEFTSHIFT, KEY_RIGHTSHIFT), has_altgr = hand->held.count(KEY_RIGHTALT);
            if ((shift != has_shift) || (altgr != has_altgr))
            {
                // The friend's layout needs other keys for it than this one
                const auto mods = [&] (bool s, bool a)
                {
                    for (int k : {KEY_LEFTSHIFT, KEY_RIGHTSHIFT})
                    {
                        press(k, s && (k == KEY_LEFTSHIFT || hand->held.count(k)));
                    }

                    press(KEY_RIGHTALT, a);
                };
                mods(shift, altgr);
                press(here, true);
                press(here, false);
                for (int k : {KEY_LEFTSHIFT, KEY_RIGHTSHIFT, KEY_RIGHTALT})
                {
                    press(k, hand->held.count(k));
                }

                return;
            }
        }

        // The same key twice without letting go: once more
        auto it = hand->sent.find(code);
        if (it != hand->sent.end())
        {
            press(it->second, false);
        }

        hand->sent[code] = here;
        press(here, true);
    }

    bool may_reach_keys()
    {
        return may_reach(key_focus());
    }

    // --- What the friend does --------------------------------------------------

    void input(const nlohmann::json& m)
    {
        const std::string t = m["t"];
        if (t == "move")
        {
            wf::geometry_t box;
            if (!area(box))
            {
                return;
            }

            const auto& all = wf::get_core().output_layout;
            wlr_box whole;
            wlr_output_layout_get_box(all->get_handle(), nullptr, &whole);
            const double x = box.x + double(m["x"]) * (box.width - 1), y = box.y + double(m["y"]) * (box.height - 1);
            wlr_pointer_motion_absolute_event ev{};
            ev.pointer   = &hand->pointer;
            ev.time_msec = wf::get_current_time();
            ev.x = (x - whole.x) / whole.width;
            ev.y = (y - whole.y) / whole.height;
            wl_signal_emit_mutable(&hand->pointer.events.motion_absolute, &ev);
            wl_signal_emit_mutable(&hand->pointer.events.frame, &hand->pointer);
        } else if (t == "button")
        {
            const int n = m["n"];
            const uint32_t code = n == 1 ? BTN_LEFT : n == 2 ? BTN_MIDDLE : BTN_RIGHT;
            const bool on = m["on"];
            if (on && (hand->buttons.count(code) || !may_reach(wf::get_core().get_cursor_focus_view())))
            {
                return;
            }

            if (on || hand->buttons.count(code))
            {
                button(code, on);
            }
        } else if (t == "wheel")
        {
            if (!may_reach(wf::get_core().get_cursor_focus_view()))
            {
                return;
            }

            for (const auto& [name, way] : {std::pair{"y", WL_POINTER_AXIS_VERTICAL_SCROLL}, {"x", WL_POINTER_AXIS_HORIZONTAL_SCROLL}})
            {
                const double notches = std::clamp(double(m[name]), -10.0, 10.0);
                if (notches == 0)
                {
                    continue;
                }

                wlr_pointer_axis_event ev{};
                ev.pointer     = &hand->pointer;
                ev.time_msec   = wf::get_current_time();
                ev.source      = WL_POINTER_AXIS_SOURCE_WHEEL;
                ev.orientation = way;
                ev.delta = notches * 15;
                ev.delta_discrete = int(std::lround(notches * WLR_POINTER_AXIS_DISCRETE_STEP));
                wl_signal_emit_mutable(&hand->pointer.events.axis, &ev);
            }

            wl_signal_emit_mutable(&hand->pointer.events.frame, &hand->pointer);
        } else if (t == "key")
        {
            key(m["n"], m["on"], m.contains("s") ? std::string(m["s"]) : std::string());
        }
    }

    // --- The person's own mouse -------------------------------------------------

    void own(const wlr_pointer *pointer, double dx, double dy)
    {
        if (hand && (pointer != &hand->pointer) && hand->shake.mine(dx, dy, wf::get_current_time()))
        {
            over("mine");
        }
    }

    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_motion_event>> on_motion =
        [this] (wf::input_event_signal<wlr_pointer_motion_event> *ev)
    {
        own(ev->event->pointer, ev->event->delta_x, ev->event->delta_y);
    };
    // (a tablet, or a virtual machine's mouse: every place it says counts as a small move)
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_motion_absolute_event>> on_motion_absolute =
        [this] (wf::input_event_signal<wlr_pointer_motion_absolute_event> *ev)
    {
        own(ev->event->pointer, 3, 0);
    };
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_button_event>> on_button =
        [this] (wf::input_event_signal<wlr_pointer_button_event> *ev)
    {
        own(ev->event->pointer, 100, 0);
    };

    // --- The desktop's calls -----------------------------------------------------

    wf::ipc::method_callback_full ipc_watch = [this] (nlohmann::json, wf::ipc::client_interface_t *client) -> nlohmann::json
    {
        if (client)
        {
            watchers.insert(client);
        }

        return wf::ipc::json_ok();
    };
    wf::ipc::method_callback ipc_area = [this] (nlohmann::json data) -> nlohmann::json
    {
        output = data.contains("output") && data["output"].is_string() ? std::string(data["output"]) : std::string();
        view   = data.contains("view") && data["view"].is_number_unsigned() ? uint32_t(data["view"]) : 0;
        if (hand && eyes.locked())
        {
            over("lock");
        }

        return describe();
    };
    wf::ipc::method_callback ipc_use = [this] (nlohmann::json data) -> nlohmann::json
    {
        const int seconds = data.contains("seconds") && data["seconds"].is_number_integer() ? int(data["seconds"]) : 0;
        if (seconds <= 0)
        {
            stop();
            return wf::ipc::json_ok();
        }

        if (watchers.empty() || eyes.locked() || (output.empty() && !view))
        {
            return wf::ipc::json_error("not now");
        }

        start(seconds);
        return hand ? wf::ipc::json_ok() : wf::ipc::json_error("no devices");
    };
    wf::ipc::method_callback ipc_input = [this] (nlohmann::json data) -> nlohmann::json
    {
        if (!hand)
        {
            return wf::ipc::json_error("not now");
        }

        if (eyes.locked())
        {
            over("lock");
            return wf::ipc::json_error("locked");
        }

        const auto number = [&] (const char *k, double least, double most)
        {
            return data.contains(k) && data[k].is_number() && (double(data[k]) >= least) && (double(data[k]) <= most);
        };
        const auto flag = [&] { return data.contains("on") && data["on"].is_boolean(); };
        const std::string t = data.contains("t") && data["t"].is_string() ? std::string(data["t"]) : std::string();
        const bool fine = t == "move" ? number("x", 0, 1) && number("y", 0, 1) : t == "button" ? number("n", 1, 3) && flag() :
            t == "wheel" ? number("x", -100, 100) && number("y", -100, 100) :
            t == "key" ? number("n", 1, 248) && flag() && (!data.contains("s") || data["s"].is_string()) : false;
        if (!fine)
        {
            return wf::ipc::json_error("not one of ours");
        }

        input(data);
        return wf::ipc::json_ok();
    };
    wf::signal::connection_t<wf::ipc::client_disconnected_signal> on_client_disconnected =
        [this] (wf::ipc::client_disconnected_signal *ev)
    {
        if (watchers.erase(ev->client) && watchers.empty())
        {
            stop();   // the desktop is gone: so is its word
            output.clear();
            view = 0;
        }
    };
};

friend_hand_t::friend_hand_t(eyes_t eyes) : d(std::make_unique<impl>())
{
    d->eyes = std::move(eyes);
    d->ipc->register_method("zirah-friend/watch", d->ipc_watch);
    d->ipc->register_method("zirah-friend/area", d->ipc_area);
    d->ipc->register_method("zirah-friend/use", d->ipc_use);
    d->ipc->register_method("zirah-friend/input", d->ipc_input);
    d->ipc->connect(&d->on_client_disconnected);
}

friend_hand_t::~friend_hand_t()
{
    d->ipc->unregister_method("zirah-friend/watch");
    d->ipc->unregister_method("zirah-friend/area");
    d->ipc->unregister_method("zirah-friend/use");
    d->ipc->unregister_method("zirah-friend/input");
    d->stop();
}
}
