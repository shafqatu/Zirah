#include "arrange.hpp"
#include "sizes.hpp"
#include "zirah-window-v1-protocol.h"

#include <wayfire/output.hpp>
#include <wayfire/output-layout.hpp>
#include <wayfire/plugins/ipc/ipc-helpers.hpp>
#include <wayfire/scene.hpp>
#include <wayfire/seat.hpp>
#include <wayfire/toplevel.hpp>
#include <wayfire/toplevel-view.hpp>
#include <wayfire/window-manager.hpp>
#include <wayfire/workarea.hpp>
#include <wayfire/workspace-set.hpp>

#include <linux/input-event-codes.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace
{
using zirah_arrange::clock;

// A card the pointer opened that nobody closed (the shell gone): its watch ends by itself
constexpr int WATCH_MOST_MS = 120 * 1000;

// A point on a node's surface to the whole desktop, and back: through every
// node above it (each one's to_global/to_local is one step: the view's place,
// the screen's place in the layout)
wf::pointf_t to_desktop(wf::scene::node_t *node, wf::pointf_t p)
{
    for (; node; node = node->parent())
    {
        p = node->to_global(p);
    }

    return p;
}

wf::pointf_t from_desktop(wf::scene::node_t *node, wf::pointf_t p)
{
    std::vector<wf::scene::node_t*> chain;
    for (; node; node = node->parent())
    {
        chain.push_back(node);
    }

    for (auto it = chain.rbegin(); it != chain.rend(); ++it)
    {
        p = (*it)->to_local(p);
    }

    return p;
}

wlr_surface *root_of(wlr_surface *s)
{
    return s ? wlr_surface_get_root_surface(s) : nullptr;
}

// ---- zirah-window-v1: the requests ----

// One app's zirah_window_v1, for one of its surfaces (which may go first)
struct window_t
{
    wl_listener surface_gone;         // (the first thing in it)
    wl_resource *surface;
};

// The plugin's one, while it's loaded (an app's objects can outlive it as the desktop ends)
zirah_arranger *the_one = nullptr;

void window_destroy(wl_client*, wl_resource *resource)
{
    wl_resource_destroy(resource);
}

void window_show_arrange(wl_client *client, wl_resource *resource, wl_resource*, uint32_t serial,
    int32_t x, int32_t y, int32_t width, int32_t height)
{
    auto *w = static_cast<window_t*>(wl_resource_get_user_data(resource));
    if (w && the_one)
    {
        the_one->asked_by_app(client, w->surface, serial, {x, y, width, height});
    }
}

const struct zirah_window_v1_interface window_impl = {
    window_destroy,
    window_show_arrange,
};

void window_resource_gone(wl_resource *resource)
{
    auto *w = static_cast<window_t*>(wl_resource_get_user_data(resource));
    if (!w)
    {
        return;
    }

    if (w->surface)
    {
        wl_list_remove(&w->surface_gone.link);
    }

    delete w;
}

void manager_destroy(wl_client*, wl_resource *resource)
{
    wl_resource_destroy(resource);
}

void manager_get_window(wl_client *client, wl_resource *resource, uint32_t id, wl_resource *surface)
{
    auto *res = wl_resource_create(client, &zirah_window_v1_interface, wl_resource_get_version(resource), id);
    if (!res)
    {
        wl_client_post_no_memory(client);
        return;
    }

    auto *w = new window_t;
    w->surface = surface;
    w->surface_gone.notify = [] (wl_listener *listener, void*)
    {
        // (the listener is the first thing in it)
        auto *w = reinterpret_cast<window_t*>(listener);
        wl_list_remove(&w->surface_gone.link);
        w->surface = nullptr;
    };
    wl_resource_add_destroy_listener(surface, &w->surface_gone);
    wl_resource_set_implementation(res, &window_impl, w, window_resource_gone);
}

const struct zirah_window_manager_v1_interface manager_impl = {
    manager_destroy,
    manager_get_window,
};

void bind_manager(wl_client *client, void *data, uint32_t version, uint32_t id)
{
    auto *res = wl_resource_create(client, &zirah_window_manager_v1_interface, version, id);
    if (!res)
    {
        wl_client_post_no_memory(client);
        return;
    }

    wl_resource_set_implementation(res, &manager_impl, data, nullptr);
}
}

void zirah_arranger::init(std::function<void(const nlohmann::json&)> tell_)
{
    tell = std::move(tell_);
    the_one = this;
    global = wl_global_create(wf::get_core().display, &zirah_window_manager_v1_interface, 1, this, bind_manager);

    // The serials the person's keys, clicks and touches send each app: an
    // app's request that carries one of its own latest is the person's
    on_key_before = [this] (wf::input_event_signal<wlr_keyboard_key_event> *ev)
    {
        serial_before = wl_display_get_serial(wf::get_core().display);
        // Esc, while a card the pointer opened is up: the card's, not the window's
        if (ev->event->keycode == KEY_ESC)
        {
            const bool down = ev->event->state == WL_KEYBOARD_KEY_STATE_PRESSED;
            if (down && watch)
            {
                ev->mode = wf::input_event_processing_mode_t::IGNORE;
                esc_held = true;
                tell({{"event", "zirah-window"}, {"kind", "arrange-esc"}});
            } else if (!down && esc_held)
            {
                ev->mode = wf::input_event_processing_mode_t::IGNORE;
                esc_held = false;
            }
        }
    };
    on_key_after = [this] (wf::post_input_event_signal<wlr_keyboard_key_event>*)
    {
        sent(wf::get_core().get_current_seat()->keyboard_state.focused_client);
    };
    on_button_before = [this] (wf::input_event_signal<wlr_pointer_button_event>*)
    {
        serial_before = wl_display_get_serial(wf::get_core().display);
    };
    on_button_after = [this] (wf::post_input_event_signal<wlr_pointer_button_event> *ev)
    {
        sent(wf::get_core().get_current_seat()->pointer_state.focused_client);
        if (watch && (ev->event->state == WL_POINTER_BUTTON_STATE_PRESSED))
        {
            follow(true);
        }
    };
    on_touch_before = [this] (wf::input_event_signal<wlr_touch_down_event>*)
    {
        serial_before = wl_display_get_serial(wf::get_core().display);
    };
    on_touch_after = [this] (wf::post_input_event_signal<wlr_touch_down_event> *ev)
    {
        wlr_seat *seat = wf::get_core().get_current_seat();
        wlr_touch_point *point = wlr_seat_touch_get_point(seat, ev->event->touch_id);
        sent(point ? point->client : nullptr);
    };
    on_motion = [this] (wf::post_input_event_signal<wlr_pointer_motion_event>*) { follow(false); };
    on_motion_absolute = [this] (wf::post_input_event_signal<wlr_pointer_motion_absolute_event>*) { follow(false); };
    on_unmapped = [this] (wf::view_unmapped_signal *ev)
    {
        if (watch && ev->view && (ev->view->get_id() == watch->view))
        {
            end_watch();
        }
    };

    // A frame's maximize button (src/decoration): the pointer is on it
    on_frame_asked = [this] (zirah_arrange::asked_signal *ev)
    {
        ask_shell(ev->view, ev->box, true);
    };

    wf::get_core().connect(&on_key_before);
    wf::get_core().connect(&on_key_after);
    wf::get_core().connect(&on_button_before);
    wf::get_core().connect(&on_button_after);
    wf::get_core().connect(&on_touch_before);
    wf::get_core().connect(&on_touch_after);
    wf::get_core().connect(&on_frame_asked);

    ipc_end = [this] (nlohmann::json) -> nlohmann::json
    {
        end_watch();
        return wf::ipc::json_ok();
    };
    ipc_place = [this] (nlohmann::json data) -> nlohmann::json
    {
        if (!data.contains("view_id") || !data["view_id"].is_number_integer())
        {
            return wf::ipc::json_error("which window?");
        }

        for (const char *f : {"x", "y", "width", "height"})
        {
            if (!data.contains(f) || !data[f].is_number())
            {
                return wf::ipc::json_error(std::string("no ") + f);
            }
        }

        auto view = wf::toplevel_cast(wf::ipc::find_view_by_id(data["view_id"]));
        if (!view || !view->is_mapped() || !view->get_output())
        {
            return wf::ipc::json_error("no such window");
        }

        const double x = data["x"], y = data["y"], w = data["width"], h = data["height"];
        const bool fine = (x >= 0) && (y >= 0) && (w > 0.05) && (h > 0.05) && (x + w <= 1.0001) && (y + h <= 1.0001);
        if (!fine)
        {
            return wf::ipc::json_error("not a part of the screen");
        }

        // Grid's own name for the part, when it has one (its halves and quarters)
        std::string slot;
        if (data.contains("slot") && data["slot"].is_string())
        {
            slot = data["slot"].get<std::string>();
            static const char *grids[] = {"l", "r", "tl", "tr", "bl", "br"};
            if (std::none_of(std::begin(grids), std::end(grids), [&] (const char *g) { return slot == g; }))
            {
                slot.clear();
            }
        }

        zirah_arrange::put_in_part(view, x, y, w, h, slot);
        return wf::ipc::json_ok();
    };
    ipc_to_output = [this] (nlohmann::json data) -> nlohmann::json
    {
        if (!data.contains("view_id") || !data["view_id"].is_number_integer() ||
            !data.contains("output") || !data["output"].is_string())
        {
            return wf::ipc::json_error("which window, which screen?");
        }

        auto view = wf::toplevel_cast(wf::ipc::find_view_by_id(data["view_id"]));
        wf::output_t *to = wf::get_core().output_layout->find_output(data["output"].get<std::string>());
        if (!view || !view->is_mapped() || !view->get_output() || !to)
        {
            return wf::ipc::json_error("no such window or screen");
        }

        wf::output_t *from = view->get_output();
        if (from == to)
        {
            return wf::ipc::json_ok();
        }

        // Its part of the free area here, the same part there (the one Arrange put it in,
        // when it still is there: not the room it took beside a neighbour)
        const wf::geometry_t wa = from->workarea->get_workarea();
        const wf::geometry_t g  = view->get_pending_geometry();
        const uint32_t edges    = view->pending_tiled_edges();
        double x = std::clamp((g.x - wa.x) / (double)wa.width, 0.0, 1.0);
        double y = std::clamp((g.y - wa.y) / (double)wa.height, 0.0, 1.0);
        double w = std::clamp(g.width / (double)wa.width, 0.0, 1.0 - x);
        double h = std::clamp(g.height / (double)wa.height, 0.0, 1.0 - y);
        if (auto p = view->get_data<zirah_arrange::placed_t>(); p && zirah_arrange::still_placed(view, *p))
        {
            x = p->x, y = p->y, w = p->width, h = p->height;
        }

        wf::move_view_to_output(view, to, true);
        if (edges == wf::TILED_EDGES_ALL)
        {
            wf::get_core().default_wm->tile_request(view, wf::TILED_EDGES_ALL);
        } else if (edges && (w > 0.05) && (h > 0.05))
        {
            zirah_arrange::put_in_part(view, x, y, w, h, "", false);
        }

        wf::get_core().default_wm->focus_raise_view(view);
        return wf::ipc::json_ok();
    };
    // Every screen, where it is and its free area (on it): the card's little screens and
    // the sizes it shows are this area's
    ipc_screens = [] (nlohmann::json) -> nlohmann::json
    {
        auto list = nlohmann::json::array();
        for (wf::output_t *o : wf::get_core().output_layout->get_outputs())
        {
            const wf::geometry_t g = o->get_layout_geometry(), wa = o->workarea->get_workarea();
            list.push_back({
                {"name", o->handle->name}, {"x", g.x}, {"y", g.y}, {"width", g.width}, {"height", g.height},
                {"area", {{"x", wa.x}, {"y", wa.y}, {"width", wa.width}, {"height", wa.height}}},
            });
        }

        auto ok = wf::ipc::json_ok();
        ok["screens"] = list;
        return ok;
    };
    ipc->register_method("zirah-desktop/arrange-end", ipc_end);
    ipc->register_method("zirah-desktop/place", ipc_place);
    ipc->register_method("zirah-desktop/to-output", ipc_to_output);
    ipc->register_method("zirah-desktop/screens", ipc_screens);
}

void zirah_arranger::fini()
{
    ipc->unregister_method("zirah-desktop/arrange-end");
    ipc->unregister_method("zirah-desktop/place");
    ipc->unregister_method("zirah-desktop/to-output");
    ipc->unregister_method("zirah-desktop/screens");
    end_watch();
    on_frame_asked.disconnect();
    on_key_before.disconnect();
    on_key_after.disconnect();
    on_button_before.disconnect();
    on_button_after.disconnect();
    on_touch_before.disconnect();
    on_touch_after.disconnect();
    if (global)
    {
        // (an app's objects stay, asking nobody: the plugin goes only as the desktop ends)
        wl_global_destroy(global);
        global = nullptr;
    }

    the_one = nullptr;

    for (auto& [client, c] : clients)
    {
        wl_list_remove(&c->gone.link);
    }

    clients.clear();
}

zirah_arranger::client_t& zirah_arranger::of(wl_client *client)
{
    auto it = clients.find(client);
    if (it != clients.end())
    {
        return *it->second;
    }

    auto c = std::make_unique<client_t>();
    c->self   = this;
    c->client = client;
    c->gone.notify = [] (wl_listener *listener, void*)
    {
        // (the listener is the first thing in it)
        auto *c = reinterpret_cast<client_t*>(listener);
        wl_list_remove(&c->gone.link);
        c->self->clients.erase(c->client);
    };
    wl_client_add_destroy_listener(client, &c->gone);
    return *clients.emplace(client, std::move(c)).first->second;
}

// What a key, click or touch was sent to an app: the serials since `serial_before`
void zirah_arranger::sent(wlr_seat_client *to)
{
    const uint32_t after = wl_display_get_serial(wf::get_core().display);
    if (to && to->client && (after != serial_before))
    {
        of(to->client).inputs.add(serial_before + 1, after, clock::now());
    }
}

void zirah_arranger::asked_by_app(wl_client *client, wl_resource *surface_resource, uint32_t serial,
    zirah_arrange::rect_t box)
{
    const auto now = clock::now();
    client_t& c    = of(client);
    if (!c.rate.take(now))
    {
        return;
    }

    zirah_arrange::ask_t a;
    wlr_surface *surface = surface_resource ? wlr_surface_from_resource(surface_resource) : nullptr;
    a.own = surface && (wl_resource_get_client(surface_resource) == client);
    wayfire_toplevel_view view = surface ? wf::toplevel_cast(wf::wl_surface_to_wayfire_view(surface_resource)) : nullptr;
    a.window = view && view->is_mapped() && view->get_output() && (view->get_wlr_surface() == surface);
    a.box    = box;
    if (a.window)
    {
        a.fullscreen    = view->toplevel()->current().fullscreen || view->toplevel()->pending().fullscreen;
        a.surface_width = surface->current.width;
        wlr_seat *seat  = wf::get_core().get_current_seat();
        if (root_of(seat->pointer_state.focused_surface) == surface)
        {
            const auto at = from_desktop(view->get_surface_root_node().get(), wf::get_core().get_cursor_position());
            a.pointer = true;
            a.px = at.x;
            a.py = at.y;
        }

        wlr_touch_point *point;
        wl_list_for_each(point, &seat->touch_state.touch_points, link)
        {
            if (point->surface == surface)
            {
                a.touch = true;
                a.tx = point->sx;
                a.ty = point->sy;
            }
        }

        a.focused = root_of(seat->keyboard_state.focused_surface) == surface;
    }

    a.serial_recent = c.inputs.recent(serial, now);
    const auto verdict = zirah_arrange::judge(a);
    if ((verdict != zirah_arrange::verdict_t::pointer) && (verdict != zirah_arrange::verdict_t::key))
    {
        LOGD("zirah-desktop: an app's Arrange card not opened: ", zirah_arrange::said(verdict));
        return;
    }

    ask_shell(view, {box.x, box.y, box.width, box.height}, verdict == zirah_arrange::verdict_t::pointer);
}

// The shell shows the card under the box (on the view's surface)
void zirah_arranger::ask_shell(wayfire_toplevel_view view, wf::geometry_t box, bool pointer)
{
    if (!view || !view->is_mapped() || !view->get_output() || view->toplevel()->current().fullscreen)
    {
        return;
    }

    auto *node   = view->get_surface_root_node().get();
    const auto a = to_desktop(node, {(double)box.x, (double)box.y});
    const auto b = to_desktop(node, {(double)box.x + box.width, (double)box.y + box.height});
    const wf::geometry_t g = {
        (int)std::lround(std::min(a.x, b.x)), (int)std::lround(std::min(a.y, b.y)),
        (int)std::lround(std::abs(b.x - a.x)), (int)std::lround(std::abs(b.y - a.y)),
    };
    wf::output_t *output = view->get_output();
    const wf::geometry_t og = output->get_layout_geometry();
    tell({
        {"event", "zirah-window"}, {"kind", "arrange"}, {"view", view->get_id()},
        {"output", output->handle->name}, {"x", g.x - og.x}, {"y", g.y - og.y}, {"width", g.width},
        {"height", g.height}, {"how", pointer ? "pointer" : "key"},
    });
    if (pointer)
    {
        start_watch(view->get_id(), g);
    } else
    {
        end_watch();
    }
}

void zirah_arranger::start_watch(uint32_t view, wf::geometry_t box)
{
    const bool was = watch.has_value();
    watch = watch_t{view, box, true};
    if (!was)
    {
        wf::get_core().connect(&on_motion);
        wf::get_core().connect(&on_motion_absolute);
        wf::get_core().connect(&on_unmapped);
    }

    watch_ends.disconnect();
    watch_ends.set_timeout(WATCH_MOST_MS, [this] { end_watch(); });
}

void zirah_arranger::end_watch()
{
    watch.reset();
    watch_ends.disconnect();
    on_motion.disconnect();
    on_motion_absolute.disconnect();
    on_unmapped.disconnect();
}

void zirah_arranger::follow(bool pressed)
{
    if (!watch)
    {
        return;
    }

    const auto at = wf::get_core().get_cursor_position();
    const bool in = zirah_arrange::rect_t{watch->box.x, watch->box.y, watch->box.width, watch->box.height}
        .contains(at.x, at.y, zirah_arrange::SLACK);
    if ((in != watch->inside) || pressed)
    {
        watch->inside = in;
        tell({{"event", "zirah-window"}, {"kind", "arrange-pointer"}, {"inside", in}, {"pressed", pressed}});
    }
}

// ---- a window to a part of its screen (arrange.hpp, sizes.hpp) ----

namespace
{
uint64_t placings = 0;     // put_in_part's order

zirah_sizes::box_t box_of(wf::geometry_t g)
{
    return {g.x, g.y, g.width, g.height};
}

wf::geometry_t geometry_of(zirah_sizes::box_t b)
{
    return {b.x, b.y, b.width, b.height};
}

// The least and most a window takes, its frame included: its frame as it is
// now, or (a frame Zirah draws) as it would be against `edges`
zirah_sizes::limits_t limits_of(wayfire_toplevel_view view, std::optional<uint32_t> edges = {})
{
    wf::decoration_margins_t m = view->toplevel()->pending().margins;
    if (edges)
    {
        zirah_arrange::frame_signal frame;
        frame.view = view;
        frame.tiled_edges = *edges;
        wf::get_core().emit(&frame);
        if (frame.answered)
        {
            m = frame.margins;
        }
    }

    wf::dimensions_t least = view->toplevel()->get_min_size();
    const wf::dimensions_t most = view->toplevel()->get_max_size();
    zirah_sizes::least_for(view->get_app_id(), least.width, least.height, most.width, most.height);
    return zirah_sizes::with_frame(least.width, least.height, most.width, most.height, m.left + m.right,
        m.top + m.bottom);
}

// Grid's own note of the slot it put a window in (its plugin's wf_grid_slot_data,
// kept under its type's name): dropped once Arrange puts the window somewhere
// else, or grid would put it back in that slot when the free area changes
void forget_grid_slot(wayfire_toplevel_view view)
{
    view->erase_data("17wf_grid_slot_data");
}

void remember_part(wayfire_toplevel_view view, double x, double y, double w, double h, uint32_t edges,
    uint64_t order = 0)
{
    auto p = std::make_unique<zirah_arrange::placed_t>();
    p->x       = x;
    p->y       = y;
    p->width   = w;
    p->height  = h;
    p->edges   = edges;
    p->desktop = view->get_wset() ? view->get_wset()->get_current_workspace() : wf::point_t{0, 0};
    p->given   = wf::dimensions(view->get_pending_geometry());
    p->area    = view->get_output() ? wf::dimensions(view->get_output()->workarea->get_workarea()) : p->given;
    p->order   = order ? order : ++placings;
    view->store_data(std::move(p));
}

// The screen edges a part touches
uint32_t edges_of(double x, double y, double w, double h)
{
    constexpr double NEAR = 0.002;
    uint32_t edges = 0;
    if (x <= NEAR)
    {
        edges |= WLR_EDGE_LEFT;
    }

    if (x + w >= 1 - NEAR)
    {
        edges |= WLR_EDGE_RIGHT;
    }

    if (y <= NEAR)
    {
        edges |= WLR_EDGE_TOP;
    }

    if (y + h >= 1 - NEAR)
    {
        edges |= WLR_EDGE_BOTTOM;
    }

    return edges;
}
}

bool zirah_arrange::still_placed(wayfire_toplevel_view view, const placed_t& p)
{
    if (!view->get_output() || (p.edges != view->pending_tiled_edges()) || (p.area.width <= 0) ||
        (p.area.height <= 0))
    {
        return false;
    }

    const wf::dimensions_t now = wf::dimensions(view->get_pending_geometry());
    const wf::dimensions_t wa  = wf::dimensions(view->get_output()->workarea->get_workarea());
    const auto limits = limits_of(view);
    // 24 points either way: as given (Wayfire leaves a snapped window's size alone when the
    // screen's changes), or in proportion to the free area it's in now
    auto same = [] (int now, int given, int area_now, int area_then, int least)
    {
        return (std::abs(now - given) <= 24) || (std::abs(now - given * (double)area_now / area_then) <= 24) ||
               ((least > 0) && (now <= least + 2));
    };
    return same(now.width, p.given.width, wa.width, p.area.width, limits.min_width) &&
           same(now.height, p.given.height, wa.height, p.area.height, limits.min_height);
}

// As grid does its halves: tiled against the edges it touches, its own size kept
// for "Back to its own size" (only a window that floats is remembered: one moved
// from part to part keeps its own size). Beside the snapped windows on this
// desktop, the line between them moves when one can't be as small as its part
// (sizes.hpp, make_room): Firefox at 150 % is 500 points at its narrowest, and
// in a half of 480 it lay 20 over its neighbour (31 Dec 2026).
void zirah_arrange::put_in_part(wayfire_toplevel_view view, double x, double y, double w, double h,
    const std::string& slot, bool remember, const std::vector<wayfire_toplevel_view>& later)
{
    wf::output_t *output = view->get_output();
    if (!output)
    {
        return;
    }

    const wf::geometry_t wa = output->workarea->get_workarea();
    const int x0 = (int)std::lround(x * wa.width), x1 = (int)std::lround(std::min(1.0, x + w) * wa.width);
    const int y0 = (int)std::lround(y * wa.height), y1 = (int)std::lround(std::min(1.0, y + h) * wa.height);
    const uint32_t edges = edges_of(x, y, w, h);
    if (edges == wf::TILED_EDGES_ALL)
    {
        view->erase_data<placed_t>();
        wf::get_core().default_wm->tile_request(view, wf::TILED_EDGES_ALL);
        return;
    }

    if (view->toplevel()->pending().fullscreen)
    {
        wf::get_core().default_wm->fullscreen_request(view, output, false);
    }

    // The snapped windows on this desktop (not maximized ones: a window over them takes their place)
    const wf::geometry_t part = {wa.x + x0, wa.y + y0, x1 - x0, y1 - y0};
    std::vector<wayfire_toplevel_view> beside;
    std::vector<zirah_sizes::other_t> others;
    if (output->wset())
    {
        for (auto& v : output->wset()->get_views(
            wf::WSET_MAPPED_ONLY | wf::WSET_EXCLUDE_MINIMIZED | wf::WSET_CURRENT_WORKSPACE))
        {
            const uint32_t e = v->pending_tiled_edges();
            if ((v == view) || !e || (e == wf::TILED_EDGES_ALL) || v->pending_fullscreen() ||
                (std::find(later.begin(), later.end(), v) != later.end()))
            {
                continue;
            }

            others.push_back({box_of(v->get_pending_geometry()), limits_of(v),
                (v->get_allowed_actions() & wf::VIEW_ALLOW_RESIZE) != 0});
            beside.push_back(v);
        }
    }

    const auto least = limits_of(view, edges);
    const auto room  = zirah_sizes::make_room(box_of(part), least, others, box_of(wa));
    // Something moves when the window ends up elsewhere than in its plain part (once both are
    // kept within its least: a window alone that's wider than its half grows into the empty
    // side either way, and grid may put it there), or a neighbour gave way
    auto ends_as = [&] (zirah_sizes::box_t b)
    {
        return zirah_sizes::clamp(b, least, WLR_EDGE_LEFT | WLR_EDGE_TOP, edges, box_of(wa));
    };
    bool moves = !(ends_as(room.box) == ends_as(box_of(part)));
    for (size_t i = 0; i < others.size(); i++)
    {
        moves = moves || !(room.others[i] == others[i].box);
    }

    if (remember)
    {
        wf::get_core().default_wm->update_last_windowed_geometry(view);
    }

    if (!moves && !slot.empty())
    {
        // Grid's own part: grid puts it there, animated, and keeps it there
        wf::shared_data::ref_ptr_t<wf::ipc::method_repository_t> ipc;
        const auto r = ipc->call_method("grid/slot_" + slot, {{"view_id", view->get_id()}});
        if (!r.contains("error"))
        {
            view->erase_data<placed_t>();
            return;
        }
    }

    // (a window refitted keeps its place in the order)
    auto had = view->get_data<placed_t>();
    const uint64_t order = (!remember && had) ? had->order : 0;
    forget_grid_slot(view);
    // (a refit that finds it where it belongs sends the app nothing; one whose app didn't take
    // the size it was last sent, Notes hidden behind Office, gets it again)
    if ((view->pending_tiled_edges() != edges) || !(box_of(view->get_pending_geometry()) == room.box) ||
        !(box_of(view->get_geometry()) == room.box))
    {
        view->toplevel()->pending().tiled_edges = edges;
        view->set_geometry(geometry_of(room.box));
    }

    remember_part(view, x, y, w, h, edges, order);

    // The neighbours that gave way: each keeps the part it had, for when the free area changes
    for (size_t i = 0; i < beside.size(); i++)
    {
        if (room.others[i] == others[i].box)
        {
            continue;
        }

        auto v = beside[i];
        const wf::geometry_t was = v->get_pending_geometry();
        auto had = v->get_data<placed_t>();
        const bool ours = had && still_placed(v, *had);
        // (a window in a grid half that gave way: the half, in fractions of the free area)
        const double px = ours ? had->x : (was.x - wa.x) / (double)wa.width;
        const double py = ours ? had->y : (was.y - wa.y) / (double)wa.height;
        const double pw = ours ? had->width : was.width / (double)wa.width;
        const double ph = ours ? had->height : was.height / (double)wa.height;
        const uint64_t order = ours ? had->order : 0;
        forget_grid_slot(v);
        v->set_geometry(geometry_of(room.others[i]));
        remember_part(v, px, py, pw, ph, v->pending_tiled_edges(), order);
    }
}
