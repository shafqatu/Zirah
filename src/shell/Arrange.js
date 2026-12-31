.pragma library
// Arrange: the little screens of the card under a window's maximize button and
// of the Window card (board SnapLayoutsA, 31 Dec 2026): which layouts a screen
// gets, their parts, where a part puts a window and which part a window is in
// now. ArrangeScreen.qml, ArrangeTiles.qml, WindowMenu.qml and the tests
// (tests/tst_arrange.cpp) share it.
//
// One rule picks the layouts: a layout shows only when each of its parts is at
// least 460 × 340 points of the screen's free area (what the top bar leaves).
// That gives three on a small screen, six at 1440 × 900, eight from 1840
// points wide (2560 × 1600 at 125%: 2048), and top and bottom on a screen
// turned on its side.

var MIN_W = 460
var MIN_H = 340

// Each part: [x, y, width, height] in fractions of the free area, and its name
// (the same names as Super+arrows and the shortcut sheet; the cards translate
// them: qsTranslate("Arrange", name))
var layouts = (function () {
    const h = 1 / 2, a = 1 / 3, b = 2 / 3, q = 1 / 4
    return {
        halves: { label: QT_TRANSLATE_NOOP("Arrange", "Halves"), parts: [[0, 0, h, 1, QT_TRANSLATE_NOOP("Arrange", "Left half")], [h, 0, h, 1, QT_TRANSLATE_NOOP("Arrange", "Right half")]] },
        thirds: { label: QT_TRANSLATE_NOOP("Arrange", "Thirds"), parts: [[0, 0, a, 1, QT_TRANSLATE_NOOP("Arrange", "Left third")], [a, 0, a, 1, QT_TRANSLATE_NOOP("Arrange", "Middle third")], [b, 0, a, 1, QT_TRANSLATE_NOOP("Arrange", "Right third")]] },
        wideL: { label: QT_TRANSLATE_NOOP("Arrange", "⅔ + ⅓"), parts: [[0, 0, b, 1, QT_TRANSLATE_NOOP("Arrange", "Left two-thirds")], [b, 0, a, 1, QT_TRANSLATE_NOOP("Arrange", "Right third")]] },
        wideR: { label: QT_TRANSLATE_NOOP("Arrange", "⅓ + ⅔"), parts: [[0, 0, a, 1, QT_TRANSLATE_NOOP("Arrange", "Left third")], [a, 0, b, 1, QT_TRANSLATE_NOOP("Arrange", "Right two-thirds")]] },
        quarters: { label: QT_TRANSLATE_NOOP("Arrange", "Quarters"), parts: [[0, 0, h, h, QT_TRANSLATE_NOOP("Arrange", "Top left")], [h, 0, h, h, QT_TRANSLATE_NOOP("Arrange", "Top right")], [0, h, h, h, QT_TRANSLATE_NOOP("Arrange", "Bottom left")], [h, h, h, h, QT_TRANSLATE_NOOP("Arrange", "Bottom right")]] },
        fill: { label: QT_TRANSLATE_NOOP("Arrange", "Fill", "a layout: the whole screen"), parts: [[0, 0, 1, 1, QT_TRANSLATE_NOOP("Arrange", "Fill the screen")]] },
        centre: { label: QT_TRANSLATE_NOOP("Arrange", "¼ + ½ + ¼"), parts: [[0, 0, q, 1, QT_TRANSLATE_NOOP("Arrange", "Left side")], [q, 0, h, 1, QT_TRANSLATE_NOOP("Arrange", "Middle", "a part of the screen")], [3 * q, 0, q, 1, QT_TRANSLATE_NOOP("Arrange", "Right side")]] },
        four: { label: QT_TRANSLATE_NOOP("Arrange", "Four across"), parts: [[0, 0, q, 1, QT_TRANSLATE_NOOP("Arrange", "First column")], [q, 0, q, 1, QT_TRANSLATE_NOOP("Arrange", "Second column")], [h, 0, q, 1, QT_TRANSLATE_NOOP("Arrange", "Third column")], [3 * q, 0, q, 1, QT_TRANSLATE_NOOP("Arrange", "Fourth column")]] },
        stack2: { label: QT_TRANSLATE_NOOP("Arrange", "Top and bottom"), parts: [[0, 0, 1, h, QT_TRANSLATE_NOOP("Arrange", "Top half")], [0, h, 1, h, QT_TRANSLATE_NOOP("Arrange", "Bottom half")]] },
        stack3: { label: QT_TRANSLATE_NOOP("Arrange", "Thirds, stacked"), parts: [[0, 0, 1, a, QT_TRANSLATE_NOOP("Arrange", "Top third")], [0, a, 1, a, QT_TRANSLATE_NOOP("Arrange", "Middle third")], [0, b, 1, a, QT_TRANSLATE_NOOP("Arrange", "Bottom third")]] }
    }
})()

// The words that mean something else elsewhere in Zirah ("Fill" a colour,
// "Middle" a setting): their own sense, for qsTranslate("Arrange", text, sense)
var senses = { "Fill": "a layout: the whole screen", "Middle": "a part of the screen" }
function say(text) { return qsTranslate("Arrange", text, senses[text] || "") }

// Whether every part of layout `id` is big enough on a free area of W × H points
function fits(id, W, H) {
    const l = layouts[id]
    return !!l && l.parts.every(p => p[2] * W >= MIN_W - 0.001 && p[3] * H >= MIN_H - 0.001)
}

// The layouts a free area of W × H points gets, in the card's order
function setFor(W, H) {
    const order = H > W ? ["stack2", "stack3", "halves", "fill"]
                        : ["halves", "thirds", "wideL", "wideR", "quarters", "centre", "four", "fill"]
    return order.filter(id => fits(id, W, H))
}

function part(id, index) {
    const l = layouts[id]
    return l && index >= 0 && index < l.parts.length ? l.parts[index] : null
}
function partName(id, index) { const p = part(id, index); return p ? p[4] : "" }
function partCount(id) { return layouts[id] ? layouts[id].parts.length : 0 }

// Where part `index` of layout `id` puts a window on the free area `area`
// ({x, y, width, height}, in points): whole points, and parts that meet share
// their edge exactly
function partBox(id, index, area) {
    const p = part(id, index)
    if (!p || !area) return null
    const x0 = Math.round(p[0] * area.width), x1 = Math.round((p[0] + p[2]) * area.width)
    const y0 = Math.round(p[1] * area.height), y1 = Math.round((p[1] + p[3]) * area.height)
    return { x: area.x + x0, y: area.y + y0, width: x1 - x0, height: y1 - y0 }
}

// The part of one of the layouts in `set` a window of `box` takes now (within
// a few points: frames and rounding), the first one in the card's order; null
// for a window that floats or lies elsewhere. Failing that, the part it and the
// window each cover nine tenths of, the most: a window beside a neighbour that
// couldn't be as small as its own part, or one held at its least, is still in
// its part (src/desktop-plugin/sizes.hpp)
function partOf(box, area, set) {
    if (!box || !area) return null
    const near = (a, b) => Math.abs(a - b) <= 3
    let best = null, most = 0
    for (const id of set || []) {
        for (let i = 0; i < partCount(id); ++i) {
            const b = partBox(id, i, area)
            if (near(b.x, box.x) && near(b.y, box.y) && near(b.width, box.width) && near(b.height, box.height))
                return { layout: id, part: i }
            const ox = Math.max(0, Math.min(b.x + b.width, box.x + box.width) - Math.max(b.x, box.x))
            const oy = Math.max(0, Math.min(b.y + b.height, box.y + box.height) - Math.max(b.y, box.y))
            const shared = Math.min(ox * oy / (b.width * b.height), ox * oy / Math.max(1, box.width * box.height))
            if (shared >= 0.9 && shared > most) { best = { layout: id, part: i }; most = shared }
        }
    }
    return best
}

// Grid's own slot for a part it has (Super+arrows: halves, quarters, the whole
// screen), "" for the others (Wayfire's grid has no thirds: zirah-desktop/place)
function slotOf(id, index) {
    const name = partName(id, index)
    return ({ "Left half": "l", "Right half": "r", "Top left": "tl", "Top right": "tr", "Bottom left": "bl",
              "Bottom right": "br", "Fill the screen": "c" })[name] || ""
}

// The parts of layout `id` other windows already fill, and those windows:
// {parts: [indexes], ids: [window ids]}. A window fills a part when it's
// snapped (not maximized, put away or in full screen) and covers more than
// half of it; one that only reaches into it (it couldn't be as narrow as its
// own part) doesn't. `windows` as Shell.windowsHere has them, `skip` the ids
// not to count (the ones Arrange just placed), `done` the parts they're in
// (a window they cover there is still offered). Fill the rest asks only for
// the other parts, and leaves those windows out of its list.
function filled(id, area, windows, skip, done) {
    const parts = [], ids = []
    for (let i = 0; i < partCount(id); ++i) {
        if ((done || []).indexOf(i) >= 0) continue
        const b = partBox(id, i, area)
        for (const w of windows || []) {
            const tiled = w.tiled || 0
            if ((skip || []).indexOf(w.id) >= 0 || tiled === 0 || tiled === 15 || w.minimized || w.fullscreen) continue
            const ox = Math.max(0, Math.min(b.x + b.width, w.x + w.width) - Math.max(b.x, w.x))
            const oy = Math.max(0, Math.min(b.y + b.height, w.y + w.height) - Math.max(b.y, w.y))
            if (2 * ox * oy > b.width * b.height) {
                if (parts.indexOf(i) < 0) parts.push(i)
                if (ids.indexOf(w.id) < 0) ids.push(w.id)
            }
        }
    }
    return { parts: parts, ids: ids }
}

// The parts of a layout still left after `done` (indexes), in order
function rest(id, done) {
    const out = []
    for (let i = 0; i < partCount(id); ++i) if ((done || []).indexOf(i) < 0) out.push(i)
    return out
}

// ---- moving with the keys ----
// What has the keyboard: a part of a little screen {tile, part}, or one of the
// foot's buttons {foot}. Left and right go from part to part, on into the next
// little screen; up and down to the little screen above or below (`columns` in
// a row), down from the last row into the foot, up from the foot back.
function move(set, at, key, columns, footCount) {
    const n = set.length
    if (n === 0) return at
    columns = columns || 3
    if (!at || (at.foot === undefined && (at.tile === undefined || at.tile < 0 || at.tile >= n)))
        return { tile: 0, part: 0 }
    if (at.foot !== undefined) {
        if (key === "left") return { foot: Math.max(0, at.foot - 1) }
        if (key === "right") return { foot: Math.min(footCount - 1, at.foot + 1) }
        if (key === "up") {
            const lastRow = Math.floor((n - 1) / columns) * columns
            const tile = Math.min(n - 1, lastRow + Math.min(columns - 1, at.foot))
            return { tile: tile, part: 0 }
        }
        return at
    }
    const parts = partCount(set[at.tile])
    if (key === "right") {
        if (at.part + 1 < parts) return { tile: at.tile, part: at.part + 1 }
        return at.tile + 1 < n ? { tile: at.tile + 1, part: 0 } : at
    }
    if (key === "left") {
        if (at.part > 0) return { tile: at.tile, part: at.part - 1 }
        return at.tile > 0 ? { tile: at.tile - 1, part: partCount(set[at.tile - 1]) - 1 } : at
    }
    if (key === "down" || key === "up") {
        const to = at.tile + (key === "down" ? columns : -columns)
        if (to < 0) return at
        if (to >= n) {
            // Below the last row: the foot, or the last little screen when the row below is short
            if (key === "down" && Math.floor(at.tile / columns) < Math.floor((n - 1) / columns))
                return { tile: n - 1, part: Math.min(at.part, partCount(set[n - 1]) - 1) }
            return footCount > 0 ? { foot: Math.min(footCount - 1, at.tile % columns) } : at
        }
        return { tile: to, part: Math.min(at.part, partCount(set[to]) - 1) }
    }
    return at
}
