pragma Singleton
import QtQuick
import Zirah.Ui

// Zirah Store's colours in each theme, from the design's board (the same
// rules as Lockers'): the coloured top cards (a light wash, or a deep colour
// with white text), the category tiles, the status colours and the lines
// between rows. Mono stays one bit: black and white, patterns, no colours.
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

    // A colour for an app without one of its own (bars, tiles), from its id
    readonly property var hues: ["#DB2777", "#0284C7", "#E11D48", "#4F46E5", "#2563EB", "#B45309", "#D97706", "#059669", "#7C3AED", "#0891B2"]
    function hueOf(id) {
        let h = 0
        for (let i = 0; i < (id || "").length; i++) h = (h * 31 + id.charCodeAt(i)) & 0x7fffffff
        return hues[h % hues.length]
    }

    // Icons (24-unit SVG paths, as on the board)
    readonly property var icons: ({
        sparkle: "M12 3l2.2 5.8L20 11l-5.8 2.2L12 19l-2.2-5.8L4 11l5.8-2.2z M19 3v4 M17 5h4",
        pen: "M4 20l4-1 11-11-3-3L5 16z M14 7l3 3",
        briefcase: "M4 8h16v11H4z M9 8V5h6v3 M4 13h16",
        gamepad: "M7 9h10a4 4 0 0 1 4 4 3 3 0 0 1-5 2.2L14.5 14h-5L8 15.2A3 3 0 0 1 3 13a4 4 0 0 1 4-4z M8 11v3 M6.5 12.5h3 M15.5 12h.01 M17.5 13.5h.01",
        book: "M4 5h6a2 2 0 0 1 2 2v12a2 2 0 0 0-2-2H4z M20 5h-6a2 2 0 0 0-2 2v12a2 2 0 0 1 2-2h6z",
        code: "M8 8l-4 4 4 4 M16 8l4 4-4 4 M13.5 6l-3 12",
        chat: "M4 5h16v11H9l-5 4z",
        music: "M9 18V6l11-2v12 M9 18a3 3 0 1 1-6 0a3 3 0 1 1 6 0z M20 16a3 3 0 1 1-6 0a3 3 0 1 1 6 0z",
        tools: "M14.5 5.5a4 4 0 0 0-5 5L4 16l4 4 5.5-5.5a4 4 0 0 0 5-5l-2.5 2.5-3-1-1-3z",
        apps: "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h6v6h-6z",
        refresh: "M20 11a8 8 0 0 0-14.5-4.5L4 8 M4 4v4h4 M4 13a8 8 0 0 0 14.5 4.5L20 16 M20 20v-4h-4",
        gear: "M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M12 2v3 M12 19v3 M4.9 4.9l2.1 2.1 M17 17l2.1 2.1 M2 12h3 M19 12h3 M4.9 19.1L7 17 M17 7l2.1-2.1",
        checked: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5",
        people: "M9 11a3.5 3.5 0 1 0 0-7a3.5 3.5 0 1 0 0 7z M3 20c0-3.3 2.7-6 6-6s6 2.7 6 6 M16 4.5a3.5 3.5 0 0 1 0 6.5 M18 14c2 .7 3 2.8 3 6",
        search: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20",
        photo: "M4 5h16v14H4z M4 16l5-5 4 4 2-2 5 5 M15 9h.01",
        warn: "M12 4l9 16H3z M12 10v4 M12 17h.01",
        folder: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z",
        usb: "M12 3v14 M9 6l3-3 3 3 M7 11v2l5 3 5-3v-2 M12 17a2 2 0 1 0 0 4a2 2 0 1 0 0-4z",
        lock: "M6 11V8a6 6 0 0 1 12 0v3 M5 11h14v10H5z",
        check: "M5 12.5l4.5 4.5L19 7.5", ok: "M5 12.5l4.5 4.5L19 7.5",
        star: "M12 3l2.8 5.8 6.2.9-4.5 4.4 1 6.2L12 17.4l-5.5 2.9 1-6.2L3 9.7l6.2-.9z",
        copyright: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M15 9.5a3.5 3.5 0 1 0 0 5",
        box: "M12 3l8 4.5v9L12 21l-8-4.5v-9z M12 12l8-4.5 M12 12v9 M12 12L4 7.5",
        layers: "M12 3l9 5-9 5-9-5z M3 13l9 5 9-5",
        back: "M15 5l-7 7 7 7", next: "M9 5l7 7-7 7",
        download: "M12 4v11 M7 10l5 5 5-5 M4 19h16",
        globe: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c3 3 3 15 0 18 M12 3c-3 3-3 15 0 18",
        bell: "M6 16V11a6 6 0 0 1 12 0v5l2 2H4z M10 21h4",
        sound: "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M16 9a4 4 0 0 1 0 6",
        pick: "M6 3h8l4 4v14H6z M14 3v4h4 M9 14l2 2 4-4",
        camera: "M4 8h3l2-3h6l2 3h3v11H4z M12 10a3.5 3.5 0 1 0 0 7a3.5 3.5 0 1 0 0-7z",
        eye: "M2 12s3.5-7 10-7 10 7 10 7-3.5 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z",
        door: "M6 3h12v18H6z M14 12h.01 M3 21h18",
        window: "M3 5h18v14H3z M3 9h18",
        cog: "M4 5h16v11H4z M8 20h8 M12 16v4",
        chip: "M7 7h10v10H7z M10 3v4 M14 3v4 M10 17v4 M14 17v4 M3 10h4 M3 14h4 M17 10h4 M17 14h4",
        bluetooth: "M7 7l10 10-5 5V2l5 5L7 17",
        printer: "M6 9V3h12v6 M6 17H4v-8h16v8h-2 M6 14h12v7H6z",
        key: "M4 12a4 4 0 1 0 8 0a4 4 0 1 0-8 0z M12 12h9 M18 12v3 M21 12v2",
        plus: "M12 5v14 M5 12h14", more: "M5 12h.01 M12 12h.01 M19 12h.01", x: "M6 6l12 12 M18 6L6 18",
        undo: "M9 14L4 9l5-5 M4 9h11a5 5 0 0 1 0 10h-3",
        gauge: "M4 17a8 8 0 1 1 16 0 M12 17l4-5",
        open: "M14 4h6v6 M20 4l-9 9 M18 14v6H4V6h6",
        arrow: "M5 12h14 M13 6l6 6-6 6", trash: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13",
        clock: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3 2",
        pause: "M8 5v14 M16 5v14"
    })
}
