#ifndef DECO_SUBSURFACE_HPP
#define DECO_SUBSURFACE_HPP

#include "wayfire/object.hpp"
#include "wayfire/toplevel.hpp"
#include <wayfire/signal-definitions.hpp>
#include <wayfire/toplevel-view.hpp>
#include <wayfire/plugins/common/shared-core-data.hpp>
#include "once.hpp"

class simple_decoration_node_t;
namespace wf
{
namespace decor
{
class once_chip_node_t;
class once_edge_node_t;
}

/**
 * A decorator object attached as custom data to a toplevel object.
 */
class simple_decorator_t : public wf::custom_data_t
{
    wayfire_toplevel_view view;
    std::shared_ptr<simple_decoration_node_t> deco;
    wf::shared_data::ref_ptr_t<zirah_once::clients_t> once_clients;
    std::shared_ptr<wf::decor::once_chip_node_t> chip;      // a once-window's, see deco-once.hpp
    std::shared_ptr<wf::decor::once_edge_node_t> edge;

    wf::signal::connection_t<wf::view_activated_state_signal> on_view_activated;
    wf::signal::connection_t<wf::view_geometry_changed_signal> on_view_geometry_changed;
    wf::signal::connection_t<wf::view_fullscreen_signal> on_view_fullscreen;
    wf::signal::connection_t<wf::view_mapped_signal> on_view_mapped;

  public:
    simple_decorator_t(wayfire_toplevel_view view);
    ~simple_decorator_t();
    wf::decoration_margins_t get_margins(const wf::toplevel_state_t& state);
    /** Lay the frame out for a window of this size (margins included). */
    void resize_frame(wf::dimensions_t size);
    /**
     * Give the window its ring and chip if its program runs in a once-locker.
     * Asked again when the window is mapped: a frame can be made before the
     * window has contents, when nothing says yet whose it is.
     */
    void look_for_once();
    /** The words on the chip changed (zirah-decoration/once_label). */
    void relabel_once();
    /** The window in @state shares the top bar's row (zirah-decoration/join). */
    bool joins(const wf::toplevel_state_t& state) const;
    /** Then a maximized window reaches the top of the screen, under the bar. */
    void reach_top(wf::toplevel_state_t& state) const;
    /** The shell said something new about the bar's row. */
    void join_changed();

  private:
    int joined_height = 0;   // the bar's height while in its row, as the margins were last made
};

/** The program behind a window, also while the transaction that maps it is being made. */
wl_client *client_of(wayfire_toplevel_view view);
}

#endif /* end of include guard: DECO_SUBSURFACE_HPP */
