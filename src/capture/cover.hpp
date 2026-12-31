#pragma once

// The covered screen (Zirah Remote, src/remote/CONTRACT.md "The covered
// screen"). Someone signs in from a paired computer while this Zirah is
// locked, or nobody has touched it for 5 minutes: it unlocks for them and
// covers its own screens. Their desktop goes on screens only Zirah Remote's
// screen program sees, a headless twin of each real screen with the real
// one's workspaces, windows and all; the real screens keep only what the
// shell puts on them: its cover ("In use from another computer", with a
// password field). The twins have sizes of their own, so the desktop can be
// drawn at the other computer's window size and scale (cover-fit).
//
// While covered and not locked, this computer's own keyboards, mice,
// touchpads, touchscreens and tablets reach nothing: their pointers are
// switched off (libinput), their keys are dropped before Wayfire sees them
// (no shortcut, no app), and typing goes to the shell that covered, as text
// for the cover's password field. Zirah Remote's own keyboard and pointer
// (virtual devices: only its screen program may make a pointer, gate.cpp)
// and a friend's hand go on as before. While locked (the lock screen is up)
// everything works as always: the lock screen is the lock screen.
//
// "Locked" for this computer's own keys and pointer is the lock up: every
// real screen held by the lock (Wayfire inhibits them once it's locked) and a
// lock surface on one. A lock only asked for (Wayfire's LOCKING, up to 1 s)
// isn't: until it's up, nothing here reaches the desktop.
//
// If the shell that covered goes (a crash), or a twin goes that uncover()
// didn't take away (anyone's wlr-randr), this computer's own input stays
// kept from the desktop ("lockdown") until the lock is up, and the session
// is locked (asked again every 10 s); then the desktop comes back to the real
// screens behind the lock (after the lock was up for 2 s): never uncovered
// without a lock or the shell's word.
//
// IPC, the shell's only, and only on a connection it made while holding its
// group (ipc-server.cpp, held_group: the other programs' lists don't have them):
//   zirah-capture/cover {}             → {"covered", "locked" (asked for or up), "lockUp",
//                                          "lockdown", "orphan", "idle": seconds since a
//                                          key, click or move on this computer's own devices,
//                                          "real": [names], "screens": [twins]}
//   zirah-capture/cover {"on": true}   → covers (the same answer); the caller gets the keys
//   zirah-capture/cover {"on": false}  → the desktop back on the real screens, twins gone
//   zirah-capture/cover-fit {"screen": twin, "width", "height", "scale"}
//                                       a twin at that size in pixels and scale (1–3),
//                                       or {"screen", "own": true}: its real screen's again
// A twin: {"name": "HEADLESS-1", "of": "eDP-1", "width", "height", "scale", "x", "y"}
//   (width × height in pixels; x, y its place in the layout, in points)
// Wayfire reading its configuration again (any option set over IPC) gives each
// screen what its section says: a twin's section says what the twin has, held
// against the file too, until the twin goes (hold).
// Events to the client that covered:
//   {"event": "zirah-capture/cover-key", "key": "text", "text": "é"}
//   {"event": "zirah-capture/cover-key", "key": "back" | "enter" | "escape"}
//   {"event": "zirah-capture/cover-changed"}: twins or real screens came or went, or
//     it uncovered by itself (ask again)

#include <wayfire/plugins/common/shared-core-data.hpp>
#include <wayfire/plugins/ipc/ipc-method-repository.hpp>
#include <wayfire/signal-definitions.hpp>
#include <wayfire/util.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace wf::config
{
class section_t;
}

struct wlr_backend;
struct wlr_keyboard;
struct wlr_output;
struct xkb_state;
struct wlr_keyboard_key_event;
struct wlr_pointer_button_event;
struct wlr_pointer_motion_event;
struct wlr_pointer_motion_absolute_event;
struct wlr_pointer_axis_event;
struct wlr_pointer_swipe_begin_event;
struct wlr_pointer_pinch_begin_event;
struct wlr_pointer_hold_begin_event;
struct wlr_pointer_swipe_update_event;
struct wlr_pointer_swipe_end_event;
struct wlr_pointer_pinch_update_event;
struct wlr_pointer_pinch_end_event;
struct wlr_pointer_hold_end_event;
struct wlr_touch_down_event;
struct wlr_touch_motion_event;
struct wlr_touch_up_event;
struct wlr_tablet_tool_tip_event;
struct wlr_tablet_tool_axis_event;
struct wlr_tablet_tool_proximity_event;
struct wlr_tablet_tool_button_event;

namespace wf
{
class output_t;
class workspace_set_t;
class input_device_t;
}

namespace zirah_capture
{
class cover_t
{
  public:
    /** @locked: the session is locked now (the plugin's own test) */
    explicit cover_t(std::function<bool()> locked);
    ~cover_t();
    cover_t(const cover_t&) = delete;
    cover_t& operator =(const cover_t&) = delete;

    bool covered() const
    {
        return !twins.empty();
    }

  private:
    struct twin_t
    {
        std::string real;          // the real screen's name
        wlr_output *handle = nullptr;
        std::string name;          // the twin's own
        int width = 0, height = 0; // pixels
        double scale = 1;
        bool own = true;           // at its real screen's size and scale
        int x = 0;                 // its place in the layout
        bool swapped = false;      // the real screen's desktop is on it
        int64_t set_since = 0;     // (configure: how often it was set lately)
        int sets = 0;
        std::shared_ptr<wf::config::section_t> held;   // its output section, held at its size (hold())
        std::unique_ptr<wf::wl_listener_wrapper> destroyed;   // (leaving: destroyed by something else)
        std::shared_ptr<wf::workspace_set_t> fresh;   // the empty one the real screen shows meanwhile
    };

    std::function<bool()> locked;
    wf::shared_data::ref_ptr_t<wf::ipc::method_repository_t> ipc;
    wlr_backend *backend = nullptr;
    std::vector<twin_t> twins;
    std::vector<twin_t> leaving;   // uncovered: gone for the clients, going for the compositor (leave)
    wf::wl_timer<true> leave_watch;
    std::map<std::string, wf::point_t> pinned;   // real screens Wayfire placed by itself, held while covered
    wf::ipc::client_interface_t *owner = nullptr;
    bool orphan = false;           // the shell that covered went: locking, then uncovering
    bool lockdown = false;         // input kept from the desktop until the lock is up, covered or not
    bool was_locked = false;       // (lock_up, as last seen)
    int64_t up_since = 0;          // the lock up since (the orphan's uncover waits 2 s of it)
    int64_t relock_at = 0;         // lock-session asked for last (orphan, lockdown)
    int64_t last_real = 0;         // the last key, click or move on this computer's own devices
    std::set<wf::input_device_t*> switched_off;   // pointers this switched off
    std::map<wlr_keyboard*, xkb_state*> keys;      // each real keyboard's own state, for the cover's text
    wf::wl_timer<true> watch;      // the lock coming and going while covered
    wf::wl_idle_call later;

    nlohmann::json state() const;
    bool lock_up() const;
    void tell_owner();
    void add_twin(wf::output_t *real);
    void relock(const char *why);
    std::vector<wf::output_t*> real_outputs() const;
    twin_t *twin_named(const std::string& name);
    bool cover();
    void uncover(const char *why);
    void leave(std::vector<twin_t>&& gone);
    bool let_twins_go(bool now);
    void refresh_soon();
    void refresh();
    void settle();
    void configure(twin_t& t);
    void hold(twin_t& t);
    static void let_go(twin_t& t);
    wf::pointf_t on_twins(wf::pointf_t at) const;
    void pointer_safe();
    void place();
    void guard_views();
    void pointers(bool on);
    bool blocking() const;
    void typed(wlr_keyboard *keyboard, uint32_t keycode, bool down);
    void forget_keys();
    bool tick();
    bool step();
    bool in_tick = false;

    wf::ipc::method_callback_full ipc_cover;
    wf::ipc::method_callback_full ipc_fit;
    wf::signal::connection_t<wf::ipc::client_disconnected_signal> on_client_gone;
    wf::signal::connection_t<wf::output_added_signal> on_output_added;
    wf::signal::connection_t<wf::output_removed_signal> on_output_removed;
    wf::signal::connection_t<wf::output_layout_configuration_changed_signal> on_layout_changed;
    wf::signal::connection_t<wf::input_device_added_signal> on_device_added;
    wf::signal::connection_t<wf::reload_config_signal> on_reload;
    wf::wl_idle_call reload_later;
    bool pointer_new = false;          // Wayfire's pointer theme made again, its image not yet set (pointer_safe)
    wf::wl_timer<false> pointer_set;
    wf::wl_timer<false> place_later;   // a twin's size asked for too often: set once that's over
    wf::signal::connection_t<wf::input_device_removed_signal> on_device_removed;
    wf::signal::connection_t<wf::view_mapped_signal> on_view_mapped;
    wf::signal::connection_t<wf::view_moved_to_wset_signal> on_view_moved;
    wf::signal::connection_t<wf::input_event_signal<wlr_keyboard_key_event>> on_key;
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_button_event>> on_button;
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_motion_event>> on_motion;
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_motion_absolute_event>> on_motion_absolute;
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_axis_event>> on_axis;
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_swipe_begin_event>> on_swipe;
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_pinch_begin_event>> on_pinch;
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_hold_begin_event>> on_hold;
    wf::signal::connection_t<wf::input_event_signal<wlr_touch_down_event>> on_touch;
    wf::signal::connection_t<wf::input_event_signal<wlr_tablet_tool_tip_event>> on_tip;
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_swipe_update_event>> on_swipe_update;
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_swipe_end_event>> on_swipe_end;
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_pinch_update_event>> on_pinch_update;
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_pinch_end_event>> on_pinch_end;
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_hold_end_event>> on_hold_end;
    wf::signal::connection_t<wf::input_event_signal<wlr_touch_motion_event>> on_touch_motion;
    wf::signal::connection_t<wf::input_event_signal<wlr_touch_up_event>> on_touch_up;
    wf::signal::connection_t<wf::input_event_signal<wlr_tablet_tool_axis_event>> on_tablet_axis;
    wf::signal::connection_t<wf::input_event_signal<wlr_tablet_tool_proximity_event>> on_tablet_proximity;
    wf::signal::connection_t<wf::input_event_signal<wlr_tablet_tool_button_event>> on_tablet_button;
};
}
