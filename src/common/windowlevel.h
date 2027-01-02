#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// How see-through windows are, each look its own (0.9.14, the person's pick
// "Each look its own"): shell.json prefs "look.window.frosted", ".glass",
// ".gel", ".unix", ".gray" and ".mono", 0 solid to 100, -1 the look's own
// (30% in Frosted and Glass, Solid in the others; Theme.winOwn). Switching
// looks brings back that look's level; Control Panel › Appearance › See-through
// windows and its "Back to Zirah's own" change the current look's only.
//
// Until 0.9.13 there was one "look.window" for all. It could be set only in
// Frosted and Glass (the card had no slider in the other looks) and which of
// the two wasn't noted, so it goes to both; the other looks start at their own.
//
// The shell (its prefs and cards) and every app (Theme.winSee,
// common/zirahapp.cpp) read it through here; QML writes it with Theme.t.style,
// whose names these are (tests/tst_windowlevel.cpp holds them to Theme.qml).
#include <QString>
#include <QStringList>
#include <QVariant>
#include <QVariantMap>
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace zirah::windowlevel
{
// Theme.qml's style for a look's name ("Unix Classic" → "unix"); a name it
// doesn't know is drawn as Frosted there, so it is Frosted here too
inline QString lookId(const QString &theme)
{
    if (theme == QLatin1String("Glass")) return QStringLiteral("glass");
    if (theme == QLatin1String("Gel")) return QStringLiteral("gel");
    if (theme == QLatin1String("Unix Classic")) return QStringLiteral("unix");
    if (theme == QLatin1String("Gray Classic")) return QStringLiteral("gray");
    if (theme == QLatin1String("Mono")) return QStringLiteral("mono");
    return QStringLiteral("frosted");
}

inline QString keyFor(const QString &theme) { return QStringLiteral("look.window.") + lookId(theme); }

inline const QStringList &keys()
{
    static const QStringList k{QStringLiteral("look.window.frosted"), QStringLiteral("look.window.glass"),
                               QStringLiteral("look.window.gel"), QStringLiteral("look.window.unix"),
                               QStringLiteral("look.window.gray"), QStringLiteral("look.window.mono")};
    return k;
}

// 0.9.13's one "look.window" into the looks' own, once: true when it moved.
// A level that was chosen (0..100) goes to Frosted and Glass; "the look's own"
// (-1, or anything else) needs nothing. The old key goes either way.
inline bool migrate(QVariantMap &prefs)
{
    const QString old = QStringLiteral("look.window");
    if (!prefs.contains(old)) return false;
    bool ok = false;
    const double v = prefs.value(old).toDouble(&ok);
    prefs.remove(old);
    for (const QString &k : keys())
        if (prefs.contains(k)) return true;              // already moved: the looks' own win
    if (ok && v >= 0) {
        const int level = qBound(0, qRound(v), 100);
        prefs.insert(QStringLiteral("look.window.frosted"), level);
        prefs.insert(QStringLiteral("look.window.glass"), level);
    }
    return true;
}

// The level chosen for a look, in percent, or -1 for the look's own
inline double chosen(const QVariantMap &prefs, const QString &theme)
{
    bool ok = false;
    const double v = prefs.value(keyFor(theme)).toDouble(&ok);
    return ok && v >= 0 ? qMin(v, 100.0) : -1.0;
}

// What Theme.winSee gets: 0 (solid) to 1, or -1 for the look's own. Reduce
// transparency (Accessibility) makes every look's windows solid.
inline double see(const QVariantMap &prefs, const QString &theme)
{
    if (prefs.value(QStringLiteral("a11y.solid")).toBool()) return 0.0;
    const double v = chosen(prefs, theme);
    return v < 0 ? -1.0 : v / 100.0;
}

// How WindowBackdrop decodes the wallpaper it shows softened under the glass
// (Image.sourceSize): this small, and drawn large
inline constexpr int softWidth = 144;
inline constexpr int softHeight = 90;

// How light a wallpaper is under Glass's pane (0.9.14), as WindowBackdrop
// shows it softened, in WCAG's luminance, 0 black to 1 white: top, the middle
// (median) of its top 14 rows of 90, the top 15%, where the title row falls
// for most windows' shapes (a window wider than the picture shows its middle
// band); dark and light, its darkest and lightest tenth anywhere (the 10th and
// the 90th percentile), which the panels may lie over. PIXELS: the picture
// decoded softWidth × softHeight (its middle, when its shape is another),
// 0xAARRGGBB from the top, STRIDE pixels from one row to the next. The shell
// measures it once when the wallpaper changes (shell.json "wallpaperLight");
// Glass's pane and panels are as strong as their words need over it
// (src/ui/panetint.js). All -1: no picture.
struct Light
{
    double top = -1, dark = -1, light = -1;
};
inline Light wallpaperLight(const quint32 *pixels, int width, int height, int stride)
{
    if (!pixels || width <= 0 || height <= 0 || stride < width) return {};
    static const std::array<double, 256> lin = [] {
        std::array<double, 256> t{};
        for (int i = 0; i < 256; ++i) {
            const double v = i / 255.0;
            t[size_t(i)] = v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
        }
        return t;
    }();
    const int rows = std::max(1, int(std::lround(height * 14.0 / softHeight)));
    std::vector<double> top, all;
    top.reserve(size_t(rows) * size_t(width));
    all.reserve(size_t(height) * size_t(width));
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const quint32 p = pixels[size_t(y) * size_t(stride) + size_t(x)];
            const double l = 0.2126 * lin[(p >> 16) & 0xff] + 0.7152 * lin[(p >> 8) & 0xff] + 0.0722 * lin[p & 0xff];
            all.push_back(l);
            if (y < rows) top.push_back(l);
        }
    const auto at = [](std::vector<double> &v, double share) {
        const auto it = v.begin() + std::ptrdiff_t(std::min(v.size() - 1, size_t(double(v.size()) * share)));
        std::nth_element(v.begin(), it, v.end());
        return *it;
    };
    Light out;
    out.top = at(top, 0.5);
    out.dark = at(all, 0.1);
    out.light = at(all, 0.9);
    return out;
}

}
