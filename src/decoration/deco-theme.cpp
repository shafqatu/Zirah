#include "deco-theme.hpp"
#include "deco-layout.hpp"
#include <wayfire/core.hpp>
#include <wayfire/opengl.hpp>
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace wf
{
namespace decor
{
namespace
{
wf::color_t hex(uint32_t rgb, double a = 1.0)
{
    return {((rgb >> 16) & 0xFF) / 255.0, ((rgb >> 8) & 0xFF) / 255.0, (rgb & 0xFF) / 255.0, a};
}

paint_t solid(wf::color_t c)
{
    return {paint_t::SOLID, {{0.0, c}}};
}

paint_t vertical(std::vector<std::pair<double, wf::color_t>> stops)
{
    return {paint_t::VERTICAL, std::move(stops)};
}

void set_paint(cairo_t *cr, const paint_t& p, double x, double y, double w, double h)
{
    if ((p.kind == paint_t::SOLID) || (p.stops.size() < 2))
    {
        const auto& c = p.stops.empty() ? wf::color_t{0, 0, 0, 0} : p.stops.front().second;
        cairo_set_source_rgba(cr, c.r, c.g, c.b, c.a);
        return;
    }

    cairo_pattern_t *pat = nullptr;
    switch (p.kind)
    {
      case paint_t::VERTICAL:
        pat = cairo_pattern_create_linear(x, y, x, y + h);
        break;

      case paint_t::DIAGONAL:
        pat = cairo_pattern_create_linear(x, y, x + w, y + h);
        break;

      default: // RADIAL: light from the top centre, like a gel button
        pat = cairo_pattern_create_radial(x + w / 2, y + h * 0.3, 0, x + w / 2, y + h * 0.3, w * 0.72);
        break;
    }

    for (const auto& [pos, c] : p.stops)
    {
        cairo_pattern_add_color_stop_rgba(pat, pos, c.r, c.g, c.b, c.a);
    }

    cairo_set_source(cr, pat);
    cairo_pattern_destroy(pat);
}

void shape_path(cairo_t *cr, const style_t& s, double x, double y, double w, double h)
{
    switch (s.button_shape)
    {
      case style_t::CIRCLE:
        cairo_new_path(cr);
        cairo_arc(cr, x + w / 2, y + h / 2, std::min(w, h) / 2, 0, 2 * M_PI);
        break;

      case style_t::ROUNDED:
      {
        double r = std::min(s.button_radius * w / s.button_size, std::min(w, h) / 2);
        cairo_new_path(cr);
        cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
        cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
        cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
        cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
        cairo_close_path(cr);
        break;
      }

      default:
        cairo_new_path(cr);
        cairo_rectangle(cr, x, y, w, h);
        break;
    }
}

/** Premultiplied copy of a colour, for GL rectangle fills. */
wf::color_t premultiplied(wf::color_t c)
{
    return {c.r * c.a, c.g * c.a, c.b * c.a, c.a};
}
} // namespace

static style_t light_style(const std::string& name)
{
    style_t s;
    if (name == "Glass")
    {
        s.name = name;
        s.title_height  = 36;
        // Charcoal glass (since 2 December 2026; it was white over navy)
        s.outline_color = hex(0xFFFFFF, 0.22);
        s.bar = vertical({{0.0, hex(0x323236)}, {1.0, hex(0x242427)}});
        s.bar_inactive = solid(hex(0x26262A));
        s.bar_line = hex(0xFFFFFF, 0.10);
        s.title    = hex(0xF4F4F5);
        s.title_inactive = hex(0xF4F4F5, 0.5);
        s.button_shape   = style_t::ROUNDED;
        s.button_radius  = 5;
        s.button_size    = 18;
        s.button_gap     = 10;
        s.button_fill    = vertical({{0.0, hex(0xFFFFFF, 0.42)}, {1.0, hex(0xFFFFFF, 0.12)}});
        s.button_fill_inactive = solid(hex(0xFFFFFF, 0.12));
        s.button_border = true;
        s.button_border_color = hex(0xFFFFFF, 0.28);
        s.glyph = hex(0xFFFFFF);
        s.glyph_inactive = hex(0xFFFFFF, 0.5);
    } else if (name == "Gel")
    {
        s.name = name;
        s.title_height  = 36;
        s.outline_color = hex(0x000000, 0.28);
        s.bar = vertical({{0.0, hex(0xF7F8FA)}, {1.0, hex(0xE3E7ED)}});
        s.bar_inactive = vertical({{0.0, hex(0xF6F7F9)}, {1.0, hex(0xEDEFF3)}});
        s.bar_line = hex(0xB9C0CB);
        s.title    = hex(0x111827);
        s.title_inactive = hex(0x6B7280);
        s.button_shape   = style_t::CIRCLE;
        s.button_size    = 18;
        s.button_gap     = 10;
        s.button_fill    = {paint_t::RADIAL,
            {{0.0, hex(0xDCEBFF)}, {0.45, hex(0x6FA5EE)}, {1.0, hex(0x1E5FC9)}}};
        s.button_fill_inactive = {paint_t::RADIAL,
            {{0.0, hex(0xF3F4F6)}, {0.45, hex(0xD1D5DB)}, {1.0, hex(0x9CA3AF)}}};
        s.button_border = true;
        s.button_border_color = hex(0x1A4E9E);
        s.button_gloss = true;
        s.glyph = hex(0x0B2E66);
        s.glyph_inactive = hex(0x4B5563);
    } else if (name == "Unix Classic")
    {
        s.name = name;
        s.title_height  = 32;
        s.outline_color = hex(0x2A2D38);
        s.shadow = 4;
        s.shadow_color = hex(0x000000, 0.3);
        s.bar = solid(hex(0x5D6F99));
        s.bar_inactive = solid(hex(0xB4B8C5));
        s.bar_line = hex(0x2A2D38);
        s.font     = "IBM Plex Sans";
        s.title    = hex(0xFFFFFF);
        s.title_inactive = hex(0x2F3440);
        s.button_shape   = style_t::SQUARE;
        s.button_size    = 20;
        s.button_gap     = 8;
        s.button_left    = 9;
        s.button_fill    = solid(hex(0xB4B8C5));
        s.button_fill_inactive = solid(hex(0xB4B8C5));
        s.button_border = true;
        s.button_border_color = hex(0x2A2D38);
        s.button_bevel = true;
        s.bevel_light  = hex(0xE6E8EE);
        s.bevel_dark   = hex(0x5E6373);
        s.glyph = hex(0x111111);
        s.glyph_inactive = hex(0x2F3440);
    } else if (name == "Gray Classic")
    {
        s.name = name;
        s.title_height  = 30;
        s.outline_color = hex(0x000000);
        s.shadow = 2;
        s.shadow_color = hex(0x000000, 0.3);
        s.bar = solid(hex(0xE4E4E4));
        s.bar_inactive = solid(hex(0xE4E4E4));
        s.bar_line  = hex(0x000000);
        s.stripes   = true;
        s.stripe_bg = hex(0xE4E4E4);
        s.stripe_line = hex(0xA8A8A8);
        s.font  = "Chivo";
        s.title = hex(0x000000);
        s.title_inactive = hex(0x8A8A8A);
        s.button_shape   = style_t::SQUARE;
        s.button_size    = 18;
        s.button_gap     = 8;
        s.button_left    = 10;
        s.button_fill    = {paint_t::DIAGONAL, {{0.0, hex(0xFFFFFF)}, {1.0, hex(0xBBBBBB)}}};
        s.button_fill_inactive = solid(hex(0xE4E4E4));
        s.button_border = true;
        s.button_border_color = hex(0x000000);
        s.glyph = hex(0x000000);
        s.glyph_inactive = hex(0xA8A8A8);
    } else if (name == "Mono")
    {
        s.name = name;
        s.title_height  = 30;
        s.outline_color = hex(0x000000);
        s.shadow = 2;
        s.shadow_color = hex(0x000000);
        s.bar = solid(hex(0xFFFFFF));
        s.bar_inactive = solid(hex(0xFFFFFF));
        s.bar_line  = hex(0x000000);
        s.stripes   = true;
        s.stripe_bg = hex(0xFFFFFF);
        s.stripe_line = hex(0x000000);
        s.font    = "Atkinson Hyperlegible";   // (0.9.6; Pixelify Sans before)
        s.font_px = 14;
        s.title   = hex(0x000000);
        s.title_inactive = hex(0x000000);
        s.button_shape   = style_t::SQUARE;
        s.button_size    = 18;
        s.button_gap     = 8;
        s.button_left    = 10;
        s.button_fill    = solid(hex(0xFFFFFF));
        s.button_fill_inactive = solid(hex(0xFFFFFF));
        s.button_border = true;
        s.button_border_color = hex(0x000000);
        s.glyph = hex(0x000000);
        s.glyph_inactive = hex(0x000000);
    } else
    {
        // Frosted, the default.
        s.name = "Frosted";
        s.title_height  = 36;
        s.outline_color = hex(0x0F172A, 0.16);
        s.bar = solid(hex(0xFFFFFF));
        s.bar_inactive = solid(hex(0xF8FAFC));
        s.bar_line = hex(0x0F172A, 0.08);
        s.title    = hex(0x0F172A);
        s.title_inactive = hex(0x64748B);
        s.button_shape   = style_t::CIRCLE;
        s.button_size    = 18;
        s.button_gap     = 10;
        s.button_fill    = solid(hex(0xCBD5E1));
        s.button_fill_inactive = solid(hex(0xE2E8F0));
        s.glyph = hex(0x334155);
        s.glyph_inactive = hex(0x94A3B8);
    }

    return s;
}

// The dark versions ("Frosted Night" and so on): the canvas board's night
// colours for the title bar and buttons, the shapes and fonts unchanged.
static void apply_night(style_t& s)
{
    if (s.name == "Glass")
    {
        s.outline_color = hex(0xFFFFFF, 0.16);
        s.bar = vertical({{0.0, hex(0x1C1C1F)}, {1.0, hex(0x131315)}});
        s.bar_inactive = solid(hex(0x141416));
        s.bar_line = hex(0xFFFFFF, 0.10);
        s.title    = hex(0xF4F4F5);
        s.title_inactive = hex(0xF4F4F5, 0.5);
        s.button_fill = vertical({{0.0, hex(0xFFFFFF, 0.35)}, {1.0, hex(0xFFFFFF, 0.08)}});
        s.button_fill_inactive = solid(hex(0xFFFFFF, 0.12));
        s.button_border_color = hex(0xFFFFFF, 0.3);
        s.glyph = hex(0xFFFFFF);
        s.glyph_inactive = hex(0xFFFFFF, 0.5);
    } else if (s.name == "Gel")
    {
        s.outline_color = hex(0x000000, 0.6);
        s.bar = vertical({{0.0, hex(0x3A414C)}, {1.0, hex(0x262C35)}});
        s.bar_inactive = vertical({{0.0, hex(0x2F353F)}, {1.0, hex(0x262C35)}});
        s.bar_line = hex(0x0B0F16);
        s.title    = hex(0xE5E7EB);
        s.title_inactive = hex(0x9CA3AF);
        s.button_fill_inactive = {paint_t::RADIAL, {{0.0, hex(0x4B5563)}, {0.6, hex(0x374151)}, {1.0, hex(0x1F2937)}}};
        s.glyph_inactive = hex(0x9CA3AF);
    } else if (s.name == "Unix Classic")
    {
        s.outline_color = hex(0x0E1014);
        s.bar = solid(hex(0x2F4A6B));
        s.bar_inactive = solid(hex(0x3A3F4B));
        s.bar_line = hex(0x0E1014);
        s.title    = hex(0xFFFFFF);
        s.title_inactive = hex(0xAEB4C2);
        s.button_fill = solid(hex(0x3A3F4B));
        s.button_fill_inactive = solid(hex(0x3A3F4B));
        s.button_border_color = hex(0x0E1014);
        s.bevel_light = hex(0x5A6070);
        s.bevel_dark  = hex(0x15171C);
        s.glyph = hex(0xE6E8EE);
        s.glyph_inactive = hex(0xAEB4C2);
    } else if (s.name == "Gray Classic")
    {
        s.bar = solid(hex(0x444444));
        s.bar_inactive = solid(hex(0x3A3A3A));
        s.stripe_bg = hex(0x444444);
        s.stripe_line = hex(0x2A2A2A);
        s.title    = hex(0xF2F2F2);
        s.title_inactive = hex(0x8A8A8A);
        s.button_fill = {paint_t::DIAGONAL, {{0.0, hex(0x6A6A6A)}, {1.0, hex(0x3A3A3A)}}};
        s.button_fill_inactive = solid(hex(0x3A3A3A));
        s.glyph = hex(0xF2F2F2);
        s.glyph_inactive = hex(0x8A8A8A);
    } else if (s.name == "Mono")
    {
        s.outline_color = hex(0xFFFFFF);
        s.shadow_color = hex(0xFFFFFF);
        s.bar = solid(hex(0x000000));
        s.bar_inactive = solid(hex(0x000000));
        s.bar_line  = hex(0xFFFFFF);
        s.stripe_bg = hex(0x000000);
        s.stripe_line = hex(0xFFFFFF);
        s.title = hex(0xFFFFFF);
        s.title_inactive = hex(0xFFFFFF);
        s.button_fill = solid(hex(0x000000));
        s.button_fill_inactive = solid(hex(0x000000));
        s.button_border_color = hex(0xFFFFFF);
        s.glyph = hex(0xFFFFFF);
        s.glyph_inactive = hex(0xFFFFFF);
    } else // Frosted
    {
        s.outline_color = hex(0xFFFFFF, 0.12);
        s.bar = solid(hex(0x111827));
        s.bar_inactive = solid(hex(0x0F172A));
        s.bar_line = hex(0xFFFFFF, 0.08);
        s.title    = hex(0xE2E8F0);
        s.title_inactive = hex(0x64748B);
        s.button_fill = solid(hex(0x475569));
        s.button_fill_inactive = solid(hex(0x334155));
        s.glyph = hex(0xE2E8F0);
        s.glyph_inactive = hex(0x64748B);
    }
}

// The top bar's colours, for a title bar that shares its row (Theme.qml:
// barSolid, barGrad, barBorder and barText of each look and its dark version)
static void apply_join(style_t& s)
{
    const bool n = s.night;
    if (s.name == "Glass")
    {
        s.join_bar   = solid(hex(n ? 0x141416 : 0x26262A));
        s.join_line  = hex(0xFFFFFF, 0.22);
        s.join_title = hex(0xFFFFFF);
    } else if (s.name == "Gel")
    {
        s.join_bar = n ? vertical({{0.0, hex(0x3A414C)}, {0.55, hex(0x2B313B)}, {1.0, hex(0x262C35)}})
                       : vertical({{0.0, hex(0xFFFFFF)}, {0.55, hex(0xF1F3F6)}, {1.0, hex(0xE4E8EE)}});
        s.join_line  = hex(n ? 0x0B0F16 : 0xA9B1BD);
        s.join_title = hex(n ? 0xE5E7EB : 0x111827);
    } else if (s.name == "Unix Classic")
    {
        s.join_bar   = solid(hex(n ? 0x3A3F4B : 0xB4B8C5));
        s.join_line  = hex(n ? 0x0E1014 : 0x2A2D38);
        s.join_title = hex(n ? 0xE6E8EE : 0x111111);
    } else if (s.name == "Gray Classic")
    {
        s.join_bar   = solid(hex(n ? 0x3A3A3A : 0xE3E3E3));
        s.join_line  = hex(0x000000);
        s.join_title = hex(n ? 0xF2F2F2 : 0x000000);
    } else if (s.name == "Mono")
    {
        s.join_bar   = solid(hex(n ? 0x000000 : 0xFFFFFF));
        s.join_line  = hex(n ? 0xFFFFFF : 0x000000);
        s.join_title = hex(n ? 0xFFFFFF : 0x000000);
    } else // Frosted
    {
        s.join_bar   = solid(hex(n ? 0x111827 : 0xF8FAFC));
        s.join_line  = n ? hex(0xFFFFFF, 0.08) : hex(0x0F172A, 0.08);
        s.join_title = hex(n ? 0xE2E8F0 : 0x0F172A);
    }
}

style_t style_for_theme(const std::string& name)
{
    static const std::string night = " Night";
    style_t s;
    if ((name.size() > night.size()) && (name.compare(name.size() - night.size(), night.size(), night) == 0))
    {
        s = light_style(name.substr(0, name.size() - night.size()));
        apply_night(s);
        s.night = true;
    } else
    {
        s = light_style(name);
    }

    apply_join(s);
    return s;
}

// The shell's word on the top bar's row (zirah-decoration/join): read when
// asked, like the theme's name (no option_wrapper_t in a frame)
join_spec_t current_join()
{
    join_spec_t j;
    auto option = wf::get_core().config.get_option("zirah-decoration/join");
    if (!option)
    {
        return j;
    }

    int start = 0, end = 0, height = 0;
    if ((std::sscanf(option->get_value_str().c_str(), "%d %d %d", &start, &end, &height) == 3) &&
        (height >= 20) && (height <= 80) && (start >= 0) && (end >= 0) && (start < 4000) && (end < 4000))
    {
        j = {start, end, height};
    }

    return j;
}

namespace
{
// The theme in zirah-decoration/theme, read once when the frame is made: a
// new theme makes new frames (decoration.cpp). A frame must not keep an
// option_wrapper_t on that option. The plugin rebuilds the frames from
// inside the option's change handler, and wf-config calls the handlers from
// a copy of its list, so the handler of a frame freed by the rebuild was
// called next: Wayfire crashed in notify_updated() when the look changed,
// as soon as the new frame didn't land at the old one's address (16 Dec 2026).
std::string current_theme_name()
{
    auto option = wf::get_core().config.get_option("zirah-decoration/theme");
    return option ? option->get_value_str() : std::string("Frosted");
}
}

decoration_theme_t::decoration_theme_t(bool frame_only) : frame_only(frame_only)
{
    s = style_for_theme(current_theme_name());
    if (frame_only)
    {
        s.title_height = 0;
        // Rounded themes: the app draws its own rounded outline.
        if ((s.name == "Frosted") || (s.name == "Glass") || (s.name == "Gel"))
        {
            s.outline = 0;
        }
    }
}

void decoration_theme_t::set_buttons(button_type_t flags)
{
    button_flags = flags;
}

int decoration_theme_t::button_count() const
{
    int n = 0;
    for (auto b : {BUTTON_CLOSE, BUTTON_MINIMIZE, BUTTON_TOGGLE_MAXIMIZE})
    {
        n += (button_flags & b) ? 1 : 0;
    }

    return n;
}

int decoration_theme_t::buttons_extent() const
{
    int n = button_count();
    return s.button_left + n * s.button_size + std::max(0, n - 1) * s.button_gap + 10;
}

void decoration_theme_t::render_frame(const wf::render_target_t& fb, wf::geometry_t v,
    const wf::geometry_t& scissor, bool active, bool with_shadow) const
{
    OpenGL::render_begin(fb);
    fb.logic_scissor(scissor);
    const auto matrix = fb.get_orthographic_projection();

    if (with_shadow && (s.shadow > 0))
    {
        const auto c = premultiplied(s.shadow_color);
        // Right strip, then bottom strip; they do not overlap.
        OpenGL::render_rectangle({v.x + v.width, v.y + s.shadow, s.shadow, v.height}, c, matrix);
        OpenGL::render_rectangle({v.x + s.shadow, v.y + v.height, v.width - s.shadow, s.shadow}, c, matrix);
    }

    if (s.outline > 0)
    {
        auto c = s.outline_color;
        if (!active && (s.name == "Frosted"))
        {
            c.a *= 0.7;
        }

        c = premultiplied(c);
        const int o = s.outline;
        OpenGL::render_rectangle({v.x, v.y, v.width, o}, c, matrix);
        OpenGL::render_rectangle({v.x, v.y + v.height - o, v.width, o}, c, matrix);
        OpenGL::render_rectangle({v.x, v.y + o, o, v.height - 2 * o}, c, matrix);
        OpenGL::render_rectangle({v.x + v.width - o, v.y + o, o, v.height - 2 * o}, c, matrix);
    }

    OpenGL::render_end();
}

cairo_surface_t*decoration_theme_t::render_titlebar(const std::string& title,
    int width, int height, double scale, bool active, int end_room) const
{
    auto surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, std::max(1, width), std::max(1, height));
    if ((width <= 0) || (height <= 0))
    {
        return surface;
    }

    auto cr = cairo_create(surface);
    cairo_scale(cr, scale, scale);
    const double W = width / scale;
    const double H = height / scale;

    // Fill: in the top bar's row, the bar's own colours (the bar draws only its items there)
    const bool joined = join.height > 0;
    set_paint(cr, joined ? s.join_bar : active ? s.bar : s.bar_inactive, 0, 0, W, H);
    cairo_rectangle(cr, 0, 0, W, H);
    cairo_fill(cr);

    // Title, centred over the whole bar; beside a chip, as near to that as it fits.
    // In the top bar's row: centred between the bar's ends and the buttons.
    const double reserve = buttons_extent();
    const bool rtl = desktop_right_to_left();
    double left  = (end_room && rtl) ? end_room : reserve;
    double right = (end_room && !rtl) ? end_room : reserve;
    if (joined)
    {
        left  = join.start + (rtl ? 16 : reserve);
        right = join.end + (rtl ? reserve : 16);
    }

    const bool stripes   = s.stripes && (active || s.stripes_inactive) && !joined;
    const double gap     = stripes ? 8 : 0;
    const double max_title = std::max(0.0, W - left - right - 2 * gap - (stripes ? 24 : 0));

    PangoFontDescription *font = pango_font_description_from_string(s.font.c_str());
    pango_font_description_set_weight(font, PANGO_WEIGHT_SEMIBOLD);
    pango_font_description_set_absolute_size(font, s.font_px * PANGO_SCALE);
    PangoLayout *layout = pango_cairo_create_layout(cr);
    pango_layout_set_font_description(layout, font);
    pango_layout_set_text(layout, title.c_str(), -1);
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_width(layout, (int)(max_title * PANGO_SCALE));
    pango_layout_set_single_paragraph_mode(layout, true);
    // Where the words are in the layout's box: a right-to-left title (Urdu,
    // Arabic, Pashto) sits at the box's far end, so it's drawn from its own start
    PangoRectangle words{};
    pango_layout_get_pixel_extents(layout, nullptr, &words);
    const int tw = words.width, th = words.height;
    double tx = (W - tw) / 2;
    if (end_room || joined)
    {
        tx = joined ? left + (W - left - right - tw) / 2 : std::min(tx, W - right - gap - tw);
    }

    tx = std::round(std::max(left + gap, tx));
    const double ty = std::round((H - th) / 2);

    // Pinstripes on both sides of the title
    if (stripes)
    {
        const double band = 11;
        const double by   = std::round((H - band) / 2);
        auto draw_band = [&] (double x0, double x1)
        {
            if (x1 - x0 < 6)
            {
                return;
            }

            cairo_set_source_rgba(cr, s.stripe_bg.r, s.stripe_bg.g, s.stripe_bg.b, s.stripe_bg.a);
            cairo_rectangle(cr, x0, by, x1 - x0, band);
            cairo_fill(cr);
            cairo_set_source_rgba(cr, s.stripe_line.r, s.stripe_line.g, s.stripe_line.b, s.stripe_line.a);
            for (double y = by + 1; y < by + band; y += 2)
            {
                cairo_rectangle(cr, x0, y, x1 - x0, 1);
            }

            cairo_fill(cr);
        };
        if (!title.empty())
        {
            draw_band(left, tx - gap);
            draw_band(tx + tw + gap, W - right);
        } else
        {
            draw_band(left, W - right);
        }
    }

    wf::color_t tc = active ? s.title : s.title_inactive;
    if (joined)
    {
        tc = s.join_title;
        tc.a *= active ? 1.0 : 0.6;
    }

    // In the bar's row with less room than a short word between the buttons and
    // the bar's items: no title at all, never an ellipsis pressed against them
    // (the bar plans room for a joined window, TopBar.qml windowRoom)
    if (!joined || (max_title >= 40))
    {
        cairo_set_source_rgba(cr, tc.r, tc.g, tc.b, tc.a);
        cairo_move_to(cr, tx - words.x, ty - words.y);
        pango_cairo_show_layout(cr, layout);
    }

    g_object_unref(layout);
    pango_font_description_free(font);

    // Line under the bar
    const wf::color_t line = joined ? s.join_line : s.bar_line;
    if (line.a > 0)
    {
        cairo_set_source_rgba(cr, line.r, line.g, line.b, line.a);
        cairo_rectangle(cr, 0, H - 1, W, 1);
        cairo_fill(cr);
    }

    cairo_destroy(cr);
    return surface;
}

cairo_surface_t*decoration_theme_t::get_button_surface(button_type_t button,
    const button_state_t& state) const
{
    const int px = std::max(1, (int)std::round(state.size));
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, px, px);
    auto cr = cairo_create(surface);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_BEST);

    const double k = px / (double)s.button_size;   // pixels per logical px
    const double w = px, h = px;
    const bool pressed = state.hover_progress < -1e-3;

    // Face
    shape_path(cr, s, 0, 0, w, h);
    set_paint(cr, state.active ? s.button_fill : s.button_fill_inactive, 0, 0, w, h);
    cairo_fill_preserve(cr);
    if (std::fabs(state.hover_progress) > 1e-3)
    {
        double a = pressed ? 0.22 * -state.hover_progress / 0.7 : 0.10 * state.hover_progress;
        cairo_set_source_rgba(cr, 0, 0, 0, std::min(0.3, a));
        cairo_fill_preserve(cr);
    }

    cairo_new_path(cr);

    // Gloss: a bright cap on the top half
    if (s.button_gloss && state.active)
    {
        cairo_save(cr);
        cairo_translate(cr, w / 2, h * 0.3);
        cairo_scale(cr, w * 0.32, h * 0.2);
        cairo_arc(cr, 0, 0, 1, 0, 2 * M_PI);
        cairo_restore(cr);
        cairo_set_source_rgba(cr, 1, 1, 1, 0.65);
        cairo_fill(cr);
    }

    // Bevel: raised, or sunken while pressed
    if (s.button_bevel)
    {
        const double b = std::max(1.0, std::round(k));
        const auto& tl = pressed ? s.bevel_dark : s.bevel_light;
        const auto& br = pressed ? s.bevel_light : s.bevel_dark;
        cairo_set_source_rgba(cr, tl.r, tl.g, tl.b, tl.a);
        cairo_rectangle(cr, b, b, w - 2 * b, b);
        cairo_rectangle(cr, b, b, b, h - 2 * b);
        cairo_fill(cr);
        cairo_set_source_rgba(cr, br.r, br.g, br.b, br.a);
        cairo_rectangle(cr, b, h - 2 * b, w - 2 * b, b);
        cairo_rectangle(cr, w - 2 * b, b, b, h - 2 * b);
        cairo_fill(cr);
    }

    // Outline
    if (s.button_border)
    {
        const double lw = std::max(1.0, std::round(k));
        shape_path(cr, s, lw / 2, lw / 2, w - lw, h - lw);
        const auto& c = (!state.active && (s.name == "Gray Classic")) ? s.glyph_inactive : s.button_border_color;
        cairo_set_source_rgba(cr, c.r, c.g, c.b, c.a);
        cairo_set_line_width(cr, lw);
        cairo_stroke(cr);
    }

    // Glyph, drawn in a 24-unit box like the design's icons
    const double box = std::round(w * 0.62);
    const double ox  = (w - box) / 2, oy = (h - box) / 2;
    const double u   = box / 24.0;
    const auto& g    = state.active ? s.glyph : s.glyph_inactive;
    cairo_set_source_rgba(cr, g.r, g.g, g.b, g.a);
    cairo_set_line_width(cr, std::max(1.2 * k, 3.5 * u));
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    auto P = [&] (double x, double y) { return std::pair<double, double>{ox + x * u, oy + y * u}; };
    auto move = [&] (double x, double y) { auto [a, b] = P(x, y); cairo_move_to(cr, a, b); };
    auto line = [&] (double x, double y) { auto [a, b] = P(x, y); cairo_line_to(cr, a, b); };
    switch (button)
    {
      case BUTTON_CLOSE:
        move(6, 6); line(18, 18);
        move(18, 6); line(6, 18);
        break;

      case BUTTON_MINIMIZE:
        move(5, 12); line(19, 12);
        break;

      case BUTTON_TOGGLE_MAXIMIZE:
        move(9, 4); line(4, 4); line(4, 9);
        move(15, 4); line(20, 4); line(20, 9);
        move(15, 20); line(20, 20); line(20, 15);
        move(9, 20); line(4, 20); line(4, 15);
        break;
    }

    cairo_stroke(cr);
    cairo_destroy(cr);
    return surface;
}
}
}
