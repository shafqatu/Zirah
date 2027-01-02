pragma Singleton
import QtQuick
import Zirah.Ui

// Lockers' colours in each theme, from the design's board: the coloured top
// cards (a light wash, or a deep colour with white text), the image tiles,
// the status colours and the lines between rows. Mono stays one bit: black
// and white (white on black in Mono Inverted), patterns instead of colours.
QtObject {
    id: look
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool glass: t.style === "glass" && t.dark === true   // the dark glass: Glass Midnight (Glass was charcoal by day until 0.9.13)
    readonly property bool gel: t.style === "gel"
    readonly property bool unix: t.style === "unix"
    readonly property bool gray: t.style === "gray"
    readonly property bool classic: unix || gray
    readonly property bool dark: t.dark === true
    readonly property bool square: t.appRadius === 0
    readonly property color ink: c.text
    readonly property color paper: mono ? c.bg : (dark ? "#1E1E21" : "#FFFFFF")

    // Corners
    readonly property real ir: square ? 0 : 8
    readonly property real heroR: square ? 0 : 12
    readonly property real pillR: square ? 0 : 10
    readonly property real rowR: square ? 0 : 6

    function rgba(h, a) { const x = Qt.color(h); return Qt.rgba(x.r, x.g, x.b, a) }
    function mix(a, b, f) {
        const x = Qt.color(a), y = Qt.color(b)
        return Qt.rgba(x.r + (y.r - x.r) * f, x.g + (y.g - x.g) * f, x.b + (y.b - x.b) * f, 1)
    }

    // Lines between rows and under the tabs
    readonly property color line: mono ? ink : (dark ? c.divider : (classic ? c.divider : rgba("#0F172A", 0.10)))
    // Cards on the page
    readonly property color card: mono ? paper : (dark ? Qt.rgba(1, 1, 1, 0.05) : (unix ? "#C3C7D2" : (gray ? "#EEEEEE" : Qt.rgba(1, 1, 1, 0.82))))
    readonly property color cardSolid: mono ? paper : (dark ? "#27272B" : (unix ? "#D3D6DE" : "#FFFFFF"))
    readonly property color cardBorder: mono ? ink : (dark ? Qt.rgba(1, 1, 1, 0.10) : (unix ? "#5E6373" : (gray ? "#888888" : rgba("#0F172A", 0.09))))
    readonly property color track: mono ? paper : (dark ? Qt.rgba(1, 1, 1, 0.12) : (unix ? "#9EA3B2" : (gray ? "#CCCCCC" : rgba("#0F172A", 0.08))))
    readonly property color iconBg: mono ? paper : (dark ? Qt.rgba(1, 1, 1, 0.08) : rgba("#0F172A", 0.05))
    readonly property color code: mono ? paper : (dark ? Qt.rgba(0, 0, 0, 0.3) : (unix ? "#C3C7D2" : (gray ? "#FFFFFF" : "#F8FAFC")))
    // The accent on the page (Unix Classic's slate is too light for text on its grey)
    readonly property color accent: mono ? ink : (unix && !dark ? Qt.darker(c.accent, 1.5) : c.accent)
    readonly property color accentFill: mono ? ink : c.accent
    readonly property color accentSoft: mono ? paper : rgba(c.accent, dark ? 0.18 : 0.10)

    // Status: ok, warn, bad, info, none → { ink, fill, soft }
    function tone(kind) {
        if (mono) return { ink: ink, fill: ink, soft: paper }
        const map = {
            ok: { ink: dark ? "#4ADE80" : (unix ? "#2F7D32" : (gray ? "#1E7B1E" : "#15803D")), fill: dark ? "#22C55E" : (unix ? "#2F7D32" : "#16A34A"), base: "#16A34A" },
            warn: { ink: dark ? "#FBBF24" : "#B45309", fill: "#F59E0B", base: "#F59E0B" },
            bad: { ink: dark ? "#F87171" : (unix ? "#9B2335" : "#DC2626"), fill: dark ? "#EF4444" : (unix ? "#9B2335" : "#DC2626"), base: "#DC2626" },
            info: { ink: accent, fill: accentFill, base: String(c.accent) },
            none: { ink: c.muted, fill: dark ? Qt.rgba(1, 1, 1, 0.4) : "#94A3B8", base: "#94A3B8" }
        }
        const m = map[kind] || map.none
        return { ink: m.ink, fill: m.fill, soft: kind === "none" ? (dark ? Qt.rgba(1, 1, 1, 0.08) : rgba("#0F172A", 0.06)) : rgba(m.base, dark ? 0.16 : 0.12) }
    }

    // An image's or box's tile: its colour with a white letter (box: a lighter strip on top)
    function tileBg(h, box) {
        if (mono) return box ? ink : paper
        if (unix) return mix(h, "#2A2D38", 0.35)
        if (gray) return mix(h, "#000000", 0.12)
        return h
    }
    function tileInk(box) { return mono ? (box ? paper : ink) : "#FFFFFF" }
    function tileBorder(h) { return mono ? ink : (classic ? (unix ? "#1F2330" : "#000000") : (gel ? mix(h, "#0F172A", 0.35) : "transparent")) }

    // A light card washed in a colour (the pages' top cards)
    function heroOf(h) {
        if (mono) return { a: paper, b: paper, border: ink, ink: ink, mid: ink, soft: paper }
        if (dark) return { a: rgba(h, 0.26), b: rgba(h, 0.12), border: rgba(h, 0.38), ink: mix(h, "#FFFFFF", 0.45), mid: mix(h, "#FFFFFF", 0.12), soft: rgba(h, 0.24) }
        if (unix) return { a: mix(h, "#D3D6DE", 0.85), b: mix(h, "#D3D6DE", 0.9), border: "#5E6373", ink: mix(h, "#1F2330", 0.45), mid: mix(h, "#8A8F9E", 0.35), soft: mix(h, "#D3D6DE", 0.78) }
        if (gray) return { a: mix(h, "#FFFFFF", 0.88), b: mix(h, "#FFFFFF", 0.92), border: "#888888", ink: mix(h, "#000000", 0.35), mid: mix(h, "#808080", 0.15), soft: mix(h, "#FFFFFF", 0.8) }
        return { a: mix(h, "#FFFFFF", gel ? 0.78 : 0.82), b: mix(h, "#FFFFFF", 0.94), border: mix(h, "#FFFFFF", 0.7), ink: mix(h, "#0F172A", 0.3), mid: h, soft: mix(h, "#FFFFFF", 0.85) }
    }
    // A deep card in a colour, with white text
    function deepOf(h) {
        if (mono) return { a: ink, b: ink, text: paper, muted: paper, border: ink }
        if (unix) return { a: mix(h, "#2A2D38", 0.55), b: mix(h, "#2A2D38", 0.55), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.85), border: "#2A2D38" }
        if (gray) return { a: mix(h, "#000000", 0.35), b: mix(h, "#000000", 0.35), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.85), border: "#000000" }
        if (dark) return { a: mix(h, "#18181B", 0.3), b: mix(h, "#18181B", 0.68), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.78), border: Qt.rgba(1, 1, 1, 0.14) }
        return { a: mix(h, "#0F172A", 0.18), b: mix(h, "#0F172A", 0.55), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.8), border: "transparent" }
    }
    // Colours that tell the memory parts apart on a deep card
    function partColor(i) {
        if (mono) return i % 2 === 0 ? paper : Qt.rgba(paper.r, paper.g, paper.b, 0.5)
        const list = classic ? ["#9CC3FF", "#F9C97A", "#FFB4A0", "#9FE3C4", "#E0C3FF"] : ["#A5B4FC", "#FCD34D", "#FDBA74", "#6EE7B7", "#F9A8D4"]
        return list[i % list.length]
    }
    // The terminal inside: dark in most themes, black on white in Gray Classic and Mono
    readonly property bool lightTerm: mono || gray
    readonly property color termBg: mono ? paper : (gray ? "#FFFFFF" : (unix ? "#1C2B31" : (glass ? "#111113" : "#0F172A")))
    readonly property color termInk: lightTerm ? (mono ? ink : "#000000") : "#E2E8F0"

    // Icons (24-unit SVG paths, as on the board)
    readonly property var icons: ({
        grid: "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h6v6h-6z",
        cube: "M12 3l8 4.5v9L12 21l-8-4.5v-9z M12 12l8-4.5 M12 12v9 M12 12L4 7.5",
        box: "M3 5h18v15H3z M3 9h18 M7 13l3 2.5L7 18 M12 18h4",
        project: "M5 5h6v6H5z M13 13h6v6h-6z M8 11v5h5",
        layers: "M12 3l9 5-9 5-9-5z M3 13l9 5 9-5",
        can: "M5 6c0-1.7 3.1-3 7-3s7 1.3 7 3v12c0 1.7-3.1 3-7 3s-7-1.3-7-3z M5 6c0 1.7 3.1 3 7 3s7-1.3 7-3",
        vm: "M3 4h18v12H3z M8 20h8 M12 16v4",
        plus: "M12 5v14 M5 12h14",
        folder: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z",
        plug: "M9 2v6 M15 2v6 M6 8h12v4a6 6 0 0 1-12 0z M12 18v4",
        globe: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c3 3 3 15 0 18 M12 3c-3 3-3 15 0 18",
        key: "M4 12a4 4 0 1 0 8 0a4 4 0 1 0-8 0z M12 12h9 M18 12v3 M21 12v2",
        lock: "M6 11V8a6 6 0 0 1 12 0v3 M5 11h14v10H5z",
        dock: "M3 17h18v4H3z M6 12h5v5H6z M13 12h5v5h-5z",
        disk: "M4 5h16v14H4z M4 14h16 M8 17h.01",
        refresh: "M20 11a8 8 0 0 0-14.5-4.5L4 8 M4 4v4h4 M4 13a8 8 0 0 0 14.5 4.5L20 16 M20 20v-4h-4",
        stop: "M7 7h10v10H7z", play: "M8 5l11 7-11 7z", restart: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v5h-5",
        more: "M5 12h.01 M12 12h.01 M19 12h.01",
        term: "M4 6l5 5-5 5 M11 18h9", window: "M3 5h18v14H3z M3 9h18",
        sound: "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M16 9a4 4 0 0 1 0 6",
        chip: "M7 7h10v10H7z M10 3v4 M14 3v4 M10 17v4 M14 17v4 M3 10h4 M3 14h4 M17 10h4 M17 14h4",
        usb: "M12 3v14 M9 6l3-3 3 3 M7 11v2l5 3 5-3v-2 M12 17a2 2 0 1 0 0 4a2 2 0 1 0 0-4z",
        shield: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z", ok: "M5 12.5l4.5 4.5L19 7.5",
        clock: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3 2",
        sliders: "M4 7h10 M18 7h2 M4 17h4 M12 17h8 M14 5v4 M8 15v4", pkg: "M4 8l8-4 8 4v8l-8 4-8-4z M4 8l8 4 8-4 M12 12v8",
        arrowIn: "M12 4v11 M7 10l5 5 5-5 M4 19h16", warn: "M12 4l9 16H3z M12 10v4 M12 17h.01",
        trash: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13", search: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20",
        back: "M15 5l-7 7 7 7", laptop: "M4 5h16v10H4z M2 19h20", x: "M6 6l12 12 M18 6L6 18",
        file: "M6 3h8l4 4v14H6z M14 3v4h4",
        chev: "M9 6l6 6-6 6", mic: "M12 3a3 3 0 0 0-3 3v6a3 3 0 0 0 6 0V6a3 3 0 0 0-3-3z M5 11a7 7 0 0 0 14 0 M12 18v3",
        calc: "M6 3h12v18H6z M9 7h6 M9 11.5h.01 M12 11.5h.01 M15 11.5h.01 M9 15h.01 M12 15h.01 M15 15h.01 M9 18h.01 M12 18h.01 M15 18h.01"
    })
}
