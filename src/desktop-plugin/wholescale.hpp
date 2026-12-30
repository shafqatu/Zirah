#pragma once

// Apps that draw only at whole sizes get the next whole size up (31 Dec 2026).
//
// An app that can draw at 1x, 2x, 3x… but nothing between learns which to use
// from wl_surface.preferred_buffer_scale. On a screen at 125, 150 or 175 %
// Wayfire 0.9 asks for the whole size below: wlr_surface_node_t::
// update_pending_outputs hands wlroots the screen's scale cut down to a whole
// number (1), as upstream Wayfire still does. The app then draws at 1x and
// Wayfire stretches it up, so it's soft; and an app that sizes its type by the
// screen's own whole size (wl_output.scale, which wlroots rounds up: 2) comes
// out twice too big. Zirah Office's editor does both (LibreOffice asks Qt for
// whole sizes only and takes its dots per inch from the screen): on the Acer's
// Default 125 % its toolbars, tabs and sheet were twice too big and soft
// beside menus of the right size. sway and wlroots' own scene ask for the next
// whole size up and shrink what's drawn, as docs/design.md says Zirah does
// ("Apps that know only whole sizes are drawn at the next whole size and
// shrunk"): sharp, and the size the screen says.
//
// Zirah doesn't build its own Wayfire (the user, 29 Dec 2026), so this changes
// that one call from here: Wayfire calls wlroots' function through its own
// entry in the program's table of library functions (the GOT entry the dynamic
// linker filled in at start). While this plugin is loaded, that entry points to
// set_scale_up() instead, which asks for the largest scale of the screens the
// window is on, rounded up, and calls wlroots' function with it. Nothing else
// Wayfire does changes. Apps that draw at any size go by the exact scale
// (wp-fractional-scale-v1) as before: Zirah's own Qt apps and the shell
// (Qt's PassThrough), Firefox; Wine binds wl_compositor below version 6, so
// it is never told this number (all seen in QEMU, 31 Dec). xwayland-satellite
// in Lockers boxes listens for both (not tried). When the entry isn't there,
// or doesn't hold wlroots' function (some other Wayfire build), nothing is
// changed and the log says so.
//
// The shell's own size changes (desktop.cpp, tell_scale) use whole() too.

#include <wayfire/nonstd/wlroots-full.hpp>

#include <cstdint>

class zirah_whole_scale
{
  public:
    void init();
    void fini();

    /** The whole size for a screen at SCALE: the next one up (1.25 → 2, 2 → 2). */
    static int32_t whole(float scale);

  private:
    void **slot = nullptr;   // Wayfire's entry for wlr_surface_set_preferred_buffer_scale
    bool read_only = false;  // in the part the dynamic linker makes read-only after start
};
