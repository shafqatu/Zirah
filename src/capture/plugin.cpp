// zirah-capture: Zirah's screen capture, as a Wayfire 0.9 plugin.
//
// Wayfire offers wlr-screencopy to every client and has no way to keep a
// window out of a capture. This plugin serves Zirah's own protocol
// (zirah-capture-v1.xml) instead, to Zirah's capture programs only (gate.cpp),
// paints protected windows black in captures and leaves out the capture
// tools' own overlays (render.cpp), refuses while the session is locked, and
// hides wlr-screencopy from everything but Zirah Remote's screen program (remote desktop),
// to which it gives the pointer's picture too (pointer.hpp), so the other
// computer shows one pointer, its own, in the Zirah's shape.
//
// It also serves Wayfire's IPC socket in place of Wayfire's ipc plugin, to
// Zirah's own programs only, each for the methods it uses (ipc-server.cpp).
//
// IPC methods of its own (the shell's; Scroll for me is the screenshot app's):
//   zirah-capture/protect  {"app-id": "zirah-overlay", "on": true}
//   zirah-capture/sessions → {"sessions": [{"label", "exe", "pid", "since"}]}
//   zirah-friend/…         a friend who helps: ../friend/plugin/hand.hpp
//   zirah-capture/scroll   {"x", "y", "delta"}: wheel steps (+ = down) to the window
//                           under a point, only inside an area being captured
//   zirah-capture/cover…   the covered screen, for Zirah Remote: cover.hpp
//   zirah-capture/blur     {"on": false}: the blur plugin out of the list, and
//                           back (guard.hpp)

#include "zirah-capture-v1-server-protocol.h"
#include "cover.hpp"
#include "gate.hpp"
#include "guard.hpp"
#include "hand.hpp"
#include "ipc-server.hpp"
#include "pointer.hpp"
#include "render.hpp"
#include "trust.hpp"

#include <wayfire/core.hpp>
#include <wayfire/nonstd/wlroots-full.hpp>
#include <wayfire/output-layout.hpp>
#include <wayfire/output.hpp>
#include <wayfire/plugin.hpp>
#include <wayfire/plugins/common/shared-core-data.hpp>
#include <wayfire/plugins/ipc/ipc-method-repository.hpp>
#include <wayfire/scene-operations.hpp>
#include <wayfire/signal-definitions.hpp>
#include <wayfire/toplevel-view.hpp>
#include <wayfire/toplevel.hpp>
#include <wayfire/unstable/wlr-surface-node.hpp>
#include <wayfire/util/log.hpp>

#include <algorithm>
#include <climits>
#include <cmath>
#include <drm_fourcc.h>
#include <ctime>
#include <map>
#include <set>

namespace zirah_capture
{
class plugin_t;

namespace
{
// Windows that are always black in captures: Passwords and the keyring's
// password prompt. The shell can add its own layer surfaces over IPC.
const std::set<std::string> builtin_protected = {
    "org.zirah.Passwords",
    // The keyring's prompt is a layer surface (src/keyring/prompt), and Wayfire
    // reports a layer surface's namespace as its app id
    "zirah-keyring",
    "zirah-keyring-prompt",
    "org.zirah.KeyringPrompt",
};

// A client counts as streaming this long after its last stream frame.
constexpr int64_t STREAM_WINDOW_MS = 2000;
// "Scroll for me" works only in an area captured this recently.
constexpr int64_t SCROLL_WINDOW_MS = 3000;
// Show clicks: a press is ringed this long, fading out.
constexpr int64_t CLICK_RING_MS = 500;
// A protected window's closing animation shows a snapshot this plugin can't
// paint over in place; its last box is painted black this long instead.
constexpr int64_t CLOSED_BLACK_MS = 2000;
constexpr int MAX_REGION = 32768;
// The invisible resize margin around floating windows' Zirah frames
// (src/decoration/deco-theme.hpp RESIZE_MARGIN); it isn't part of the window.
constexpr int DECORATION_RESIZE_MARGIN = 6;

struct manager_t
{
    pid_t pid = 0;
    std::string exe, label;
    bool told_traced = false;   // logged once
    int64_t last_stream = -1;   // ms (wf::get_current_time) of the last stream frame
    int64_t since = 0;          // unix seconds the current stream began
};

enum class kind_t
{
    output,
    region,
    view,
};

struct frame_t
{
    std::weak_ptr<manager_t> manager;
    kind_t kind = kind_t::region;
    wf::output_t *output = nullptr;
    wf::geometry_t region = {0, 0, 0, 0};
    uint32_t view_id = 0;
    uint32_t flags   = 0;
    capture_spec_t spec;
    bool used = false;   // copied or failed: a frame is good for one copy
    int64_t created = 0;   // wf::get_current_time() when the client asked
};

wayfire_view find_view(uint32_t id)
{
    // The same ids as ipc-rules' window-rules/list-views.
    for (auto& view : wf::get_core().get_all_views())
    {
        if (view->get_id() == id)
        {
            return view;
        }
    }

    return nullptr;
}

bool has_output(wf::output_t *output)
{
    auto all = wf::get_core().output_layout->get_outputs();
    return std::find(all.begin(), all.end(), output) != all.end();
}

wf::point_t output_origin(wayfire_view view)
{
    return view->get_output() ? wf::origin(view->get_output()->get_layout_geometry()) : wf::point_t{0, 0};
}

// A window's visible frame, in the coordinates of its surface tree's parent:
// a Zirah-framed floating window has a transparent resize margin around it.
wf::geometry_t frame_box(wayfire_view view)
{
    auto box = view->get_surface_root_node()->get_bounding_box();
    if (auto toplevel = wf::toplevel_cast(view))
    {
        box = toplevel->get_geometry();
        const auto& state = toplevel->toplevel()->current();
        if (!state.fullscreen && !state.tiled_edges && (state.margins.left >= DECORATION_RESIZE_MARGIN) &&
            (state.margins.right >= DECORATION_RESIZE_MARGIN))
        {
            const int m = DECORATION_RESIZE_MARGIN;
            box = {box.x + m, box.y + m, box.width - 2 * m, box.height - 2 * m};
        }
    }

    return box;
}

// Labels end up in IPC replies, and nlohmann::json throws on invalid UTF-8
// (which would take Wayfire down): keep whole, valid characters only.
std::string clean_label(const char *text)
{
    std::string out;
    const auto *p = reinterpret_cast<const unsigned char*>(text);
    while (*p && out.size() < 200)
    {
        int len = (*p < 0x80) ? 1 : ((*p >> 5) == 0x6) ? 2 : ((*p >> 4) == 0xe) ? 3 : ((*p >> 3) == 0x1e) ? 4 : 0;
        bool valid = len > 0;
        for (int i = 1; valid && i < len; i++)
        {
            valid = (p[i] & 0xc0) == 0x80;
        }

        if (!valid)
        {
            p++;
            continue;
        }

        if (*p >= 0x20)
        {
            out.append(reinterpret_cast<const char*>(p), len);
        }

        p += len;
    }

    return out;
}

std::string base_name(const std::string& path)
{
    auto slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

plugin_t *instance = nullptr;
}

class plugin_t : public wf::plugin_interface_t
{
  public:
    void init() override
    {
        instance = this;
#ifdef ZIRAH_CAPTURE_DEV_CLIENT
        LOGW("zirah-capture: development build, ", ZIRAH_CAPTURE_DEV_CLIENT, " may capture the screen");
#endif
        auto display = wf::get_core().display;
        // The device /usr's files are on now, before any system add-on joins
        // (trust.hpp: the shell, started now, is checked again after that)
        zirah_trust::remember_system_file("/usr/bin/zirah-shell");
        // First, so WAYFIRE_SOCKET is set before anything is started
        server = std::make_unique<ipc_server_t>();
        gate   = std::make_unique<gate_t>(display);
        guard  = std::make_unique<ipc_guard_t>();
        global = wl_global_create(display, &zirah_capture_manager_v1_interface, 1, this, bind_manager);
        // The pointer's picture, for Zirah Remote (pointer.hpp)
        pointer = std::make_unique<pointer_shapes_t>(display, *gate);

        ipc->register_method("zirah-capture/protect", ipc_protect);
        ipc->register_method("zirah-capture/sessions", ipc_sessions);
        ipc->register_method("zirah-capture/watch", ipc_watch);
        ipc->connect(&on_client_disconnected);
        ipc->register_method("zirah-capture/scroll", ipc_scroll);
        cover = std::make_unique<cover_t>([this] { return locked(); });

        hand = std::make_unique<friend_hand_t>(friend_hand_t::eyes_t{
            [this] (const std::string& app_id) { return is_protected(app_id); },
            [this]
            {
                std::vector<wf::geometry_t> boxes;
                for (auto& [id, node] : protect_nodes)
                {
                    if (auto view = find_view(id); view && view->is_mapped())
                    {
                        boxes.push_back(wf::geometry_intersection(view->get_bounding_box(), frame_box(view)) + output_origin(view));
                    }
                }

                return boxes;
            },
            [this] { return locked(); }, find_view,
            [] (wayfire_view view)
            {
                return wf::geometry_intersection(view->get_surface_root_node()->get_bounding_box(), frame_box(view)) + output_origin(view);
            }});

        wf::get_core().connect(&on_mapped);
        wf::get_core().connect(&on_app_id_changed);
        wf::get_core().connect(&on_pre_unmap);
        wf::get_core().connect(&on_unmapped);
        wf::get_core().connect(&on_button);
        for (auto& view : wf::get_core().get_all_views())
        {
            update_protection(view);
        }
    }

    void fini() override
    {
        cover.reset();
        hand.reset();
        ipc->unregister_method("zirah-capture/protect");
        ipc->unregister_method("zirah-capture/sessions");
        ipc->unregister_method("zirah-capture/watch");
        ipc->unregister_method("zirah-capture/scroll");
        for (auto& [id, node] : protect_nodes)
        {
            wf::scene::remove_child(node);
        }

        protect_nodes.clear();
        if (global)
        {
            wl_global_destroy(global);
            global = nullptr;
        }

        pointer.reset();
        guard.reset();
        gate.reset();
        server.reset();
        renderer.release();
        instance = nullptr;
    }

    // Unloading would take the global filter, the IPC server and the IPC
    // guard with it: Wayfire keeps this one loaded (and the guard stops IPC
    // changing the plugin list at all).
    bool is_unloadable() override
    {
        return false;
    }

    // Started before every other plugin, as Wayfire's ipc plugin is: the
    // socket must be there for what autostart runs
    int get_order_hint() const override
    {
        return INT_MIN;
    }

  private:
    std::unique_ptr<ipc_server_t> server;
    std::unique_ptr<gate_t> gate;
    std::unique_ptr<pointer_shapes_t> pointer;
    std::unique_ptr<ipc_guard_t> guard;
    std::unique_ptr<friend_hand_t> hand;   // a friend who helps (src/friend)
    std::unique_ptr<cover_t> cover;        // the covered screen (Zirah Remote)
    wl_global *global = nullptr;
    renderer_t renderer;
    std::map<wl_resource*, std::shared_ptr<manager_t>> managers;
    wf::shared_data::ref_ptr_t<wf::ipc::method_repository_t> ipc;

    // Who called zirah-capture/watch (the shell): told when a recording or a share starts
    std::set<wf::ipc::client_interface_t*> watchers;
    wf::signal::connection_t<wf::ipc::client_disconnected_signal> on_client_disconnected =
        [this] (wf::ipc::client_disconnected_signal *ev) { watchers.erase(ev->client); };
    wf::ipc::method_callback_full ipc_watch = [this] (nlohmann::json, wf::ipc::client_interface_t *client) -> nlohmann::json
    {
        if (client)
        {
            watchers.insert(client);
        }

        return wf::ipc::json_ok();
    };

    std::set<std::string> switched_protected;   // zirah-* ids the shell switched on
    std::map<uint32_t, std::shared_ptr<protect_node_t>> protect_nodes;   // by view id

    struct timed_box
    {
        wf::geometry_t box;
        int64_t time;
    };
    std::vector<timed_box> closed_protected;   // time = until
    std::vector<timed_box> recent_areas;       // time = captured at

    struct press_t
    {
        wf::pointf_t at;   // global
        int64_t time;
    };
    std::vector<press_t> presses;   // pointer presses of the last CLICK_RING_MS

    // --- Session lock ------------------------------------------------------

    bool locked()
    {
        // From the moment a lock is asked for (the lock object exists) until
        // it is released. Outputs are inhibited while locked, also after a
        // locker crashed, and the lock layer holds the lock surfaces.
        if (gate->lock_objects() > 0)
        {
            return true;
        }

        for (auto output : wf::get_core().output_layout->get_outputs())
        {
            if (output->is_inhibited() || !output->node_for_layer(wf::scene::layer::LOCK)->get_children().empty())
            {
                return true;
            }
        }

        return false;
    }

    // --- Protected windows -------------------------------------------------

    bool is_protected(const std::string& app_id) const
    {
        return builtin_protected.count(app_id) || switched_protected.count(app_id);
    }

    void update_protection(wayfire_view view)
    {
        const bool want = view->is_mapped() && is_protected(view->get_app_id());
        auto it = protect_nodes.find(view->get_id());
        if (want && (it == protect_nodes.end()))
        {
            auto node = std::make_shared<protect_node_t>();
            wf::scene::add_front(view->get_surface_root_node(), node);
            protect_nodes[view->get_id()] = node;
        } else if (!want && (it != protect_nodes.end()))
        {
            wf::scene::remove_child(it->second);
            protect_nodes.erase(it);
        }
    }

    void remember_closing(wayfire_view view)
    {
        if (protect_nodes.count(view->get_id()))
        {
            closed_protected.push_back({view->get_bounding_box() + output_origin(view),
                wf::get_current_time() + CLOSED_BLACK_MS});
        }
    }

    wf::signal::connection_t<wf::view_mapped_signal> on_mapped = [this] (wf::view_mapped_signal *ev)
    {
        update_protection(ev->view);
    };

    wf::signal::connection_t<wf::view_app_id_changed_signal> on_app_id_changed =
        [this] (wf::view_app_id_changed_signal *ev)
    {
        update_protection(ev->view);
    };

    wf::signal::connection_t<wf::view_pre_unmap_signal> on_pre_unmap = [this] (wf::view_pre_unmap_signal *ev)
    {
        remember_closing(ev->view);
    };

    wf::signal::connection_t<wf::view_unmapped_signal> on_unmapped = [this] (wf::view_unmapped_signal *ev)
    {
        remember_closing(ev->view);
        update_protection(ev->view);
    };

    // --- Show clicks -------------------------------------------------------

    // Every pointer button press, after Wayfire has handled it; this only
    // watches, the screen and the event are untouched. Presses on protected
    // windows or on surfaces left out of captures are not kept: a ring there
    // would show where someone clicked in a window the recording mustn't show.
    wf::signal::connection_t<wf::post_input_event_signal<wlr_pointer_button_event>> on_button =
        [this] (wf::post_input_event_signal<wlr_pointer_button_event> *ev)
    {
        if (ev->event->state != WL_POINTER_BUTTON_STATE_PRESSED)
        {
            return;
        }

        if (auto view = wf::get_core().get_cursor_focus_view())
        {
            if (is_protected(view->get_app_id()) || is_hidden_app_id(view->get_app_id()))
            {
                return;
            }
        }

        const int64_t now = wf::get_current_time();
        std::erase_if(presses, [&] (const press_t& p) { return now - p.time > CLICK_RING_MS; });
        if (presses.size() < 32)
        {
            presses.push_back({wf::get_core().get_cursor_position(), now});
        }
    };

    // --- Protocol ----------------------------------------------------------

    static void bind_manager(wl_client *client, void *data, uint32_t version, uint32_t id)
    {
        auto self = static_cast<plugin_t*>(data);
        auto res  = wl_resource_create(client, &zirah_capture_manager_v1_interface, version, id);
        if (!res)
        {
            wl_client_post_no_memory(client);
            return;
        }

        // libwayland checks the global filter on bind as well; this is only a
        // second lock on the same door.
        const auto& info = self->gate->info(client);
        if (!info.capture)
        {
            wl_resource_post_error(res, 0, "zirah_capture_manager_v1 is not offered to this program");
            return;
        }

        auto manager = std::make_shared<manager_t>();
        manager->pid = info.pid;
        manager->exe = info.exe;
        self->managers[res] = manager;
        wl_resource_set_implementation(res, &manager_impl, manager.get(), [] (wl_resource *r)
        {
            if (instance)
            {
                instance->managers.erase(r);
            }
        });
    }

    static frame_t *new_frame_state(wl_resource *manager, kind_t kind, uint32_t flags)
    {
        auto frame   = new frame_t();
        frame->created = wf::get_current_time();
        frame->kind  = kind;
        frame->flags = flags;
        if (instance && instance->managers.count(manager))
        {
            frame->manager = instance->managers[manager];
        }

        return frame;
    }

    static void capture_output(wl_client *client, wl_resource *manager, uint32_t id, wl_resource *output,
        uint32_t flags)
    {
        auto frame = new_frame_state(manager, kind_t::output, flags);
        auto wlr   = wlr_output_from_resource(output);
        frame->output = wlr ? wf::get_core().output_layout->find_output(wlr) : nullptr;
        start_frame(client, manager, id, frame);
    }

    static void capture_region(wl_client *client, wl_resource *manager, uint32_t id, int32_t x, int32_t y,
        int32_t width, int32_t height, uint32_t flags)
    {
        auto frame = new_frame_state(manager, kind_t::region, flags);
        frame->region = {x, y, width, height};
        start_frame(client, manager, id, frame);
    }

    static void capture_view(wl_client *client, wl_resource *manager, uint32_t id, uint32_t view_id,
        uint32_t flags)
    {
        auto frame = new_frame_state(manager, kind_t::view, flags);
        frame->view_id = view_id;
        start_frame(client, manager, id, frame);
    }

    static void set_label(wl_client*, wl_resource *manager, const char *label)
    {
        static_cast<manager_t*>(wl_resource_get_user_data(manager))->label = clean_label(label);
    }

    static void destroy_resource(wl_client*, wl_resource *resource)
    {
        wl_resource_destroy(resource);
    }

    static constexpr struct zirah_capture_manager_v1_interface manager_impl = {
        .capture_output = capture_output,
        .capture_region = capture_region,
        .capture_view   = capture_view,
        .set_label = set_label,
        .destroy   = destroy_resource,
    };

    static void start_frame(wl_client *client, wl_resource *manager, uint32_t id, frame_t *frame)
    {
        auto res = wl_resource_create(client, &zirah_capture_frame_v1_interface,
            wl_resource_get_version(manager), id);
        if (!res)
        {
            delete frame;
            wl_client_post_no_memory(client);
            return;
        }

        wl_resource_set_implementation(res, &frame_impl, frame, [] (wl_resource *r)
        {
            delete static_cast<frame_t*>(wl_resource_get_user_data(r));
        });

        uint32_t reason = ZIRAH_CAPTURE_FRAME_V1_REASON_BUSY;
        if (!instance || !instance->describe(*frame, reason))
        {
            frame->used = true;
            zirah_capture_frame_v1_send_failed(res, reason);
            return;
        }

        frame->spec.view = nullptr;   // looked up again at copy time
        const auto& s = frame->spec;
        zirah_capture_frame_v1_send_buffer(res, WL_SHM_FORMAT_ARGB8888, s.width, s.height, s.width * 4);
        zirah_capture_frame_v1_send_scale(res, wl_fixed_from_double(s.scale));
        zirah_capture_frame_v1_send_geometry(res, s.global_area.x, s.global_area.y,
            s.global_area.width, s.global_area.height);
        zirah_capture_frame_v1_send_buffer_done(res);
    }

    static void copy(wl_client*, wl_resource *res, wl_resource *buffer)
    {
        auto frame = static_cast<frame_t*>(wl_resource_get_user_data(res));
        if (frame->used || !instance)
        {
            zirah_capture_frame_v1_send_failed(res, ZIRAH_CAPTURE_FRAME_V1_REASON_INVALID);
            return;
        }

        frame->used = true;
        // Being traced is checked when a program connects, and again here for
        // every picture: something that attached since could read it out
        if (auto m = frame->manager.lock(); m && zirah_trust::traced(m->pid))
        {
            if (!m->told_traced)
            {
                LOGW("zirah-capture: refusing pictures to ", m->exe, " (pid ", m->pid, "): it is being traced");
                m->told_traced = true;
            }

            zirah_capture_frame_v1_send_failed(res, ZIRAH_CAPTURE_FRAME_V1_REASON_BUSY);
            return;
        }

        const int64_t start   = wf::get_current_time();
        const uint32_t reason = instance->copy_frame(*frame, buffer);
        instance->log_timing(*frame, reason, start, wl_resource_get_client(res));
        if (reason != UINT32_MAX)
        {
            zirah_capture_frame_v1_send_failed(res, reason);
            return;
        }

        timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        zirah_capture_frame_v1_send_ready(res, (uint64_t)now.tv_sec >> 32, now.tv_sec & 0xffffffff,
            now.tv_nsec);
    }

    static constexpr struct zirah_capture_frame_v1_interface frame_impl = {
        .copy    = copy,
        .destroy = destroy_resource,
    };

    /** Work out what a frame captures, now. False with a reason if it can't. */
    bool describe(frame_t& frame, uint32_t& reason)
    {
        if (locked())
        {
            reason = ZIRAH_CAPTURE_FRAME_V1_REASON_LOCKED;
            return false;
        }

        reason = ZIRAH_CAPTURE_FRAME_V1_REASON_INVALID;
        auto& s = frame.spec;
        s = capture_spec_t{};
        s.cursor = frame.flags & ZIRAH_CAPTURE_MANAGER_V1_FLAGS_CURSOR;
        switch (frame.kind)
        {
          case kind_t::output:
            if (!frame.output || !has_output(frame.output))
            {
                reason = ZIRAH_CAPTURE_FRAME_V1_REASON_GONE;
                return false;
            }

            s.area  = s.global_area = frame.output->get_layout_geometry();
            s.scale = frame.output->handle->scale;
            break;

          case kind_t::region:
            if ((frame.region.width <= 0) || (frame.region.height <= 0) ||
                (frame.region.width > MAX_REGION) || (frame.region.height > MAX_REGION))
            {
                return false;
            }

            s.area  = s.global_area = frame.region;
            s.scale = 0;
            for (auto output : wf::get_core().output_layout->get_outputs())
            {
                if (output->get_layout_geometry() & frame.region)
                {
                    s.scale = std::max(s.scale, output->handle->scale);
                }
            }

            if (s.scale <= 0)
            {
                return false;   // on no screen at all
            }

            break;

          case kind_t::view:
          {
            auto view = find_view(frame.view_id);
            if (!view || !view->is_mapped())
            {
                reason = ZIRAH_CAPTURE_FRAME_V1_REASON_GONE;
                return false;
            }

            if (is_hidden_app_id(view->get_app_id()))
            {
                return false;
            }

            auto box = view->get_surface_root_node()->get_bounding_box();
            if (!(frame.flags & ZIRAH_CAPTURE_MANAGER_V1_FLAGS_SHADOW))
            {
                box = wf::geometry_intersection(box, frame_box(view));
            }

            s.view  = view;
            s.area  = box;
            s.global_area = box + output_origin(view);
            s.scale = view->get_output() ? view->get_output()->handle->scale : 1;
            break;
          }
        }

        if ((s.area.width <= 0) || (s.area.height <= 0) || (s.scale <= 0))
        {
            return false;
        }

        s.width  = (int)std::ceil(s.area.width * s.scale);
        s.height = (int)std::ceil(s.area.height * s.scale);
        return (s.width <= renderer.max_size()) && (s.height <= renderer.max_size());
    }

    // One line for each capture that took over a second, so a slow machine
    // can be told from a stuck one. A copy never waits for anything (no
    // output frame, damage or other request): all of its time is spent
    // drawing and reading back, right in the request, and the answer is sent
    // at once. Every capture is logged at debug level (wayfire -d).
    void log_timing(const frame_t& frame, uint32_t reason, int64_t start, wl_client *client)
    {
        const int64_t took = wf::get_current_time() - start;
        const auto& t = renderer.last_timing;
        const char *result = (reason == UINT32_MAX) ? "ready" : "failed";
        const std::string who = gate ? gate->info(client).exe : "";
        if (took > 1000)
        {
            LOGW("zirah-capture: a ", frame.spec.width, "x", frame.spec.height, " capture for ", who, " took ",
                took, " ms (", result, "; drawing ", (int64_t)t.draw_ms, " ms, which includes shader compiles, ",
                "reading back ", (int64_t)t.read_ms, " ms, which includes software rasterising; the copy came ",
                start - frame.created, " ms after the request). It waited on nothing else.");
        } else
        {
            LOGD("zirah-capture: ", frame.spec.width, "x", frame.spec.height, " capture for ", who, ": ",
                result, " in ", took, " ms (drawing ", (int64_t)t.draw_ms, " ms, reading back ",
                (int64_t)t.read_ms, " ms)");
        }
    }

    /** Fill the client's buffer. UINT32_MAX when it worked, otherwise the reason. */
    uint32_t copy_frame(frame_t& frame, wl_resource *buffer)
    {
        // The area is looked up again: the window may have moved since the
        // frame was described. The buffer keeps the size the client was told.
        const capture_spec_t told = frame.spec;
        renderer.last_timing = {};
        uint32_t reason;
        if (!describe(frame, reason))
        {
            return reason;
        }

        auto& s = frame.spec;
        s.scale  = told.scale;
        s.width  = told.width;
        s.height = told.height;
        s.area.width  = s.global_area.width = told.area.width;
        s.area.height = s.global_area.height = told.area.height;

        // wlroots serves wl_shm itself (libwayland's wl_shm_buffer_get doesn't
        // know its buffers); only shared-memory buffers are taken.
        wlr_buffer *client_buffer = wlr_buffer_try_from_resource(buffer);
        wlr_shm_attributes shm;
        if (!client_buffer || !wlr_buffer_get_shm(client_buffer, &shm) ||
            ((shm.format != DRM_FORMAT_ARGB8888) && (shm.format != DRM_FORMAT_XRGB8888)) ||
            (shm.width != s.width) || (shm.height != s.height) ||
            (shm.stride < s.width * 4) || (shm.stride % 4 != 0))
        {
            if (client_buffer)
            {
                wlr_buffer_unlock(client_buffer);
            }

            return ZIRAH_CAPTURE_FRAME_V1_REASON_INVALID;
        }

        const int64_t now = wf::get_current_time();
        const uint32_t show_clicks = ZIRAH_CAPTURE_MANAGER_V1_FLAGS_STREAM | ZIRAH_CAPTURE_MANAGER_V1_FLAGS_CLICKS;
        if ((frame.flags & show_clicks) == show_clicks)
        {
            for (const auto& p : presses)
            {
                const int64_t age = now - p.time;
                if ((age <= CLICK_RING_MS) && (s.global_area & p.at))
                {
                    s.clicks.push_back({p.at, 1.0f - (float)age / CLICK_RING_MS});
                }
            }
        }

        if (!s.view)
        {
            std::erase_if(closed_protected, [&] (const timed_box& b) { return b.time < now; });
            for (const auto& b : closed_protected)
            {
                s.black.push_back(b.box);
            }
        }

        // wlroots' data access also guards against the client shrinking the
        // memory under us (SIGBUS).
        void *data = nullptr;
        uint32_t format;
        size_t stride;
        bool ok = wlr_buffer_begin_data_ptr_access(client_buffer, WLR_BUFFER_DATA_PTR_ACCESS_WRITE,
            &data, &format, &stride);
        if (ok)
        {
            ok = renderer.render(s, static_cast<uint8_t*>(data), stride);
            wlr_buffer_end_data_ptr_access(client_buffer);
        }

        wlr_buffer_unlock(client_buffer);
        s.view = nullptr;   // never kept between requests
        if (!ok)
        {
            return ZIRAH_CAPTURE_FRAME_V1_REASON_BUSY;
        }

        std::erase_if(recent_areas, [&] (const timed_box& b) { return now - b.time > SCROLL_WINDOW_MS; });
        if (recent_areas.size() < 64)
        {
            recent_areas.push_back({s.global_area, now});
        }

        auto manager = frame.manager.lock();
        if (manager && (frame.flags & ZIRAH_CAPTURE_MANAGER_V1_FLAGS_STREAM))
        {
            const bool starts = (manager->last_stream < 0) || (now - manager->last_stream > STREAM_WINDOW_MS);
            if (starts)
            {
                manager->since = time(nullptr);
            }

            manager->last_stream = now;
            if (starts)
            {
                // The shell asks zirah-capture/sessions then, and only while there is one
                for (auto client : watchers)
                {
                    client->send_json({{"event", "zirah-capture"}, {"kind", "started"}});
                }
            }
        }

        return UINT32_MAX;
    }

    // --- IPC ---------------------------------------------------------------

    wf::ipc::method_callback ipc_protect = [this] (nlohmann::json data) -> nlohmann::json
    {
        WFJSON_EXPECT_FIELD(data, "app-id", string);
        WFJSON_EXPECT_FIELD(data, "on", boolean);
        const std::string app_id = data["app-id"];
        // (Travel's window shows the trip password: black while a friend helps, src/friend)
        if ((app_id.rfind("zirah-", 0) != 0) && (app_id != "org.zirah.Travel"))
        {
            return wf::ipc::json_error("only app ids starting with zirah- can be switched");
        }

        if (builtin_protected.count(app_id))
        {
            return wf::ipc::json_error("this app id is always protected");
        }

        if (data["on"].get<bool>())
        {
            switched_protected.insert(app_id);
        } else
        {
            switched_protected.erase(app_id);
        }

        for (auto& view : wf::get_core().get_all_views())
        {
            update_protection(view);
        }

        return wf::ipc::json_ok();
    };

    wf::ipc::method_callback ipc_sessions = [this] (nlohmann::json) -> nlohmann::json
    {
        const int64_t now = wf::get_current_time();
        auto list = nlohmann::json::array();
        for (const auto& [res, m] : managers)
        {
            if ((m->last_stream >= 0) && (now - m->last_stream <= STREAM_WINDOW_MS))
            {
                list.push_back({
                    {"label", m->label.empty() ? base_name(m->exe) : m->label},
                    {"exe", m->exe},
                    {"pid", m->pid},
                    {"since", m->since},
                });
            }
        }

        return nlohmann::json{{"sessions", list}};
    };

    // Scrolling for the screenshot app's scrolling capture. It sends wheel
    // steps to a window that isn't under the pointer, which is input from
    // something other than the person, so it is held in tight limits: only
    // inside an area an allowed capture program captured in the last few
    // seconds, only to ordinary unprotected windows, never while the session
    // is locked or a button is held, and at most 10 steps at a time.
    wf::ipc::method_callback ipc_scroll = [this] (nlohmann::json data) -> nlohmann::json
    {
        WFJSON_EXPECT_FIELD(data, "x", number);
        WFJSON_EXPECT_FIELD(data, "y", number);
        WFJSON_EXPECT_FIELD(data, "delta", number);
        const wf::pointf_t at{data["x"].get<double>(), data["y"].get<double>()};
        const int steps = std::clamp((int)std::lround(data["delta"].get<double>()), -10, 10);
        if (steps == 0)
        {
            return wf::ipc::json_ok();
        }

        if (locked())
        {
            return wf::ipc::json_error("the session is locked");
        }

        const int64_t now = wf::get_current_time();
        const bool captured = std::any_of(recent_areas.begin(), recent_areas.end(), [&] (const timed_box& b)
        {
            return (now - b.time <= SCROLL_WINDOW_MS) && (b.box & at);
        });
        if (!captured)
        {
            return wf::ipc::json_error("the point is not in an area being captured");
        }

        wlr_seat *seat = wf::get_core().get_current_seat();
        if ((seat->pointer_state.button_count > 0) ||
            (seat->pointer_state.grab != seat->pointer_state.default_grab))
        {
            return wf::ipc::json_error("the pointer is busy");
        }

        std::optional<wf::scene::input_node_t> hit;
        {
            hide_excluded_t hide;   // look past the capture tool's own overlay
            hit = wf::get_core().scene()->find_node_at(at);
        }

        auto surface_node = hit ? dynamic_cast<wf::scene::wlr_surface_node_t*>(hit->node.get()) : nullptr;
        wayfire_view view = nullptr;
        for (auto node = hit ? hit->node.get() : nullptr; node && !view; node = node->parent())
        {
            view = wf::node_to_view(node);
        }

        if (!surface_node || !view || !wf::toplevel_cast(view) || is_protected(view->get_app_id()))
        {
            return wf::ipc::json_error("no window there");
        }

        // Enter the window, scroll, then give the pointer back to the
        // surface that had it, as if nothing happened in between.
        wlr_surface *previous = seat->pointer_state.focused_surface;
        const double px = seat->pointer_state.sx, py = seat->pointer_state.sy;
        wlr_surface *target = surface_node->get_surface();
        wlr_seat_pointer_notify_enter(seat, target, hit->local_coords.x, hit->local_coords.y);
        wlr_seat_pointer_notify_axis(seat, (uint32_t)now, WL_POINTER_AXIS_VERTICAL_SCROLL, 15.0 * steps,
            steps * 120, WL_POINTER_AXIS_SOURCE_WHEEL, WL_POINTER_AXIS_RELATIVE_DIRECTION_IDENTICAL);
        wlr_seat_pointer_notify_frame(seat);
        if (previous && (previous != target))
        {
            wlr_seat_pointer_notify_enter(seat, previous, px, py);
        } else if (!previous)
        {
            wlr_seat_pointer_notify_clear_focus(seat);
        }

        return wf::ipc::json_ok();
    };
};
}

DECLARE_WAYFIRE_PLUGIN(zirah_capture::plugin_t);
