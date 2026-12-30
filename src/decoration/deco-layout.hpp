#pragma once

#include <functional>
#include <vector>
#include <wayfire/region.hpp>
#include "deco-button.hpp"

namespace wf
{
namespace decor
{
static constexpr uint32_t DECORATION_AREA_RENDERABLE_BIT = (1 << 16);
static constexpr uint32_t DECORATION_AREA_RESIZE_BIT     = (1 << 17);
static constexpr uint32_t DECORATION_AREA_MOVE_BIT = (1 << 18);


/** Different types of areas around the decoration */
enum decoration_area_type_t
{
    DECORATION_AREA_MOVE          = DECORATION_AREA_MOVE_BIT,
    DECORATION_AREA_TITLE         =
        DECORATION_AREA_MOVE_BIT | DECORATION_AREA_RENDERABLE_BIT,
    DECORATION_AREA_BUTTON        = DECORATION_AREA_RENDERABLE_BIT,
    DECORATION_AREA_RESIZE_LEFT   = WLR_EDGE_LEFT | DECORATION_AREA_RESIZE_BIT,
    DECORATION_AREA_RESIZE_RIGHT  = WLR_EDGE_RIGHT | DECORATION_AREA_RESIZE_BIT,
    DECORATION_AREA_RESIZE_TOP    = WLR_EDGE_TOP | DECORATION_AREA_RESIZE_BIT,
    DECORATION_AREA_RESIZE_BOTTOM = WLR_EDGE_BOTTOM | DECORATION_AREA_RESIZE_BIT,
    /* The Window word after the buttons (drawn with the title) */
    DECORATION_AREA_MENU          = (1 << 19),
};

/**
 * Represents an area of the decoration which reacts to input events.
 */
struct decoration_area_t
{
  public:
    /**
     * Initialize a new decoration area with the given type and geometry
     */
    decoration_area_t(decoration_area_type_t type, wf::geometry_t g);

    /**
     * Initialize a new decoration area holding a button.
     *
     * @param g The geometry of the button.
     * @param hit Where a click counts: around the button too.
     * @param damage_callback Callback to execute when button needs repaint.
     * @param theme The theme to use for the button.
     */
    decoration_area_t(wf::geometry_t g, wf::geometry_t hit,
        std::function<void(wlr_box)> damage_callback,
        const decoration_theme_t& theme);

    /** @return The geometry of the decoration area, relative to the layout */
    wf::geometry_t get_geometry() const;

    /** @return Where the pointer is on the area: a button's reaches around it */
    wf::geometry_t get_hit_geometry() const;

    /** @return The area's button, if the area is a button. Otherwise UB */
    button_t& as_button();

    /** @return The type of the decoration area */
    decoration_area_type_t get_type() const;

  private:
    decoration_area_type_t type;
    wf::geometry_t geometry{};
    wf::geometry_t hit{};

    /* For buttons only */
    std::unique_ptr<button_t> button;
};


/**
 * Action which needs to be taken in response to an input event
 */
enum decoration_layout_action_t
{
    DECORATION_ACTION_NONE            = 0,
    /* Drag actions */
    DECORATION_ACTION_MOVE            = 1,
    DECORATION_ACTION_RESIZE          = 2,
    /* Button actions */
    DECORATION_ACTION_CLOSE           = 3,
    DECORATION_ACTION_TOGGLE_MAXIMIZE = 4,
    DECORATION_ACTION_MINIMIZE        = 5,
    /* The window's menu (the shell's Window card), at `at` */
    DECORATION_ACTION_MENU            = 6,
    /* The Arrange card under the maximize button, `box` (src/decoration/arrange.hpp) */
    DECORATION_ACTION_ARRANGE         = 7,
};

/**
 * The person's first language is read from the right: window buttons are on
 * the right then, and what sits at the end of a title bar on the left.
 */
bool desktop_right_to_left();

class decoration_theme_t;
/**
 * Manages the layout of the decorations, i.e positioning of the title,
 * buttons, etc.
 *
 * Also dispatches the input events to the appropriate place.
 */
class decoration_layout_t
{
  public:
    /**
     * Create a new decoration layout for the given theme.
     * When the theme changes, the decoration layout needs to be created again.
     *
     * @param damage_callback The function to be called when a part of the
     * layout needs a repaint.
     */
    decoration_layout_t(const decoration_theme_t& theme,
        std::function<void(wlr_box)> damage_callback);

    /**
     * Regenerate the layout for a decoration of the given size, whose
     * visible frame is inset by @pad (the invisible resize margin).
     */
    void resize(int width, int height, int pad);

    /** Show the buttons in their focused or unfocused look */
    void set_active(bool active);

    /**
     * @return The decoration areas which need to be rendered, in top to bottom
     *  order.
     */
    std::vector<nonstd::observer_ptr<decoration_area_t>> get_renderable_areas();

    /** @return The combined region of all layout areas */
    wf::region_t calculate_region() const;

    struct action_response_t
    {
        decoration_layout_action_t action;
        /* For resizing action, determine the edges for resize request */
        uint32_t edges;
        /* For the menu: where it opens, in the decoration's coordinates */
        wf::point_t at{0, 0};
        /* For Arrange: the maximize button and the room around it */
        wf::geometry_t box{0, 0, 0, 0};
    };

    /** Handle motion event to (x, y) relative to the decoration */
    action_response_t handle_motion(int x, int y);

    /**
     * Handle press or release event.
     * @param pressed Whether the event is a press(true) or release(false)
     *  event.
     * @return The action which needs to be carried out in response to this
     *  event.
     */
    action_response_t handle_press_event(bool pressed = true);

    /**
     * Handle focus lost event.
     */
    void handle_focus_lost();

    /**
     * A right click: the window's menu at the pointer when it's on the title
     * row; on the maximize button, the Arrange card.
     */
    action_response_t handle_menu_click();

    /**
     * The pointer rested on the maximize button (0.45 s) or pressed it long
     * (0.5 s): the Arrange card, under that box (the board SnapLayoutsA).
     * A click still maximizes, card or not.
     */
    std::function<void(wf::geometry_t)> arrange_asked;

  private:
    const int titlebar_size;
    const int outline;
    const int button_size;
    const decoration_theme_t& theme;

    std::function<void(wlr_box)> damage_callback;

    std::vector<std::unique_ptr<decoration_area_t>> layout_areas;

    bool is_grabbed = false;
    /* Position where the grab has started */
    wf::point_t grab_origin;
    /* Last position of the input */
    std::optional<wf::point_t> current_input;
    /* double-click timer */
    wf::wl_timer<false> timer;
    bool double_click_at_release = false;
    /* Resting on the maximize button, or pressing it long: the Arrange card */
    wf::wl_timer<false> arrange_timer;
    bool arrange_held = false;      // the long press opened it: its release doesn't maximize
    bool is_maximize(nonstd::observer_ptr<decoration_area_t> area) const;
    void arrange_after(int ms, wf::geometry_t box, bool held);

    /** Create the buttons, left to right from @origin of the title bar */
    void create_buttons(wf::point_t origin, int width);

    /** Calculate resize edges based on @current_input */
    uint32_t calculate_resize_edges() const;
    /** Update the cursor based on @current_input */
    void update_cursor() const;

    /**
     * Find the layout area at the given coordinates, if any
     * @return The layout area or null on failure
     */
    nonstd::observer_ptr<decoration_area_t> find_area_at(std::optional<wf::point_t> point);

    /** Unset hover state of hovered button at @position, if any */
    void unset_hover(std::optional<wf::point_t> position);
};
}
}
