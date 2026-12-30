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
}
