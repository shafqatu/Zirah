// SPDX-License-Identifier: GPL-3.0-or-later
// The board's colours in each of Zirah's looks (L10: it follows the look), or
// wooden in every look; the four colours keep their shapes either way (L7).
.pragma library

function hex(c) {
    const s = String(c)
    if (s[0] !== "#") return null
    const h = s.length === 9 ? s.slice(3) : s.slice(1)
    return [parseInt(h.slice(0, 2), 16), parseInt(h.slice(2, 4), 16), parseInt(h.slice(4, 6), 16)]
}
function two(n) { const s = Math.round(Math.max(0, Math.min(255, n))).toString(16); return s.length < 2 ? "0" + s : s }
function mix(a, b, f) {
    const x = hex(a), y = hex(b)
    if (!x || !y) return a
    return "#" + two(x[0] + (y[0] - x[0]) * f) + two(x[1] + (y[1] - x[1]) * f) + two(x[2] + (y[2] - x[2]) * f)
}
// A colour with alpha, as #AARRGGBB
function A(c, alpha) {
    const x = hex(c)
    if (!x) return c
    return "#" + two(alpha * 255) + two(x[0]) + two(x[1]) + two(x[2])
}

const BASE = { red: "#E5484D", green: "#2F9E62", yellow: "#E9B000", blue: "#3B76F0" }
const NAMES = ["red", "green", "yellow", "blue"]
const SHAPES = ["circle", "square", "triangle", "diamond"]

function shape(colour) { return SHAPES[colour] || "circle" }

// The tinted cards and strips (green, blue, amber, red, violet, stone)
const HUES = { green: "#16A34A", blue: "#2563EB", amber: "#D97706", red: "#DC2626", violet: "#7C3AED", stone: "#64748B" }
function tint(name, dark, mono, ink, bg) {
    const h = HUES[name] || HUES.stone
    if (mono) return { wash: bg, line: ink, ink: ink, mid: ink, hero: bg }
    if (dark) return { wash: A(h, 0.16), line: A(h, 0.45), ink: mix(h, "#FFFFFF", 0.45), mid: mix(h, "#FFFFFF", 0.2), hero: A(h, 0.2) }
    return { wash: mix(h, "#FFFFFF", 0.92), line: mix(h, "#FFFFFF", 0.62), ink: mix(h, "#000000", 0.25), mid: h, hero: mix(h, "#FFFFFF", 0.88) }
}

// style: frosted | glass | gel | unix | gray | mono; dark: night (or Glass);
// square: the look's square corners; ink and bg: the text and page colours;
// accent: the look's accent (the highlight of a piece that can move)
function make(style, dark, square, ink, bg, accent, wooden) {
    const mono = style === "mono"
    const classic = style === "unix" || style === "gray"
    const dk = dark && !mono
    const lp = function (h, n) {
        const darkGlyph = n === "yellow" ? "#3D2A00" : "#FFFFFF"
        if (mono) return { fill: bg, soft: bg, lane: bg, tok: bg, tokLine: ink, glyph: ink, laneGlyph: ink, mark: ink, spotLine: ink }
        if (wooden) return { fill: mix(h, "#8A5A2B", 0.25), soft: mix(h, "#F3DDB5", 0.7), lane: mix(h, "#F3DDB5", 0.35), tok: h,
                             tokLine: mix(h, "#000000", 0.45), glyph: darkGlyph, laneGlyph: A(darkGlyph, 0.8), mark: mix(h, "#F3DDB5", 0.5), spotLine: mix(h, "#5C3A1A", 0.3) }
        if (dk) return { fill: mix(h, "#000000", 0.18), soft: A(h, 0.22), lane: A(h, 0.62), tok: h, tokLine: mix(h, "#000000", 0.5), glyph: darkGlyph,
                         laneGlyph: A(darkGlyph, 0.7), mark: A(h, 0.45), spotLine: A(h, 0.7) }
        if (classic) return { fill: mix(h, "#808080", 0.22), soft: mix(h, "#FFFFFF", 0.75), lane: mix(h, "#808080", 0.12), tok: h, tokLine: "#202020", glyph: darkGlyph,
                              laneGlyph: A(darkGlyph, 0.75), mark: mix(h, "#FFFFFF", 0.45), spotLine: mix(h, "#000000", 0.25) }
        return { fill: h, soft: mix(h, "#FFFFFF", 0.8), lane: mix(h, "#FFFFFF", 0.2), tok: h,
                 tokLine: mix(h, "#000000", 0.35), glyph: darkGlyph, laneGlyph: A(darkGlyph, 0.8), mark: mix(h, "#FFFFFF", 0.55), spotLine: mix(h, "#FFFFFF", 0.3) }
    }
    const wood = wooden && !mono
    const lu = {
        mono: mono, dark: dk, square: square, wooden: wood,
        board: mono ? bg : wood ? "#E2BF8A" : dk ? "#1C1F26" : classic ? (style === "unix" ? "#E4E6EC" : "#F2F2F2") : "#FFFFFF",
        cell: mono ? bg : wood ? "#F3DDB5" : dk ? "#2A2E37" : "#FFFFFF",
        line: mono ? ink : wood ? "#8A5A2B" : dk ? "#2EFFFFFF" : classic ? "#7A7A7A" : "#2E0F172A",
        frame: mono ? ink : wood ? "#5C3A1A" : dk ? "#38FFFFFF" : classic ? "#404040" : "#380F172A",
        star: mono ? ink : wood ? "#6B4423" : dk ? "#A1A1AA" : "#64748B",
        hi: mono ? ink : accent, hiWash: mono ? "#00000000" : A(String(accent).length === 7 ? accent : "#2563EB", dk ? 0.22 : 0.14),
        tokShadow: mono || classic ? "#00000000" : dk ? "#80000000" : "#380F172A",
        badge: mono ? bg : dk ? "#F4F4F5" : "#1E293B", badgeLine: mono ? ink : "#00000000", badgeInk: mono ? ink : dk ? "#18181B" : "#FFFFFF",
        boardR: square ? 0 : 16, innerR: square ? 0 : 14, cellR: square ? 0 : 5, tileR: square ? 0 : 9, dieR: square ? 0 : 11,
        die: mono ? bg : dk ? "#F4F4F5" : "#FFFFFF", dieLine: mono ? ink : dk ? "#00000000" : classic ? "#404040" : "#400F172A",
        dieShadow: mono ? ink : classic ? "#808080" : dk ? "#80000000" : "#2E0F172A", pip: mono ? ink : "#1E293B",
        qrBg: "#FFFFFF", qrInk: "#0F172A",
        // Over the board: the dim behind a card, and the card (a sheet) itself
        scrim: mono ? A(bg, 0.7) : dk ? "#8C000000" : "#73FFFFFF",
        sheet: mono ? bg : dk ? "#23262E" : classic ? (style === "unix" ? "#E4E6EC" : "#F2F2F2") : "#FFFFFF",
        sheetLine: mono ? ink : dk ? "#24FFFFFF" : classic ? "#404040" : "#1F0F172A",
        hover: mono ? A(ink, 0.1) : dk ? "#1AFFFFFF" : "#0F0F172A"
    }
    for (let i = 0; i < 4; ++i) lu[i] = lp(BASE[NAMES[i]], NAMES[i])
    lu.fx = {}
    for (const n in HUES) lu.fx[n] = tint(n, dk || (dark && mono), mono, ink, bg)
    return lu
}

// ---- the board as drawn: 15 × 15 squares ----------------------------------------

function makeTrack() {
    const t = []
    for (let c = 0; c < 6; ++c) t.push([6, c])
    for (let r = 5; r >= 0; --r) t.push([r, 6])
    t.push([0, 7])
    for (let r = 0; r < 6; ++r) t.push([r, 8])
    for (let c = 9; c < 15; ++c) t.push([6, c])
    t.push([7, 14])
    for (let c = 14; c > 8; --c) t.push([8, c])
    for (let r = 9; r < 15; ++r) t.push([r, 8])
    t.push([14, 7])
    for (let r = 14; r > 8; --r) t.push([r, 6])
    for (let c = 5; c >= 0; --c) t.push([8, c])
    t.push([7, 0])
    return t
}
const TRACK = makeTrack()
const START = [1, 14, 27, 40]
const STARS = [9, 22, 35, 48]
const YARD = [[0, 0], [0, 9], [9, 9], [9, 0]]
// The four spots in a yard (in 40ths of a square, from the yard's corner)
const SPOTS = [[75, 75], [165, 75], [75, 165], [165, 165]]

function lane(colour, step) {
    if (colour === 0) return [7, step]
    if (colour === 1) return [step, 7]
    if (colour === 2) return [7, 14 - step]
    return [14 - step, 7]
}

// Where a piece is drawn, in squares (x, y of its centre): place −1 yard,
// 0–50 track, 51–55 lane, 56 home
function where(colour, piece, place) {
    if (place < 0) {
        const y = YARD[colour], s = SPOTS[piece % 4]
        return { x: y[1] + s[0] / 40, y: y[0] + s[1] / 40, home: false }
    }
    if (place <= 50) {
        const rc = TRACK[(START[colour] + place) % 52]
        return { x: rc[1] + 0.5, y: rc[0] + 0.5, home: false }
    }
    if (place <= 55) {
        const rc = lane(colour, place - 50)
        return { x: rc[1] + 0.5, y: rc[0] + 0.5, home: false }
    }
    // Home: four spots in its colour's triangle of the middle
    const hg = [[-24, -46], [0, -46], [24, -46], [0, -24]]
    const p = hg[piece % 4]
    let dx = p[0], dy = p[1]
    if (colour === 0) { dx = p[1]; dy = -p[0] }        // red: the left triangle
    else if (colour === 2) { dx = -p[1]; dy = p[0] }   // yellow: the right
    else if (colour === 3) { dx = -p[0]; dy = -p[1] }  // blue: the bottom
    return { x: 7.5 + dx / 40, y: 7.5 + dy / 40, home: true }
}

// The squares a move goes over (for the dotted line), in squares
function path(colour, from, to) {
    const out = []
    if (from < 0) { const w = where(colour, 0, 0); out.push(w); return out }
    for (let p = from; p <= Math.min(to, 55); ++p) out.push(where(colour, 0, p))
    return out
}
