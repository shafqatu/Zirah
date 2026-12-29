#pragma once
// Which parts of the screen changed, and which were sent as H.264 and have
// stood still since: those go again losslessly (planar), so still text is
// sharp ("build to lossless"), while moving parts stay H.264.
#include "screen.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace zrd
{
struct Tiles
{
    static constexpr int kSize = 64;
    int width = 0, height = 0, cols = 0, rows = 0;
    std::vector<uint8_t> lossy;      // sent as H.264, not yet losslessly
    std::vector<int64_t> touched;    // when it last changed (ms)

    void reset(int w, int h)
    {
        width = w;
        height = h;
        cols = (w + kSize - 1) / kSize;
        rows = (h + kSize - 1) / kSize;
        lossy.assign(size_t(cols) * size_t(rows), 0);
        touched.assign(lossy.size(), 0);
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
    void sentLossless(const Rect &r)
    {
        const Rect c = r.clipped(width, height);
        each(c, [&](size_t i) {
            const int tx = int(i % size_t(cols)), ty = int(i / size_t(cols));
            const Rect t = Rect{tx * kSize, ty * kSize, kSize, kSize}.clipped(width, height);
            if (t.x >= c.x && t.y >= c.y && t.right() <= c.right() && t.bottom() <= c.bottom()) lossy[i] = 0;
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
