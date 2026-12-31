#pragma once

// Arrange (the board SnapLayoutsA, 31 Dec 2026): the card under a window's
// maximize button, which the shell draws (src/shell/ArrangeScreen.qml). The
// frames Zirah draws for other apps ask for it themselves
// (src/decoration/arrange.hpp); an app that draws its own title bar asks with
// zirah-window-v1.xml, and each request is checked (arrangegate.hpp). The
// shell then places windows where the card says.
//
// Whoever called zirah-desktop/watch hears (frozen.hpp):
//   {event: "zirah-window", kind: "arrange", view, output, x, y, width, height, how: "pointer"|"key"}
//       the card, under that box (in that screen's own points); "pointer": the
//       pointer is on the button now, "key": a key or a menu asked
//   {event: "zirah-window", kind: "arrange-pointer", inside, pressed}
//       while a card the pointer asked for is open: the pointer went onto or
//       off the button, or a mouse button was pressed (anywhere)
//   {event: "zirah-window", kind: "arrange-esc"}
//       Esc while such a card is open: it doesn't take the keyboard from the
//       window, so the key is kept from the window and told instead
//
//   zirah-desktop/arrange-end                           the card closed: none of those any more
//   zirah-desktop/place {view_id, x, y, width, height[, slot]}
//                                                        the window to that part of its screen's
//                                                        free area (fractions of it), beside the
//                                                        snapped windows there (sizes.hpp, make_room);
//                                                        slot: grid's name for the part ("l", "tr"…),
//                                                        which then puts it there when nothing else
//                                                        has to move (Wayfire's grid has halves and
//                                                        quarters, not thirds)
//   zirah-desktop/to-output {view_id, output}           to the screen of that name, in the same part
//   zirah-desktop/screens                               every screen: name, place, size and free area

#include "arrangegate.hpp"
#include "../decoration/arrange.hpp"

#include <wayfire/core.hpp>
#include <wayfire/plugins/common/shared-core-data.hpp>
#include <wayfire/plugins/ipc/ipc-method-repository.hpp>
#include <wayfire/signal-definitions.hpp>
#include <wayfire/util.hpp>

#include <wayfire/nonstd/wlroots-full.hpp>

#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace zirah_arrange
{
/**
 * A window Arrange put in a part itself (not one of grid's halves or
 * quarters: a third, a part beside a neighbour that needed room, or a
 * neighbour that gave way): which part, so it goes to the same part when the
 * screen's free area changes (desktop.cpp, refit_snapped). Grid keeps its own.
 */
struct placed_t : public wf::custom_data_t
{
    double x = 0, y = 0, width = 1, height = 1;   // the part, as fractions of the free area
    wf::point_t desktop = {0, 0};                  // the desktop it's on (Wayfire's workspace)
    uint32_t edges = 0;                            // the screen edges it's against
    wf::dimensions_t given = {0, 0};               // the size it was given (anything else: not ours any more)
    wf::dimensions_t area  = {0, 0};               // in a free area of that size
    uint64_t order = 0;                            // put there after the ones with lower numbers
};

/**
 * The window to a part of its screen's free area (fractions of it), tiled
 * against the screen edges the part touches, beside the snapped windows
 * already there (sizes.hpp, make_room), its own size kept for "Back to its own
 * size" when `remember`. `slot`: grid's name for the part ("l", "tr"…, "" for
 * none); when nothing else has to move, grid puts it there instead (animated,
 * as Super+arrows) and keeps it there. `later`: windows that aren't
 * neighbours yet (a refit puts them in their own parts next).
 */
void put_in_part(wayfire_toplevel_view view, double x, double y, double w, double h,
    const std::string& slot = "", bool remember = true, const std::vector<wayfire_toplevel_view>& later = {});

/**
 * Whether the window is still in the part Arrange put it in: against the same
 * screen edges, and the size it was given, in proportion to the free area
 * (Wayfire keeps windows in proportion when a screen's size changes), or as
 * small as its app allows (sizes.hpp held it there). Not when it was resized,
 * snapped elsewhere or let go since.
 */
bool still_placed(wayfire_toplevel_view view, const placed_t& p);
}

class zirah_arranger
{
  public:
    void init(std::function<void(const nlohmann::json&)> tell);
    void fini();

    /** An app's request, from zirah-window-v1 (arrange.cpp) */
    void asked_by_app(wl_client *client, wl_resource *surface, uint32_t serial, zirah_arrange::rect_t box);

  private:
    std::function<void(const nlohmann::json&)> tell;
    wl_global *global = nullptr;

    // Each app that has been sent keys or clicks: their serials, and how often it asked
    struct client_t
    {
        wl_listener gone;             // (the first thing in it)
        zirah_arranger *self;
        wl_client *client;
        zirah_arrange::inputs_t inputs;
        zirah_arrange::rate_t rate;
    };
    std::map<wl_client*, std::unique_ptr<client_t>> clients;
    client_t& of(wl_client *client);
    uint32_t serial_before = 0;
    void sent(wlr_seat_client *to);

    // While a card the pointer asked for is open
    struct watch_t
    {
        uint32_t view;
        wf::geometry_t box;           // on the whole desktop
        bool inside;
    };
    std::optional<watch_t> watch;
    bool esc_held = false;            // an Esc kept from the window: its release too
    wf::wl_timer<false> watch_ends;

    void ask_shell(wayfire_toplevel_view view, wf::geometry_t box, bool pointer);
    void start_watch(uint32_t view, wf::geometry_t box);
    void end_watch();
    void follow(bool pressed);

    wf::shared_data::ref_ptr_t<wf::ipc::method_repository_t> ipc;
    wf::ipc::method_callback ipc_end, ipc_place, ipc_to_output, ipc_screens;

    wf::signal::connection_t<zirah_arrange::asked_signal> on_frame_asked;
    wf::signal::connection_t<wf::input_event_signal<wlr_keyboard_key_event>> on_key_before;
    wf::signal::connection_t<wf::post_input_event_signal<wlr_keyboard_key_event>> on_key_after;
    wf::signal::connection_t<wf::input_event_signal<wlr_pointer_button_event>> on_button_before;
    wf::signal::connection_t<wf::post_input_event_signal<wlr_pointer_button_event>> on_button_after;
    wf::signal::connection_t<wf::input_event_signal<wlr_touch_down_event>> on_touch_before;
    wf::signal::connection_t<wf::post_input_event_signal<wlr_touch_down_event>> on_touch_after;
    wf::signal::connection_t<wf::post_input_event_signal<wlr_pointer_motion_event>> on_motion;
    wf::signal::connection_t<wf::post_input_event_signal<wlr_pointer_motion_absolute_event>> on_motion_absolute;
    wf::signal::connection_t<wf::view_unmapped_signal> on_unmapped;
};
