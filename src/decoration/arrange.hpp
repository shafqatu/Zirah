#pragma once
// Arrange (the board SnapLayoutsA, 31 Dec 2026): what Zirah's window frames
// and desktop plugin (src/desktop-plugin, arrange.cpp) share.
#include <wayfire/geometry.hpp>
#include <wayfire/toplevel-view.hpp>

namespace zirah_arrange
{
/**
 * The pointer rested on a frame's maximize button for 0.45 s, pressed it for
 * 0.5 s or right-clicked it: the Arrange card, under the button.
 * Emitted on: core, by the frames. The desktop plugin tells the shell (IPC).
 */
struct asked_signal
{
    wayfire_toplevel_view view;
    wf::geometry_t box;     // the button and the room around it that takes its clicks, on the view's surface
};

/**
 * How big a frame Zirah draws around `view` would be with those tiled edges
 * (the room for resize drags goes when a window is snapped), so the desktop
 * knows the least a window takes in a part before it's put there
 * (src/desktop-plugin/sizes.hpp, make_room). Emitted on: core, by the desktop
 * plugin; the frames answer for the windows they draw.
 */
struct frame_signal
{
    wayfire_toplevel_view view;
    uint32_t tiled_edges = 0;
    wf::decoration_margins_t margins = {0, 0, 0, 0};
    bool answered = false;
};
}
