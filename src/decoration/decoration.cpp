#include <wayfire/per-output-plugin.hpp>
#include <wayfire/view.hpp>
#include <wayfire/workarea.hpp>
#include <wayfire/matcher.hpp>
#include <wayfire/workspace-set.hpp>
#include <wayfire/output.hpp>
#include <wayfire/signal-definitions.hpp>
#include <wayfire/txn/transaction-manager.hpp>

#include "deco-subsurface.hpp"
#include "deco-once.hpp"
#include "arrange.hpp"
#include <wayfire/option-wrapper.hpp>
#include "wayfire/core.hpp"
#include "wayfire/plugin.hpp"
#include "wayfire/signal-provider.hpp"
#include "wayfire/toplevel-view.hpp"
#include "wayfire/toplevel.hpp"
#include <wayfire/plugins/common/move-drag-interface.hpp>
#include <wayfire/plugins/common/shared-core-data.hpp>

// Zirah window frames. A fork of Wayfire's decoration plugin (MIT, see
// LICENSE.wayfire): the frames follow the Zirah theme in
// zirah-decoration/theme, which the shell sets over IPC.
class wayfire_decoration : public wf::plugin_interface_t
{
    wf::view_matcher_t ignore_views{"zirah-decoration/ignore_views"};
    wf::option_wrapper_t<std::string> theme{"zirah-decoration/theme"};
    wf::option_wrapper_t<std::string> once_label{"zirah-decoration/once_label"};
    // The Window word after a frame's buttons, in the person's language (the shell sets it)
    wf::option_wrapper_t<std::string> menu_label{"zirah-decoration/menu_label"};
    wf::shared_data::ref_ptr_t<zirah_once::clients_t> once_clients;

    wf::signal::connection_t<wf::txn::new_transaction_signal> on_new_tx =
        [=] (wf::txn::new_transaction_signal *ev)
    {
        // For each transaction, we need to consider what happens with participating views
        for (const auto& obj : ev->tx->get_objects())
        {
            if (auto toplevel = std::dynamic_pointer_cast<wf::toplevel_t>(obj))
            {
                // First check whether the toplevel already has decoration
                // In that case, we should just set the correct margins
                if (auto deco = toplevel->get_data<wf::simple_decorator_t>())
                {
                    if (!toplevel->current().mapped && toplevel->pending().mapped)
                    {
                        deco->look_for_once();
                    }

                    toplevel->pending().margins = deco->get_margins(toplevel->pending());
                    continue;
                }

                // Second case: the view is already mapped, or the transaction does not map it.
                // The view is not being decorated, so nothing to do here.
                if (toplevel->current().mapped || !toplevel->pending().mapped)
                {
                    continue;
                }

                // Third case: the transaction will map the toplevel.
                auto view = wf::find_view_for_toplevel(toplevel);
                wf::dassert(view != nullptr, "Mapping a toplevel means there must be a corresponding view!");
                if (should_decorate_view(view))
                {
                    adjust_new_decorations(view);
                }
            }
        }
    };

    // The desktop plugin asks how big this frame would be snapped (arrange.hpp)
    wf::signal::connection_t<zirah_arrange::frame_signal> on_frame_asked = [=] (zirah_arrange::frame_signal *ev)
    {
        if (!ev->view)
        {
            return;
        }

        if (auto deco = ev->view->toplevel()->get_data<wf::simple_decorator_t>())
        {
            wf::toplevel_state_t state = ev->view->toplevel()->pending();
            state.tiled_edges = ev->tiled_edges;
            ev->margins  = deco->get_margins(state);
            ev->answered = true;
        }
    };

    wf::signal::connection_t<wf::view_decoration_state_updated_signal> on_decoration_state_changed =
        [=] (wf::view_decoration_state_updated_signal *ev)
    {
        update_view_decoration(ev->view);
    };

    // Rules can name maximized or floating windows, so tiling can add or take
    // away the frame. A window that keeps its frame only needs it laid out
    // again: its margins for the new state were set when the change was made
    // (on_new_tx), and its size already includes them. Rebuilding the frame
    // here added the margins to the size a second time, so every restore from
    // maximized grew the window by 12 px and moved it up-left (11 Dec 2026).
    wf::signal::connection_t<wf::view_tiled_signal> on_view_tiled =
        [=] (wf::view_tiled_signal *ev)
    {
        auto toplevel = wf::toplevel_cast(ev->view);
        if (!toplevel)
        {
            return;
        }

        auto deco = toplevel->toplevel()->get_data<wf::simple_decorator_t>();
        if ((deco != nullptr) == should_decorate_view(toplevel))
        {
            if (deco)
            {
                deco->resize_frame(wf::dimensions(toplevel->get_geometry()));
            }

            return;
        }

        update_view_decoration(ev->view);
    };

    // A once-program's menus and other windows without a frame (deco-once.hpp)
    wf::signal::connection_t<wf::view_mapped_signal> on_view_mapped = [=] (wf::view_mapped_signal *ev)
    {
        if (!wf::toplevel_cast(ev->view) && once_clients->find(ev->view->get_client()))
        {
            ev->view->store_data(std::make_unique<wf::decor::once_popup_t>(ev->view));
        }
    };

    wf::signal::connection_t<wf::view_unmapped_signal> on_view_unmapped = [=] (wf::view_unmapped_signal *ev)
    {
        ev->view->erase_data<wf::decor::once_popup_t>();
    };

  public:
    // A maximized window dragged by its title bar comes out of maximized once
    // the pointer has gone far enough, as with Super+drag. Wayfire's move
    // plugin did that only for its own Super+drag: a move the window asks for
    // (this frame's title bar, or an app's own, which is every Zirah app) kept
    // it maximized and it sprang back on release (23 Dec 2026, Files, Control
    // Panel and Firefox alike).
    wf::shared_data::ref_ptr_t<wf::move_drag::core_drag_t> drag;
    wf::signal::connection_t<wf::move_drag::snap_off_signal> on_snap_off =
        [=] (wf::move_drag::snap_off_signal*)
    {
        if (drag->view)
        {
            wf::move_drag::adjust_view_on_snap_off(drag->view);
        }
    };

    void init() override
    {
        drag->connect(&on_snap_off);
        wf::get_core().connect(&on_view_mapped);
        wf::get_core().connect(&on_view_unmapped);
        wf::get_core().connect(&on_decoration_state_changed);
        wf::get_core().tx_manager->connect(&on_new_tx);
        wf::get_core().connect(&on_view_tiled);
        wf::get_core().connect(&on_frame_asked);

        for (auto& view : wf::get_core().get_all_views())
        {
            update_view_decoration(view);
        }

        menu_label.set_callback([=] ()
        {
            for (auto& view : wf::get_core().get_all_views())
            {
                auto toplevel = wf::toplevel_cast(view);
                auto deco     = toplevel ? toplevel->toplevel()->get_data<wf::simple_decorator_t>() : nullptr;
                if (deco)
                {
                    deco->relabel_menu();
                }
            }
        });

        once_label.set_callback([=] ()
        {
            for (auto& view : wf::get_core().get_all_views())
            {
                auto toplevel = wf::toplevel_cast(view);
                auto deco     = toplevel ? toplevel->toplevel()->get_data<wf::simple_decorator_t>() : nullptr;
                if (deco)
                {
                    deco->relabel_once();
                }
            }
        });

        // A new theme can change the frame's size, so frames are rebuilt
        // with the window's content size kept. This runs inside the option's
        // change handlers, so nothing a frame owns may hold a handler on
        // this option (deco-theme.cpp, current_theme_name()).
        theme.set_callback([=] ()
        {
            for (auto& view : wf::get_core().get_all_views())
            {
                auto toplevel = wf::toplevel_cast(view);
                if (toplevel && toplevel->toplevel()->get_data<wf::simple_decorator_t>())
                {
                    remove_decoration(toplevel);
                    adjust_new_decorations(toplevel);
                    wf::get_core().tx_manager->schedule_object(toplevel->toplevel());
                }
            }
        });
    }

    void fini() override
    {
        on_snap_off.disconnect();
        for (auto view : wf::get_core().get_all_views())
        {
            view->erase_data<wf::decor::once_popup_t>();
            if (auto toplevel = wf::toplevel_cast(view))
            {
                remove_decoration(toplevel);
                wf::get_core().tx_manager->schedule_object(toplevel->toplevel());
            }
        }
    }

    /**
     * Uses view_matcher_t to match whether the given view needs to be
     * ignored for decoration
     *
     * @param view The view to match
     * @return Whether the given view should be decorated?
     */
    bool ignore_decoration_of_view(wayfire_view view)
    {
        return ignore_views.matches(view);
    }

    /** Zirah's own apps draw their title area but get the theme's frame. */
    static bool is_zirah_app(wayfire_toplevel_view view)
    {
        return view->get_app_id().rfind("org.zirah.", 0) == 0;
    }

    bool should_decorate_view(wayfire_toplevel_view view)
    {
        // A window opened just this once always gets its ring, whatever it draws itself
        return once_clients->find(wf::client_of(view)) ||
               ((view->should_be_decorated() || is_zirah_app(view)) && !ignore_decoration_of_view(view));
    }

    void adjust_new_decorations(wayfire_toplevel_view view)
    {
        auto toplevel = view->toplevel();

        toplevel->store_data(std::make_unique<wf::simple_decorator_t>(view));
        auto deco     = toplevel->get_data<wf::simple_decorator_t>();
        auto& pending = toplevel->pending();
        pending.margins = deco->get_margins(pending);

        if (!pending.fullscreen && !pending.tiled_edges)
        {
            pending.geometry = wf::expand_geometry_by_margins(pending.geometry, pending.margins);
            if (view->get_output())
            {
                pending.geometry = wf::clamp(pending.geometry, view->get_output()->workarea->get_workarea());
            }
        }

        // The window may end up the same size as before (a new theme with the
        // same frame size), in which case no geometry change will follow:
        // lay the frame out for the final size now.
        deco->resize_frame(wf::dimensions(pending.geometry));
    }

    void remove_decoration(wayfire_toplevel_view view)
    {
        view->toplevel()->erase_data<wf::simple_decorator_t>();
        auto& pending = view->toplevel()->pending();
        if (!pending.fullscreen && !pending.tiled_edges)
        {
            pending.geometry = wf::shrink_geometry_by_margins(pending.geometry, pending.margins);
        }

        pending.margins = {0, 0, 0, 0};
    }

    void update_view_decoration(wayfire_view view)
    {
        if (auto toplevel = wf::toplevel_cast(view))
        {
            // (Off first: a ringed window that now wants a title bar would
            // have its margins added to its size twice)
            remove_decoration(toplevel);
            if (should_decorate_view(toplevel))
            {
                adjust_new_decorations(toplevel);
            }

            wf::get_core().tx_manager->schedule_object(toplevel->toplevel());
        }
    }
};

DECLARE_WAYFIRE_PLUGIN(wayfire_decoration);
