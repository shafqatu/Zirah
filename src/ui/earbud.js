.pragma library
// The colours and lines of Zirah's earbud drawings (Earbud.qml, EarbudCase.qml,
// EarbudBattery.qml, EarbudNoise.qml), from the canvas boards "AirPods" and
// "AirPodsDesktop". The shapes are Zirah's own, nobody's product outline.

// t, c: Theme.t and Theme.c; night: drawn on something dark
function inks(t, c, night) {
    if (c.mono) return { body: c.bg, shade: c.bg, tip: c.bg, line: c.text, dark: c.text, led: c.text }
    if (night) return { body: "#F4F4F5", shade: "#C9CAD1", tip: "#A1A1AA", line: "#52525B", dark: "#18181B", led: "#22C55E" }
    if (t.style === "unix" || t.style === "gray") return { body: "#FFFFFF", shade: "#DADDE6", tip: "#B4B8C5", line: "#3A3F50", dark: "#2A2D38", led: "#2F7D32" }
    return { body: "#FFFFFF", shade: "#DCE2EE", tip: "#B9C3D6", line: "#7C89A6", dark: "#1E293B", led: "#16A34A" }
}

// An ellipse as a path, turned by `turn` degrees
function oval(x, y, rx, ry, turn) {
    const a = (turn || 0) * Math.PI / 180, dx = rx * Math.cos(a), dy = rx * Math.sin(a)
    const n = (v) => v.toFixed(2)
    return "M" + n(x - dx) + " " + n(y - dy) + " a" + rx + " " + ry + " " + (turn || 0) + " 1 0 " + n(2 * dx) + " " + n(2 * dy)
         + " a" + rx + " " + ry + " " + (turn || 0) + " 1 0 " + n(-2 * dx) + " " + n(-2 * dy) + " z"
}

// What makes up each kind of earbud, back to front, in a box of 100 x 136:
// [path, fill ink ("" none), line ink ("" none), line width, opacity]
const shapes = {
    stem: [
        [oval(80, 45, 12, 19, 14), "tip", "line", 2, 1],
        ["M24 46h26v70a13 13 0 0 1-26 0z", "shade", "line", 2, 1],
        [oval(46, 38, 30, 29, 0), "body", "line", 2, 1],
        ["M30 56v56", "", "body", 5, 0.8],
        [oval(38, 28, 11, 6, -24), "dark", "", 0, 1]
    ],
    round: [
        [oval(82, 62, 12, 19, 14), "tip", "line", 2, 1],
        [oval(46, 66, 36, 33, 0), "shade", "line", 2, 1],
        [oval(40, 63, 27, 25, 0), "body", "line", 2, 1],
        [oval(62, 88, 7, 3.6, -30), "dark", "", 0, 1]
    ],
    bean: [
        ["M34 22 C58 8 84 26 80 50 C77 66 64 64 62 78 C60 100 34 112 20 94 C6 74 10 36 34 22z", "shade", "line", 2, 1],
        ["M36 30 C54 20 72 32 70 48 C68 58 56 60 53 74 C50 92 36 98 27 86 C16 70 18 40 36 30z", "body", "line", 2, 1],
        [oval(50, 40, 8, 4.6, 28), "dark", "", 0, 1]
    ],
    headset: [
        ["M18 78 V58 a32 32 0 0 1 64 0 v20", "", "line", 10, 1],
        ["M18 78 V58 a32 32 0 0 1 64 0 v20", "", "shade", 6, 1],
        ["M17 66h8a7 7 0 0 1 7 7v30a7 7 0 0 1-7 7h-8a11 11 0 0 1-11-11v-22a11 11 0 0 1 11-11z", "body", "line", 2, 1],
        ["M83 66h-8a7 7 0 0 0-7 7v30a7 7 0 0 0 7 7h8a11 11 0 0 0 11-11v-22a11 11 0 0 0-11-11z", "body", "line", 2, 1],
        ["M32 74v28 M68 74v28", "", "tip", 4, 1]
    ]
}
// Where it's pressed: the flat part of a stem, the middle of a round one
const press = {
    stem: "M37 76a10 10 0 0 1 10 10v10a10 10 0 0 1-20 0v-10a10 10 0 0 1 10-10z",
    round: oval(40, 63, 14, 14, 0), bean: oval(38, 72, 11, 11, 0), headset: oval(18, 88, 7, 12, 0)
}
function parts(shape) { return shapes[shape] || shapes.round }
function pressed(shape) { return press[shape] || press.round }

// Noise as a line across a picture 56 high, `amp(x)` its height
function noise(x0, x1, amp) {
    let d = ""
    for (let x = x0; x <= x1; x += 3) {
        const n = Math.sin(x * 0.55) * 0.55 + Math.sin(x * 0.23 + 1) * 0.35 + Math.sin(x * 1.1) * 0.2
        d += (d ? " L" : "M") + x + " " + (28 + n * amp(x)).toFixed(1)
    }
    return d
}
// What gets through in each listening mode
function heard(mode) {
    return mode === "cancel" ? () => 1.2 : mode === "adaptive" ? (x) => 14 - (x - 92) * 0.16 : mode === "open" ? () => 18 : () => 8
}
// Music before and after a call starts (320 x 64); drops: like a phone from there on
function music(drops) {
    let d = ""
    for (let x = 0; x <= 320; x += 4) {
        const after = x >= 160 && drops, n = Math.sin(x * 0.11) * 0.6 + Math.sin(x * 0.31 + 2) * 0.4
        d += (d ? " L" : "M") + x + " " + (32 + (after ? Math.round(n * 2) / 2 : n) * (after ? 7 : 24)).toFixed(1)
    }
    return d
}

// Line icons of the earbuds' pages and cards (24 x 24)
const icons = {
    buds: "M8 4a4 4 0 0 1 3 6.6V19a2 2 0 0 1-4 0v-7.2A4 4 0 0 1 8 4z M17 4a4 4 0 0 0-3 6.6V19a2 2 0 0 0 4 0v-7.2A4 4 0 0 0 17 4z",
    headphones: "M4 15v-3a8 8 0 0 1 16 0v3 M4 15a2 2 0 0 1 2-2h1v7H6a2 2 0 0 1-2-2z M20 15a2 2 0 0 0-2-2h-1v7h1a2 2 0 0 0 2-2z",
    rune: "M7 7l10 10-5 4V3l5 4L7 17",
    talk: "M4 5h16v11h-9l-4 4v-4H4z M8 9.5h8 M8 12.5h5",
    ear: "M7 9.5a5.5 5.5 0 0 1 11 0c0 4-3.6 4.6-3.6 7.6A2.9 2.9 0 0 1 9 18.4 M10 9.8a2.4 2.4 0 0 1 4.8 0c0 1.7-1.6 2-1.6 3.4",
    volume: "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M15.5 9a4 4 0 0 1 0 6 M18 6.5a8 8 0 0 1 0 11",
    mic: "M12 3a3 3 0 0 1 3 3v5a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3z M6 11a6 6 0 0 0 12 0 M12 17v4",
    star: "M12 3l2.2 5.8L20 11l-5.8 2.2L12 19l-2.2-5.8L4 11l5.8-2.2z",
    update: "M12 4v11 M7 10l5 5 5-5 M5 20h14",
    pin: "M12 21c4-4.6 6-7.8 6-10.5a6 6 0 0 0-12 0C6 13.2 8 16.4 12 21z M12 8.3a2.2 2.2 0 1 0 0 4.4a2.2 2.2 0 1 0 0-4.4z",
    share: "M4 8h13 M14 5l3 3-3 3 M20 16H7 M10 13l-3 3 3 3",
    sliders: "M4 7h9 M17 7h3 M15 4.5v5 M4 17h3 M11 17h9 M9 14.5v5",
    again: "M20 11a8 8 0 1 0-2.3 6.3 M20 5v6h-6",
    key: "M8 8a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M12 12h9 M17.5 12v3.5 M21 12v2.5",
    bolt: "M13 3L5 14h6l-1 7 8-11h-6z",
    sound: "M4 10v4 M8 7v10 M12 4v16 M16 7v10 M20 10v4",
    touch: "M9 11V5a1.8 1.8 0 0 1 3.6 0v5 M12.6 10a1.8 1.8 0 0 1 3.4 1 M16 11.4a1.7 1.7 0 0 1 3.2.8V15a6 6 0 0 1-6 6h-1.6a5 5 0 0 1-3.8-1.8L4.4 15a1.7 1.7 0 0 1 2.6-2.2L9 14.6"
}
