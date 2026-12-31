#pragma once
// Where the pointer goes: a spot in the picture of one screen, as a place in
// the whole desktop (every screen in it, in the desktop's points, as
// xdg-output says). The compositor doesn't keep a virtual pointer to the
// screen it was made for: Wayfire 0.9 takes its moves over the whole desktop
// (seen 31 Dec 2026: a click on the second screen's picture landed on the
// first, and on the covered screen's twin, right of the real one, a click
// landed left of where it was aimed). So there's one pointer for the desktop,
// and each move says where in all of it, inside the screen shown.
#include <algorithm>
#include <cstdint>
#include <optional>
#include <vector>

namespace zrd
{
// A screen in the desktop, in its points (xdg-output's logical position and size)
struct Place
{
    int x = 0, y = 0, w = 0, h = 0;
};

// Left to right, then top to bottom: the order the other computer counts screens in
inline bool leftOf(const Place &a, const Place &b) { return a.x < b.x || (a.x == b.x && a.y < b.y); }

// A wlr-virtual-pointer absolute move: x of xExtent, y of yExtent across the desktop
struct Spot
{
    uint32_t x = 0, y = 0, xExtent = 0, yExtent = 0;
    bool operator==(const Spot &o) const { return x == o.x && y == o.y && xExtent == o.xExtent && yExtent == o.yExtent; }
};

constexpr int64_t kSpotSteps = 16;   // sixteenths of a point

// all: every screen in the desktop (the one shown among them; the covered
// screen's twins and this computer's own alike, as the compositor lays them
// out); in: the one shown; x, y: a pixel of its picture, w × h. The middle of
// that pixel, and never outside that screen (a spot past the picture's edge
// stays on it). Nothing if a size is missing or the desktop is too big to say
inline std::optional<Spot> spotOf(const std::vector<Place> &all, const Place &in, int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0 || in.w <= 0 || in.h <= 0) return std::nullopt;
    int64_t left = in.x, top = in.y, right = int64_t(in.x) + in.w, bottom = int64_t(in.y) + in.h;
    for (const Place &p : all) {
        if (p.w <= 0 || p.h <= 0) continue;
        left = std::min<int64_t>(left, p.x);
        top = std::min<int64_t>(top, p.y);
        right = std::max<int64_t>(right, int64_t(p.x) + p.w);
        bottom = std::max<int64_t>(bottom, int64_t(p.y) + p.h);
    }
    const int64_t width = (right - left) * kSpotSteps, height = (bottom - top) * kSpotSteps;
    if (width <= 0 || height <= 0 || width > int64_t(UINT32_MAX) || height > int64_t(UINT32_MAX)) return std::nullopt;
    const int64_t px = std::clamp(x, 0, w - 1), py = std::clamp(y, 0, h - 1);
    const int64_t x0 = (in.x - left) * kSpotSteps, y0 = (in.y - top) * kSpotSteps;
    const int64_t sx = std::clamp(x0 + (2 * px + 1) * in.w * kSpotSteps / (2 * int64_t(w)), x0, x0 + in.w * kSpotSteps - 1);
    const int64_t sy = std::clamp(y0 + (2 * py + 1) * in.h * kSpotSteps / (2 * int64_t(h)), y0, y0 + in.h * kSpotSteps - 1);
    return Spot{uint32_t(sx), uint32_t(sy), uint32_t(width), uint32_t(height)};
}
}
