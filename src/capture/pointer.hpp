#pragma once
// The pointer's picture for Zirah Remote (zirah-pointer-v1.xml): the screen
// program leaves the pointer out of its captures and the other computer
// shows this shape as its own pointer, so there is one, moving at once.
//
// wlroots 0.18 keeps each screen's pointer image (wlr_output_cursor: a
// texture, its size on the screen and its hot spot), whoever set it: an app's
// own picture, the pointer theme's (cursor-shape names, Wayfire's own for
// moving and resizing). It changes without a signal, so while someone
// watches, every 30 ms the plugin looks at each watched screen's pointer and
// sends what changed. The picture is read back when the texture, its size or
// its hot spot changed, when the app whose pointer it is drew it again (its
// pointer surface's commit: a picture drawn into the same texture), and
// every 250 ms besides (a texture freed and a new one made at the same
// address); while it keeps changing (an animated pointer), at most every
// 100 ms, as each read waits for the graphics. It's sent only when its
// pixels differ. Nothing runs while nobody watches.
//
// A screen with no plane for the pointer has it painted into each frame, so a
// capture can't leave it out. The covered screen's twins (headless, seen by
// Zirah Remote alone) are such screens: while one is watched by a screen
// program whose app shows the pointer as its own (and by none whose app
// doesn't), the pointer is left out of its frames. wlroots skips a pointer
// that isn't visible: it's marked so after the frame's windows are drawn
// (OUTPUT_EFFECT_OVERLAY, just before the pointer would be) and marked
// again as it was when the frame is committed (the output's precommit),
// before wlroots tells the app whose pointer it is that its frame was shown
// (wlr_cursor does only for a visible one: an X11 or animated pointer
// would otherwise stand still). A real screen painted so keeps it, and the
// watcher is told its pictures have it (drawn).
//
// Offered to Zirah Remote's screen program only (gate.cpp).
#include <wayland-server-core.h>

#include <wayfire/signal-definitions.hpp>
#include <wayfire/util.hpp>

#include <memory>
#include <vector>

struct zirah_pointer_manager_v1_interface;
struct wlr_output;
struct wlr_surface;

namespace zirah_capture
{
class gate_t;

class pointer_shapes_t
{
  public:
    pointer_shapes_t(wl_display *display, gate_t& gate);
    ~pointer_shapes_t();
    pointer_shapes_t(const pointer_shapes_t&) = delete;
    pointer_shapes_t& operator =(const pointer_shapes_t&) = delete;

    struct watcher_t;

  private:
    static const zirah_pointer_manager_v1_interface manager_impl;
    static void bind(wl_client *client, void *data, uint32_t version, uint32_t id);
    static void get_pointer(wl_client *client, wl_resource *manager, uint32_t id, wl_resource *output,
        uint32_t leave_out);
    static int tick(void *data);
    void look(watcher_t& w, bool first);
    void arm();
    void hook(watcher_t& w);
    void unhook(watcher_t& w);
    // Whether the pointer is left out of this twin's frames: a watcher of it
    // asks, and none asks to keep it
    bool hiding(const wlr_output *output) const;
    void follow_surface(wlr_surface *surface);

    wl_display *display;
    gate_t& gate;
    wl_global *global = nullptr;
    wl_event_source *timer = nullptr;
    std::vector<std::unique_ptr<watcher_t>> watchers;
    wf::signal::connection_t<wf::output_pre_remove_signal> on_output_going;
    wf::signal::connection_t<wf::output_added_signal> on_output_made;
    // The pointer surface of the app under the pointer: its commits (a
    // picture drawn again, perhaps into the same texture)
    wf::wl_listener_wrapper on_set_cursor, on_seat_gone, on_surface_commit, on_surface_gone;
    uint64_t surface_commits = 0;
};
}
