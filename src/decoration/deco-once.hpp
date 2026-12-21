#pragma once
// A once-window ("Open it just this once", src/once/CONTRACT.md; the canvas
// board OnceOpen): the dashed ring around it and the "Just this once" chip at
// the end of its title bar, in each of the six looks. The compositor draws
// both, so nothing inside the locker can leave them out or draw over them.
// (18 Dec 2026)
#include "deco-theme.hpp"
#include "once.hpp"

#include <wayfire/opengl.hpp>
#include <wayfire/plugins/common/simple-texture.hpp>
#include <wayfire/region.hpp>
#include <wayfire/scene-input.hpp>
#include <wayfire/scene.hpp>
#include <wayfire/toplevel-view.hpp>
#include <wayfire/util.hpp>

#include <cairo.h>
#include <string>

namespace wf
{
namespace decor
{
/** The colours and shapes of a once-window in one look. */
struct once_look_t
{
    wf::color_t ring;               // the dashes, the chip's edge
    wf::color_t under;              // the solid band they lie on, so they show on any wallpaper
    wf::color_t chip, ink;          // the chip and its words: solid, whatever colour the title bar is
    wf::color_t chip_hover, ink_hover, chip_press, ink_press;
    double ring_radius = 0;         // 0: square corners
    double chip_radius = 0;
    std::string font;
};

once_look_t once_look_for(const style_t& s);

// ---- painting (Cairo only) ----

/** Width of the dashes, and of the solid band inside them: together RESIZE_MARGIN. */
static constexpr double ONCE_DASH = 3;

/**
 * Paint the ring of a window into @cr, whose origin is the ring's outer corner.
 * @width, @height: the ring's outer size (the window and RESIZE_MARGIN all round).
 * @outline: the window's own outline, see-through in some looks: the band goes on under it.
 * @notch: radius of the window's own corners, behind which the band goes on too.
 */
void paint_once_ring(cairo_t *cr, const once_look_t& look, double width, double height,
    double outline, double notch);

static constexpr int ONCE_CHIP_HEIGHT = 24;

/** The chip's width with these words, or with the hourglass alone (no words). */
int once_chip_width(const once_look_t& look, const std::string& label);

enum class chip_state_t { REST, HOVER, PRESSED };
void paint_once_chip(cairo_t *cr, const once_look_t& look, const std::string& label,
    double width, double height, chip_state_t state);

// ---- on the screen ----

/**
 * The ring, as four strips (a texture as large as the window would be mostly
 * empty), painted again only when the window's size or the scale changes.
 */
class once_ring_t
{
  public:
    /**
     * @param outer the ring's outer edge, in the target's coordinates.
     * Called between render_begin() and render_end().
     */
    void render(const wf::render_target_t& fb, const once_look_t& look, wf::geometry_t outer,
        int outline, int notch);

  private:
    struct strip_t
    {
        wf::geometry_t box{0, 0, 0, 0};     // from the ring's outer corner
        wf::simple_texture_t tex;
    } strips[4];

    wf::dimensions_t size{0, 0};
    double scale = 0;
    void paint(const once_look_t& look, int outline, int notch);
};

/**
 * The ring drawn over the edge of what's inside it, where there's no room around: a window in
 * full screen, and a menu or other small window without a frame that is large enough to pass for
 * the desktop. A node of its own in front of the contents, which lets every click through.
 */
class once_edge_node_t : public wf::scene::node_t
{
  public:
    explicit once_edge_node_t(const once_look_t& look);

    /** Where the edge goes, in the window's surface coordinates. An empty box: none. */
    void place(wf::geometry_t where);

    std::string stringify() const override;
    std::optional<wf::scene::input_node_t> find_node_at(const wf::pointf_t& at) override;
    void gen_render_instances(std::vector<wf::scene::render_instance_uptr>& instances,
        wf::scene::damage_callback push_damage, wf::output_t *output) override;
    wf::geometry_t get_bounding_box() override { return box; }
    void render(const wf::render_target_t& fb, const wf::region_t& region);
    /** The strip round the edge: the only part that's painted. */
    wf::region_t edge() const;

  private:
    once_look_t look;
    once_ring_t ring;
    wf::geometry_t box{0, 0, 0, 0};
};

/**
 * The edge of a once-program's window without a frame (a menu, a tooltip), kept on the view.
 * It shows once the window covers a third of its screen; a menu's own size is left alone.
 */
class once_popup_t : public wf::custom_data_t
{
  public:
    explicit once_popup_t(wayfire_view view);
    ~once_popup_t();
    void follow();

  private:
    std::weak_ptr<wf::view_interface_t> _view;
    std::shared_ptr<once_edge_node_t> edge;
    wf::wl_timer<true> sizes;       // (a popup says nothing when it's made larger)
};

/** The words on the chip: zirah-decoration/once_label, which the shell sets. */
std::string once_label();

/**
 * The chip: a node of its own in front of the window's contents, because
 * Zirah's own apps draw their title bars themselves. It takes clicks and
 * taps on itself only.
 */
class once_chip_node_t : public wf::scene::node_t, public wf::pointer_interaction_t,
    public wf::touch_interaction_t
{
  public:
    once_chip_node_t(wayfire_toplevel_view view, const once_look_t& look, const std::string& once);

    /**
     * Lay it out at the end of a title bar @bar (in the window's surface
     * coordinates), @inset from its end. An empty bar: no chip.
     */
    void place(wf::geometry_t bar, int inset);
    /** The words changed: the caller places it again. */
    void set_label(const std::string& label);
    const wf::geometry_t& get_box() const { return box; }

    std::string stringify() const override;
    std::optional<wf::scene::input_node_t> find_node_at(const wf::pointf_t& at) override;
    wf::pointer_interaction_t& pointer_interaction() override { return *this; }
    wf::touch_interaction_t& touch_interaction() override { return *this; }
    void gen_render_instances(std::vector<wf::scene::render_instance_uptr>& instances,
        wf::scene::damage_callback push_damage, wf::output_t *output) override;
    wf::geometry_t get_bounding_box() override { return box; }
    void render(const wf::render_target_t& fb, const wf::region_t& region);

    void handle_pointer_enter(wf::pointf_t at) override;
    void handle_pointer_leave() override;
    void handle_pointer_motion(wf::pointf_t at, uint32_t time_ms) override;
    void handle_pointer_button(const wlr_pointer_button_event& ev) override;
    void handle_touch_down(uint32_t time_ms, int finger_id, wf::pointf_t at) override;
    void handle_touch_up(uint32_t time_ms, int finger_id, wf::pointf_t at) override;
    void handle_touch_motion(uint32_t time_ms, int finger_id, wf::pointf_t at) override;

  private:
    std::weak_ptr<wf::toplevel_view_interface_t> _view;
    const once_look_t look;
    const std::string once;
    std::string label;
    bool words = false;                 // room for the words, or the hourglass alone
    wf::geometry_t box{0, 0, 0, 0};

    bool inside = false, pressed = false;
    chip_state_t state() const;
    void set_state(bool is_inside, bool is_pressed);
    void clicked();

    struct
    {
        wf::simple_texture_t tex;
        double scale = 0;
        bool stale   = true;
    } painted;
};
}
}
