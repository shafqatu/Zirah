#pragma once
// Zirah window frames: the look of each Zirah theme, from the design.
// Based on Wayfire's decoration plugin (MIT, see LICENSE.wayfire).
#include <string>
#include <utility>
#include <vector>
#include <wayfire/render-manager.hpp>
#include <wayfire/option-wrapper.hpp>
#include <wayfire/config/types.hpp>
#include "deco-button.hpp"

namespace wf
{
namespace decor
{
/** A fill: one colour, or a gradient through several stops. */
struct paint_t
{
    enum kind_t { SOLID, VERTICAL, DIAGONAL, RADIAL };
    kind_t kind = SOLID;
    std::vector<std::pair<double, wf::color_t>> stops;
};

/** Everything that differs between the themes' window frames. */
struct style_t
{
    std::string name;
    bool night = false;                // the dark version ("Gel Night")
    int title_height = 36;
    int outline      = 1;              // visible window outline
    wf::color_t outline_color{0, 0, 0, 0.2};
    int shadow = 0;                    // hard shadow offset to the right and bottom
    wf::color_t shadow_color{0, 0, 0, 0.3};
    paint_t bar, bar_inactive;
    wf::color_t bar_line{0, 0, 0, 0};  // line under the title bar
    bool stripes = false;              // Platinum-style pinstripes beside the title
    bool stripes_inactive = false;
    wf::color_t stripe_bg{1, 1, 1, 1}, stripe_line{0, 0, 0, 1};
    std::string font = "Inter";
    int font_px = 13;
    wf::color_t title{0, 0, 0, 1}, title_inactive{0.4, 0.4, 0.4, 1};

    enum shape_t { CIRCLE, ROUNDED, SQUARE };
    shape_t button_shape = CIRCLE;
    int button_size = 18, button_gap = 10, button_left = 12;
    double button_radius = 0;
    paint_t button_fill, button_fill_inactive;
    bool button_border = false;
    wf::color_t button_border_color{0, 0, 0, 1};
    bool button_bevel = false;         // Motif-style raised edges
    wf::color_t bevel_light{1, 1, 1, 1}, bevel_dark{0, 0, 0, 1};
    bool button_gloss = false;         // a bright top highlight, for Gel
    wf::color_t glyph{0, 0, 0, 1}, glyph_inactive{0, 0, 0, 0.6};
    // A maximized window's title bar shares the top bar's row (the shell's
    // zirah-decoration/join): drawn in the top bar's own colours (Theme.qml
    // barSolid, barGrad, barBorder, barText), as solid, since other apps'
    // windows aren't blurred
    paint_t join_bar;
    wf::color_t join_line{0, 0, 0, 0}, join_title{0, 0, 0, 1};
};

/** The style for a Zirah theme name; unknown names get Frosted. */
style_t style_for_theme(const std::string& name);

/**
 * What the shell says about the top bar for maximized windows
 * (zirah-decoration/join, "start end height" in logical pixels, "" for
 * none): how wide its two ends are, from where reading starts and from the
 * other end, and how high it is. A maximized window under the bar reaches
 * the top of the screen, and its title bar fills the row between the ends.
 */
struct join_spec_t
{
    int start = 0, end = 0, height = 0;
    bool on() const { return height > 0; }
    bool operator ==(const join_spec_t& o) const { return start == o.start && end == o.end && height == o.height; }
};
join_spec_t current_join();

/** Invisible margin around floating windows that takes resize drags (px). */
static constexpr int RESIZE_MARGIN = 6;

class decoration_theme_t
{
  public:
    /**
     * @frame_only: for Zirah apps that draw their own title area: no title
     * bar or buttons, just the theme's outline (square themes), shadow and
     * resize margin.
     */
    explicit decoration_theme_t(bool frame_only = false);
    bool is_frame_only() const { return frame_only; }

    const style_t& style() const { return s; }
    int get_title_height() const { return (join.height > 0) && !frame_only ? join.height : s.title_height; }

    /**
     * The title bar shares the top bar's row: as high as the bar, its pieces
     * between the bar's ends, @left and @right on the screen (0, 0, 0: its own row).
     */
    void set_join(int height, int left, int right) { join = {left, right, height}; }
    bool joined() const { return join.height > 0; }
    int join_left() const { return join.height > 0 ? join.start : 0; }
    int join_right() const { return join.height > 0 ? join.end : 0; }
    int get_outline() const { return s.outline; }
    int get_shadow() const { return s.shadow; }

    /** Which buttons the window gets. */
    void set_buttons(button_type_t flags);
    button_type_t button_flags;
    int button_count() const;
    /** Width taken by the buttons, from the bar's left edge, plus breathing room. */
    int buttons_extent() const;

    /**
     * Paint the outline and the hard shadow of a window whose visible frame
     * (outline included) is @visible, in output coordinates.
     */
    void render_frame(const wf::render_target_t& fb, wf::geometry_t visible,
        const wf::geometry_t& scissor, bool active, bool with_shadow) const;

    /**
     * Paint the whole title bar (fill, stripes, title) at the given pixel size.
     * @end_room: what the title and stripes leave free at the end away from the
     * buttons, for the "Just this once" chip (0: the same as at the buttons' end).
     */
    cairo_surface_t *render_titlebar(const std::string& title, int width, int height,
        double scale, bool active, int end_room = 0) const;

    struct button_state_t
    {
        double size;            // pixels
        double hover_progress;  // [-1, 1]; negative while pressed
        bool active;
    };

    cairo_surface_t *get_button_surface(button_type_t button, const button_state_t& state) const;

  private:
    // No option_wrapper_t here: see current_theme_name() in deco-theme.cpp
    style_t s;
    bool frame_only = false;
    join_spec_t join;   // here: start = left, end = right
};
}
}
