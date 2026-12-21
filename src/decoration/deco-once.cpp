#include "deco-once.hpp"
#include "deco-layout.hpp"

#include <wayfire/core.hpp>
#include <wayfire/output.hpp>
#include <wayfire/plugins/common/cairo-util.hpp>
#include <wayfire/scene-operations.hpp>
#include <wayfire/scene-render.hpp>
#include <wayfire/toplevel.hpp>

#include <linux/input-event-codes.h>
#include <pango/pangocairo.h>

#include <algorithm>
#include <cmath>

namespace wf
{
namespace decor
{
namespace
{
wf::color_t rgb(uint32_t v)
{
    return {((v >> 16) & 0xFF) / 255.0, ((v >> 8) & 0xFF) / 255.0, (v & 0xFF) / 255.0, 1.0};
}

wf::color_t mix(wf::color_t a, wf::color_t b, double f)
{
    return {a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, 1.0};
}

void set_colour(cairo_t *cr, const wf::color_t& c)
{
    cairo_set_source_rgba(cr, c.r, c.g, c.b, c.a);
}

void rounded(cairo_t *cr, double x, double y, double w, double h, double r)
{
    r = std::clamp(r, 0.0, std::min(w, h) / 2);
    cairo_new_sub_path(cr);
    if (r <= 0)
    {
        cairo_rectangle(cr, x, y, w, h);
        return;
    }

    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
    cairo_close_path(cr);
}

/**
 * A dashed edge @line wide just inside the box: dashes of @on and gaps of @off,
 * stretched a little to come out even. Square corners: each side begins and
 * ends with a dash, so the corners are closed.
 */
void dashed_edge(cairo_t *cr, double w, double h, double r, double line, double on, double off)
{
    cairo_save(cr);
    cairo_set_line_width(cr, line);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
    const double half = line / 2;
    if (r > half)
    {
        rounded(cr, half, half, w - line, h - line, r - half);
        const double round_ = std::min(r - half, std::min(w, h) / 2 - half);
        const double length = 2 * (w - line + h - line) - 8 * round_ + 2 * M_PI * round_;
        const double k = length / (std::max(1.0, std::round(length / (on + off))) * (on + off));
        const double dashes[2] = {on * k, off * k};
        cairo_set_dash(cr, dashes, 2, 0);
        cairo_stroke(cr);
    } else
    {
        auto side = [&] (double x1, double y1, double x2, double y2)
        {
            const double length = std::abs(x2 - x1) + std::abs(y2 - y1);
            const double n = std::max(1.0, std::round((length + off) / (on + off)));
            const double k = length / (n * (on + off) - off);
            const double dashes[2] = {on * k, off * k};
            cairo_set_dash(cr, dashes, 2, 0);
            cairo_move_to(cr, x1, y1);
            cairo_line_to(cr, x2, y2);
            cairo_stroke(cr);
        };
        side(0, half, w, half);
        side(0, h - half, w, h - half);
        side(half, 0, half, h);
        side(w - half, 0, w - half, h);
    }

    cairo_restore(cr);
}

/** The design's hourglass, 24 units to a side. */
void hourglass(cairo_t *cr, double x, double y, double size)
{
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, size / 24, size / 24);
    cairo_new_path(cr);
    cairo_move_to(cr, 7, 3);
    cairo_line_to(cr, 17, 3);
    cairo_move_to(cr, 7, 21);
    cairo_line_to(cr, 17, 21);
    cairo_move_to(cr, 8, 3);
    cairo_curve_to(cr, 8, 7.5, 16, 7.5, 16, 12);
    cairo_curve_to(cr, 16, 16.5, 8, 16.5, 8, 21);
    cairo_move_to(cr, 16, 3);
    cairo_curve_to(cr, 16, 7.5, 8, 7.5, 8, 12);
    cairo_curve_to(cr, 8, 16.5, 16, 16.5, 16, 21);
    cairo_set_line_width(cr, 2.2);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_stroke(cr);
    cairo_restore(cr);
}

// The chip, from its outer edge: the 1 px edge, padding, hourglass, gap, words,
// padding, edge. Zirah's own title bars leave the same room: src/ui/TitleBar.qml.
constexpr double CHIP_PAD = 10, CHIP_ICON = 13, CHIP_GAP = 6, CHIP_TEXT = 12;
constexpr int CHIP_WORDS_MAX = 200;     // a longer translation ends in "…"
constexpr int CHIP_ICON_ONLY = 31;

PangoLayout *chip_words(cairo_t *cr, const once_look_t& look, const std::string& label)
{
    PangoFontDescription *font = pango_font_description_from_string(look.font.c_str());
    pango_font_description_set_weight(font, PANGO_WEIGHT_SEMIBOLD);
    pango_font_description_set_absolute_size(font, CHIP_TEXT * PANGO_SCALE);
    PangoLayout *layout = pango_cairo_create_layout(cr);
    // The same width at every scale, so the words fit the room measured for them
    cairo_font_options_t *options = cairo_font_options_create();
    cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_OFF);
    pango_cairo_context_set_font_options(pango_layout_get_context(layout), options);
    cairo_font_options_destroy(options);
    pango_layout_context_changed(layout);
    pango_layout_set_font_description(layout, font);
    pango_font_description_free(font);
    pango_layout_set_single_paragraph_mode(layout, true);
    pango_layout_set_text(layout, label.c_str(), -1);
    return layout;
}
} // namespace

once_look_t once_look_for(const style_t& s)
{
    // Colours from the canvas (OnceOpen, "once"). Glass is dark by day too.
    once_look_t o;
    const bool mono   = s.name == "Mono";
    const bool dark   = s.night || (s.name == "Glass");
    const bool square = s.button_shape == style_t::SQUARE;
    if (mono)
    {
        o.ring = o.ink = rgb(s.night ? 0xFFFFFF : 0x000000);
        o.under = o.chip = rgb(s.night ? 0x000000 : 0xFFFFFF);
    } else if (dark)
    {
        o.ring  = rgb(0x93C5FD);
        o.ink   = rgb(0xBFDBFE);
        o.under = o.chip = rgb(0x0B1220);
    } else
    {
        const uint32_t accent = (s.name == "Gel") ? 0x1E6FE0 : (s.name == "Unix Classic") ? 0x5D6F99 :
            (s.name == "Gray Classic") ? 0x4A4AC4 : 0x2563EB;
        o.ring  = o.ink = mix(rgb(accent), rgb(0x0F172A), 0.3);
        o.under = o.chip = rgb(0xFFFFFF);
    }

    // Under the pointer: a little of the ink in it; Mono has no shades and turns round
    o.ink_hover  = mono ? o.chip : o.ink;
    o.ink_press  = o.ink_hover;
    o.chip_hover = mono ? o.ink : mix(o.chip, o.ring, 0.14);
    o.chip_press = mono ? o.ink : mix(o.chip, o.ring, 0.28);
    o.ring_radius = square ? 0 : (s.name == "Frosted") ? 11 : 13;
    o.chip_radius = square ? 0 : 10;
    o.font = s.font;
    return o;
}

void paint_once_ring(cairo_t *cr, const once_look_t& look, double width, double height,
    double outline, double notch)
{
    const double m = RESIZE_MARGIN;
    set_colour(cr, look.under);
    cairo_save(cr);
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
    cairo_new_path(cr);
    rounded(cr, 0, 0, width, height, look.ring_radius);
    const double in = m + outline;
    cairo_rectangle(cr, in, in, std::max(0.0, width - 2 * in), std::max(0.0, height - 2 * in));
    cairo_fill(cr);

    // Behind the window's own rounded corners
    const double w = width - 2 * m, h = height - 2 * m;
    if ((notch > 0) && (w > 2 * notch) && (h > 2 * notch))
    {
        for (int corner = 0; corner < 4; corner++)
        {
            cairo_save(cr);
            cairo_translate(cr, (corner & 1) ? m + w : m, (corner & 2) ? m + h : m);
            cairo_scale(cr, (corner & 1) ? -1 : 1, (corner & 2) ? -1 : 1);
            cairo_move_to(cr, 0, 0);
            cairo_line_to(cr, notch, 0);
            cairo_arc_negative(cr, notch, notch, notch - 0.5, -M_PI / 2, -M_PI);
            cairo_line_to(cr, 0, notch);
            cairo_close_path(cr);
            cairo_restore(cr);
            cairo_fill(cr);
        }
    }

    cairo_restore(cr);
    set_colour(cr, look.ring);
    dashed_edge(cr, width, height, look.ring_radius, ONCE_DASH, 6, 3);
}

int once_chip_width(const once_look_t& look, const std::string& label)
{
    if (label.empty())
    {
        return CHIP_ICON_ONLY;
    }

    auto surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1, 1);
    auto cr = cairo_create(surface);
    PangoLayout *layout = chip_words(cr, look, label);
    PangoRectangle extents;
    pango_layout_get_extents(layout, nullptr, &extents);
    g_object_unref(layout);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    const int words = std::min(CHIP_WORDS_MAX, (int)std::ceil(extents.width / (double)PANGO_SCALE));
    return words + (int)(2 * CHIP_PAD + CHIP_ICON + CHIP_GAP);
}

void paint_once_chip(cairo_t *cr, const once_look_t& look, const std::string& label,
    double width, double height, chip_state_t state)
{
    const auto& face = (state == chip_state_t::PRESSED) ? look.chip_press :
        (state == chip_state_t::HOVER) ? look.chip_hover : look.chip;
    const auto& ink = (state == chip_state_t::PRESSED) ? look.ink_press :
        (state == chip_state_t::HOVER) ? look.ink_hover : look.ink;
    cairo_new_path(cr);
    rounded(cr, 0, 0, width, height, look.chip_radius);
    set_colour(cr, face);
    cairo_fill(cr);
    set_colour(cr, look.ring);
    dashed_edge(cr, width, height, look.chip_radius, 1, 3, 2);

    set_colour(cr, ink);
    if (label.empty())
    {
        hourglass(cr, (width - CHIP_ICON) / 2, (height - CHIP_ICON) / 2, CHIP_ICON);
        return;
    }

    PangoLayout *layout = chip_words(cr, look, label);
    // Read from the right, the words are on the hourglass's left
    const bool rtl = pango_layout_get_direction(layout, 0) == PANGO_DIRECTION_RTL;
    const double room = width - 2 * CHIP_PAD - CHIP_ICON - CHIP_GAP;
    pango_layout_set_ellipsize(layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_width(layout, (int)std::ceil((room + 0.5) * PANGO_SCALE));
    int w = 0, h = 0;
    pango_layout_get_pixel_size(layout, &w, &h);
    hourglass(cr, rtl ? width - CHIP_PAD - CHIP_ICON : CHIP_PAD, (height - CHIP_ICON) / 2, CHIP_ICON);
    cairo_move_to(cr, rtl ? CHIP_PAD : CHIP_PAD + CHIP_ICON + CHIP_GAP, std::round((height - h) / 2));
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
}

// ---------------------------------------------------------------------------- the ring on the screen

void once_ring_t::paint(const once_look_t& look, int outline, int notch)
{
    // Top and bottom across the whole width, as high as the corners go; the
    // sides between them
    const int m = RESIZE_MARGIN;
    const int corner = std::min(size.height / 2,
        std::max((int)std::ceil(look.ring_radius), m + std::max(outline, notch)) + 1);
    const int side = m + outline;
    strips[0].box = {0, 0, size.width, corner};
    strips[1].box = {0, size.height - corner, size.width, corner};
    strips[2].box = {0, corner, side, size.height - 2 * corner};
    strips[3].box = {size.width - side, corner, side, size.height - 2 * corner};
    for (auto& strip : strips)
    {
        const auto& b = strip.box;
        if ((b.width <= 0) || (b.height <= 0))
        {
            continue;
        }

        const int w = std::max(1, (int)std::lround(b.width * scale));
        const int h = std::max(1, (int)std::lround(b.height * scale));
        auto surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        auto cr = cairo_create(surface);
        cairo_scale(cr, w / (double)b.width, h / (double)b.height);
        cairo_translate(cr, -b.x, -b.y);
        paint_once_ring(cr, look, size.width, size.height, outline, notch);
        cairo_destroy(cr);
        cairo_surface_flush(surface);
        cairo_surface_upload_to_texture(surface, strip.tex);
        cairo_surface_destroy(surface);
    }
}

void once_ring_t::render(const wf::render_target_t& fb, const once_look_t& look, wf::geometry_t outer,
    int outline, int notch)
{
    if ((outer.width <= 0) || (outer.height <= 0))
    {
        return;
    }

    if ((size != wf::dimensions(outer)) || (scale != fb.scale))
    {
        size  = wf::dimensions(outer);
        scale = fb.scale;
        paint(look, outline, notch);
    }

    for (auto& strip : strips)
    {
        if ((strip.box.width > 0) && (strip.box.height > 0))
        {
            OpenGL::render_texture(strip.tex.tex, fb, strip.box + wf::origin(outer),
                glm::vec4(1.0f), OpenGL::TEXTURE_TRANSFORM_INVERT_Y);
        }
    }
}

// ---------------------------------------------------------------------------- the ring with no room around

once_edge_node_t::once_edge_node_t(const once_look_t& look) : node_t(false), look(look)
{
    this->look.ring_radius = 0;     // right into the corners of the screen
}

void once_edge_node_t::place(wf::geometry_t where)
{
    if ((where.width <= 4 * RESIZE_MARGIN) || (where.height <= 4 * RESIZE_MARGIN))
    {
        where = {0, 0, 0, 0};
    }

    if (where == box)
    {
        return;
    }

    wf::scene::damage_node(this, wf::region_t{box});
    box = where;
    wf::scene::damage_node(this, wf::region_t{box});
    if (parent())
    {
        wf::scene::update(shared_from_this(), wf::scene::update_flag::GEOMETRY);
    }
}

wf::region_t once_edge_node_t::edge() const
{
    const int m = RESIZE_MARGIN + 1;    // (the strips' corners are one higher)
    wf::region_t all{box};
    if ((box.width > 2 * m) && (box.height > 2 * m))
    {
        all ^= wf::region_t{wf::geometry_t{box.x + m, box.y + m, box.width - 2 * m, box.height - 2 * m}};
    }

    return all;
}

std::string once_edge_node_t::stringify() const
{
    return "just-this-once edge " + stringify_flags();
}

std::optional<wf::scene::input_node_t> once_edge_node_t::find_node_at(const wf::pointf_t&)
{
    return {};
}

namespace
{
class edge_instance_t : public wf::scene::simple_render_instance_t<once_edge_node_t>
{
  public:
    using simple_render_instance_t::simple_render_instance_t;

    void schedule_instructions(std::vector<wf::scene::render_instruction_t>& instructions,
        const wf::render_target_t& target, wf::region_t& damage) override
    {
        wf::region_t ours = damage & self->edge();
        if (!ours.empty())
        {
            instructions.push_back({.instance = this, .target = target, .damage = std::move(ours)});
        }
    }

    void render(const wf::render_target_t& target, const wf::region_t& region) override
    {
        self->render(target, region);
    }
};
}

void once_edge_node_t::gen_render_instances(std::vector<wf::scene::render_instance_uptr>& instances,
    wf::scene::damage_callback push_damage, wf::output_t *output)
{
    instances.push_back(std::make_unique<edge_instance_t>(this, push_damage, output));
}

void once_edge_node_t::render(const wf::render_target_t& fb, const wf::region_t& region)
{
    OpenGL::render_begin(fb);
    for (const auto& rect : region)
    {
        fb.logic_scissor(wlr_box_from_pixman_box(rect));
        ring.render(fb, look, box, 0, 0);
    }

    OpenGL::render_end();
}

once_popup_t::once_popup_t(wayfire_view view) : _view(view->weak_from_this())
{
    edge = std::make_shared<once_edge_node_t>(once_look_for(decoration_theme_t{true}.style()));
    wf::scene::add_front(view->get_surface_root_node(), edge);
    follow();
    sizes.set_timeout(250, [this] ()
    {
        follow();
        return true;
    });
}

once_popup_t::~once_popup_t()
{
    wf::scene::remove_child(edge);
}

void once_popup_t::follow()
{
    auto view = _view.lock();
    wlr_surface *surface = view ? view->get_wlr_surface() : nullptr;
    wf::output_t *output = view ? view->get_output() : nullptr;
    if (!surface || !output)
    {
        return edge->place({0, 0, 0, 0});
    }

    const auto screen = output->get_screen_size();
    const wf::dimensions_t size{surface->current.width, surface->current.height};
    const bool large = 3LL * size.width * size.height > 1LL * screen.width * screen.height;
    edge->place(large ? wf::geometry_t{0, 0, size.width, size.height} : wf::geometry_t{0, 0, 0, 0});
}

// ---------------------------------------------------------------------------- the chip on the screen

std::string once_label()
{
    auto option = wf::get_core().config.get_option("zirah-decoration/once_label");
    return option ? option->get_value_str() : std::string("Just this once");
}

once_chip_node_t::once_chip_node_t(wayfire_toplevel_view view, const once_look_t& look,
    const std::string& once) : node_t(false), _view(view->weak_from_this()), look(look), once(once),
    label(once_label())
{}

void once_chip_node_t::place(wf::geometry_t bar, int inset)
{
    wf::geometry_t now{0, 0, 0, 0};
    bool with_words = false;
    if ((bar.width > 0) && (bar.height > 0))
    {
        // The words only where the title keeps some room beside them; in a
        // small window the hourglass alone, and nothing over the window buttons.
        // src/ui/TitleBar.qml goes by the same numbers.
        const int full = once_chip_width(look, label);
        with_words = !label.empty() && (bar.width >= std::max(260, full + 110));
        const int width = with_words ? full : once_chip_width(look, "");
        if (bar.width >= width + 100)
        {
            const int height = std::min(ONCE_CHIP_HEIGHT, bar.height - 6);
            now = {desktop_right_to_left() ? bar.x + inset : bar.x + bar.width - inset - width,
                bar.y + (bar.height - height) / 2, width, height};
        }
    }

    if ((now == box) && (with_words == words) && !painted.stale)
    {
        return;
    }

    wf::scene::damage_node(this, wf::region_t{box});
    painted.stale |= (wf::dimensions(now) != wf::dimensions(box)) || (with_words != words);
    box   = now;
    words = with_words;
    wf::scene::damage_node(this, wf::region_t{box});
    if (parent())
    {
        // It may have come under the pointer, or left it
        wf::scene::update(shared_from_this(),
            wf::scene::update_flag::GEOMETRY | wf::scene::update_flag::INPUT_STATE);
    }
}

void once_chip_node_t::set_label(const std::string& to)
{
    if (to != label)
    {
        label = to;
        painted.stale = true;
    }
}

std::string once_chip_node_t::stringify() const
{
    return "just-this-once chip " + stringify_flags();
}

std::optional<wf::scene::input_node_t> once_chip_node_t::find_node_at(const wf::pointf_t& at)
{
    auto view = _view.lock();
    if (view && view->is_mapped() && (box & at))
    {
        return wf::scene::input_node_t{
            .node = this,
            .local_coords = at,
        };
    }

    return {};
}

namespace
{
class chip_instance_t : public wf::scene::simple_render_instance_t<once_chip_node_t>
{
  public:
    using simple_render_instance_t::simple_render_instance_t;

    void schedule_instructions(std::vector<wf::scene::render_instruction_t>& instructions,
        const wf::render_target_t& target, wf::region_t& damage) override
    {
        wf::region_t ours = damage & self->get_bounding_box();
        if (!ours.empty())
        {
            instructions.push_back({.instance = this, .target = target, .damage = std::move(ours)});
        }
    }

    void render(const wf::render_target_t& target, const wf::region_t& region) override
    {
        self->render(target, region);
    }
};
}

void once_chip_node_t::gen_render_instances(std::vector<wf::scene::render_instance_uptr>& instances,
    wf::scene::damage_callback push_damage, wf::output_t *output)
{
    instances.push_back(std::make_unique<chip_instance_t>(this, push_damage, output));
}

void once_chip_node_t::render(const wf::render_target_t& fb, const wf::region_t& region)
{
    OpenGL::render_begin(fb);
    if (painted.stale || (painted.scale != fb.scale))
    {
        const int w  = std::max(1, (int)std::lround(box.width * fb.scale));
        const int h  = std::max(1, (int)std::lround(box.height * fb.scale));
        auto surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        auto cr = cairo_create(surface);
        cairo_scale(cr, w / (double)box.width, h / (double)box.height);
        paint_once_chip(cr, look, words ? label : "", box.width, box.height, state());
        cairo_destroy(cr);
        cairo_surface_flush(surface);
        cairo_surface_upload_to_texture(surface, painted.tex);
        cairo_surface_destroy(surface);
        painted.scale = fb.scale;
        painted.stale = false;
    }

    for (const auto& rect : region)
    {
        fb.logic_scissor(wlr_box_from_pixman_box(rect));
        OpenGL::render_texture(painted.tex.tex, fb, box, glm::vec4(1.0f), OpenGL::TEXTURE_TRANSFORM_INVERT_Y);
    }

    OpenGL::render_end();
}

chip_state_t once_chip_node_t::state() const
{
    return !inside ? chip_state_t::REST : pressed ? chip_state_t::PRESSED : chip_state_t::HOVER;
}

void once_chip_node_t::set_state(bool is_inside, bool is_pressed)
{
    const auto before = state();
    inside  = is_inside;
    pressed = is_pressed;
    if (state() != before)
    {
        painted.stale = true;
        wf::scene::damage_node(this, wf::region_t{box});
    }
}

void once_chip_node_t::clicked()
{
    auto view = _view.lock();
    if (!view || !view->get_output())
    {
        return;
    }

    // From the window's surface to its screen: what the frame is drawn at
    const auto at = view->get_surface_root_node()->to_global(wf::pointf_t{(double)box.x, (double)box.y});
    zirah_once::chip_signal ev;
    ev.once   = once;
    ev.output = view->get_output()->handle->name;
    ev.box    = {(int)std::round(at.x), (int)std::round(at.y), box.width, box.height};
    wf::get_core().emit(&ev);
}

void once_chip_node_t::handle_pointer_enter(wf::pointf_t at)
{
    wf::get_core().set_cursor("default");
    set_state(box & at, pressed);
}

void once_chip_node_t::handle_pointer_leave()
{
    set_state(false, false);
}

void once_chip_node_t::handle_pointer_motion(wf::pointf_t at, uint32_t)
{
    // (A button held down keeps the pointer here wherever it goes)
    set_state(box & at, pressed);
}

void once_chip_node_t::handle_pointer_button(const wlr_pointer_button_event& ev)
{
    if (ev.button != BTN_LEFT)
    {
        return;
    }

    // (Wayfire lets go of the button itself when something else takes the
    // pointer, with no device in the event: that's no click)
    const bool click = pressed && inside && ev.pointer && (ev.state == WL_POINTER_BUTTON_STATE_RELEASED);
    set_state(inside, ev.state == WL_POINTER_BUTTON_STATE_PRESSED);
    if (click)
    {
        clicked();
    }
}

void once_chip_node_t::handle_touch_down(uint32_t, int finger_id, wf::pointf_t at)
{
    if (finger_id == 0)
    {
        set_state(box & at, true);
    }
}

void once_chip_node_t::handle_touch_motion(uint32_t, int finger_id, wf::pointf_t at)
{
    if (finger_id == 0)
    {
        set_state(box & at, pressed);
    }
}

void once_chip_node_t::handle_touch_up(uint32_t, int finger_id, wf::pointf_t)
{
    if (finger_id == 0)
    {
        const bool tap = pressed && inside;
        set_state(false, false);
        if (tap)
        {
            clicked();
        }
    }
}
}
}
