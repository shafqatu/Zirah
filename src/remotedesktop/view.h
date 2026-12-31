#pragma once
// Sharp text on any screen (src/remote/CONTRACT.md, "The app's window"):
// while this computer's screen is covered, the twin the person sees is drawn
// at their app window's size, in that screen's own pixels, with its scale,
// so each of the Zirah's pixels is one of theirs. On a slow line (under
// about 2 Mbit/s) it's drawn at 100% instead, a quarter of the pixels on a
// 200% screen, and the app scales it, as before.
//
// What the app asks, and the line's speed, in; the twin's size out (the shell
// sets it: src/capture/cover.hpp "cover-fit"). No Wayland, no Qt: tested on
// its own (tests/tst_remotedesktop.cpp).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace zrd
{
struct ViewSize
{
    int width = 0, height = 0;   // pixels
    double scale = 1;            // 1 = 100%
    bool operator==(const ViewSize &o) const { return width == o.width && height == o.height && std::abs(scale - o.scale) < 0.001; }
    bool operator!=(const ViewSize &o) const { return !(*this == o); }
};

class ViewRule
{
public:
    // A twin as the compositor takes it (cover.hpp): even sides, 240…4096 ×
    // 240…4096, and no more pixels than H.264's level 5.1 has room for
    // (4096 × 2304, 36864 blocks of 16 × 16; the app's codec, avc1.640033)
    static constexpr int kMinSide = 240, kMaxSide = 4096;
    static constexpr int64_t kMostPixels = 4096LL * 2304, kMostBlocks = 36864;
    // A desktop of at least 800 × 600 points, its shape kept: a small app
    // window (or one dragged small for a moment) would have the bar and the
    // dock take it all and every window squeezed; the app scales it down
    static constexpr double kLeastPointsW = 800, kLeastPointsH = 600;
    static constexpr double kMinScale = 1, kMaxScale = 2;
    // Slow under 1.8 Mbit/s for 3 s; fast again from 2.6 Mbit/s for 5 s (the
    // speed wanders: each change costs a whole picture, and the apps there
    // draw themselves again)
    static constexpr int kSlowKbps = 1800, kFastKbps = 2600;
    static constexpr int64_t kSlowAfterMs = 3000, kFastAfterMs = 5000;
    // At most one new size every 100 ms (a window being dragged bigger)
    static constexpr int64_t kEveryMs = 100;
    // The first size waits until the line's speed is seen to be one side or
    // the other (its first guess is between), at most 1.5 s: a slow line's
    // first whole picture at 200% (four times the pixels) took seconds, only
    // for the size to change again at once
    static constexpr int64_t kFirstWaitMs = 1500;

    // The app's window: its size in its own pixels, and its screen's scale
    void ask(int width, int height, double scale, int64_t now)
    {
        if (width <= 0 || height <= 0 || !(scale > 0) || !std::isfinite(scale)) return;
        if (!m_ask) m_askedAt = now;
        m_ask = ViewSize{width, height, scale};
    }
    bool asked() const { return m_ask.has_value(); }

    // The line's speed (kbit/s), as it changes
    void rate(int kbps, int64_t now)
    {
        // (since when it's been in this band: slow, between, fast)
        const int band = kbps < kSlowKbps ? -1 : kbps >= kFastKbps ? 1 : 0;
        if (band != m_band) m_since = now;
        m_band = band;
    }
    bool slow(int64_t now)
    {
        if (!m_slow && m_band < 0 && now - m_since >= kSlowAfterMs) m_slow = true;
        else if (m_slow && m_band > 0 && now - m_since >= kFastAfterMs) m_slow = false;
        return m_slow;
    }

    // The twin's size for what was asked (nothing asked, or the first still
    // waiting for the line's speed: none)
    std::optional<ViewSize> wanted(int64_t now)
    {
        if (!m_ask) return std::nullopt;
        if (!m_started) {
            if (m_band == 0 && now - m_askedAt < kFirstWaitMs) return std::nullopt;
            // (the first goes by the speed as it is: nothing to stay with yet)
            m_slow = m_band < 0;
            m_started = true;
        }
        return fit(*m_ask, slow(now));
    }

    // The size to set now, if it's another than the one set last and its turn has come
    std::optional<ViewSize> due(int64_t now)
    {
        const std::optional<ViewSize> w = wanted(now);
        if (!w || (m_sent && *w == *m_sent) || (m_sentAt && now - m_sentAt < kEveryMs)) return std::nullopt;
        m_sent = w;
        m_sentAt = now;
        return w;
    }
    // The window shows another twin now (piece 3, "Several screens"): its
    // size goes again, for that one (the speed and the last size's turn kept)
    void again() { m_sent.reset(); }
    // When due() may have one (0: not waiting for its turn)
    int64_t nextAt(int64_t now)
    {
        if (m_ask && !m_started && m_band == 0 && now - m_askedAt < kFirstWaitMs) return m_askedAt + kFirstWaitMs;
        const std::optional<ViewSize> w = wanted(now);
        if (!w || (m_sent && *w == *m_sent)) return 0;
        return std::max(now, m_sentAt + kEveryMs);
    }

    static ViewSize fit(const ViewSize &ask, bool slow)
    {
        // Its size as the desktop there sees it (in points), kept whatever
        // happens, but never smaller than 800 × 600 (the same shape)
        double logicalW = ask.width / ask.scale, logicalH = ask.height / ask.scale;
        const double up = std::max({1.0, kLeastPointsW / logicalW, kLeastPointsH / logicalH});
        logicalW *= up;
        logicalH *= up;
        double scale = slow ? kMinScale : std::clamp(ask.scale, kMinScale, kMaxScale);
        double w = logicalW * scale, h = logicalH * scale;
        // Too many pixels: fewer, at a smaller scale (the same in points), and
        // only then a smaller desktop
        const double pixels = w * h;
        if (pixels > double(kMostPixels)) {
            const double f = std::sqrt(double(kMostPixels) / pixels);
            scale = std::max(kMinScale, scale * f);
            w = logicalW * scale;
            h = logicalH * scale;
            if (w * h > double(kMostPixels)) {
                const double g = std::sqrt(double(kMostPixels) / (w * h));
                w *= g;
                h *= g;
            }
        }
        if (w > kMaxSide) { h *= kMaxSide / w; w = kMaxSide; }
        if (h > kMaxSide) { w *= kMaxSide / h; h = kMaxSide; }
        ViewSize v;
        v.width = std::clamp(int(std::lround(w)), kMinSide, kMaxSide) & ~1;
        v.height = std::clamp(int(std::lround(h)), kMinSide, kMaxSide) & ~1;
        // (the encoder counts whole blocks: a side's last one counts in full)
        while (int64_t((v.width + 15) / 16) * ((v.height + 15) / 16) > kMostBlocks) {
            if (v.width >= v.height) v.width -= 16;
            else v.height -= 16;
        }
        v.scale = std::round(scale * 120) / 120;   // as Wayland's fractional scales count
        return v;
    }

private:
    std::optional<ViewSize> m_ask, m_sent;
    int64_t m_sentAt = 0, m_askedAt = 0;
    int m_band = 0;   // (no speed yet: between, so neither until one comes)
    int64_t m_since = 0;
    bool m_slow = false;
    bool m_started = false;   // the first size went (or would have: wanted())
};
}
