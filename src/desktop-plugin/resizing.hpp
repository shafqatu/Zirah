#pragma once

// Windows follow a drag of their edges, Windows programs too (31 Dec 2026).
//
// xdg-shell's "resizing" state tells an app that the sizes it's sent come
// from the person dragging its window bigger or smaller. Wayfire 0.9.0 never
// sends it: its resize plugin lost wlr_xdg_toplevel_set_resizing with 0.8's
// toplevel rework, and nothing else in Wayfire calls it. Most apps take the
// sizes anyway, but Wine 11's Wayland driver takes a size from the desktop
// only with a state (maximized, full screen, tiled, resizing), so a Windows
// program's edge moved and the program stayed as it was.
//
// So while Wayfire's resize grab holds a window (an edge or corner of its
// frame, the app's own resize request, Super+right-drag), the window's xdg
// toplevel has the resizing state, and only then. The grab is the resize
// plugin's own word: it activates on its screen ("resize",
// output_plugin_activated_changed_signal), then names the window it took
// (start_wobbly's GRAB, sent whether wobbly is loaded or not), and ends when
// it deactivates. The state goes once the drag's last size has been
// answered: a Windows program sent that size and "not resizing" together
// would take neither, and stop short of where the pointer let go.
//
// Nothing else: no other state, no other kind of window, and Wayfire itself
// unchanged.

#include <wayfire/toplevel-view.hpp>      // (before wobbly's, which uses it)
#include <wayfire/plugins/wobbly/wobbly-signal.hpp>
#include <wayfire/signal-definitions.hpp>
#include <wayfire/util.hpp>

#include <cstdint>
#include <vector>

class zirah_resizing
{
  public:
    void init();
    void fini();

  private:
    // A window in a resize grab, by its view's id (one that has gone is just
    // not found again), and the screen whose grab holds it
    struct held_t
    {
        uint32_t view;
        wf::output_t *output;
    };
    std::vector<held_t> held;

    // Windows whose grab has ended, resizing until their last size is
    // answered (or Wayfire has stopped waiting for it)
    struct ending_t
    {
        uint32_t view;
        int waited_ms;
    };
    std::vector<ending_t> ending;
    wf::wl_timer<true> settle;

    void ended(uint32_t view);
    bool settle_step();

    wf::signal::connection_t<wobbly_signal> on_grab;
    wf::signal::connection_t<wf::output_plugin_activated_changed_signal> on_plugin;
};
