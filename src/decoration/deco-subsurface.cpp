#include "wayfire/geometry.hpp"
#include "wayfire/scene-input.hpp"
#include "wayfire/scene-operations.hpp"
#include "wayfire/scene-render.hpp"
#include "wayfire/scene.hpp"
#include "wayfire/signal-provider.hpp"
#include "wayfire/toplevel.hpp"
#include <algorithm>
#include <memory>
#define GLM_FORCE_RADIANS
#include <glm/gtc/matrix_transform.hpp>

#include <linux/input-event-codes.h>

#include <wayfire/nonstd/wlroots-full.hpp>
#include <wayfire/output.hpp>
#include <wayfire/workarea.hpp>
#include <wayfire/opengl.hpp>
#include <wayfire/core.hpp>
#include <wayfire/view-transform.hpp>
#include <wayfire/signal-definitions.hpp>
#include <wayfire/toplevel-view.hpp>
#include "deco-subsurface.hpp"
#include "deco-layout.hpp"
#include "deco-theme.hpp"
#include "deco-once.hpp"
#include <wayfire/window-manager.hpp>

#include <wayfire/plugins/common/cairo-util.hpp>
#include <wayfire/unstable/wlr-surface-node.hpp>

#include <cairo.h>

class simple_decoration_node_t : public wf::scene::node_t, public wf::pointer_interaction_t,
    public wf::touch_interaction_t
{
    std::weak_ptr<wf::toplevel_view_interface_t> _view;
    wf::signal::connection_t<wf::view_title_changed_signal> title_set =
        [=] (wf::view_title_changed_signal *ev)
    {
        if (auto view = _view.lock())
        {
            view->damage();
        }
    };

    void update_title(int width, int height, double scale, bool active)
    {
        if (auto view = _view.lock())
        {
            int target_width  = width * scale;
            int target_height = height * scale;
            const wf::geometry_t join{theme.join_left(), theme.join_right(), theme.joined() ? 1 : 0, 0};
            if ((title_texture.tex.width != target_width) || (title_texture.tex.height != target_height) ||
                (title_texture.current_text != view->get_title()) || (title_texture.active != active) ||
                (title_texture.end_room != end_room) || (title_texture.join != join))
            {
                auto surface = theme.render_titlebar(view->get_title(), target_width, target_height,
                    scale, active, end_room);
                cairo_surface_upload_to_texture(surface, title_texture.tex);
                cairo_surface_destroy(surface);
                title_texture.current_text = view->get_title();
                title_texture.active = active;
                title_texture.end_room = end_room;
                title_texture.join = join;
            }
        }
    }

    struct
    {
        wf::simple_texture_t tex;
        std::string current_text = "";
        bool active = true;
        int end_room = 0;
        wf::geometry_t join{0, 0, 0, 0};   // the top bar's ends, while the row is shared
    } title_texture;

    // A once-window ("Open it just this once", deco-once.hpp): the ring in the
    // resize margin, and the chip, which is a node of its own. Nobody else's
    // window has either.
    struct
    {
        bool is = false;
        wf::decor::once_look_t look;
        wf::decor::once_ring_t ring;
        std::shared_ptr<wf::decor::once_chip_node_t> chip;
        std::shared_ptr<wf::decor::once_edge_node_t> edge;      // in full screen, the ring over its edge
    } once;
    int end_room = 0;       // what the title leaves free for the chip
    // Where the frame is drawn: cached_region, and for the ring the corners
    // behind a window that rounds its own
    wf::region_t drawn_region;
    // From the chip to the title bar's end, and the title bar of Zirah's own
    // apps (src/ui/TitleBar.qml)
    static constexpr int CHIP_INSET = 10, OWN_TITLE_HEIGHT = 40;

  public:
    wf::decor::decoration_theme_t theme;
    wf::decor::decoration_layout_t layout;
    wf::region_t cached_region;

    wf::dimensions_t size;

    /** Left and top margins of the decoration: where the client surface starts */
    int current_left = 0;
    int current_top  = 0;
    /** Invisible resize margin in use (none for tiled windows) */
    int current_pad  = 0;
    /**
     * Where the window begins on its own surface: other apps that draw their own
     * title bar (GTK's) paint their shadow on it too, left of and above the window.
     */
    wf::point_t shadow{0, 0};

    simple_decoration_node_t(wayfire_toplevel_view view) :
        node_t(false),
        // A window that draws its own title (a Zirah app) only gets the frame.
        theme{!view->should_be_decorated()},
        layout{theme, [=] (wlr_box box) { wf::scene::damage_node(shared_from_this(), box + get_offset()); }}
    {
        this->_view = view->weak_from_this();
        view->connect(&title_set);
        if (view->parent)
        {
            theme.set_buttons(wf::decor::button_type_t(wf::decor::BUTTON_TOGGLE_MAXIMIZE |
                wf::decor::BUTTON_CLOSE));
        } else
        {
            theme.set_buttons(wf::decor::button_type_t(wf::decor::BUTTON_MINIMIZE |
                wf::decor::BUTTON_TOGGLE_MAXIMIZE | wf::decor::BUTTON_CLOSE));
        }

        // make sure to hide frame if the view is fullscreen
        update_decoration_size();
    }

    void set_once(std::shared_ptr<wf::decor::once_chip_node_t> chip,
        std::shared_ptr<wf::decor::once_edge_node_t> edge, const wf::decor::once_look_t& look)
    {
        once.edge = edge;
        once.is   = true;
        once.look = look;
        once.chip = chip;
        place_chip();
        update_drawn_region();
    }

    bool is_once() const
    {
        return once.is;
    }

    /** The chip goes at the end of the title bar, whoever draws that. */
    void place_chip()
    {
        auto view = _view.lock();
        if (!once.chip || !view)
        {
            return;
        }

        // From the window's contents: its title bar is above them, or their
        // own top. Another app's own title bar has its buttons there, so it
        // gets no chip: the ring stays round it instead (has_own_title()).
        const int width = size.width - 2 * current_left;
        wf::geometry_t bar{0, 0, 0, 0};
        if (!view->toplevel()->current().fullscreen && (width > 0))
        {
            if (theme.get_title_height() > 0)
            {
                bar = {0, -theme.get_title_height(), width, theme.get_title_height()};
            } else if (!has_own_title())
            {
                bar = {0, 0, width, OWN_TITLE_HEIGHT};
            }
        }

        once.chip->place(bar, CHIP_INSET);
        once.edge->place(view->toplevel()->current().fullscreen ?
            wf::construct_box({0, 0}, wf::dimensions(view->get_geometry())) : wf::geometry_t{0, 0, 0, 0});
        const int chip_width = once.chip->get_box().width;
        end_room = chip_width > 0 ? CHIP_INSET + chip_width + 10 : 0;
    }

    /** The app draws a title bar that isn't Zirah's. */
    bool has_own_title()
    {
        auto view = _view.lock();
        return theme.is_frame_only() && !(view && (view->get_app_id().rfind("org.zirah.", 0) == 0));
    }

    /** Radius of the corners that the window rounds itself; 0 when the frame's title bar is on top. */
    int own_corners()
    {
        if (!theme.is_frame_only() || (theme.get_outline() > 0))
        {
            return 0;
        }

        // Zirah's apps (Theme.qml, appRadius); others are rounder at most,
        // and what's behind the window then doesn't show
        return has_own_title() ? 14 : (theme.style().name == "Frosted") ? 6 : 8;
    }

    void update_drawn_region()
    {
        drawn_region = cached_region;
        const int pad = current_pad, notch = own_corners();
        if (once.is && (pad > 0) && (notch > 0) && !cached_region.empty())
        {
            for (int x : {pad, size.width - pad - notch})
            {
                for (int y : {pad, size.height - pad - notch})
                {
                    drawn_region |= wf::geometry_t{x, y, notch, notch};
                }
            }
        }
    }

    wf::point_t get_offset()
    {
        return {shadow.x - current_left, shadow.y - current_top};
    }

    void render_title(const wf::render_target_t& fb,
        wf::geometry_t geometry, bool active)
    {
        update_title(geometry.width, geometry.height, fb.scale, active);
        OpenGL::render_texture(title_texture.tex.tex, fb, geometry,
            glm::vec4(1.0f), OpenGL::TEXTURE_TRANSFORM_INVERT_Y);
    }

    void set_active(bool active)
    {
        layout.set_active(active);
    }

    void render_scissor_box(const wf::render_target_t& fb, wf::point_t origin,
        const wlr_box& scissor)
    {
        bool activated = false;
        if (auto view = _view.lock())
        {
            activated = view->activated;
        }

        // The visible frame sits inside the invisible resize margin.
        const int pad = current_pad;
        wf::geometry_t visible{origin.x + pad, origin.y + pad, size.width - 2 * pad, size.height - 2 * pad};
        if (once.is && (pad > 0))
        {
            // The ring has the margin to itself: no hard shadow there
            OpenGL::render_begin(fb);
            fb.logic_scissor(scissor);
            once.ring.render(fb, once.look, wf::construct_box(origin, size), theme.get_outline(), own_corners());
            OpenGL::render_end();
        }

        theme.render_frame(fb, visible, scissor, activated, (pad > 0) && !once.is);

        // Title bar first, then the buttons on top of it
        auto renderables = layout.get_renderable_areas();
        for (auto item : renderables)
        {
            if (item->get_type() == wf::decor::DECORATION_AREA_TITLE)
            {
                OpenGL::render_begin(fb);
                fb.logic_scissor(scissor);
                render_title(fb, item->get_geometry() + origin, activated);
                OpenGL::render_end();
            }
        }

        for (auto item : renderables)
        {
            if (item->get_type() == wf::decor::DECORATION_AREA_BUTTON)
            {
                item->as_button().render(fb, item->get_geometry() + origin, scissor);
            }
        }
    }

    std::optional<wf::scene::input_node_t> find_node_at(const wf::pointf_t& at) override
    {
        if (auto view = _view.lock())
        {
            wf::pointf_t local = at - wf::pointf_t{get_offset()};
            if (cached_region.contains_pointf(local) && view->is_mapped())
            {
                return wf::scene::input_node_t{
                    .node = this,
                    .local_coords = local,
                };
            }
        }

        return {};
    }

    pointer_interaction_t& pointer_interaction() override
    {
        return *this;
    }

    touch_interaction_t& touch_interaction() override
    {
        return *this;
    }

    class decoration_render_instance_t : public wf::scene::render_instance_t
    {
        std::shared_ptr<simple_decoration_node_t> self;
        wf::scene::damage_callback push_damage;

        wf::signal::connection_t<wf::scene::node_damage_signal> on_surface_damage =
            [=] (wf::scene::node_damage_signal *data)
        {
            push_damage(data->region);
        };

      public:
        decoration_render_instance_t(simple_decoration_node_t *self, wf::scene::damage_callback push_damage)
        {
            this->self = std::dynamic_pointer_cast<simple_decoration_node_t>(self->shared_from_this());
            this->push_damage = push_damage;
            self->connect(&on_surface_damage);
        }

        void schedule_instructions(std::vector<wf::scene::render_instruction_t>& instructions,
            const wf::render_target_t& target, wf::region_t& damage) override
        {
            auto our_region = self->drawn_region + self->get_offset();
            wf::region_t our_damage = damage & our_region;
            if (!our_damage.empty())
            {
                instructions.push_back(wf::scene::render_instruction_t{
                    .instance = this,
                    .target   = target,
                    .damage   = std::move(our_damage),
                });
            }
        }

        void render(const wf::render_target_t& target,
            const wf::region_t& region) override
        {
            for (const auto& box : region)
            {
                self->render_scissor_box(target, self->get_offset(), wlr_box_from_pixman_box(box));
            }
        }
    };

    void gen_render_instances(std::vector<wf::scene::render_instance_uptr>& instances,
        wf::scene::damage_callback push_damage, wf::output_t *output = nullptr) override
    {
        instances.push_back(std::make_unique<decoration_render_instance_t>(this, push_damage));
    }

    wf::geometry_t get_bounding_box() override
    {
        return wf::construct_box(get_offset(), size);
    }

    /* wf::compositor_surface_t implementation */
    void handle_pointer_enter(wf::pointf_t point) override
    {
        point -= wf::pointf_t{get_offset()};
        layout.handle_motion(point.x, point.y);
    }

    void handle_pointer_leave() override
    {
        layout.handle_focus_lost();
    }

    void handle_pointer_motion(wf::pointf_t to, uint32_t) override
    {
        to -= wf::pointf_t{get_offset()};
        handle_action(layout.handle_motion(to.x, to.y));
    }

    void handle_pointer_button(const wlr_pointer_button_event& ev) override
    {
        if (ev.button != BTN_LEFT)
        {
            return;
        }

        handle_action(layout.handle_press_event(ev.state == WL_POINTER_BUTTON_STATE_PRESSED));
    }

    void handle_action(wf::decor::decoration_layout_t::action_response_t action)
    {
        if (auto view = _view.lock())
        {
            switch (action.action)
            {
              case wf::decor::DECORATION_ACTION_MOVE:
                return wf::get_core().default_wm->move_request(view);

              case wf::decor::DECORATION_ACTION_RESIZE:
                return wf::get_core().default_wm->resize_request(view, action.edges);

              case wf::decor::DECORATION_ACTION_CLOSE:
                return view->close();

              case wf::decor::DECORATION_ACTION_TOGGLE_MAXIMIZE:
                if (view->pending_tiled_edges())
                {
                    return wf::get_core().default_wm->tile_request(view, 0);
                } else
                {
                    return wf::get_core().default_wm->tile_request(view, wf::TILED_EDGES_ALL);
                }

                break;

              case wf::decor::DECORATION_ACTION_MINIMIZE:
                return wf::get_core().default_wm->minimize_request(view, true);
                break;

              default:
                break;
            }
        }
    }

    void handle_touch_down(uint32_t time_ms, int finger_id, wf::pointf_t position) override
    {
        handle_touch_motion(time_ms, finger_id, position);
        handle_action(layout.handle_press_event());
    }

    void handle_touch_up(uint32_t time_ms, int finger_id, wf::pointf_t lift_off_position) override
    {
        handle_action(layout.handle_press_event(false));
        layout.handle_focus_lost();
    }

    void handle_touch_motion(uint32_t time_ms, int finger_id, wf::pointf_t position) override
    {
        position -= wf::pointf_t{get_offset()};
        layout.handle_motion(position.x, position.y);
    }

    void resize(wf::dimensions_t dims)
    {
        if (auto view = _view.lock())
        {
            view->damage();
            size = dims;
            read_margins();
            layout.resize(size.width, size.height, current_pad);
            if (!view->toplevel()->current().fullscreen)
            {
                this->cached_region = layout.calculate_region();
            }

            place_chip();
            update_drawn_region();
            view->damage();
        }
    }

    /** Follow the margins the window currently has (they change when it is tiled). */
    void read_margins()
    {
        auto view = _view.lock();
        if (!view)
        {
            return;
        }

        const auto& m = view->toplevel()->current().margins;
        current_left = m.left;
        current_top  = m.top;
        current_pad  = std::max(0, m.left - theme.get_outline());

        wlr_surface *surface = view->get_wlr_surface();
        wlr_xdg_surface *xdg = surface ? wlr_xdg_surface_try_from_wlr_surface(surface) : nullptr;
        wlr_box box{0, 0, 0, 0};
        if (xdg)
        {
            wlr_xdg_surface_get_geometry(xdg, &box);
        }

        shadow = {box.x, box.y};
    }

    void update_decoration_size()
    {
        bool fullscreen = _view.lock()->toplevel()->current().fullscreen;
        read_margins();
        if (fullscreen)
        {
            current_left = current_top = current_pad = 0;
            this->cached_region.clear();
        } else
        {
            this->cached_region = layout.calculate_region();
        }

        place_chip();
        update_drawn_region();
    }
};

wl_client *wf::client_of(wayfire_toplevel_view view)
{
    if (auto client = view->get_client())
    {
        return client;
    }

    // Being mapped: the view doesn't say yet, but its contents are in place
    for (auto& child : view->get_surface_root_node()->get_children())
    {
        auto contents = dynamic_cast<wf::scene::wlr_surface_node_t*>(child.get());
        if (contents && contents->get_surface())
        {
            return wl_resource_get_client(contents->get_surface()->resource);
        }
    }

    return nullptr;
}

wf::simple_decorator_t::simple_decorator_t(wayfire_toplevel_view view)
{
    this->view = view;
    deco = std::make_shared<simple_decoration_node_t>(view);
    look_for_once();
    deco->resize(wf::dimensions(view->get_pending_geometry()));
    wf::scene::add_back(view->get_surface_root_node(), deco);

    view->connect(&on_view_activated);
    view->connect(&on_view_geometry_changed);
    view->connect(&on_view_fullscreen);
    view->connect(&on_view_mapped);

    on_view_activated = [this] (auto)
    {
        deco->set_active(this->view->activated);
        wf::scene::damage_node(deco, deco->get_bounding_box());
    };

    on_view_geometry_changed = [this] (auto)
    {
        deco->resize(wf::dimensions(this->view->get_geometry()));
    };

    on_view_fullscreen = [this] (auto)
    {
        deco->update_decoration_size();
        if (!this->view->toplevel()->current().fullscreen)
        {
            deco->resize(wf::dimensions(this->view->get_geometry()));
        }
    };

    // The frame is made while the mapping transaction is still pending, so it reads the
    // unmapped window's margins (none). A window that arrives already at its final size
    // (LibreOffice asks to be maximized before it appears) gets no geometry change after
    // mapping to correct that: its title bar sat under the window, a see-through strip
    // until the window was resized. Lay the frame out again once the margins apply.
    on_view_mapped = [this] (auto)
    {
        deco->update_decoration_size();
        if (!this->view->toplevel()->current().fullscreen)
        {
            deco->resize(wf::dimensions(this->view->get_geometry()));
        }

        // The contents were put in front when they came
        if (chip)
        {
            wf::scene::raise_to_front(edge);
            wf::scene::raise_to_front(chip);
        }
    };
}

wf::simple_decorator_t::~simple_decorator_t()
{
    wf::scene::remove_child(deco);
    if (chip)
    {
        wf::scene::remove_child(edge);
        wf::scene::remove_child(chip);
    }
}

void wf::simple_decorator_t::look_for_once()
{
    if (chip)
    {
        return;
    }

    if (const auto id = once_clients->find(client_of(view)))
    {
        const auto look = wf::decor::once_look_for(deco->theme.style());
        chip = std::make_shared<wf::decor::once_chip_node_t>(view, look, *id);
        edge = std::make_shared<wf::decor::once_edge_node_t>(look);
        deco->set_once(chip, edge, look);
        wf::scene::add_front(view->get_surface_root_node(), edge);
        wf::scene::add_front(view->get_surface_root_node(), chip);
    }
}

void wf::simple_decorator_t::relabel_once()
{
    if (chip)
    {
        chip->set_label(wf::decor::once_label());
        deco->place_chip();
        view->damage();
    }
}

void wf::simple_decorator_t::resize_frame(wf::dimensions_t size)
{
    deco->resize(size);
}

// A maximized window under the top bar shares the bar's row (the shell's
// zirah-decoration/join, Control Panel › Appearance › Top bar): Zirah's own
// apps (which draw their title bar in it themselves, src/ui/TitleBar.qml) and
// the windows Zirah frames. Not a window opened just this once (its chip is
// in its title bar), nor one on a screen without the bar (nothing reserved
// at its top).
bool wf::simple_decorator_t::joins(const wf::toplevel_state_t& state) const
{
    if (state.fullscreen || (state.tiled_edges != wf::TILED_EDGES_ALL) || deco->is_once() || deco->has_own_title())
    {
        return false;
    }

    auto output = view->get_output();
    if (!output || !wf::decor::current_join().on())
    {
        return false;
    }

    return output->workarea->get_workarea().y > output->get_relative_geometry().y;
}

void wf::simple_decorator_t::reach_top(wf::toplevel_state_t& state) const
{
    auto output = view->get_output();
    if (!output || !joins(state))
    {
        return;
    }

    // Maximized as the window manager does it, to the workarea: up to the
    // screen's top instead, under the bar. (Only from there: a window that
    // reaches the top already is left as it is.)
    const auto wa  = output->workarea->get_workarea();
    const auto og  = output->get_relative_geometry();
    const int top  = wa.y - og.y;
    auto& g = state.geometry;
    if ((top > 0) && (g.height == wa.height) && (og.height > 0) && (((g.y - wa.y) % og.height) == 0))
    {
        g.y -= top;
        g.height += top;
    }
}

void wf::simple_decorator_t::join_changed()
{
    auto& pending = view->toplevel()->pending();
    const bool now = joins(pending);
    const auto spec = wf::decor::current_join();
    const int height = now ? spec.height : 0;
    if (height != joined_height)
    {
        // In or out of the bar's row, or a bar of another height: made
        // maximized again, so the window manager places it and reach_top()
        // moves it up (decoration.cpp, on_new_tx)
        if (pending.tiled_edges == wf::TILED_EDGES_ALL)
        {
            pending.margins = get_margins(pending);
            wf::get_core().default_wm->tile_request(view, wf::TILED_EDGES_ALL);
        }

        return;
    }

    // Only the bar's ends moved: the title bar's pieces follow
    if (now)
    {
        get_margins(pending);
        deco->resize(wf::dimensions(view->get_geometry()));
    }
}

wf::decoration_margins_t wf::simple_decorator_t::get_margins(const wf::toplevel_state_t& state)
{
    if (state.fullscreen)
    {
        return {0, 0, 0, 0};
    }

    // In the top bar's row: as high as the bar, between its ends
    const bool joined = joins(state);
    const auto spec = wf::decor::current_join();
    joined_height = joined ? spec.height : 0;
    if (!deco->theme.is_frame_only())
    {
        const bool rtl = wf::decor::desktop_right_to_left();
        deco->theme.set_join(joined_height, rtl ? spec.end : spec.start, rtl ? spec.start : spec.end);
    }

    // Floating windows get an invisible margin around the frame that takes
    // resize drags (and holds the hard shadow of the classic themes). Tiled
    // and maximized windows sit flush against the screen edges and each other.
    // (A once-window with another app's own title bar has no chip, so it keeps
    // its ring then: it's never without a mark.)
    const bool ring = deco->is_once() && deco->has_own_title();
    const int pad   = (state.tiled_edges && !ring) ? 0 : wf::decor::RESIZE_MARGIN;
    const int side = pad + deco->theme.get_outline();
    return wf::decoration_margins_t{
        .left   = side,
        .right  = side,
        .bottom = side,
        .top    = side + deco->theme.get_title_height(),
    };
}
