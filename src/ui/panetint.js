.pragma library

// Glass's pane and panels over the wallpaper (0.9.14, Theme.build): how
// strong their paint is, so the words on them read at 4.5:1 or more. The
// pane is its tint over the wallpaper, softened (WindowBackdrop), and over the
// blurred desktop as far as the person lets it through; the panels are their
// enamel over the pane. The shell measures how light the wallpaper is
// (common/windowlevel.h wallpaperLight): the middle of its top, where title
// rows sit, for the pane; its darkest and lightest tenth, which a panel may
// lie over, for the panels. Over a light one the paint stays as drawn; over a
// dark one (at night, a light one) it grows until the weakest words reach the
// mark, and no further than top.
//
// Colours are [r, g, b, a], 0..1 as Qt's colours give them; words: a list of
// them, each drawn over the paint (an alpha below 1 lets it through, as Glass
// Midnight's muted words do); under: what's beneath, a grey as light as a
// luminance (0 black .. 1 white, WCAG's) or [r, g, b]. alpha() returns the
// paint's alpha, in hundredths.

const mark = 4.8        // 4.5:1, and a little over for what the words' own place adds
const top = 0.85

function linear(v) { return v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4) }
function encoded(l) { return l <= 0.0031308 ? l * 12.92 : 1.055 * Math.pow(l, 1 / 2.4) - 0.055 }
function luminance(c) { return 0.2126 * linear(c[0]) + 0.7152 * linear(c[1]) + 0.0722 * linear(c[2]) }
function contrast(a, b) { const hi = Math.max(a, b), lo = Math.min(a, b); return (hi + 0.05) / (lo + 0.05) }
function grey(light) { const g = encoded(Math.max(0, Math.min(1, light))); return [g, g, g] }
// C at alpha A over UNDER ([r, g, b] or a luminance), as drawn
function over(c, a, under) {
    const u = typeof under === "number" ? grey(under) : under
    return [c[0] * a + u[0] * (1 - a), c[1] * a + u[1] * (1 - a), c[2] * a + u[2] * (1 - a)]
}

// The least contrast of the words on the paint at alpha A over UNDER
function least(paint, words, under, a) {
    const bg = over(paint, a, under)
    const lb = luminance(bg)
    let worst = 21
    for (const w of words) worst = Math.min(worst, contrast(luminance(over(w, w[3], bg)), lb))
    return worst
}

function alpha(paint, words, under) {
    const own = paint[3]
    if (typeof under === "number" && !(under >= 0)) return own
    if (least(paint, words, under, own) >= mark) return own
    if (least(paint, words, under, top) < mark) return Math.max(own, top)
    let lo = own, hi = top
    for (let i = 0; i < 14; ++i) {
        const m = (lo + hi) / 2
        if (least(paint, words, under, m) >= mark) hi = m; else lo = m
    }
    return Math.min(top, Math.ceil(hi * 100) / 100)
}
