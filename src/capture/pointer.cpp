#include "pointer.hpp"
#include "gate.hpp"
#include "zirah-pointer-v1-server-protocol.h"

#include <wayfire/core.hpp>
#include <wayfire/nonstd/wlroots-full.hpp>
#include <wayfire/output-layout.hpp>
#include <wayfire/output.hpp>
#include <wayfire/render-manager.hpp>
#include <wayfire/util/log.hpp>

#include <algorithm>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <drm_fourcc.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

#ifndef GL_TEXTURE_EXTERNAL_OES
    #define GL_TEXTURE_EXTERNAL_OES 0x8D65
#endif

namespace zirah_capture
{
namespace
{
constexpr uint32_t TICK_MS  = 30;
constexpr int64_t REREAD_MS = 250;
// Read again at most this often while the picture keeps changing (an
// animated pointer): each read waits for the graphics (glFinish)
constexpr int64_t READ_GAP_MS = 100;
// A real screen's pictures without the pointer only once they have been so
// this long: another program's capture that asks for the pointer has
// wlroots paint it in while that capture lasts, frame by frame
constexpr int64_t UNDRAWN_MS = 500;
// A pointer's picture at most this wide and high (themes' biggest at scale
// 3 are 144; an app's own can be anything): a bigger one goes as its size
// alone, and the other computer shows an arrow of its own
constexpr int BIGGEST = 256;
const char *const manager_name = "zirah_pointer_manager_v1";

uint64_t fnv(const void *data, size_t n, uint64_t h = 1469598103934665603ull)
{
    auto p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; ++i)
    {
        h = (h ^ p[i]) * 1099511628211ull;
    }

    return h;
}

// A sealed memfd holding the bytes (-1: none)
int sealed(const std::vector<uint8_t>& bytes)
{
    const int fd = memfd_create("zirah-pointer", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0)
    {
        return -1;
    }

    size_t done = 0;
    while (done < bytes.size())
    {
        const ssize_t n = write(fd, bytes.data() + done, bytes.size() - done);
        if (n < 0 && errno == EINTR)
        {
            continue;
        }

        if (n <= 0)
        {
            close(fd);
            return -1;
        }

        done += size_t(n);
    }

    fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL);
    return fd;
}

// Whether the pointer's picture is on the output, as wlroots works it out
// (output_cursor_update_visible)
bool on_output(const wlr_output_cursor *c)
{
    int w = 0, h = 0;
    wlr_output_transformed_resolution(c->output, &w, &h);
    const double x = c->x - c->hotspot_x, y = c->y - c->hotspot_y;
    return x < w && y < h && x + c->width > 0 && y + c->height > 0;
}

// Whether wlroots can read the texture back: not one an external image (a
// video decoder's dmabuf) is sampled through, which it can't bind to read
// (and then leaves a debug group open each time)
bool readable(wlr_texture *t)
{
    if (!wlr_texture_is_gles2(t))
    {
        return true;
    }

    wlr_gles2_texture_attribs a{};
    wlr_gles2_texture_get_attribs(t, &a);
    return a.target != GL_TEXTURE_EXTERNAL_OES;
}
}

struct pointer_shapes_t::watcher_t
{
    // (the output's destroy listener, with the watcher it's for)
    struct gone_t
    {
        wl_listener listener;
        watcher_t *watcher;
    };

    pointer_shapes_t *owner = nullptr;
    wl_resource *resource   = nullptr;
    wlr_output *output = nullptr;   // (nullptr once the output went)
    gone_t output_gone{{}, nullptr};
    bool wants_out = false;         // its app shows the pointer as its own (leave_out 1)
    bool quiet     = false;         // only keeps it in the pictures: no events, nothing read (leave_out 2)
    bool shown     = false;         // a shape went, and no hidden since
    // What the pointer's image was when it was last read
    const wlr_texture *texture = nullptr;
    uint32_t width  = 0, height = 0;
    int32_t hot_x   = 0, hot_y = 0;
    wlr_fbox src{};
    uint64_t commits = 0;           // the owner's surface_commits then
    int64_t read_at  = 0;
    uint64_t sent    = 0;           // what was sent: a hash of the picture, its size, hot spot and scale
    int32_t x = INT_MIN, y = INT_MIN;
    int drawn = -1;                 // what drawn said last (-1: nothing yet)
    int64_t undrawn_since = 0;      // a real screen's pictures without it since (0: they have it)
    // The covered screen's twins: the pointer left out of each frame
    wf::output_t *wo = nullptr;
    bool hooked = false;
    wf::effect_hook_t leave_out;
    wf::wl_listener_wrapper on_precommit;
    std::vector<wlr_output_cursor*> left_out;
};

namespace
{
const struct zirah_pointer_v1_interface pointer_impl = {
    .destroy = [] (wl_client*, wl_resource *r) { wl_resource_destroy(r); },
};

// The pointers left out of a frame, as they were (a pointer wlroots has let go
// of meanwhile isn't on the output's list any more, and is left alone)
void put_back(pointer_shapes_t::watcher_t& w)
{
    if (w.left_out.empty())
    {
        return;
    }

    if (w.output)
    {
        wlr_output_cursor *c;
        wl_list_for_each(c, &w.output->cursors, link)
        {
            if (std::find(w.left_out.begin(), w.left_out.end(), c) != w.left_out.end())
            {
                c->visible = on_output(c);
            }
        }
    }

    w.left_out.clear();
}
}

const struct zirah_pointer_manager_v1_interface pointer_shapes_t::manager_impl = {
    .get_pointer = pointer_shapes_t::get_pointer,
    .destroy     = [] (wl_client*, wl_resource *r) { wl_resource_destroy(r); },
};

pointer_shapes_t::pointer_shapes_t(wl_display *display, gate_t& gate) : display(display), gate(gate)
{
    global = wl_global_create(display, &zirah_pointer_manager_v1_interface, 1, this, bind);
    // (before the output and its frames' hooks go)
    on_output_going = [this] (wf::output_pre_remove_signal *ev)
    {
        for (auto& w : watchers)
        {
            if (w->wo == ev->output)
            {
                unhook(*w);
            }
        }
    };
    wf::get_core().output_layout->connect(&on_output_going);
    on_output_made = [this] (wf::output_added_signal *ev)
    {
        for (auto& w : watchers)
        {
            if (ev->output && (w->output == ev->output->handle))
            {
                hook(*w);
            }
        }
    };
    wf::get_core().output_layout->connect(&on_output_made);

    // The app under the pointer sets its pointer's surface (Wayfire takes it
    // only from that app: the same check here), and draws into it again
    on_surface_commit.set_callback([this] (void *data)
    {
        auto s = static_cast<wlr_surface*>(data);
        if (s && (s->current.committed & WLR_SURFACE_STATE_BUFFER))
        {
            ++surface_commits;
        }
    });
    on_surface_gone.set_callback([this] (void*) { follow_surface(nullptr); });
    on_set_cursor.set_callback([this] (void *data)
    {
        auto ev = static_cast<wlr_seat_pointer_request_set_cursor_event*>(data);
        wlr_seat *seat = wf::get_core().get_current_seat();
        if (!seat || (ev->seat_client != seat->pointer_state.focused_client))
        {
            return;
        }

        follow_surface(ev->surface);
        ++surface_commits;
    });
    on_seat_gone.set_callback([this] (void*)
    {
        follow_surface(nullptr);
        on_set_cursor.disconnect();
        on_seat_gone.disconnect();
    });
    if (wlr_seat *seat = wf::get_core().get_current_seat())
    {
        on_set_cursor.connect(&seat->events.request_set_cursor);
        on_seat_gone.connect(&seat->events.destroy);
    }
}

void pointer_shapes_t::follow_surface(wlr_surface *surface)
{
    on_surface_commit.disconnect();
    on_surface_gone.disconnect();
    if (surface)
    {
        on_surface_commit.connect(&surface->events.commit);
        on_surface_gone.connect(&surface->events.destroy);
    }
}

bool pointer_shapes_t::hiding(const wlr_output *output) const
{
    bool asked = false;
    for (const auto& w : watchers)
    {
        if (w->output != output)
        {
            continue;
        }

        if (!w->wants_out)
        {
            return false;
        }

        asked = true;
    }

    return asked;
}

// A twin (headless: nobody here sees it) has its pointer painted into each
// frame: left out after the frame's windows (before wlroots paints it, last)
// till the frame is committed. Again when Wayfire makes the output anew (a twin
// turned off and on: its wf::output_t went, the wlr_output stayed)
void pointer_shapes_t::hook(watcher_t& w)
{
    if (w.wo || !w.output || !wlr_output_is_headless(w.output))
    {
        return;
    }

    w.wo = wf::get_core().output_layout->find_output(w.output);
    if (!w.wo)
    {
        return;
    }

    if (w.wants_out)
    {
        watcher_t *p = &w;
        w.leave_out = [p]
        {
            if (!p->output || !p->owner->hiding(p->output))
            {
                return;
            }

            wlr_output_cursor *c;
            wl_list_for_each(c, &p->output->cursors, link)
            {
                if (c->enabled && c->visible && (c != p->output->hardware_cursor))
                {
                    c->visible = false;
                    p->left_out.push_back(c);
                }
            }
        };
        w.on_precommit.set_callback([p] (void*) { put_back(*p); });
        w.on_precommit.connect(&w.output->events.precommit);
        w.wo->render->add_effect(&w.leave_out, wf::OUTPUT_EFFECT_OVERLAY);
        w.hooked = true;
    }

    w.wo->render->damage_whole();
}

void pointer_shapes_t::unhook(watcher_t& w)
{
    put_back(w);
    w.on_precommit.disconnect();
    if (w.wo)
    {
        if (w.hooked)
        {
            w.wo->render->rem_effect(&w.leave_out);
        }

        w.wo->render->damage_whole();
        w.wo = nullptr;
    }

    w.hooked = false;
}

pointer_shapes_t::~pointer_shapes_t()
{
    if (global)
    {
        wl_global_destroy(global);
    }

    if (timer)
    {
        wl_event_source_remove(timer);
    }

    for (auto& w : watchers)
    {
        unhook(*w);
        wl_list_remove(&w->output_gone.listener.link);
        wl_resource_set_user_data(w->resource, nullptr);
    }

    watchers.clear();
}

void pointer_shapes_t::bind(wl_client *client, void *data, uint32_t version, uint32_t id)
{
    auto self = static_cast<pointer_shapes_t*>(data);
    auto res  = wl_resource_create(client, &zirah_pointer_manager_v1_interface, version, id);
    if (!res)
    {
        wl_client_post_no_memory(client);
        return;
    }

    // libwayland checks the global filter on bind as well; this is only a
    // second lock on the same door.
    if (!self->gate.info(client).allowed.count(manager_name))
    {
        wl_resource_post_error(res, 0, "zirah_pointer_manager_v1 is not offered to this program");
        return;
    }

    wl_resource_set_implementation(res, &manager_impl, self, nullptr);
}

void pointer_shapes_t::get_pointer(wl_client *client, wl_resource *manager, uint32_t id, wl_resource *output,
    uint32_t leave_out)
{
    auto self = static_cast<pointer_shapes_t*>(wl_resource_get_user_data(manager));
    auto res  = wl_resource_create(client, &zirah_pointer_v1_interface, wl_resource_get_version(manager), id);
    if (!res)
    {
        wl_client_post_no_memory(client);
        return;
    }

    auto made = std::make_unique<watcher_t>();
    watcher_t *w = made.get();
    w->owner     = self;
    w->resource  = res;
    w->output    = output ? wlr_output_from_resource(output) : nullptr;
    w->wants_out = leave_out == 1;
    w->quiet     = leave_out == 2;
    w->output_gone.watcher = w;
    wl_list_init(&w->output_gone.listener.link);
    if (w->output)
    {
        static_assert(offsetof(watcher_t::gone_t, listener) == 0);
        w->output_gone.listener.notify = [] (wl_listener *l, void*)
        {
            auto w = reinterpret_cast<watcher_t::gone_t*>(l)->watcher;
            wl_list_remove(&w->output_gone.listener.link);
            wl_list_init(&w->output_gone.listener.link);
            w->owner->unhook(*w);
            w->output = nullptr;
            if (w->shown)
            {
                zirah_pointer_v1_send_hidden(w->resource);
                w->shown = false;
            }
        };
        wl_signal_add(&w->output->events.destroy, &w->output_gone.listener);
        self->hook(*w);
    }

    wl_resource_set_implementation(res, &pointer_impl, w, [] (wl_resource *r)
    {
        auto w = static_cast<watcher_t*>(wl_resource_get_user_data(r));
        if (!w || !w->owner)
        {
            return;
        }

        auto self = w->owner;
        self->unhook(*w);
        wl_list_remove(&w->output_gone.listener.link);
        std::erase_if(self->watchers, [w] (const std::unique_ptr<watcher_t>& p) { return p.get() == w; });
        self->arm();
    });
    self->watchers.push_back(std::move(made));
    if (!w->quiet)
    {
        self->look(*w, true);
    }

    self->arm();
}

int pointer_shapes_t::tick(void *data)
{
    auto self = static_cast<pointer_shapes_t*>(data);
    for (auto& w : self->watchers)
    {
        if (!w->quiet)
        {
            self->look(*w, false);
        }
    }

    self->arm();
    return 0;
}

void pointer_shapes_t::arm()
{
    if (!timer)
    {
        timer = wl_event_loop_add_timer(wl_display_get_event_loop(display), tick, this);
        if (!timer)
        {
            return;
        }
    }

    // (0: off, while nobody watches but to keep it in)
    const bool any = std::any_of(watchers.begin(), watchers.end(),
        [] (const std::unique_ptr<watcher_t>& w) { return !w->quiet; });
    wl_event_source_timer_update(timer, any ? int(TICK_MS) : 0);
}

void pointer_shapes_t::look(watcher_t& w, bool first)
{
    // (a frame left out without being committed: its marks back)
    put_back(w);

    // The screen's pointer with a picture, where the pointer is on it
    wlr_output_cursor *cursor = nullptr;
    if (w.output)
    {
        wlr_output_cursor *c;
        wl_list_for_each(c, &w.output->cursors, link)
        {
            if (c->enabled && c->visible && c->texture)
            {
                cursor = c;
                break;
            }
        }
    }

    if (!cursor)
    {
        if (w.shown || first)
        {
            zirah_pointer_v1_send_hidden(w.resource);
        }

        w.shown = false;
        w.x     = w.y = INT_MIN;
        return;
    }

    // Painted into the pictures: a twin's unless it's left out; a real screen's
    // when the pointer has no plane of its own (or a capture has wlroots paint
    // it in: 1 at once, 0 only once it has lasted)
    const int64_t now = wf::get_current_time();
    int drawn;
    if (w.wo)
    {
        drawn = hiding(w.output) ? 0 : 1;
    } else
    {
        drawn = cursor != w.output->hardware_cursor ? 1 : 0;
        if (drawn == 1)
        {
            w.undrawn_since = 0;
        } else if (w.drawn == 1)
        {
            w.undrawn_since = w.undrawn_since ? w.undrawn_since : now;
            drawn = now - w.undrawn_since >= UNDRAWN_MS ? 0 : 1;
        }
    }

    if (drawn != w.drawn)
    {
        zirah_pointer_v1_send_drawn(w.resource, uint32_t(drawn));
        w.drawn = drawn;
    }

    const bool changed = cursor->texture != w.texture || cursor->width != w.width || cursor->height != w.height ||
        cursor->hotspot_x != w.hot_x || cursor->hotspot_y != w.hot_y ||
        std::memcmp(&cursor->src_box, &w.src, sizeof w.src) != 0 || surface_commits != w.commits;
    const bool may = first || now - w.read_at >= READ_GAP_MS;
    if (((changed || !w.shown) && may) || (now - w.read_at >= REREAD_MS))
    {
        w.texture = cursor->texture;
        w.width   = cursor->width;
        w.height  = cursor->height;
        w.hot_x   = cursor->hotspot_x;
        w.hot_y   = cursor->hotspot_y;
        w.src     = cursor->src_box;
        w.commits = surface_commits;
        w.read_at = now;

        wlr_texture *t = cursor->texture;
        wlr_box box{0, 0, int(t->width), int(t->height)};
        if (!wlr_fbox_empty(&cursor->src_box))
        {
            box = {int(std::lround(cursor->src_box.x)), int(std::lround(cursor->src_box.y)),
                int(std::lround(cursor->src_box.width)), int(std::lround(cursor->src_box.height))};
        }

        std::vector<uint8_t> px;
        bool ok = false;
        if ((box.width > 0) && (box.height > 0) && (box.width <= BIGGEST) && (box.height <= BIGGEST) &&
            readable(t))
        {
            px.resize(size_t(box.width) * size_t(box.height) * 4);
            auto read = [&] (uint32_t format)
            {
                const wlr_texture_read_pixels_options o{
                    .data    = px.data(),
                    .format  = format,
                    .stride  = uint32_t(box.width) * 4,
                    .dst_x   = 0,
                    .dst_y   = 0,
                    .src_box = box,
                };
                return wlr_texture_read_pixels(t, &o);
            };
            // (not wlr_texture_preferred_read_format first: in wlroots 0.18 it
            // binds the texture to ask, and leaves a debug group open when it can't)
            ok = read(DRM_FORMAT_ARGB8888);
            const bool swapped = !ok;
            if (!ok)
            {
                ok = read(DRM_FORMAT_ABGR8888);
            }

            if (ok && swapped)
            {
                // (R and B the other way round)
                for (size_t i = 0; i + 3 < px.size(); i += 4)
                {
                    std::swap(px[i], px[i + 2]);
                }
            }
        }

        // Not read (too big, or the graphics wouldn't): its size and hot spot
        // alone, and the other computer shows an arrow of its own
        if (!ok)
        {
            px.clear();
        }

        const uint32_t scale = uint32_t(std::clamp<long>(std::lround(w.output->scale * 120.0f), 60, 960));
        const int32_t dims[7] = {ok ? box.width : 0, ok ? box.height : 0, int32_t(cursor->width),
            int32_t(cursor->height), cursor->hotspot_x, cursor->hotspot_y, int32_t(scale)};
        const uint64_t h = fnv(dims, sizeof dims, fnv(px.data(), px.size()));
        if (!w.shown || (h != w.sent))
        {
            const int fd = sealed(px);
            if (fd >= 0)
            {
                zirah_pointer_v1_send_shape(w.resource, fd, uint32_t(ok ? box.width : 0), uint32_t(ok ? box.height : 0),
                    cursor->width, cursor->height, cursor->hotspot_x, cursor->hotspot_y, scale);
                close(fd);
                w.sent  = h;
                w.shown = true;
                w.x     = w.y = INT_MIN;   // (its place again with it)
            }
        }
    }

    if (!w.shown)
    {
        return;
    }

    // wlroots keeps the hot spot's place in the output's pixels
    const int32_t x = int32_t(std::lround(cursor->x)), y = int32_t(std::lround(cursor->y));
    if ((x != w.x) || (y != w.y))
    {
        zirah_pointer_v1_send_position(w.resource, x, y);
        w.x = x;
        w.y = y;
    }
}
}
