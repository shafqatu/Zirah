.pragma library

// The assistant's colours (the canvas boards AISetup and AIRecords,
// ai-common.js): its purple (FxIcon "ai"), finished for the theme, and the
// tones, tiers and kinds its pages use. Shared with Welcome's step 8.

var AI = "#9333EA"
var DEEP = "#6D28D9"
// The models' sizes, and the kinds of things handed to it (the AI log)
var tierHue = { Tiny: "#0891B2", Small: "#16A34A", Medium: AI, Large: "#EA580C" }
var kindHue = { typed: "#2563EB", text: "#0891B2", file: "#EA580C", security: "#16A34A", office: "#9333EA", workflows: "#0D9488", change: "#64748B" }
// People's circles, by their place among the accounts (Alex blue, Sam pink…)
var people = ["#2563EB", "#DB2777", "#7C3AED", "#EA580C", "#16A34A", "#0D9488"]

// Colour mixing (as Paint.js; kept here so this file stands alone)
var Paint = {
    mix: function (a, b, f) {
        a = Qt.color(a); b = Qt.color(b)
        return Qt.rgba(a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, 1)
    },
    alpha: function (a, x) { a = Qt.color(a); return Qt.rgba(a.r, a.g, a.b, x) }
}

// {ink, soft, line, mid, dk, mono, classic, unix, gray, gel, square}
function ai(t, c) {
    const mono = c.mono === true
    const unix = t.style === "unix", gray = t.style === "gray", classic = unix || gray
    const dk = !mono && t.dark === true
    const violet = Qt.rgba(192 / 255, 132 / 255, 252 / 255, 1)
    return {
        mono: mono, dk: dk, unix: unix, gray: gray, classic: classic, gel: t.style === "gel", square: c.square === true,
        ink: mono ? c.text : dk ? "#D8B4FE" : unix ? "#5B21B6" : gray ? "#5B1FA0" : "#7E22CE",
        soft: mono ? c.bg : dk ? Paint.alpha(violet, 0.16) : unix ? Paint.mix(AI, "#D3D6DE", 0.8) : Paint.alpha(AI, 0.09),
        line: mono ? c.text : dk ? Paint.alpha(violet, 0.45) : Paint.alpha(AI, 0.35),
        mid: hue(AI, t, c).mid,
        // A card on the page (the boards' k.card): white on the light themes
        card: mono ? c.bg : classic ? t.cardBg : dk ? Qt.rgba(1, 1, 1, 0.05) : t.style === "gel" ? t.cardBg : Qt.rgba(1, 1, 1, 0.82),
        cardBorder: mono ? c.text : classic || t.style === "gel" ? t.cardBorder : dk ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.09),
        track: mono ? c.bg : classic ? (dk ? Paint.mix(t.text, c.bg, 0.72) : unix ? "#9EA3B2" : "#CCCCCC") : dk ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08),
        // The system's share of a bar (memory, disk)
        system: mono ? c.text : dk ? Qt.rgba(1, 1, 1, 0.35) : classic ? "#8A8F9E" : "#94A3B8"
    }
}

// A colour of the page, as the boards finish it: {ink, mid, soft, wash, line}
function hue(h, t, c) {
    const mono = c.mono === true
    const unix = t.style === "unix", gray = t.style === "gray"
    const dk = !mono && t.dark === true
    if (mono) return { ink: c.text, mid: c.text, soft: c.bg, wash: c.bg, line: c.text }
    if (dk) return { ink: Paint.mix(h, "#FFFFFF", 0.45), mid: Paint.mix(h, "#FFFFFF", 0.12), soft: Paint.alpha(h, 0.24), wash: Paint.alpha(h, 0.12), line: Paint.alpha(h, 0.55) }
    if (unix) return { ink: Paint.mix(h, "#1F2330", 0.45), mid: Paint.mix(h, "#8A8F9E", 0.35), soft: Paint.mix(h, "#D3D6DE", 0.78), wash: Paint.mix(h, "#D3D6DE", 0.88), line: "#5E6373" }
    if (gray) return { ink: Paint.mix(h, "#000000", 0.35), mid: Paint.mix(h, "#808080", 0.15), soft: Paint.mix(h, "#FFFFFF", 0.8), wash: Paint.mix(h, "#FFFFFF", 0.9), line: "#888888" }
    return { ink: Paint.mix(h, "#0F172A", 0.3), mid: Qt.color(h), soft: Paint.mix(h, "#FFFFFF", 0.85), wash: Paint.mix(h, "#FFFFFF", 0.93), line: Paint.mix(h, "#FFFFFF", 0.55) }
}

// ok, warn, bad, none: {ink, fill, soft, line}
function tones(t, c) {
    const mono = c.mono === true
    const unix = t.style === "unix", gray = t.style === "gray", classic = unix || gray
    const dk = !mono && t.dark === true
    const ink = c.text, paper = c.bg
    const w = (a) => Qt.rgba(1, 1, 1, a)
    return {
        ok: { ink: mono ? ink : dk ? (classic ? t.okDot : "#4ADE80") : unix ? "#2F7D32" : gray ? "#1E7B1E" : "#15803D",
              fill: mono ? ink : dk ? (classic ? t.okDot : "#22C55E") : unix ? "#2F7D32" : "#16A34A",
              soft: mono ? paper : dk ? Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0.14) : Paint.alpha("#16A34A", 0.12),
              line: mono ? ink : dk ? Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0.4) : Paint.alpha("#16A34A", 0.4) },
        warn: { ink: mono ? ink : dk ? "#FBBF24" : "#B45309", fill: mono ? ink : "#F59E0B",
                soft: mono ? paper : dk ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.14) : Paint.alpha("#F59E0B", 0.14),
                line: mono ? ink : dk ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.45) : Paint.alpha("#D97706", 0.45) },
        bad: { ink: mono ? ink : dk ? (classic ? t.danger : "#F87171") : t.danger,
               fill: mono ? ink : dk ? (classic ? t.danger : "#EF4444") : t.danger,
               soft: mono ? paper : dk ? Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.12) : Paint.alpha(unix ? "#9B2335" : "#DC2626", 0.08),
               line: mono ? ink : dk ? Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.55) : Paint.alpha(unix ? "#9B2335" : "#DC2626", 0.55) },
        none: { ink: c.muted, fill: mono ? ink : dk ? w(0.4) : "#94A3B8", soft: mono ? paper : dk ? w(0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06),
                line: mono ? ink : classic ? t.divider : dk ? w(0.10) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.10) }
    }
}

// The room the walls picture draws: its floor and its walls
function room(t, c) {
    const mono = c.mono === true, dk = !mono && t.dark === true
    const unix = t.style === "unix", gray = t.style === "gray"
    return { fill: mono ? c.bg : dk ? "#2A2A2E" : unix ? "#D3D6DE" : gray ? "#FFFFFF" : "#F8FAFC",
             wall: mono ? c.text : dk ? "#8A8A93" : unix ? "#5E6373" : gray ? "#555555" : t.style === "gel" ? "#5B7DB8" : "#94A3B8",
             width: unix || gray || mono ? 4 : 6,
             no: mono ? c.text : dk ? Qt.rgba(1, 1, 1, 0.3) : Qt.rgba(100 / 255, 116 / 255, 139 / 255, 0.6) }
}

// Line drawings the pages share (24-unit paths)
var icons = {
    spark: "M12 3l1.8 5.2L19 10l-5.2 1.8L12 17l-1.8-5.2L5 10l5.2-1.8z M19 16l.8 2.2L22 19l-2.2.8L19 22l-.8-2.2L16 19l2.2-.8z",
    sparkOne: "M12 3l1.8 5.2L19 10l-5.2 1.8L12 17l-1.8-5.2L5 10l5.2-1.8z",
    // Zirah Workflows: two boxes wired into a third
    flow: "M3 4.5h6v5H3z M3 14.5h6v5H3z M15 9.5h6v5h-6z M9 7h3v5h3 M9 17h3v-5",
    check: "M5 12.5l4.5 4.5L19 7.5",
    cross: "M7 7l10 10 M17 7L7 17",
    chat: "M4 5h16v11H9l-5 4z",
    memory: "M4 8h16v8H4z M7 8v8 M10 8v8 M13 8v8 M16 8v8 M6 16v3 M18 16v3",
    cpu: "M8 8h8v8H8z M5 5h14v14H5z M9 2v3 M15 2v3 M9 19v3 M15 19v3 M2 9h3 M2 15h3 M19 9h3 M19 15h3",
    gpu: "M3 7h18v10H3z M7 17v3 M17 17v3 M8 12a2 2 0 1 0 4 0a2 2 0 1 0-4 0z M15 10h3 M15 14h3",
    disk: "M4 6h16v12H4z M4 13h16 M16 16h.01",
    fingerprint: "M7 11a5 5 0 0 1 10 0c0 3-.5 5.5-1.5 7.5 M12 11c0 3.5-.6 6.5-2 9 M9.5 11a2.5 2.5 0 0 1 5 0c0 1.2-.1 2.4-.3 3.5 M4.5 14c.3-1 .5-2 .5-3a7 7 0 0 1 12.5-4.3 M19 11c0 1 0 2-.2 3",
    history: "M4 12a8 8 0 1 0 2.3-5.6 M4 4v4.5h4.5 M12 8v4l3 2",
    eye: "M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z",
    hand: "M8 11V5.5a1.5 1.5 0 0 1 3 0V11 M11 10V4.5a1.5 1.5 0 0 1 3 0V11 M14 10.5V6.5a1.5 1.5 0 0 1 3 0V14c0 4-2.5 7-6.5 7-3 0-4.5-1.5-6-4l-2-3.5a1.5 1.5 0 0 1 2.6-1.5L8 14V8",
    click: "M9 9l11 4-5 1.5L13.5 20z M5 3v3 M1.5 6.5l2 1.5 M3 11l2.5-1 M10 2.5L9 5",
    lock: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3",
    shield: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z",
    text: "M5 6h14 M5 10h14 M5 14h10 M5 18h7",
    doc: "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6",
    file: "M7 3h7l5 5v13H7z M14 3v5h5",
    globe: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.5 3.5 5.5 3.5 9s-1 6.5-3.5 9 M12 3c-2.5 2.5-3.5 5.5-3.5 9s1 6.5 3.5 9",
    down: "M12 4v12 M7 11l5 5 5-5 M5 20h14",
    clock: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3 2",
    meter: "M4 16a8 8 0 1 1 16 0 M12 16l4-5",
    restart: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4.5h-4.5",
    wifi: "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01",
    plus: "M12 5v14 M5 12h14",
    power: "M12 3v8 M6.4 6.6a8 8 0 1 0 11.2 0",
    trash: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13 M10 11v6 M14 11v6",
    key: "M15 7a4 4 0 1 0-3.7 5.5L4 19.8V21h3v-2h2v-2h2l1.5-1.5A4 4 0 0 0 15 7z",
    info: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v6 M12 7.5h.01",
    warn: "M12 4l9 16H3z M12 10v4 M12 17h.01",
    usb: "M9 3h6v5H9z M7 8h10v9a4 4 0 0 1-4 4h-2a4 4 0 0 1-4-4z",
    checked: "M12 3l2.4 1.8 3-.2.8 2.9 2.5 1.7-1 2.8 1 2.8-2.5 1.7-.8 2.9-3-.2L12 21l-2.4-1.8-3 .2-.8-2.9-2.5-1.7 1-2.8-1-2.8 2.5-1.7.8-2.9 3 .2z M9 12l2 2 4-4",
    chevron: "M6 9l6 6 6-6",
    gear: "M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M19.4 13a7.6 7.6 0 0 0 0-2l2-1.6-2-3.4-2.4 1a7 7 0 0 0-1.7-1L15 3.5h-4L10.7 6a7 7 0 0 0-1.7 1l-2.4-1-2 3.4L6.6 11a7.6 7.6 0 0 0 0 2l-2 1.6 2 3.4 2.4-1a7 7 0 0 0 1.7 1l.3 2.5h4l.3-2.5a7 7 0 0 0 1.7-1l2.4 1 2-3.4z"
}

// "Things people ask it" (examples; they're the boards' own)
function asks() {
    return [qsTr("Turn on the night light"), qsTr("Set a timer for 10 minutes"), qsTr("Explain this error message"),
            qsTr("Make this email shorter and kinder"), qsTr("What does “metered network” mean?"), qsTr("Why would an app want the microphone?")]
}

// Numbers in words
function gb(n) { return (Math.round(n * 10) / 10).toLocaleString(Qt.locale(), "f", n % 1 === 0 || n >= 100 ? 0 : 1) + " GB" }
// Bytes, as the disk line says them: "212 GB", "7.5 GB", "820 MB"
function size(n) {
    if (n >= 1e11) return Math.round(n / 1e9).toLocaleString(Qt.locale(), "f", 0) + " GB"
    if (n >= 1e9) return (n / 1e9).toLocaleString(Qt.locale(), "f", 1) + " GB"
    if (n >= 1e7) return Math.round(n / 1e6) + " MB"
    if (n >= 1e6) return (n / 1e6).toLocaleString(Qt.locale(), "f", 1) + " MB"
    return Math.round(n / 1e3) + " KB"
}
function grouped(n) { return Math.round(n).toLocaleString(Qt.locale(), "f", 0) }
// "2026-12-01" → "1 Dec"
function shortDate(iso) {
    const d = new Date(iso + "T12:00:00")
    return isNaN(d.getTime()) ? iso : d.toLocaleDateString(Qt.locale(), "d MMM")
}
function hhmm(epoch) { return new Date(epoch * 1000).toLocaleTimeString(Qt.locale(), "HH:mm") }
