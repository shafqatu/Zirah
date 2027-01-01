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
    double gloss_alpha = 0.65;         // how bright it is (Glass at night: dim, so light signs read)
    wf::color_t glyph{0, 0, 0, 1}, glyph_inactive{0, 0, 0, 0.6};
};

/** The style for a Zirah theme name; unknown names get Frosted. */
style_t style_for_theme(const std::string& name);

/** Invisible margin around floating windows that takes resize drags (px). */
static constexpr int RESIZE_MARGIN = 6;

/**
 * Every window's one row (0.9.7, "menus in a slim window row"; 32 since 0.9.8):
 * its buttons, its menus as words and its title, in every look. Zirah's own
 * apps draw theirs as high (src/ui/TitleBar.qml).
 */
static constexpr int SLIM_ROW = 32;

/**
 * The word after the buttons in a frame Zirah draws (Firefox, box apps,
 * Windows programs): it opens the shell's Window card, as a right click on
 * the row does (zirah-decoration/menu_label, which the shell sets in the
 * person's language).
 */
std::string menu_label();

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
    int get_title_height() const { return s.title_height; }
    int get_outline() const { return s.outline; }
    int get_shadow() const { return s.shadow; }

    /** Which buttons the window gets. */
    void set_buttons(button_type_t flags);
    button_type_t button_flags;
    int button_count() const;
    /** Width taken by the buttons, from the bar's left edge, plus breathing room. */
    int buttons_extent() const;
    /** The Window word after the buttons (a top-level window's frame): on or off. */
    void set_menu_word(bool on) { menu_word = on && !frame_only; }
    bool has_menu_word() const { return menu_word; }
    /** Its width with its padding (0 without it), and where it starts from the buttons' end. */
    int menu_word_width() const;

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
    bool menu_word  = false;
};
}
}
