#pragma once
// Which parts of the screen changed, and which were sent as H.264 and have
// stood still since: those go again losslessly (planar), so still text is
// sharp ("build to lossless"), while moving parts stay H.264.
#include "screen.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace zrd
{
struct Tiles
{
    static constexpr int kSize = 64;
    int width = 0, height = 0, cols = 0, rows = 0;
    std::vector<uint8_t> lossy;      // sent as H.264, not yet losslessly
    std::vector<int64_t> touched;    // when it last changed (ms)
    // The piece each tile last went in, losslessly: when (ms), and the piece's
    // first column and width in tiles (see stillComing)
    std::vector<int64_t> sharpAt;
    std::vector<int16_t> pieceX, pieceW;
    // How long a piece may still be on its way: the line's queue and trip, with
    // room (a satellite's trip is 0.6 s)
    static constexpr int64_t kComingMs = 3000;

    void reset(int w, int h)
    {
        width = w;
        height = h;
        cols = (w + kSize - 1) / kSize;
        rows = (h + kSize - 1) / kSize;
        lossy.assign(size_t(cols) * size_t(rows), 0);
        touched.assign(lossy.size(), 0);
        sharpAt.assign(lossy.size(), INT64_MIN / 2);
        pieceX.assign(lossy.size(), 0);
        pieceW.assign(lossy.size(), 1);
    }
    template<typename F> void each(const Rect &r, F f) const
    {
        const Rect c = r.clipped(width, height);
        if (c.empty()) return;
        for (int ty = c.y / kSize; ty <= (c.bottom() - 1) / kSize; ++ty)
            for (int tx = c.x / kSize; tx <= (c.right() - 1) / kSize; ++tx) f(size_t(ty) * size_t(cols) + size_t(tx));
    }
    void touch(const Rect &r, int64_t now) { each(r, [&](size_t i) { touched[i] = now; }); }
    void sentLossy(const Rect &r) { each(r, [&](size_t i) { lossy[i] = 1; }); }
    // Only tiles wholly inside: a part of one is still H.264
    void sentLossless(const Rect &r, int64_t now = 0)
    {
        const Rect c = r.clipped(width, height);
        const int16_t x0 = int16_t(c.x / kSize), w = int16_t((c.right() - 1) / kSize - c.x / kSize + 1);
        each(c, [&](size_t i) {
            const int tx = int(i % size_t(cols)), ty = int(i / size_t(cols));
            const Rect t = Rect{tx * kSize, ty * kSize, kSize, kSize}.clipped(width, height);
            if (t.x >= c.x && t.y >= c.y && t.right() <= c.right() && t.bottom() <= c.bottom()) {
                lossy[i] = 0;
                sharpAt[i] = now;
                pieceX[i] = x0;
                pieceW[i] = w;
            }
        });
    }
    // A frame changing a tile whose piece (of several tiles) may still be on its
    // way: the app drops a whole piece when a frame after it changed any part of
    // it and came first (frames, datagrams, go ahead of the tiles' streams), so
    // the rest of that piece goes again too. Until 31 Dec 2026 only the changed
    // tile went again, and the rest of its piece stayed blurry for good on a
    // satellite's 0.6 s
    void stillComing(const Rect &r, int64_t now)
    {
        each(r, [&](size_t i) {
            if (pieceW[i] <= 1 || now - sharpAt[i] >= kComingMs) return;
            const size_t row = i / size_t(cols) * size_t(cols);
            const int x0 = pieceX[i], w = pieceW[i];
            for (int tx = x0; tx < x0 + w && tx < cols; ++tx) {
                lossy[row + size_t(tx)] = 1;
                pieceW[row + size_t(tx)] = 1;
            }
        });
    }
    bool anyLossy() const { return std::find(lossy.begin(), lossy.end(), 1) != lossy.end(); }
    // Lossy tiles still for quietMs, as few rectangles as rows of whole tiles make
    std::vector<Rect> settled(int64_t now, int64_t quietMs) const
    {
        std::vector<uint8_t> mask(lossy.size(), 0);
        for (size_t i = 0; i < lossy.size(); ++i) mask[i] = lossy[i] && now - touched[i] >= quietMs;
        return rectsOf(mask);
    }
    std::vector<Rect> rectsOf(const std::vector<uint8_t> &mask) const
    {
        // Runs along each row, then the same run in the rows below joined to it
        std::vector<Rect> out;
        std::vector<Rect> open;   // runs of the row above, still growing
        for (int ty = 0; ty < rows; ++ty) {
            std::vector<Rect> runs;
            for (int tx = 0; tx < cols;) {
                if (!mask[size_t(ty) * size_t(cols) + size_t(tx)]) { ++tx; continue; }
                int end = tx;
                while (end < cols && mask[size_t(ty) * size_t(cols) + size_t(end)]) ++end;
                runs.push_back(Rect{tx, ty, end - tx, 1});
                tx = end;
            }
            std::vector<Rect> next;
            for (const Rect &run : runs) {
                auto it = std::find_if(open.begin(), open.end(), [&](const Rect &o) { return o.x == run.x && o.w == run.w; });
                if (it != open.end()) {
                    Rect grown = *it;
                    grown.h += 1;
                    next.push_back(grown);
                    open.erase(it);
                } else {
                    next.push_back(run);
                }
            }
            for (const Rect &o : open) out.push_back(o);
            open = next;
        }
        for (const Rect &o : open) out.push_back(o);
        for (Rect &r : out) r = Rect{r.x * kSize, r.y * kSize, r.w * kSize, r.h * kSize}.clipped(width, height);
        return out;
    }
};

// What really changed, from what the compositor says changed: a window often
// gives its whole surface for a caret or one letter (Firefox, Qt and others),
// and the app clears its exact tiles inside each rectangle, so each letter
// typed made a whole window blurry until its tiles came again (31 Dec 2026:
// a third of the screen for each key in Notes, all of it in Firefox, with
// 100–150 KB of tiles a second to make it sharp again). Each 64 × 64 piece of
// the damage is compared with the picture sent before, kept here (4 bytes a
// pixel, rows packed), which then takes what differs; of a piece, the rows
// from the first that differs to the last go. A different size, or nothing
// kept yet: all of it (and all of it kept)
class Kept
{
public:
    std::vector<Rect> changed(const Frame &f)
    {
        const size_t row = size_t(f.width) * 4;
        if (f.width != m_width || f.height != m_height) {
            keepAll(f);
            return {Rect{0, 0, f.width, f.height}};
        }
        std::vector<Rect> out;
        for (const Rect &d : f.damage) {
            const Rect c = d.clipped(f.width, f.height);
            if (c.empty()) continue;
            for (int ty = c.y / Tiles::kSize * Tiles::kSize; ty < c.bottom(); ty += Tiles::kSize) {
                for (int tx = c.x / Tiles::kSize * Tiles::kSize; tx < c.right(); tx += Tiles::kSize) {
                    const int x0 = std::max(c.x, tx), x1 = std::min(c.right(), tx + Tiles::kSize);
                    const int y0 = std::max(c.y, ty), y1 = std::min(c.bottom(), ty + Tiles::kSize);
                    const size_t n = size_t(x1 - x0) * 4;
                    int first = -1, last = -1;
                    for (int y = y0; y < y1; ++y) {
                        const uint8_t *now = f.data + size_t(y) * size_t(f.stride) + size_t(x0) * 4;
                        uint8_t *was = m_pixels.data() + size_t(y) * row + size_t(x0) * 4;
                        if (memcmp(now, was, n) == 0) continue;
                        memcpy(was, now, n);
                        if (first < 0) first = y;
                        last = y;
                    }
                    if (first >= 0) out.push_back(Rect{x0, first, x1 - x0, last - first + 1});
                }
            }
        }
        return out;
    }
    // A whole picture sent (a key frame, the app asked again)
    void keepAll(const Frame &f)
    {
        m_width = f.width;
        m_height = f.height;
        const size_t row = size_t(f.width) * 4;
        m_pixels.resize(row * size_t(f.height));
        for (int y = 0; y < f.height; ++y) memcpy(m_pixels.data() + size_t(y) * row, f.data + size_t(y) * size_t(f.stride), row);
    }
private:
    int m_width = 0, m_height = 0;
    std::vector<uint8_t> m_pixels;
};

// The changed parts as few rectangles: as they are when there are a few, else
// rounded out to whole tiles
inline std::vector<Rect> simplify(const std::vector<Rect> &damage, int width, int height, size_t most = 16)
{
    std::vector<Rect> clipped;
    for (const Rect &r : damage)
        if (Rect c = r.clipped(width, height); !c.empty()) clipped.push_back(c);
    if (clipped.size() <= most) return clipped;
    Tiles t;
    t.reset(width, height);
    std::vector<uint8_t> mask(t.lossy.size(), 0);
    for (const Rect &r : clipped) t.each(r, [&](size_t i) { mask[i] = 1; });
    return t.rectsOf(mask);
}
}
