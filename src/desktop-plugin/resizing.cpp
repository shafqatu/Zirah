// Windows follow a drag of their edges: resizing.hpp.
#include "resizing.hpp"

#include <wayfire/core.hpp>
#include <wayfire/debug.hpp>
#include <wayfire/output.hpp>
#include <wayfire/output-layout.hpp>
#include <wayfire/toplevel.hpp>
#include <wayfire/toplevel-view.hpp>
#include <wayfire/txn/transaction-manager.hpp>
#include <wayfire/nonstd/wlroots-full.hpp>

#include <algorithm>

namespace
{
// How often, and how long at most, a window whose grab has ended waits for
// its last size to be answered (Wayfire waits core/transaction_timeout for
// an app, 1 s in Zirah's wayfire.ini, then shows the size anyway)
constexpr int SETTLE_EVERY_MS   = 16;
constexpr int SETTLE_AT_MOST_MS = 1100;

wayfire_toplevel_view view_by_id(uint32_t id)
{
    for (auto& view : wf::get_core().get_all_views())
    {
        if (view->get_id() == id)
        {
            return wf::toplevel_cast(view);
        }
    }

    return nullptr;
}

// The window's xdg toplevel while it's on the screen; none for other kinds
wlr_xdg_toplevel *xdg_toplevel_of(wayfire_toplevel_view view)
{
    wlr_surface *surface = (view && view->is_mapped()) ? view->get_wlr_surface() : nullptr;
    wlr_xdg_toplevel *toplevel = surface ? wlr_xdg_toplevel_try_from_wlr_surface(surface) : nullptr;
    return (toplevel && toplevel->base->initialized) ? toplevel : nullptr;
}

void set_resizing(wayfire_toplevel_view view, bool on)
{
    wlr_xdg_toplevel *toplevel = xdg_toplevel_of(view);
    if (!toplevel || (toplevel->scheduled.resizing == on))
    {
        return;
    }

    // With the next configure, at the size Wayfire last asked for. Wayfire
    // takes an answer to a later configure for the one it waits for, so an
    // extra one never holds up a change.
    wlr_xdg_toplevel_set_resizing(toplevel, on);
    LOGI("zirah-desktop: ", view->get_app_id(), " (", view->get_id(), ") ", on ? "resizing" : "resized");
}
}

void zirah_resizing::init()
{
    on_grab.set_callback([this] (wobbly_signal *ev)
    {
        if (!(ev->events & WOBBLY_EVENT_GRAB) || !ev->view)
        {
            return;
        }

        // The resize plugin's grab: it has just activated on the window's
        // screen (on the one the grab began on, for a window reaching onto
        // another) and holds no window yet. Move's grab, and the others,
        // come with their own plugin active instead.
        auto free_grab = [this] (wf::output_t *output)
        {
            return output && output->is_plugin_active("resize") &&
                std::none_of(held.begin(), held.end(), [=] (const held_t& h) { return h.output == output; });
        };
        wf::output_t *output = ev->view->get_output();
        if (!free_grab(output))
        {
            output = nullptr;
            for (wf::output_t *o : wf::get_core().output_layout->get_outputs())
            {
                if (free_grab(o))
                {
                    output = o;
                    break;
                }
            }
        }

        if (!output)
        {
            return;
        }

        const uint32_t id = ev->view->get_id();
        held.push_back({id, output});
        // Grabbed again before the last drag settled: it simply stays resizing
        ending.erase(std::remove_if(ending.begin(), ending.end(),
            [=] (const ending_t& e) { return e.view == id; }), ending.end());
        set_resizing(ev->view, true);
    });

    on_plugin.set_callback([this] (wf::output_plugin_activated_changed_signal *ev)
    {
        if (ev->activated || (ev->plugin_name != "resize"))
        {
            return;
        }

        for (auto it = held.begin(); it != held.end();)
        {
            if (it->output == ev->output)
            {
                ended(it->view);
                it = held.erase(it);
            } else
            {
                ++it;
            }
        }
    });

    wf::get_core().connect(&on_grab);
    wf::get_core().connect(&on_plugin);
}

// Not at once: the drag's last size may not even have been sent yet (Wayfire
// starts each change when the event loop is next idle)
void zirah_resizing::ended(uint32_t view)
{
    ending.push_back({view, 0});
    if (!settle.is_connected())
    {
        settle.set_timeout(SETTLE_EVERY_MS, [this] { return settle_step(); });
    }
}

bool zirah_resizing::settle_step()
{
    auto& tx = wf::get_core().tx_manager;
    for (auto it = ending.begin(); it != ending.end();)
    {
        const wayfire_toplevel_view view = view_by_id(it->view);
        it->waited_ms += SETTLE_EVERY_MS;
        if (view && (it->waited_ms < SETTLE_AT_MOST_MS) &&
            (tx->is_object_committed(view->toplevel()) || tx->is_object_pending(view->toplevel())))
        {
            ++it;
            continue;
        }

        set_resizing(view, false);
        it = ending.erase(it);
    }

    return !ending.empty();
}

void zirah_resizing::fini()
{
    on_grab.disconnect();
    on_plugin.disconnect();
    settle.disconnect();
    for (const held_t& h : held)
    {
        set_resizing(view_by_id(h.view), false);
    }

    for (const ending_t& e : ending)
    {
        set_resizing(view_by_id(e.view), false);
    }

    held.clear();
    ending.clear();
}
