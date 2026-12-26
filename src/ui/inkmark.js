.pragma library

// The lines of the professor's pen (InkMark.qml): a ring drawn by hand around
// a thing, a line under it, or an arrow that takes a window to the edge. Each
// is a list of strokes, each stroke a list of points, in the coordinates the
// thing was given in. W and H are the room: the ring stays inside it.

function bezier(out, a, b, c, d) {
    for (let i = out.length ? 1 : 0; i <= 24; ++i) {
        const t = i / 24, u = 1 - t
        out.push([u * u * u * a[0] + 3 * u * u * t * b[0] + 3 * u * t * t * c[0] + t * t * t * d[0],
                  u * u * u * a[1] + 3 * u * u * t * b[1] + 3 * u * t * t * c[1] + t * t * t * d[1]])
    }
    return out
}

function strokes(kind, x, y, w, h, W, H) {
    if (kind === "line") {
        const b = y + h + 7
        const one = bezier([], [x + 6, b], [x + w * .3, b - 5], [x + w * .6, b + 5], [x + w - 8, b - 2])
        return [bezier(one, [x + w - 8, b - 2], [x + w * .7, b + 5], [x + w * .5, b + 3], [x + w * .4, b + 6])]
    }
    if (kind === "arrow") {
        // From the window's title down to the screen's left edge
        const a = x + w * .30, b = y + h * .5, q = Math.max(16, W * .012), z = b + Math.min(96, H * .16)
        return [bezier([], [a, b], [a - (a - q) * .45, b - 46], [q + (a - q) * .5, b - 20], [q, z]),
                [[q + 3, z - 25], [q, z], [q + 22, z - 13]]]
    }
    const pad = Math.min(13, 8 + h * .06)
    // A line of a menu: close around it, so the lines above and below stay readable.
    // A word or a button in a bar (File among the menus, the power button beside the
    // clock): close at its sides, where the next one starts a few points away, and the
    // room above and below instead (an item's own padding keeps its text clear).
    const row = h <= 34 && w > h * 4, small = !row && h <= 40 && w <= 160
    const up = row ? 1.5 : pad, out0 = row ? 3 : small ? 1 : pad + w * .02
    const x0 = Math.max(4, x - out0), x1 = Math.min(W - 4, x + w + out0)
    const y0 = Math.max(3, y - up), y1 = Math.min(H - 4, y + h + up)
    const cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, rx = (x1 - x0) / 2, ry = (y1 - y0) / 2
    // Around something big (a dialog, a card) squarer, and no wilder, so it stays off the words inside
    const big = h > 110 && w > 170, p = big ? .34 : w / h > 2 ? .66 : .9, calm = big ? Math.min(1, 90 / Math.max(rx, ry)) : 1
    const out = []
    for (let i = 0; i <= 84; ++i) {
        const k = i / 84, a = -2.45 + k * Math.PI * 2 * 1.075, s = 1 + calm * (-.035 + .05 * k + .013 * Math.sin(3 * a + 1))
        const c = Math.cos(a), n = Math.sin(a)
        out.push([cx + rx * s * Math.sign(c) * Math.pow(Math.abs(c), p),
                  Math.max(2.5, cy + ry * (s + calm * .03 * k) * Math.sign(n) * Math.pow(Math.abs(n), p))])
    }
    return [out]
}

/** The room the strokes take, with the pen's width around them: { x, y, w, h } in whole points. */
function box(list) {
    let l = 1e9, t = 1e9, r = -1e9, b = -1e9
    for (const s of list) for (const p of s) { l = Math.min(l, p[0]); t = Math.min(t, p[1]); r = Math.max(r, p[0]); b = Math.max(b, p[1]) }
    l = Math.floor(l - 6); t = Math.floor(t - 6); r = Math.ceil(r + 6); b = Math.ceil(b + 6)
    return { x: l, y: t, w: r - l, h: b - t }
}

function length(list) {
    let n = 0
    for (const s of list) for (let i = 1; i < s.length; ++i) n += Math.hypot(s[i][0] - s[i - 1][0], s[i][1] - s[i - 1][1])
    return n
}

/** The part of the strokes drawn after `len` points of ink, moved by -x, -y. */
function upTo(list, len, x, y) {
    const out = []
    for (const s of list) {
        if (len <= 0) break
        const part = [[s[0][0] - x, s[0][1] - y]]
        for (let i = 1; i < s.length && len > 0; ++i) {
            const d = Math.hypot(s[i][0] - s[i - 1][0], s[i][1] - s[i - 1][1]), f = d > len ? len / d : 1
            part.push([s[i - 1][0] + (s[i][0] - s[i - 1][0]) * f - x, s[i - 1][1] + (s[i][1] - s[i - 1][1]) * f - y])
            len -= d
        }
        out.push(part)
    }
    return out
}
