#include "deco-layout.hpp"
#include "deco-theme.hpp"
#include <cstdlib>
#include <wayfire/core.hpp>
#include <wayfire/nonstd/reverse.hpp>
#include <wayfire/nonstd/wlroots-full.hpp>
#include <wayfire/util.hpp>


namespace wf
{
namespace decor
{
/**
 * Represents an area of the decoration which reacts to input events.
 */
decoration_area_t::decoration_area_t(decoration_area_type_t type, wf::geometry_t g)
{
    this->type     = type;
    this->geometry = g;
    this->hit = g;

    assert(type != DECORATION_AREA_BUTTON);
}

/**
 * Initialize a new decoration area holding a button
 */
decoration_area_t::decoration_area_t(wf::geometry_t g, wf::geometry_t hit,
    std::function<void(wlr_box)> damage_callback,
    const decoration_theme_t& theme)
{
    this->type     = DECORATION_AREA_BUTTON;
    this->geometry = g;
    this->hit = hit;

    this->button = std::make_unique<button_t>(theme,
        std::bind(damage_callback, g));
}

wf::geometry_t decoration_area_t::get_geometry() const
{
    return geometry;
}

wf::geometry_t decoration_area_t::get_hit_geometry() const
{
    return hit;
}

button_t& decoration_area_t::as_button()
{
    assert(button);

    return *button;
}

decoration_area_type_t decoration_area_t::get_type() const
{
    return type;
}

decoration_layout_t::decoration_layout_t(const decoration_theme_t& th,
    std::function<void(wlr_box)> callback) :

    titlebar_size(th.get_title_height()),
    outline(th.get_outline()),
    button_size(th.style().button_size),
    theme(th),
    damage_callback(callback)
{}

// The person's first language is read from the right (Urdu, Pashto): Zirah's
// own windows are turned round then (src/language), with their buttons on the
// right, so other apps' frames have them there too.
bool desktop_right_to_left()
{
    static const bool rtl = [] {
        std::string first;
        for (const char *v : {"LANGUAGE", "LC_ALL", "LANG"})
        {
            const char *s = getenv(v);
            if (s && *s) { first = s; break; }
        }
        first = first.substr(0, first.find_first_of(":_.@"));
        for (const char *code : {"ur", "ps", "ar", "fa", "he", "yi", "sd", "ug", "dv", "ckb"})
        {
            if (first == code) return true;
        }
        return false;
    }();
    return rtl;
}

void decoration_layout_t::create_buttons(wf::point_t origin, int width)
{
    // Zirah puts the window buttons on the left: close, minimize, maximize;
    // on the right, close outermost, for a language read from the right.
    std::vector<button_type_t> buttons;
    for (auto type : {BUTTON_CLOSE, BUTTON_MINIMIZE, BUTTON_TOGGLE_MAXIMIZE})
    {
        if (theme.button_flags & type)
        {
            buttons.push_back(type);
        }
    }

    const auto& st = theme.style();
    wf::geometry_t g = {
        origin.x + st.button_left,
        origin.y + (titlebar_size - button_size) / 2,
        button_size, button_size,
    };
    const bool rtl = desktop_right_to_left();
    if (rtl)
    {
        g.x = origin.x + width - st.button_left - button_size;
    }

    for (auto type : buttons)
    {
        // A click counts in the space around the button too: half of what's
        // between two, and nearly the bar's height (src/ui/WindowButtons.qml)
        const wf::geometry_t hit = {
            g.x - st.button_gap / 2, origin.y + 2,
            button_size + st.button_gap, titlebar_size - 4,
        };
        this->layout_areas.push_back(std::make_unique<decoration_area_t>(g, hit, damage_callback, theme));
        this->layout_areas.back()->as_button().set_button_type(type);
        g.x += (rtl ? -1 : 1) * (button_size + st.button_gap);
    }
}

void decoration_layout_t::set_active(bool active)
{
    for (auto& area : layout_areas)
    {
        if (area->get_type() == DECORATION_AREA_BUTTON)
        {
            area->as_button().set_active(active);
        }
    }
}

/** Regenerate layout using the new size */
void decoration_layout_t::resize(int width, int height, int pad)
{
    this->layout_areas.clear();
    // The visible frame, inside the invisible resize margin
    const wf::geometry_t v = {pad, pad, width - 2 * pad, height - 2 * pad};
    if (this->titlebar_size > 0)
    {
        // Buttons first, so they win hit tests over the title bar; then the
        // Window word after them (the theme draws it with the title)
        create_buttons({v.x + outline, v.y + outline}, v.width - 2 * outline);
        if (const int ww = theme.menu_word_width(); ww > 0)
        {
            const int inner = v.width - 2 * outline;
            const int wx    = desktop_right_to_left() ? inner - theme.buttons_extent() - ww : theme.buttons_extent();
            this->layout_areas.push_back(std::make_unique<decoration_area_t>(
                DECORATION_AREA_MENU, wf::geometry_t{v.x + outline + wx, v.y + outline, ww, titlebar_size}));
        }

        this->layout_areas.push_back(std::make_unique<decoration_area_t>(
            DECORATION_AREA_TITLE, wf::geometry_t{v.x + outline, v.y + outline,
                v.width - 2 * outline, titlebar_size}));
    }

    // Resize edges: the outline plus the invisible margin. Where two meet,
    // the corner resizes both ways.
    const int r = pad + outline;
    this->layout_areas.push_back(std::make_unique<decoration_area_t>(
        DECORATION_AREA_RESIZE_LEFT, wf::geometry_t{0, 0, r, height}));
    this->layout_areas.push_back(std::make_unique<decoration_area_t>(
        DECORATION_AREA_RESIZE_RIGHT, wf::geometry_t{width - r, 0, r, height}));
    this->layout_areas.push_back(std::make_unique<decoration_area_t>(
        DECORATION_AREA_RESIZE_TOP, wf::geometry_t{0, 0, width, r}));
    this->layout_areas.push_back(std::make_unique<decoration_area_t>(
        DECORATION_AREA_RESIZE_BOTTOM, wf::geometry_t{0, height - r, width, r}));
}

/**
 * @return The decoration areas which need to be rendered, in top to bottom
 *  order.
 */
std::vector<nonstd::observer_ptr<decoration_area_t>> decoration_layout_t::get_renderable_areas()
{
    std::vector<nonstd::observer_ptr<decoration_area_t>> renderable;
    for (auto& area : layout_areas)
    {
        if (area->get_type() & DECORATION_AREA_RENDERABLE_BIT)
        {
            renderable.push_back({area});
        }
    }

    return renderable;
}

wf::region_t decoration_layout_t::calculate_region() const
{
    wf::region_t r{};
    for (auto& area : layout_areas)
    {
        auto g = area->get_geometry();
        if ((g.width > 0) && (g.height > 0))
        {
            r |= g;
        }
    }

    return r;
}

void decoration_layout_t::unset_hover(std::optional<wf::point_t> position)
{
    auto area = find_area_at(position);
    if (area && (area->get_type() == DECORATION_AREA_BUTTON))
    {
        area->as_button().set_hover(false);
    }
}

// How long the pointer rests on the maximize button, or presses it, before the Arrange card opens
static constexpr int ARRANGE_REST_MS  = 450;
static constexpr int ARRANGE_PRESS_MS = 500;

bool decoration_layout_t::is_maximize(nonstd::observer_ptr<decoration_area_t> area) const
{
    return area && (area->get_type() == DECORATION_AREA_BUTTON) &&
           (area->as_button().get_button_type() == BUTTON_TOGGLE_MAXIMIZE);
}

void decoration_layout_t::arrange_after(int ms, wf::geometry_t box, bool held)
{
    arrange_timer.disconnect();
    arrange_timer.set_timeout(ms, [this, box, held] ()
    {
        arrange_held = held;
        if (arrange_asked)
        {
            arrange_asked(box);
        }
    });
}

decoration_layout_t::action_response_t decoration_layout_t::handle_menu_click()
{
    auto area = find_area_at(current_input);
    // On the maximize button: the Arrange card, at once
    if (current_input && is_maximize(area))
    {
        arrange_timer.disconnect();
        action_response_t r{DECORATION_ACTION_ARRANGE, 0};
        r.box = area->get_hit_geometry();
        return r;
    }

    if (!current_input || !area || !((area->get_type() == DECORATION_AREA_TITLE) ||
        (area->get_type() == DECORATION_AREA_MENU)))
    {
        return {DECORATION_ACTION_NONE, 0};
    }

    action_response_t r{DECORATION_ACTION_MENU, 0};
    r.at = *current_input;
    return r;
}

/** Handle motion event to (x, y) relative to the decoration */
decoration_layout_t::action_response_t decoration_layout_t::handle_motion(
    int x, int y)
{
    auto previous_area = find_area_at(current_input);
    auto current_area  = find_area_at(wf::point_t{x, y});

    // A move starts once the pointer has gone 3 px from a press on the title,
    // as in Zirah's own title bars, so a hand that shifts during a double
    // click still maximizes. Wherever the pointer is by then: a quick drag
    // down from a slim title is already below it at its first step. The move
    // takes the release, so a double click waiting for it is dropped: left
    // set, a later click on the title toggled maximize on its own.
    auto begin_area = is_grabbed ? find_area_at(grab_origin) : nullptr;
    if (begin_area && (begin_area->get_type() & DECORATION_AREA_MOVE_BIT) &&
        ((std::abs(x - grab_origin.x) > 3) || (std::abs(y - grab_origin.y) > 3)))
    {
        is_grabbed = false;
        double_click_at_release = false;
        arrange_timer.disconnect();
        return {DECORATION_ACTION_MOVE, 0};
    }

    if (previous_area != current_area)
    {
        unset_hover(current_input);
        if (current_area && (current_area->get_type() == DECORATION_AREA_BUTTON))
        {
            current_area->as_button().set_hover(true);
        }

        // Resting on the maximize button opens the Arrange card; passing over
        // it doesn't, nor does anything while a button is down (a drag)
        if (!arrange_held)
        {
            arrange_timer.disconnect();
        }

        if (!is_grabbed && is_maximize(current_area))
        {
            arrange_after(ARRANGE_REST_MS, current_area->get_hit_geometry(), false);
        }
    }

    this->current_input = {x, y};
    update_cursor();

    return {DECORATION_ACTION_NONE, 0};
}

/**
 * Handle press or release event.
 * @param pressed Whether the event is a press(true) or release(false)
 *  event.
 * @return The action which needs to be carried out in response to this
 *  event.
 * */
decoration_layout_t::action_response_t decoration_layout_t::handle_press_event(
    bool pressed)
{
    if (pressed)
    {
        auto area = find_area_at(current_input);
        if (area && (area->get_type() & DECORATION_AREA_MOVE_BIT))
        {
            if (timer.is_connected())
            {
                double_click_at_release = true;
                timer.disconnect();     // a third click starts a new pair
            } else
            {
                timer.set_timeout(300, [] () { return false; });
            }
        }

        if (area && (area->get_type() & DECORATION_AREA_RESIZE_BIT))
        {
            return {DECORATION_ACTION_RESIZE, calculate_resize_edges()};
        }

        if (area && (area->get_type() == DECORATION_AREA_BUTTON))
        {
            area->as_button().set_pressed(true);
        }

        // A press on the maximize button held 0.5 s opens the Arrange card
        // (a touchpad's, a finger's); its release then doesn't maximize
        arrange_timer.disconnect();
        arrange_held = false;
        if (is_maximize(area))
        {
            arrange_after(ARRANGE_PRESS_MS, area->get_hit_geometry(), true);
        }

        is_grabbed  = true;
        grab_origin = current_input.value_or(wf::point_t{0, 0});
    }

    if (!pressed && double_click_at_release)
    {
        // The press is over, so the grab is too: left set, the next pointer
        // motion over the title (button up) started a move and the window
        // stuck to the pointer until the next click (11 Dec 2026).
        double_click_at_release = false;
        is_grabbed = false;
        return {DECORATION_ACTION_TOGGLE_MAXIMIZE, 0};
    } else if (!pressed && is_grabbed)
    {
        is_grabbed = false;
        auto begin_area = find_area_at(grab_origin);
        auto end_area   = find_area_at(current_input);
        arrange_timer.disconnect();
        if (arrange_held)
        {
            arrange_held = false;
            if (begin_area && (begin_area->get_type() == DECORATION_AREA_BUTTON))
            {
                begin_area->as_button().set_pressed(false);
            }

            return {DECORATION_ACTION_NONE, 0};
        }

        if (begin_area && (begin_area->get_type() == DECORATION_AREA_MENU) && (begin_area == end_area))
        {
            const auto g = begin_area->get_geometry();
            action_response_t r{DECORATION_ACTION_MENU, 0};
            r.at = desktop_right_to_left() ? wf::point_t{g.x + g.width, g.y + g.height} : wf::point_t{g.x, g.y + g.height};
            return r;
        }

        if (begin_area && (begin_area->get_type() == DECORATION_AREA_BUTTON))
        {
            begin_area->as_button().set_pressed(false);
            if (end_area && (begin_area == end_area))
            {
                switch (begin_area->as_button().get_button_type())
                {
                  case BUTTON_CLOSE:
                    return {DECORATION_ACTION_CLOSE, 0};

                  case BUTTON_TOGGLE_MAXIMIZE:
                    return {DECORATION_ACTION_TOGGLE_MAXIMIZE, 0};

                  case BUTTON_MINIMIZE:
                    return {DECORATION_ACTION_MINIMIZE, 0};

                  default:
                    break;
                }
            }
        }
    }

    return {DECORATION_ACTION_NONE, 0};
}

/**
 * Find the layout area at the given coordinates, if any
 * @return The layout area or null on failure
 */
nonstd::observer_ptr<decoration_area_t> decoration_layout_t::find_area_at(std::optional<wf::point_t> point)
{
    if (!point)
    {
        return nullptr;
    }

    for (auto& area : this->layout_areas)
    {
        if (area->get_hit_geometry() & *point)
        {
            return {area};
        }
    }

    return nullptr;
}

/** Calculate resize edges based on @current_input */
uint32_t decoration_layout_t::calculate_resize_edges() const
{
    if (!this->current_input.has_value())
    {
        return 0;
    }

    uint32_t edges = 0;
    for (auto& area : layout_areas)
    {
        if (area->get_geometry() & *this->current_input)
        {
            if (area->get_type() & DECORATION_AREA_RESIZE_BIT)
            {
                edges |= (area->get_type() & ~DECORATION_AREA_RESIZE_BIT);
            }
        }
    }

    return edges;
}

/** Update the cursor based on @current_input */
void decoration_layout_t::update_cursor() const
{
    uint32_t edges   = calculate_resize_edges();
    auto cursor_name = edges > 0 ?
        wlr_xcursor_get_resize_name((wlr_edges)edges) : "default";
    wf::get_core().set_cursor(cursor_name);
}

void decoration_layout_t::handle_focus_lost()
{
    arrange_timer.disconnect();
    arrange_held = false;
    if (is_grabbed)
    {
        this->is_grabbed = false;
        auto area = find_area_at(grab_origin);
        if (area && (area->get_type() == DECORATION_AREA_BUTTON))
        {
            area->as_button().set_pressed(false);
        }
    }

    this->unset_hover(current_input);
    // The pointer comes back somewhere new (the window may have moved under it):
    // resting on the maximize button again must start its wait again
    this->current_input.reset();
}
}
}
