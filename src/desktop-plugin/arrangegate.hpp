#pragma once

// Whether an app's request for the Arrange card holds (zirah-window-v1.xml,
// arrange.cpp): the rules alone, with nothing of Wayfire's, so the tests
// (tests/tst_arrangegate.cpp) can play every case.
//
// A walled app (Mail, a box's app) must never open the card for a window that
// isn't its own, nor while nobody is at it: it would put the shell's card,
// and through it the other windows' names, in front of the person whenever it
// liked. So a request holds only for the app's own mapped window, out of full
// screen, for a box in its top row, and only when
//   - the pointer (or a finger) is in that box on that window now: it rested
//     on the maximize button, pressed it long or right-clicked it; or
//   - the window has the keyboard and the request carries the serial of one
//     of the app's own latest keys or clicks, at most 3 s old: ↓ on the
//     focused maximize button, or Arrange… in the window's own menu.
// A few may come in a row, then about one a second.

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>

namespace zirah_arrange
{
using clock = std::chrono::steady_clock;

struct rect_t
{
    int x = 0, y = 0, width = 0, height = 0;

    /** Whether (px, py) is in it, or within `slack` points of it */
    bool contains(double px, double py, double slack = 0) const
    {
        return px >= x - slack && px < x + width + slack && py >= y - slack && py < y + height + slack;
    }
};

// The box: the maximize button and the room around it that takes its clicks
constexpr int MOST_BOX = 64;         // points each way
constexpr int TOP_ROW  = 64;         // within the window's top 64 points
constexpr double SLACK = 3;          // the pointer may be this far outside it
constexpr auto FRESH = std::chrono::seconds(3);

/** A box an app may name on its own surface, `surface_width` wide */
inline bool sane_box(const rect_t& box, int surface_width)
{
    return box.width > 0 && box.height > 0 && box.width <= MOST_BOX && box.height <= MOST_BOX &&
           box.x >= 0 && box.x + box.width <= surface_width && box.y >= 0 && box.y + box.height <= TOP_ROW;
}

/** The serials one app was sent for the person's latest keys, clicks and touches */
class inputs_t
{
  public:
    /** One key, click or touch sent this app the serials first..last, at `at` */
    void add(uint32_t first, uint32_t last, clock::time_point at)
    {
        list.push_back({first, last, at});
        while (list.size() > KEPT)
        {
            list.pop_front();
        }
    }

    /** Whether `serial` was one of them, at most FRESH ago */
    bool recent(uint32_t serial, clock::time_point now) const
    {
        for (const auto& one : list)
        {
            // (unsigned: serials go round past 2³²)
            if ((now - one.at <= FRESH) && (now >= one.at) && (serial - one.first <= one.last - one.first))
            {
                return true;
            }
        }

        return false;
    }

  private:
    static constexpr size_t KEPT = 16;
    struct one_t
    {
        uint32_t first, last;
        clock::time_point at;
    };
    std::deque<one_t> list;
};

/** At most BURST requests in a row, then one a second; never two within GAP */
class rate_t
{
  public:
    static constexpr double BURST = 4;
    static constexpr auto GAP = std::chrono::milliseconds(150);

    bool take(clock::time_point now)
    {
        if (started)
        {
            const double secs = std::chrono::duration<double>(now - last).count();
            tokens = std::min(BURST, tokens + std::max(0.0, secs));
            if (now - last < GAP)
            {
                last = now;
                return false;
            }
        }

        started = true;
        last    = now;
        if (tokens < 1)
        {
            return false;
        }

        tokens -= 1;
        return true;
    }

  private:
    double tokens = BURST;
    bool started  = false;
    clock::time_point last{};
};

/** What the compositor knows when a request comes */
struct ask_t
{
    bool own = false;             // the surface is the asking app's
    bool window = false;          // the main surface of a mapped window (not a popup, a part, a panel)
    bool fullscreen = false;
    rect_t box;                   // on the surface
    int surface_width = 0;
    bool pointer = false;         // the pointer is on this window…
    double px = 0, py = 0;        // …here on its surface
    bool touch = false;           // a finger is on it…
    double tx = 0, ty = 0;        // …here
    bool focused = false;         // the window has the keyboard
    bool serial_recent = false;   // the serial is one of the app's latest keys or clicks (inputs_t)
};

enum class verdict_t
{
    pointer,        // yes: the pointer or a finger is on the button
    key,            // yes: a key or a click of the person's asked for it
    not_own,
    not_window,
    full_screen,
    bad_box,
    nobody,         // no pointer there, no fresh key or click: dropped
};

inline verdict_t judge(const ask_t& a)
{
    if (!a.own)
    {
        return verdict_t::not_own;
    }

    if (!a.window)
    {
        return verdict_t::not_window;
    }

    if (a.fullscreen)
    {
        return verdict_t::full_screen;
    }

    if (!sane_box(a.box, a.surface_width))
    {
        return verdict_t::bad_box;
    }

    if ((a.pointer && a.box.contains(a.px, a.py, SLACK)) || (a.touch && a.box.contains(a.tx, a.ty, SLACK)))
    {
        return verdict_t::pointer;
    }

    if (a.focused && a.serial_recent)
    {
        return verdict_t::key;
    }

    return verdict_t::nobody;
}

inline const char *said(verdict_t v)
{
    switch (v)
    {
      case verdict_t::pointer:     return "pointer";
      case verdict_t::key:         return "key";
      case verdict_t::not_own:     return "not its own window";
      case verdict_t::not_window:  return "not a window";
      case verdict_t::full_screen: return "in full screen";
      case verdict_t::bad_box:     return "not a button's box";
      case verdict_t::nobody:      return "no pointer there, no key or click of its own";
    }

    return "";
}
}
