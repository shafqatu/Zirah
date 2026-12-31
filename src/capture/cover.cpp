// The covered screen: cover.hpp says what and why.
#include "cover.hpp"

#include <wayfire/config-backend.hpp>
#include <wayfire/config/section.hpp>
#include <wayfire/core.hpp>
#include <wayfire/input-device.hpp>
#include <wayfire/nonstd/wlroots-full.hpp>
#include <wayfire/output-layout.hpp>
#include <wayfire/output.hpp>
#include <wayfire/seat.hpp>
#include <wayfire/toplevel-view.hpp>
#include <wayfire/unstable/wlr-surface-node.hpp>
#include <wayfire/util/log.hpp>
#include <wayfire/workspace-set.hpp>

extern "C" {
#include <libinput.h>
#include <wlr/backend/headless.h>
#include <wlr/backend/libinput.h>
#include <wlr/backend/multi.h>
}
#include <xkbcommon/xkbcommon.h>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace zirah_capture
{
namespace
{
int64_t now_ms()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

// A client's surface anywhere on the screen: a window, a panel, a lock surface
bool holds_surfaces(wf::scene::node_t *node)
{
    if (dynamic_cast<wf::scene::wlr_surface_node_t*>(node))
    {
        return true;
    }

    for (auto& child : node->get_children())
    {
        if (holds_surfaces(child.get()))
        {
            return true;
        }
    }

    return false;
}

bool holds_surfaces(wf::output_t *output)
{
    for (size_t l = 0; l < size_t(wf::scene::layer::ALL_LAYERS); ++l)
    {
        if (auto node = output->node_for_layer(wf::scene::layer(l)); node && holds_surfaces(node.get()))
        {
            return true;
        }
    }

    return false;
}

// This computer's own devices come through libinput; Zirah Remote's keyboard
// and pointer (virtual-keyboard, wlr-virtual-pointer) and a friend's hand
// (src/friend: a headless backend's) don't
bool is_real(wlr_input_device *device)
{
    return device && wlr_input_device_is_libinput(device);
}

template<class T>
wlr_input_device *device_of(wlr_input_device *given, T *base)
{
    return given ? given : base;
}

// The sizes a twin may take (cover-fit): from a phone's window to 8K, and the
// scales Zirah offers its own screens
constexpr int min_side = 240, max_width = 7680, max_height = 4320;
constexpr double min_scale = 1.0, max_scale = 3.0;
// (a desktop of fewer points has the bar and the dock take it all, and every
// window squeezed: the screen's program asks for 800 × 600 at least)
constexpr double min_points_w = 640, min_points_h = 480;
// While covered: how often the lock's coming and going is looked at
constexpr int watch_ms = 250;
// The shell that covered went: how long the lock may take before it's asked again
constexpr int64_t relock_ms = 10000;
// The shell that covered went: the lock up this long before it's uncovered
constexpr int64_t settled_ms = 2000;
}

cover_t::cover_t(std::function<bool()> locked_) : locked(std::move(locked_))
{
    last_real = now_ms();
    ipc_cover = [this] (nlohmann::json data, wf::ipc::client_interface_t *client) -> nlohmann::json
    {
        if (data.contains("on"))
        {
            if (!data["on"].is_boolean())
            {
                return wf::ipc::json_error("on: true or false");
            }

            if (data["on"].get<bool>())
            {
                if (!client)
                {
                    return wf::ipc::json_error("only a program on the IPC socket can cover");
                }

                // (a shell started again after a crash takes over a cover that's being locked)
                if (covered() && owner && (owner != client) && !orphan)
                {
                    return wf::ipc::json_error("covered already, by another connection");
                }

                if (!covered() && !cover())
                {
                    return wf::ipc::json_error("there is no screen to cover");
                }

                owner  = client;
                orphan = false;
            } else if (covered() || lockdown)
            {
                // Only the shell that covered, and only behind the lock, or
                // when the password was typed on the cover ("back"): never
                // on anyone else's word, nor bare
                if (!client || (client != owner))
                {
                    return wf::ipc::json_error("only the connection that covered may uncover");
                }

                if (!lock_up() && !data.value("back", false))
                {
                    return wf::ipc::json_error("not uncovered: the lock isn't up");
                }

                uncover("the shell said so");
            }
        }

        return state();
    };

    ipc_fit = [this] (nlohmann::json data, wf::ipc::client_interface_t *client) -> nlohmann::json
    {
        if (!client || (client != owner))
        {
            return wf::ipc::json_error("only the connection that covered may fit its twins");
        }

        if (!data.contains("screen") || !data["screen"].is_string())
        {
            return wf::ipc::json_error("screen: a twin's name");
        }

        twin_t *t = twin_named(data["screen"].get<std::string>());
        if (!t)
        {
            return wf::ipc::json_error("no such twin (not covered?)");
        }

        if (data.value("own", false))
        {
            t->own = true;
        } else
        {
            if (!data.contains("width") || !data["width"].is_number_integer() || !data.contains("height") ||
                !data["height"].is_number_integer() || !data.contains("scale") || !data["scale"].is_number())
            {
                return wf::ipc::json_error("width, height (pixels) and scale");
            }

            const int w = data["width"].get<int>(), h = data["height"].get<int>();
            const double s = data["scale"].get<double>();
            if ((w < min_side) || (h < min_side) || (w > max_width) || (h > max_height) || !(s >= min_scale) ||
                !(s <= max_scale) || (w / s < min_points_w) || (h / s < min_points_h))
            {
                return wf::ipc::json_error("that size or scale isn't one a screen may have");
            }

            t->own    = false;
            t->width  = w & ~1;   // (even: H.264's 4:2:0 halves both)
            t->height = h & ~1;
            t->scale  = std::round(s * 120) / 120;   // as Wayland's fractional scales count
        }

        place();
        return state();
    };

    on_client_gone = [this] (wf::ipc::client_disconnected_signal *ev)
    {
        if (!covered() || (ev->client != owner))
        {
            return;
        }

        // The shell that covered went (a crash): nothing of the desktop on
        // this computer's own screens until it's locked
        owner    = nullptr;
        orphan   = true;
        lockdown = true;
        LOGW("zirah-capture: cover: the shell that covered the screen went; locking it, then uncovering");
        relock("the shell went");
    };

    on_output_added = [this] (wf::output_added_signal*)
    {
        refresh_soon();
        tell_owner();
    };

    on_output_removed = [this] (wf::output_removed_signal *ev)
    {
        auto it = std::find_if(twins.begin(), twins.end(),
            [ev] (const twin_t& t) { return t.handle == ev->output->handle; });
        if (it == twins.end())
        {
            return;
        }

        // Only uncover() takes twins away; anyone else's doing locks the
        // screen: whatever was on it may land on a real screen now
        // (this computer's own input stays kept from the desktop until the
        // lock is up, twins or not: lockdown)
        LOGW("zirah-capture: cover: ", it->name, " went while covered; locking the screen");
        let_go(*it);
        twins.erase(it);
        lockdown = true;
        relock("a twin went");
        tell_owner();
        if (twins.empty())
        {
            owner  = nullptr;
            orphan = false;
        }
    };

    // (the shell's Displays, a screen plugged in, Wayfire reading its
    // configuration again: the twins keep their sizes and places)
    on_layout_changed = [this] (wf::output_layout_configuration_changed_signal*)
    {
        // (diagnosis: something going round setting the layout)
        static int64_t since = 0;
        static int times     = 0;
        const int64_t at     = now_ms();
        if (at - since > 2000)
        {
            if (times > 20)
            {
                LOGW("zirah-capture: cover: the screens' layout changed ", times, " times in 2 s");
            }

            since = at;
            times = 0;
        }

        ++times;
        refresh_soon();
    };
    // A mouse plugged in while covered: off too (once Wayfire has set it up)
    on_device_added = [this] (wf::input_device_added_signal*) { refresh_soon(); };
    // Wayfire reading its configuration again switches devices back on
    on_reload = [this] (wf::reload_config_signal*)
    {
        // It makes its pointer's theme again too, freeing the old one, and
        // sets the pointer's image from the new one only when idle: until
        // then a screen coming or changing its scale has wlroots load the
        // image from the freed theme (pointer_safe)
        pointer_new = true;
        pointer_set.set_timeout(5, [this] { pointer_new = false; });
        if (covered() || lockdown)
        {
            reload_later.run_once([this] { pointers(!blocking()); });
        }
    };

    on_device_removed = [this] (wf::input_device_removed_signal *ev)
    {
        switched_off.erase(ev->device.get());
        if (auto dev = ev->device->get_wlr_handle(); dev && (dev->type == WLR_INPUT_DEVICE_KEYBOARD))
        {
            auto kb = wlr_keyboard_from_input_device(dev);
            if (auto it = keys.find(kb); it != keys.end())
            {
                xkb_state_unref(it->second);
                keys.erase(it);
            }
        }
    };

    on_view_mapped = [this] (wf::view_mapped_signal *ev)
    {
        // A window opening on a twin that's going (uncovered: at most 2 s): on
        // this computer's own screen instead
        if (auto view = wf::toplevel_cast(ev->view); view && view->get_output() && !leaving.empty())
        {
            const bool on_leaving = std::any_of(leaving.begin(), leaving.end(),
                [&] (const twin_t& t) { return t.handle == view->get_output()->handle; });
            const auto reals = real_outputs();
            if (on_leaving && !reals.empty())
            {
                wf::move_view_to_output(view, reals.front(), true);
            }
        }

        refresh_soon();
    };
    on_view_moved  = [this] (wf::view_moved_to_wset_signal*) { refresh_soon(); };

    // --- This computer's own keys and pointers ---------------------------

    on_key = [this] (wf::input_event_signal<wlr_keyboard_key_event> *sig)
    {
        if (!is_real(sig->device))
        {
            return;
        }

        last_real = now_ms();
        if (!blocking())
        {
            return;
        }

        // Nothing of it reaches the desktop: not a shortcut, not an app, not
        // even the keyboard's modifiers; the cover gets what it types
        sig->mode = wf::input_event_processing_mode_t::IGNORE;
        // (a release still updates it: a modifier held as the cover came,
        // or as the lock went, isn't left held)
        if (sig->event->state == WL_KEYBOARD_KEY_STATE_PRESSED)
        {
            sig->event->update_state = false;
        }

        typed(wlr_keyboard_from_input_device(sig->device), sig->event->keycode,
            sig->event->state == WL_KEYBOARD_KEY_STATE_PRESSED);
    };

    on_button = [this] (wf::input_event_signal<wlr_pointer_button_event> *sig)
    {
        if (!is_real(device_of(sig->device, &sig->event->pointer->base)))
        {
            return;
        }

        last_real = now_ms();
        if (blocking())
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
        }
    };

    // (a pointer is switched off while covered; these are for one that
    // couldn't be: a keyboard with a touchpad of its own, whose keys the
    // cover needs. Zirah Remote's own pointer stays on the twins: on_twins())
    on_motion = [this] (wf::input_event_signal<wlr_pointer_motion_event> *sig)
    {
        if (!is_real(device_of(sig->device, &sig->event->pointer->base)))
        {
            if (covered())
            {
                const auto at = wf::get_core().get_cursor_position();
                const auto to = on_twins({at.x + sig->event->delta_x, at.y + sig->event->delta_y});
                sig->event->delta_x    = sig->event->unaccel_dx = to.x - at.x;
                sig->event->delta_y    = sig->event->unaccel_dy = to.y - at.y;
            }

            return;
        }

        last_real = now_ms();
        if (blocking())
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            sig->event->delta_x    = sig->event->delta_y = 0;
            sig->event->unaccel_dx = sig->event->unaccel_dy = 0;
        }
    };

    on_motion_absolute = [this] (wf::input_event_signal<wlr_pointer_motion_absolute_event> *sig)
    {
        if (!is_real(device_of(sig->device, &sig->event->pointer->base)))
        {
            // (its numbers are a share of the whole layout, as below)
            wlr_box box;
            wlr_output_layout_get_box(wf::get_core().output_layout->get_handle(), nullptr, &box);
            if (covered() && (box.width > 0) && (box.height > 0))
            {
                const auto to = on_twins({box.x + sig->event->x * box.width, box.y + sig->event->y * box.height});
                sig->event->x = std::clamp((to.x - box.x) / box.width, 0.0, 1.0);
                sig->event->y = std::clamp((to.y - box.y) / box.height, 0.0, 1.0);
            }

            return;
        }

        last_real = now_ms();
        if (blocking())
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            // Where the pointer is now, as a share of the whole layout (an
            // absolute pointer's numbers): it stays put
            wlr_box box;
            wlr_output_layout_get_box(wf::get_core().output_layout->get_handle(), nullptr, &box);
            const auto at = wf::get_core().get_cursor_position();
            if ((box.width > 0) && (box.height > 0))
            {
                sig->event->x = std::clamp((at.x - box.x) / box.width, 0.0, 1.0);
                sig->event->y = std::clamp((at.y - box.y) / box.height, 0.0, 1.0);
            }
        }
    };

    on_axis = [this] (wf::input_event_signal<wlr_pointer_axis_event> *sig)
    {
        if (!is_real(device_of(sig->device, &sig->event->pointer->base)))
        {
            return;
        }

        last_real = now_ms();
        if (blocking())
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            sig->event->delta = 0;
            sig->event->delta_discrete = 0;
        }
    };

    on_swipe = [this] (wf::input_event_signal<wlr_pointer_swipe_begin_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->pointer->base)))
        {
            last_real = now_ms();
            if (blocking())
            {
                sig->mode = wf::input_event_processing_mode_t::IGNORE;
            }
        }
    };
    on_pinch = [this] (wf::input_event_signal<wlr_pointer_pinch_begin_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->pointer->base)))
        {
            last_real = now_ms();
            if (blocking())
            {
                sig->mode = wf::input_event_processing_mode_t::IGNORE;
            }
        }
    };
    on_hold = [this] (wf::input_event_signal<wlr_pointer_hold_begin_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->pointer->base)))
        {
            last_real = now_ms();
            if (blocking())
            {
                sig->mode = wf::input_event_processing_mode_t::IGNORE;
            }
        }
    };
    on_touch = [this] (wf::input_event_signal<wlr_touch_down_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->touch->base)))
        {
            last_real = now_ms();
            if (blocking())
            {
                sig->mode = wf::input_event_processing_mode_t::IGNORE;
            }
        }
    };
    on_tip = [this] (wf::input_event_signal<wlr_tablet_tool_tip_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->tablet->base)))
        {
            last_real = now_ms();
            if (blocking())
            {
                sig->mode = wf::input_event_processing_mode_t::IGNORE;
            }
        }
    };

    // The rest of a touch, a gesture or a pen's doings, for one that began
    // before or couldn't be switched off: dropped, and still (nothing moves)
    on_swipe_update = [this] (wf::input_event_signal<wlr_pointer_swipe_update_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->pointer->base)) && blocking())
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            sig->event->dx = sig->event->dy = 0;
        }
    };
    on_swipe_end = [this] (wf::input_event_signal<wlr_pointer_swipe_end_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->pointer->base)) && blocking())
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            sig->event->cancelled = true;
        }
    };
    on_pinch_update = [this] (wf::input_event_signal<wlr_pointer_pinch_update_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->pointer->base)) && blocking())
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            sig->event->dx    = sig->event->dy = 0;
            sig->event->scale = 1;
            sig->event->rotation = 0;
        }
    };
    on_pinch_end = [this] (wf::input_event_signal<wlr_pointer_pinch_end_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->pointer->base)) && blocking())
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            sig->event->cancelled = true;
        }
    };
    on_hold_end = [this] (wf::input_event_signal<wlr_pointer_hold_end_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->pointer->base)) && blocking())
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            sig->event->cancelled = true;
        }
    };
    on_touch_motion = [this] (wf::input_event_signal<wlr_touch_motion_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->touch->base)) && blocking())
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
        }
    };
    on_touch_up = [this] (wf::input_event_signal<wlr_touch_up_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->touch->base)) && blocking())
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
        }
    };
    on_tablet_axis = [this] (wf::input_event_signal<wlr_tablet_tool_axis_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->tablet->base)) && blocking())
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
            sig->event->updated_axes = 0;
        }
    };
    on_tablet_proximity = [this] (wf::input_event_signal<wlr_tablet_tool_proximity_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->tablet->base)) && blocking())
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
        }
    };
    on_tablet_button = [this] (wf::input_event_signal<wlr_tablet_tool_button_event> *sig)
    {
        if (is_real(device_of(sig->device, &sig->event->tablet->base)) && blocking())
        {
            sig->mode = wf::input_event_processing_mode_t::IGNORE;
        }
    };

    auto& core = wf::get_core();
    ipc->register_method("zirah-capture/cover", ipc_cover);
    ipc->register_method("zirah-capture/cover-fit", ipc_fit);
    ipc->connect(&on_client_gone);
    core.output_layout->connect(&on_output_added);
    core.output_layout->connect(&on_output_removed);
    core.output_layout->connect(&on_layout_changed);
    core.connect(&on_device_added);
    core.connect(&on_reload);
    core.connect(&on_device_removed);
    core.connect(&on_view_mapped);
    core.connect(&on_view_moved);
    core.connect(&on_key);
    core.connect(&on_button);
    core.connect(&on_motion);
    core.connect(&on_motion_absolute);
    core.connect(&on_axis);
    core.connect(&on_swipe);
    core.connect(&on_pinch);
    core.connect(&on_hold);
    core.connect(&on_touch);
    core.connect(&on_tip);
    core.connect(&on_swipe_update);
    core.connect(&on_swipe_end);
    core.connect(&on_pinch_update);
    core.connect(&on_pinch_end);
    core.connect(&on_hold_end);
    core.connect(&on_touch_motion);
    core.connect(&on_touch_up);
    core.connect(&on_tablet_axis);
    core.connect(&on_tablet_proximity);
    core.connect(&on_tablet_button);
}

cover_t::~cover_t()
{
    ipc->unregister_method("zirah-capture/cover");
    ipc->unregister_method("zirah-capture/cover-fit");
    // Unloaded while covered, the compositor going on (its plugins read
    // again): nothing keeps input from the desktop from here, so it's locked
    if ((covered() || lockdown) && (wf::get_core().get_current_state() != wf::compositor_state_t::SHUTDOWN))
    {
        LOGW("zirah-capture: cover: unloaded while covered; locking the screen");
        wf::get_core().run("loginctl lock-session");
    }

    // (the desktop goes back where it came from)
    lockdown = false;
    uncover("the compositor is going");
    leave_watch.disconnect();
    let_twins_go(true);
    pointers(true);
    if (backend)
    {
        wlr_multi_backend_remove(wf::get_core().backend, backend);
        wlr_backend_destroy(backend);
        backend = nullptr;
    }
}

void cover_t::refresh_soon()
{
    if (covered())
    {
        later.run_once([this] { refresh(); });
    }
}

void cover_t::refresh()
{
    // Each step is done only where it's needed, so this may run at any time
    if (!covered())
    {
        return;
    }

    // A screen plugged in while covered: a twin of its own (the shell covers it)
    for (auto real : real_outputs())
    {
        const auto name = real->to_string();
        if (std::none_of(twins.begin(), twins.end(), [&name] (const twin_t& t) { return t.real == name; }))
        {
            add_twin(real);
        }
    }

    settle();
    place();
    guard_views();
    // (again each time: a device plugged in, or Wayfire reading its
    // configuration again, switches its own back on)
    pointers(!blocking());
}

bool cover_t::blocking() const
{
    // (asked at each event: the lock may have just gone, and a key then is the desktop's)
    return (covered() || lockdown) && !lock_up();
}

bool cover_t::lock_up() const
{
    // Every real screen held by the lock, and a lock surface (or the crashed
    // lock's stand-in) on one: Wayfire's session-lock inhibits the screens and
    // moves the keyboard to the lock once it's locked, not while it's locking
    bool surface = false, any = false;
    for (auto o : real_outputs())
    {
        any = true;
        if (!o->is_inhibited())
        {
            return false;
        }

        surface = surface || !o->node_for_layer(wf::scene::layer::LOCK)->get_children().empty();
    }

    return any && surface && locked();
}

void cover_t::tell_owner()
{
    if (owner && !orphan)
    {
        owner->send_json(nlohmann::json{{"event", "zirah-capture/cover-changed"}});
    }
}

void cover_t::relock(const char *why)
{
    relock_at = now_ms();
    LOGI("zirah-capture: cover: asking for the lock (", why, ")");
    wf::get_core().run("loginctl lock-session");
    if (!watch.is_connected())
    {
        watch.set_timeout(watch_ms, [this] { return tick(); });
    }
}

std::vector<wf::output_t*> cover_t::real_outputs() const
{
    std::vector<wf::output_t*> out;
    for (auto o : wf::get_core().output_layout->get_outputs())
    {
        const bool twin = std::any_of(twins.begin(), twins.end(),
            [o] (const twin_t& t) { return t.handle == o->handle; });
        if (!twin && !wlr_output_is_headless(o->handle))
        {
            out.push_back(o);
        }
    }

    // The main screen first is the shell's business; here: left to right
    std::sort(out.begin(), out.end(), [] (wf::output_t *a, wf::output_t *b)
    {
        const auto ga = a->get_layout_geometry(), gb = b->get_layout_geometry();
        return ga.x < gb.x || (ga.x == gb.x && ga.y < gb.y);
    });
    return out;
}

// While covered, a pointer that isn't this computer's own (Zirah Remote's)
// stays on the twins: the nearest point of the nearest one. The screen's
// program keeps each move on the twin it shows, by where the screens were
// when it last heard (xdg-output); while the layout changes (a twin set to
// the app window's size) its numbers could point at a real screen for a
// moment, and a click there would reach the cover
wf::pointf_t cover_t::on_twins(wf::pointf_t at) const
{
    auto *layout = wf::get_core().output_layout->get_handle();
    bool found   = false;
    wf::pointf_t best = at;
    double best_d     = 0;
    for (const auto& t : twins)
    {
        wlr_box b;
        wlr_output_layout_get_box(layout, t.handle, &b);
        if ((b.width <= 0) || (b.height <= 0))
        {
            continue;
        }

        // (inside it: its last point is a little short of its edge)
        const wf::pointf_t in{std::clamp(at.x, double(b.x), b.x + b.width - 1.0 / 256),
            std::clamp(at.y, double(b.y), b.y + b.height - 1.0 / 256)};
        const double d = (in.x - at.x) * (in.x - at.x) + (in.y - at.y) * (in.y - at.y);
        if (!found || (d < best_d))
        {
            found  = true;
            best   = in;
            best_d = d;
        }
    }

    // (no twin in the layout yet: it stays where it is)
    return found ? best : wf::get_core().get_cursor_position();
}

cover_t::twin_t*cover_t::twin_named(const std::string& name)
{
    for (auto& t : twins)
    {
        if (t.name == name)
        {
            return &t;
        }
    }

    return nullptr;
}

nlohmann::json cover_t::state() const
{
    auto r = wf::ipc::json_ok();
    r["covered"]  = covered();
    r["locked"]   = locked();
    r["lockUp"]   = lock_up();
    r["lockdown"] = lockdown;
    r["orphan"]   = orphan;
    r["idle"]    = (now_ms() - last_real) / 1000;
    r["real"]    = nlohmann::json::array();
    for (auto o : real_outputs())
    {
        r["real"].push_back(o->to_string());
    }

    r["screens"] = nlohmann::json::array();
    for (const auto& t : twins)
    {
        nlohmann::json s = {{"name", t.name}, {"of", t.real}, {"width", t.width}, {"height", t.height},
            {"scale", t.scale}, {"own", t.own}, {"x", t.x}, {"y", 0}};
        if (auto o = wf::get_core().output_layout->find_output(t.handle))
        {
            const auto g = o->get_layout_geometry();
            s["x"] = g.x;
            s["y"] = g.y;
        }

        r["screens"].push_back(s);
    }

    return r;
}

// --- Covering and uncovering ---------------------------------------------

bool cover_t::cover()
{
    auto& core = wf::get_core();
    const auto reals = real_outputs();
    if (reals.empty())
    {
        return false;
    }

    if (!backend)
    {
        backend = wlr_headless_backend_create(core.ev_loop);
        if (!backend)
        {
            LOGE("zirah-capture: cover: no headless backend");
            return false;
        }

        if (!wlr_multi_backend_add(core.backend, backend))
        {
            wlr_backend_destroy(backend);
            backend = nullptr;
            LOGE("zirah-capture: cover: the headless backend can't join");
            return false;
        }

        wlr_backend_start(backend);
    }

    for (auto real : reals)
    {
        add_twin(real);
    }

    if (twins.empty())
    {
        return false;
    }

    was_locked = lock_up();
    // (pens off even while the lock is up: pointers()); the lock screen keeps the rest
    pointers(was_locked);

    place();
    settle();
    if (!watch.is_connected())
    {
        watch.set_timeout(watch_ms, [this] { return tick(); });
    }

    return true;
}

void cover_t::add_twin(wf::output_t *real)
{
    int w = 0, h = 0;
    wlr_output_transformed_resolution(real->handle, &w, &h);
    if (!backend || (w <= 0) || (h <= 0))
    {
        return;
    }

    twin_t t;
    t.real   = real->to_string();
    t.width  = w;
    t.height = h;
    t.scale  = real->handle->scale > 0 ? real->handle->scale : 1;
    // (Wayfire sets it up as it comes: output_added, inside this call)
    pointer_safe();
    t.handle = wlr_headless_add_output(backend, w, h);
    if (!t.handle)
    {
        LOGE("zirah-capture: cover: no twin for ", t.real);
        return;
    }

    t.name = t.handle->name;
    twins.push_back(std::move(t));
    LOGI("zirah-capture: cover: ", twins.back().name, " stands in for ", twins.back().real, " (", w, "×", h, ")");
}

void cover_t::settle()
{
    auto& core   = wf::get_core();
    auto& layout = *core.output_layout;
    wf::output_t *focus  = nullptr;
    wf::output_t *active = core.seat->get_active_output();
    for (auto& t : twins)
    {
        auto twin = layout.find_output(t.handle);
        if (!twin || t.swapped)
        {
            continue;
        }

        auto real = layout.find_output(t.real);
        if (!real)
        {
            continue;
        }

        // The real screen's desktop, as it is, onto the twin; the real screen
        // gets an empty one (only the shell's cover and wallpaper show there)
        auto desk = real->wset();
        t.fresh = wf::workspace_set_t::create();
        real->set_workspace_set(t.fresh);
        twin->set_workspace_set(desk);
        t.swapped = true;
        if ((real == active) || !focus)
        {
            focus = twin;
        }
    }

    if (focus)
    {
        core.seat->focus_output(focus);
        const auto g = focus->get_layout_geometry();
        core.warp_cursor({g.x + g.width / 2.0, g.y + g.height / 2.0});
    }
}

void cover_t::configure(twin_t& t)
{
    auto& layout = *wf::get_core().output_layout;
    if (t.own)
    {
        // Its real screen's size and scale (as it is now: Displays may change it)
        if (auto real = layout.find_output(t.real))
        {
            int w = 0, h = 0;
            wlr_output_transformed_resolution(real->handle, &w, &h);
            if ((w > 0) && (h > 0))
            {
                t.width  = w;
                t.height = h;
                t.scale  = real->handle->scale > 0 ? real->handle->scale : 1;
            }
        }
    }

    auto config = layout.get_current_configuration();
    auto it     = config.find(t.handle);
    if (it == config.end())
    {
        return;
    }

    wf::output_state_t& st = it->second;
    const bool same = (st.source == wf::OUTPUT_IMAGE_SOURCE_SELF) && (st.mode.width == t.width) &&
        (st.mode.height == t.height) && (std::abs(st.scale - t.scale) < 0.001) &&
        (st.transform == WL_OUTPUT_TRANSFORM_NORMAL) && !st.position.is_automatic_position() &&
        (st.position.get_x() == t.x) && (st.position.get_y() == 0);
    if (same)
    {
        hold(t);
        return;
    }

    // Set at most 6 times in 2 s: applying the layout says it changed, which
    // brings this back here; if something keeps setting it otherwise, the
    // twin keeps what it has rather than going round and round. What was
    // asked last (an app window dragged bigger) is set once that's over
    const int64_t at = now_ms();
    if (at - t.set_since > 2000)
    {
        t.set_since = at;
        t.sets = 0;
    }

    if (++t.sets > 6)
    {
        if (!place_later.is_connected())
        {
            place_later.set_timeout(uint32_t(std::max<int64_t>(t.set_since + 2010 - at, 10)), [this] { place(); });
        }

        if (t.sets == 7)
        {
            LOGW("zirah-capture: cover: ", t.name, " keeps changing: source ", int(st.source), " mode ",
                st.mode.width, "×", st.mode.height, "@", st.mode.refresh, " scale ", st.scale, " transform ",
                int(st.transform), " at ", st.position.is_automatic_position() ? std::string("auto") :
                std::to_string(st.position.get_x()) + "," + std::to_string(st.position.get_y()),
                "; wanted ", t.width, "×", t.height, " at ", t.scale, " at ", t.x, ",0");
        }

        return;
    }

    // A real screen Wayfire places by itself goes right of every placed one,
    // the twin too, which then goes right of it again, and so on: each stays
    // where it is now while covered (put back on uncover)
    for (auto& [handle, other] : config)
    {
        if (wlr_output_is_headless(handle) || (other.source == wf::OUTPUT_IMAGE_SOURCE_NONE) ||
            !other.position.is_automatic_position())
        {
            continue;
        }

        if (auto o = layout.find_output(handle))
        {
            const auto g = o->get_layout_geometry();
            other.position = wf::output_config::position_t(g.x, g.y);
            pinned[o->to_string()] = {g.x, g.y};
        }
    }

    st.source = wf::OUTPUT_IMAGE_SOURCE_SELF;
    st.mode.width   = t.width;
    st.mode.height  = t.height;
    st.mode.refresh = 60000;
    st.uses_custom_mode = true;
    st.scale     = t.scale;
    st.transform = WL_OUTPUT_TRANSFORM_NORMAL;
    st.position  = wf::output_config::position_t(t.x, 0);
    hold(t);
    pointer_safe();
    if (!layout.apply_configuration(config))
    {
        LOGW("zirah-capture: cover: ", t.name, " didn't take ", t.width, "×", t.height, " at ", t.scale);
    }
}

// Wayfire reading its configuration again (any option set over IPC: the
// dock's room, Displays…) gives every screen what its output section says,
// a twin's by default scale 1 at a place of Wayfire's own: the twin would go
// to that and back here again, its windows laid out twice, the dock moved and
// its room set again (another reading), round and round. So its section says
// what it has, held against the configuration file too, until it goes
void cover_t::hold(twin_t& t)
{
    if (!t.held)
    {
        auto& backend = wf::get_core().config_backend;
        t.held = backend ? backend->get_output_section(t.handle) : nullptr;
        if (!t.held)
        {
            return;
        }

        for (const char *name : {"mode", "position", "scale", "transform"})
        {
            if (auto opt = t.held->get_option_or(name))
            {
                opt->set_locked(true);
            }
        }
    }

    const std::pair<const char*, std::string> want[] = {
        {"mode", std::to_string(t.width) + "x" + std::to_string(t.height) + "@60000"},
        {"position", std::to_string(t.x) + ", 0"},
        {"scale", wf::option_type::to_string<double>(t.scale)},
        {"transform", "normal"},
    };
    for (const auto& [name, value] : want)
    {
        auto opt = t.held->get_option_or(name);
        if (opt && (opt->get_value_str() != value) && !opt->set_value_str(value))
        {
            LOGW("zirah-capture: cover: ", t.name, "'s ", name, " can't be ", value);
        }
    }
}

// The twin goes: its section as it was (the next twin may have its name)
void cover_t::let_go(twin_t& t)
{
    if (!t.held)
    {
        return;
    }

    for (const char *name : {"mode", "position", "scale", "transform"})
    {
        if (auto opt = t.held->get_option_or(name))
        {
            opt->reset_to_default();
            opt->set_locked(false);
        }
    }

    t.held = nullptr;
}

// Right after Wayfire made its pointer's theme again (on_reload) and before
// it sets the pointer's image from it, the pointer still names an image of
// the freed theme: a screen that comes, or changes its scale, then has
// wlroots load that image at its scale from the freed theme (Wayfire
// crashed: a twin set to scale 2 while the shell set the dock's room). The
// image is let go of first; Wayfire's own setting it comes next, as always
// after reading its configuration (a hidden pointer has none to let go of)
void cover_t::pointer_safe()
{
    if (pointer_new)
    {
        auto& core = wf::get_core();
        wlr_cursor_unset_image(core.get_wlr_cursor());
        core.set_cursor("default");
    }
}

void cover_t::place()
{
    // Side by side, right of the real screens (never over them: the pointer
    // and the place of new windows go by the layout)
    int right = 0;
    for (auto o : real_outputs())
    {
        const auto g = o->get_layout_geometry();
        right = std::max(right, g.x + g.width);
    }

    // (and of twins still going: a new one never on top of one)
    for (auto& t : leaving)
    {
        if (auto o = t.handle ? wf::get_core().output_layout->find_output(t.handle) : nullptr)
        {
            const auto g = o->get_layout_geometry();
            right = std::max(right, g.x + g.width);
        }
    }

    for (auto& t : twins)
    {
        t.x = right;
        right += int(std::ceil(t.width / t.scale));
    }

    for (auto& t : twins)
    {
        configure(t);
    }
}

void cover_t::guard_views()
{
    // Nothing of the desktop on this computer's own screens while covered: a
    // window that opens there, or is sent there, goes to the twin
    if (!covered())
    {
        return;
    }

    auto& layout = *wf::get_core().output_layout;
    for (auto real : real_outputs())
    {
        wf::output_t *to = nullptr;
        for (auto& t : twins)
        {
            if (t.swapped && (t.real == real->to_string()))
            {
                to = layout.find_output(t.handle);
            }
        }

        if (!to)
        {
            for (auto& t : twins)
            {
                if (auto o = layout.find_output(t.handle))
                {
                    to = o;
                    break;
                }
            }
        }

        if (!to)
        {
            continue;
        }

        for (auto& view : real->wset()->get_views())
        {
            LOGI("zirah-capture: cover: a window came to ", real->to_string(), "; it goes to ", to->to_string());
            wf::move_view_to_output(view, to, true);
        }
    }
}

void cover_t::uncover(const char *why)
{
    if (!covered())
    {
        return;
    }

    auto& core   = wf::get_core();
    auto& layout = *core.output_layout;
    std::vector<twin_t> gone;
    gone.swap(twins);   // (covered() is false from here: the guards stand down)
    const auto reals = real_outputs();
    wf::output_t *main = reals.empty() ? nullptr : reals.front();
    if (auto active = core.seat->get_active_output())
    {
        for (auto& t : gone)
        {
            if ((t.handle == active->handle) && layout.find_output(t.real))
            {
                main = layout.find_output(t.real);
            }
        }
    }

    // Each desktop back on its own screen; one whose screen went meanwhile,
    // onto the first
    for (auto& t : gone)
    {
        auto twin = layout.find_output(t.handle);
        auto real = layout.find_output(t.real);
        if (!twin || !t.swapped)
        {
            continue;
        }

        if (real)
        {
            auto desk  = twin->wset();
            auto fresh = real->wset();
            twin->set_workspace_set(wf::workspace_set_t::create());
            real->set_workspace_set(desk);
            for (auto& view : fresh->get_views())
            {
                wf::move_view_to_output(view, real, true);
            }
        }
    }

    // (and whatever else is on a twin: onto its real screen, or the first)
    for (auto& t : gone)
    {
        auto twin = layout.find_output(t.handle);
        auto to   = layout.find_output(t.real) ? layout.find_output(t.real) : main;
        if (twin && to)
        {
            for (auto& view : twin->wset()->get_views())
            {
                wf::move_view_to_output(view, to, true);
            }
        }
    }

    if (main)
    {
        core.seat->focus_output(main);
        const auto g = main->get_layout_geometry();
        core.warp_cursor({g.x + g.width / 2.0, g.y + g.height / 2.0});
    }

    // (lockdown stays until the lock is up: the watch goes on for it)
    if (!lockdown || lock_up())
    {
        lockdown = false;
        pointers(true);
        forget_keys();
        if (!in_tick)
        {
            watch.disconnect();
        }
    }

    owner  = nullptr;
    orphan = false;

    later.disconnect();
    place_later.disconnect();
    leave(std::move(gone));

    // The real screens Wayfire placed by itself before: so again, unless
    // something placed them meanwhile (Displays)
    if (!pinned.empty())
    {
        auto config = layout.get_current_configuration();
        bool any    = false;
        for (auto& [handle, st] : config)
        {
            auto o  = layout.find_output(handle);
            auto it = o ? pinned.find(o->to_string()) : pinned.end();
            if ((it != pinned.end()) && !st.position.is_automatic_position() &&
                (st.position.get_x() == it->second.x) && (st.position.get_y() == it->second.y))
            {
                st.position = wf::output_config::position_t();
                any = true;
            }
        }

        pinned.clear();
        if (any && !layout.apply_configuration(config))
        {
            LOGW("zirah-capture: cover: the screens' places couldn't be put back");
        }
    }

    LOGI("zirah-capture: cover: the desktop is on this computer's own screens again (", why, ")");
}

// The twins go: first for the clients (their wl_output goes), then, once
// nothing of a client is on one (at most 2 s), for the compositor. Wayfire's
// session lock lets go of a lock surface only while its screen is there: a
// screen taken away under the lock screen's surface left that surface's
// controller on the gone screen's layer, and the lock screen's next frame
// there crashed Wayfire (31 Dec 2026: relocked as they left, a twin at scale
// 2, the lock drawing it slower). Seeing its screen go, a client takes its
// surfaces off it itself (the lock screen its window, the shell its panels)
void cover_t::leave(std::vector<twin_t>&& gone)
{
    const int64_t at = now_ms();
    for (auto& t : gone)
    {
        wlr_output_destroy_global(t.handle);
        t.set_since = at;
        // Destroyed meanwhile by something else (anyone's destroy-headless-
        // output): forgotten, never destroyed again (as at the end here: the
        // entry is gone by then, and only the listener goes)
        t.destroyed = std::make_unique<wf::wl_listener_wrapper>();
        auto *listener = t.destroyed.get();
        wlr_output *handle = t.handle;
        listener->set_callback([this, listener, handle] (void*)
        {
            listener->disconnect();
            for (auto& l : leaving)
            {
                if (l.handle == handle)
                {
                    let_go(l);
                    l.handle = nullptr;
                }
            }
        });
        listener->connect(&t.handle->events.destroy);
        leaving.push_back(std::move(t));
    }

    if (!let_twins_go(false) || leave_watch.is_connected())
    {
        return;
    }

    leave_watch.set_timeout(25, [this] { return let_twins_go(false); });
}

// @now: whatever is still on them (the compositor going)
bool cover_t::let_twins_go(bool now)
{
    auto& layout = *wf::get_core().output_layout;
    const int64_t at = now_ms();
    for (auto it = leaving.begin(); it != leaving.end();)
    {
        if (!it->handle)
        {
            it = leaving.erase(it);
            continue;
        }

        auto o = layout.find_output(it->handle);
        const bool held = o && holds_surfaces(o);
        if (held && !now && (at - it->set_since < 2000))
        {
            ++it;
            continue;
        }

        if (held && !now)
        {
            LOGW("zirah-capture: cover: ", it->name, " still has a client's surface after 2 s; it goes anyway");
        }

        twin_t t = std::move(*it);
        it = leaving.erase(it);
        let_go(t);
        wlr_output_destroy(t.handle);
    }

    return !leaving.empty();
}

bool cover_t::tick()
{
    in_tick = true;
    const bool again = step();
    in_tick = false;
    return again;
}

bool cover_t::step()
{
    if (!covered() && !lockdown)
    {
        return false;
    }

    const bool now = lock_up();
    if (now && !was_locked)
    {
        up_since = now_ms();
    }

    if (now != was_locked)
    {
        was_locked = now;
        // The lock screen is the lock screen: everything works on it
        pointers(now);
        if (!now)
        {
            forget_keys();
        }
    }

    if (lockdown && now && !orphan)
    {
        // (a twin went, and the lock is up now: as covered as before, or not covered)
        lockdown = false;
        if (!covered())
        {
            pointers(true);   // (its pens too)
            LOGI("zirah-capture: cover: locked; this computer's own keys and pointer work again");
            return false;
        }
    }

    if (orphan && now && (now_ms() - up_since >= settled_ms))
    {
        // The desktop back behind the lock, once it has held a while (a lock
        // screen that was opening as the shell went has had its say)
        lockdown = false;
        uncover("locked after the shell went");
        pointers(true);   // (its pens too, if no twin was left to uncover)
        return false;
    }

    if ((orphan || lockdown) && !now && (now_ms() - relock_at > relock_ms))
    {
        relock(orphan ? "the shell went" : "a twin went");
    }

    return true;
}

namespace
{
bool is_pen(wlr_input_device *dev)
{
    return dev && ((dev->type == WLR_INPUT_DEVICE_TABLET) || (dev->type == WLR_INPUT_DEVICE_TABLET_PAD));
}
}

void cover_t::pointers(bool on)
{
    // Pens and their pads can't be stopped event by event (Wayfire 0.9's
    // tablet goes by no processing mode): off for as long as it's covered
    // or locked down, on the lock screen too, even one with keys of its own
    const bool pens_off = covered() || lockdown;
    if (on)
    {
        for (auto it = switched_off.begin(); it != switched_off.end();)
        {
            if (pens_off && is_pen((*it)->get_wlr_handle()))
            {
                ++it;
                continue;
            }

            (*it)->set_enabled(true);
            it = switched_off.erase(it);
        }
    }

    for (auto& d : wf::get_core().get_input_devices())
    {
        wlr_input_device *dev = d->get_wlr_handle();
        const bool pen = is_pen(dev);
        if (!is_real(dev) || (on && !(pen && pens_off)) ||
            (!pen && ((dev->type == WLR_INPUT_DEVICE_KEYBOARD) || (dev->type == WLR_INPUT_DEVICE_SWITCH))))
        {
            continue;
        }

        // (a keyboard with a touchpad of its own stays on: its keys are the
        // cover's; its pointer's events are dropped one by one instead)
        libinput_device *li = wlr_libinput_get_device_handle(dev);
        if (!li || (!pen && libinput_device_has_capability(li, LIBINPUT_DEVICE_CAP_KEYBOARD)))
        {
            continue;
        }

        // One the person switched off is theirs (not switched on after); one
        // this switched off is switched off again (Wayfire may have switched
        // it back on, reading its configuration)
        if (!switched_off.count(d.get()) && !d->is_enabled())
        {
            continue;
        }

        if (d->set_enabled(false))
        {
            switched_off.insert(d.get());
        }
    }
}

// --- What's typed on the cover -------------------------------------------

void cover_t::typed(wlr_keyboard *keyboard, uint32_t keycode, bool down)
{
    if (!keyboard || !keyboard->keymap)
    {
        return;
    }

    // Each keyboard's own state, from its own keymap (its layout): the
    // keyboard's state in wlroots isn't moved by these keys (update_state)
    xkb_state *& st = keys[keyboard];
    if (st && (xkb_state_get_keymap(st) != keyboard->keymap))
    {
        xkb_state_unref(st);
        st = nullptr;
    }

    if (!st && !(st = xkb_state_new(keyboard->keymap)))
    {
        return;
    }

    const xkb_keycode_t code = keycode + 8;
    if (down && owner && !orphan)
    {
        const xkb_keysym_t sym = xkb_state_key_get_one_sym(st, code);
        const char *key = nullptr;
        std::string text;
        if ((sym == XKB_KEY_Return) || (sym == XKB_KEY_KP_Enter))
        {
            key = "enter";
        } else if (sym == XKB_KEY_BackSpace)
        {
            key = "back";
        } else if (sym == XKB_KEY_Escape)
        {
            key = "escape";
        } else if (!xkb_state_mod_name_is_active(st, XKB_MOD_NAME_CTRL, XKB_STATE_MODS_EFFECTIVE) &&
                   !xkb_state_mod_name_is_active(st, XKB_MOD_NAME_ALT, XKB_STATE_MODS_EFFECTIVE) &&
                   !xkb_state_mod_name_is_active(st, XKB_MOD_NAME_LOGO, XKB_STATE_MODS_EFFECTIVE))
        {
            char buf[64] = {};
            const int n = xkb_state_key_get_utf8(st, code, buf, sizeof(buf));
            if ((n > 0) && (n < int(sizeof(buf))) && (static_cast<unsigned char>(buf[0]) >= 0x20) && (buf[0] != 0x7f))
            {
                key  = "text";
                text = buf;
            }

            std::fill(std::begin(buf), std::end(buf), 0);
        }

        if (key)
        {
            nlohmann::json ev = {{"event", "zirah-capture/cover-key"}, {"key", key}};
            if (!text.empty())
            {
                ev["text"] = text;
            }

            owner->send_json(ev);
            std::fill(text.begin(), text.end(), '\0');
        }
    }

    xkb_state_update_key(st, code, down ? XKB_KEY_DOWN : XKB_KEY_UP);
}

void cover_t::forget_keys()
{
    for (auto& [kb, st] : keys)
    {
        xkb_state_unref(st);
    }

    keys.clear();
}
}
