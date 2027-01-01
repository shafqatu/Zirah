#pragma once

// Windows keep the sizes their apps allow (31 Dec 2026): the rules alone, with
// nothing of Wayfire's, so the tests (tests/tst_sizes.cpp) can play every case.
//
// An app tells the desktop the least and the most its window may be
// (xdg_toplevel's set_min_size and set_max_size: Qt's minimumWidth and the
// like, GTK's, Firefox's, an X11 program's size hints through
// xwayland-satellite). Wayfire 0.9.0 passes them on but keeps neither: its
// resize plugin (Super+right-drag, and the edges, which ask it too) shrank
// Control Panel to 200 × 290 points and Notes to 124 wide, and a Zirah app
// drawn smaller than its least lays its parts over each other (Ludo's buttons
// over its cards). So every size the desktop asks of a window goes through
// clamp() first, whoever asks: a drag, Super+arrows, Arrange, a screen whose
// size changed (desktop.cpp, as Wayfire starts the change).
//   - A window that floats keeps the edge a drag doesn't move (its gravity):
//     the left edge dragged past the least stops there, and the window doesn't
//     slide along.
//   - A snapped or maximized one keeps the screen edge it's against and grows
//     toward the middle, staying on the screen when it fits; one that may not
//     be as big as its part sits in the middle of it.
//   - A full-screen one is left alone (desktop.cpp): it covers its screen.
//
// Arrange puts a window beside the snapped windows already there with
// make_room() (arrange.cpp). The rule (docs/design.md, Arrange): a window never
// gets less than its least, so when that's more than its part, the line
// between it and its neighbour moves.
//   1. A neighbour that already reaches into the part (it couldn't be as
//      narrow as its own part) keeps what it took; the window gets the rest.
//   2. When the rest is less than the window's least, the neighbours in its
//      way give way, the one toward the middle of the screen first, down to
//      their own least and never below the card's smallest part (460 × 340,
//      src/shell/Arrange.js).
//   3. Only what's still missing then makes the two overlap: the window keeps
//      its least (clamp) and lies over the edge of its neighbour.
// Side by side the windows share the width, stacked the height; each the
// same way.

#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstdlib>
#include <string_view>
#include <vector>

namespace zirah_sizes
{
// The edges a window is snapped against: wlroots' WLR_EDGE_*
constexpr uint32_t TOP    = 1;
constexpr uint32_t BOTTOM = 2;
constexpr uint32_t LEFT   = 4;
constexpr uint32_t RIGHT  = 8;
constexpr uint32_t ALL    = TOP | BOTTOM | LEFT | RIGHT;

// The card's smallest part (src/shell/Arrange.js: MIN_W, MIN_H): a neighbour
// never gives way below it
constexpr int FLOOR_WIDTH  = 460;
constexpr int FLOOR_HEIGHT = 340;

// Edges that meet, give or take rounding
constexpr int NEAR = 2;

struct box_t
{
    int x = 0, y = 0, width = 0, height = 0;

    int right() const
    {
        return x + width;
    }

    int bottom() const
    {
        return y + height;
    }

    bool operator ==(const box_t&) const = default;
};

// A Windows program's least (0.9.14). Wine's Wayland driver tells the desktop
// the least and the most only for a window that may not be resized (both its
// size); one that may be says none, so a Windows program could be dragged down
// to a strip. So a window of Zirah's Windows apps (app id
// zirah.windows.<app>.<program>, src/windows/CONTRACT.md: every Windows
// program's, Open once's too) that says no least at all is given this one, in
// points like every least, and never more than a most it says. Every other
// app keeps what it says, none included.
constexpr int WINDOWS_LEAST_WIDTH  = 320;
constexpr int WINDOWS_LEAST_HEIGHT = 200;

inline bool windows_program(std::string_view app_id)
{
    return app_id.starts_with("zirah.windows.");
}

/** An app's least as the desktop keeps it (its surface's, 0 for none): a
 *  Windows program's floor when it says none */
inline void least_for(std::string_view app_id, int& min_width, int& min_height, int max_width, int max_height)
{
    if ((min_width > 0) || (min_height > 0) || !windows_program(app_id))
    {
        return;
    }

    min_width  = max_width > 0 ? std::min(WINDOWS_LEAST_WIDTH, max_width) : WINDOWS_LEAST_WIDTH;
    min_height = max_height > 0 ? std::min(WINDOWS_LEAST_HEIGHT, max_height) : WINDOWS_LEAST_HEIGHT;
}

/** The least and the most a window may be, its frame included; 0: none */
struct limits_t
{
    int min_width = 0, min_height = 0, max_width = 0, max_height = 0;
};

/** An app's least and most (its surface's, 0 for none) with its frame around them */
inline limits_t with_frame(int min_width, int min_height, int max_width, int max_height, int frame_width,
    int frame_height)
{
    limits_t l;
    l.min_width  = min_width > 0 ? min_width + frame_width : 0;
    l.min_height = min_height > 0 ? min_height + frame_height : 0;
    l.max_width  = max_width > 0 ? max_width + frame_width : 0;
    l.max_height = max_height > 0 ? max_height + frame_height : 0;
    return l;
}

/** One length within least..most (a most below the least is no most: the least wins) */
inline int within(int length, int least, int most)
{
    if ((most > 0) && (most >= least))
    {
        length = std::min(length, most);
    }

    return least > 0 ? std::max(length, least) : length;
}

namespace detail
{
// One way of clamp(): along x (edges LEFT, RIGHT) or y (TOP, BOTTOM)
inline void clamp_along(int& pos, int& length, int least, int most, uint32_t gravity, uint32_t tiled,
    uint32_t start_edge, uint32_t end_edge, int area_pos, int area_length)
{
    const int asked_pos = pos, asked_length = length;
    length = within(length, least, most);
    if (length == asked_length)
    {
        return;
    }

    if (!tiled)
    {
        // The edge a drag doesn't move stays
        pos = (gravity & end_edge) ? asked_pos + asked_length - length : asked_pos;
        return;
    }

    if (length > asked_length)
    {
        // From the screen edge it's against, toward the middle
        pos = ((tiled & end_edge) && !(tiled & start_edge)) ? asked_pos + asked_length - length : asked_pos;
    } else
    {
        pos = asked_pos + (asked_length - length) / 2;
    }

    // On the screen when it fits; one that doesn't keeps its top or left on it
    if (area_length > 0)
    {
        pos = std::max(area_pos, std::min(pos, area_pos + area_length - length));
    }
}
}

/**
 * What a window asked to be (or was given) becomes within its limits.
 * gravity: the edges a drag doesn't move (WLR_EDGE_*); tiled: the screen edges
 * it's snapped against, 0 for a window that floats; area: the screen's free
 * area on the window's desktop, which a snapped one stays in when it fits.
 * A box of no size (the app picks its own) is left as it is.
 */
inline box_t clamp(box_t asked, const limits_t& l, uint32_t gravity, uint32_t tiled, box_t area = {})
{
    if ((asked.width <= 0) || (asked.height <= 0))
    {
        return asked;
    }

    box_t b = asked;
    detail::clamp_along(b.x, b.width, l.min_width, l.max_width, gravity, tiled, LEFT, RIGHT, area.x, area.width);
    detail::clamp_along(b.y, b.height, l.min_height, l.max_height, gravity, tiled, TOP, BOTTOM, area.y,
        area.height);
    return b;
}

/** A snapped window beside the one being placed */
struct other_t
{
    box_t box;
    limits_t limits;
    bool resizable = true;     // (one that may not be resized never gives way)
};

/** Where make_room() puts the window, and its neighbours after (in the order given) */
struct room_t
{
    box_t box;
    std::vector<box_t> others;
};

namespace detail
{
inline int overlap(int a0, int a1, int b0, int b1)
{
    return std::max(0, std::min(a1, b1) - std::max(a0, b0));
}

// Side by side: their heights share at least half the smaller one's
inline bool side_by_side(const box_t& a, const box_t& b)
{
    const int shared = overlap(a.y, a.bottom(), b.y, b.bottom());
    return (shared > 0) && (2 * shared >= std::min(a.height, b.height));
}

inline box_t turned(const box_t& b)
{
    return {b.y, b.x, b.height, b.width};
}

inline limits_t turned(const limits_t& l)
{
    return {l.min_height, l.min_width, l.max_height, l.max_width};
}

// make_room() across (x); down (y) is the same on turned boxes
inline void room_across(box_t& part, int least, std::vector<other_t>& others, const box_t& area, int floor)
{
    int start = part.x, end = part.right();
    const int middle = part.x + part.width / 2;

    // 1. A neighbour that already reaches into the part keeps what it took (one
    //    that lies mostly in the part is in it, not beside it: the window covers it)
    for (const other_t& o : others)
    {
        if (!side_by_side(part, o.box))
        {
            continue;
        }

        const int in = overlap(part.x, part.right(), o.box.x, o.box.right());
        if ((in == 0) || (2 * in >= part.width) || (2 * in >= o.box.width))
        {
            continue;
        }

        if (o.box.x + o.box.width / 2 < middle)
        {
            start = std::max(start, o.box.right());
        } else
        {
            end = std::min(end, o.box.x);
        }
    }

    if (end - start <= 0)
    {
        start = part.x;
        end   = part.right();
    }

    // 2. Still too little: the neighbours in its way give way, the side toward
    //    the screen's middle first, down to their own least (and the floor)
    int need = least - (end - start);
    const bool left_first = middle > area.x + area.width / 2;
    for (int side = 0; (side < 2) && (need > 0); side++)
    {
        const bool left = (side == 0) == left_first;
        // How far it may reach: the screen's edge, and each neighbour in the way
        // kept at its least
        int limit = left ? area.x : area.right();
        if (area.width <= 0)
        {
            limit = left ? INT_MIN / 2 : INT_MAX / 2;
        }

        auto in_way = [&] (const other_t& o)
        {
            if (!side_by_side(part, o.box))
            {
                return false;
            }

            return left ? (o.box.right() <= start + NEAR) && (o.box.right() > start - need) :
                          (o.box.x >= end - NEAR) && (o.box.x < end + need);
        };
        for (const other_t& o : others)
        {
            if (!in_way(o))
            {
                continue;
            }

            const int keep = o.resizable ? std::max(o.limits.min_width, floor) : o.box.width;
            limit = left ? std::max(limit, o.box.x + keep) : std::min(limit, o.box.right() - keep);
        }

        const int grow = std::min(need, std::max(0, left ? start - limit : limit - end));
        if (grow <= 0)
        {
            continue;
        }

        for (other_t& o : others)
        {
            if (!in_way(o))
            {
                continue;
            }

            if (left && (o.box.right() > start - grow))
            {
                o.box.width = start - grow - o.box.x;
            } else if (!left && (o.box.x < end + grow))
            {
                o.box.width = o.box.right() - (end + grow);
                o.box.x     = end + grow;
            }
        }

        if (left)
        {
            start -= grow;
        } else
        {
            end += grow;
        }

        need -= grow;
    }

    // 3. Whatever is still missing, clamp() adds as the window is given its box
    part.x     = start;
    part.width = end - start;
}
}

/**
 * Where a window that needs at least `least` goes in `part` (a part of the
 * screen's free area `area`), beside the snapped windows `others` there; see
 * the rule at the top. The window's box may still be less than its least: the
 * desktop's clamp() adds the rest as the box is given.
 */
inline room_t make_room(box_t part, const limits_t& least, std::vector<other_t> others, const box_t& area,
    int floor_width = FLOOR_WIDTH, int floor_height = FLOOR_HEIGHT)
{
    detail::room_across(part, least.min_width, others, area, floor_width);

    box_t down = detail::turned(part);
    for (other_t& o : others)
    {
        o.box    = detail::turned(o.box);
        o.limits = detail::turned(o.limits);
    }

    detail::room_across(down, least.min_height, others, detail::turned(area), floor_height);

    room_t r;
    r.box = detail::turned(down);
    for (const other_t& o : others)
    {
        r.others.push_back(detail::turned(o.box));
    }

    return r;
}
}
