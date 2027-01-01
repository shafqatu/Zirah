pragma Singleton
import QtQuick
import Zirah.Ui

// Zirah Calendar's colours in each theme, from the design's boards (the same
// rules as the other must-have boards): an event is its calendar's colour,
// washed (picked: deep); people get a colour of their own; Mono stays one
// bit, black and white.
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
    readonly property color muted: c.muted
    readonly property color paper: mono ? "#FFFFFF" : (dark ? "#1E1E21" : "#FFFFFF")

    readonly property real ir: square ? 0 : 8
    readonly property real boxR: square ? 0 : 5
    readonly property real heroR: square ? 0 : 12
    readonly property real pillR: square ? 0 : 10
    readonly property real rowR: square ? 0 : 6

    function rgba(h, a) { const x = Qt.color(h); return Qt.rgba(x.r, x.g, x.b, a) }
    function mix(a, b, f) {
        const x = Qt.color(a), y = Qt.color(b)
        return Qt.rgba(x.r + (y.r - x.r) * f, x.g + (y.g - x.g) * f, x.b + (y.b - x.b) * f, 1)
    }
    function plural(n, one, many) { return n === 1 ? one : many.arg(n) }

    readonly property color line: mono ? "#000000" : (dark ? Qt.rgba(1, 1, 1, 0.10) : (classic ? c.divider : rgba("#0F172A", 0.09)))
    readonly property color lineSoft: mono ? "#000000" : (dark ? Qt.rgba(1, 1, 1, 0.06) : (classic ? Qt.rgba(0, 0, 0, 0.12) : rgba("#0F172A", 0.05)))
    readonly property color card: mono ? "#FFFFFF" : (dark ? Qt.rgba(1, 1, 1, 0.05) : (unix ? "#C3C7D2" : (gray ? "#EEEEEE" : Qt.rgba(1, 1, 1, 0.82))))
    readonly property color cardSolid: mono ? "#FFFFFF" : (dark ? "#27272B" : (unix ? "#D3D6DE" : (gray ? "#FFFFFF" : "#FFFFFF")))
    readonly property color cardBorder: mono ? "#000000" : (dark ? Qt.rgba(1, 1, 1, 0.10) : (unix ? "#5E6373" : (gray ? "#888888" : rgba("#0F172A", 0.09))))
    readonly property color accent: mono ? "#000000" : (unix && !dark ? Qt.darker(c.accent, 1.5) : c.accent)
    readonly property color accentFill: mono ? "#000000" : c.accent
    readonly property color accentSoft: mono ? "#FFFFFF" : rgba(c.accent, dark ? 0.18 : 0.10)
    readonly property color todayBg: mono ? "#FFFFFF" : (dark ? Qt.rgba(1, 1, 1, 0.035) : (classic ? Qt.rgba(1, 1, 1, 0.35) : rgba(c.accent, 0.035)))
    readonly property color weekendBg: mono ? "#FFFFFF" : (dark ? Qt.rgba(0, 0, 0, 0.12) : (classic ? Qt.rgba(0, 0, 0, 0.04) : rgba("#0F172A", 0.018)))
    readonly property color nowInk: mono ? "#000000" : (dark ? "#F87171" : (unix ? "#9B2335" : "#DC2626"))
    // The sheet over the window
    readonly property color sheetBg: mono ? "#FFFFFF" : (dark ? "#232327" : (unix ? "#D3D6DE" : (gray ? "#DDDDDD" : "#FFFFFF")))
    readonly property color sheetBorder: mono ? "#000000" : (dark ? Qt.rgba(1, 1, 1, 0.14) : (unix ? "#2A2D38" : (gray ? "#000000" : rgba("#0F172A", 0.12))))
    readonly property color dim: mono ? Qt.rgba(1, 1, 1, 0.55) : (dark ? Qt.rgba(0, 0, 0, 0.45) : (classic ? Qt.rgba(0, 0, 0, 0.18) : rgba("#0F172A", 0.22)))

    // A colour's washes in this theme (the boards' hueOf)
    function hue(h) {
        if (!h) h = "#64748B"
        if (mono) return { h: "#000000", ink: "#000000", mid: "#000000", deep: "#000000", soft: "#FFFFFF", wash: "#FFFFFF", line: "#000000", faint: "#FFFFFF" }
        if (dark) return { h: h, ink: mix(h, "#FFFFFF", 0.45), mid: mix(h, "#FFFFFF", 0.12), deep: h, soft: rgba(h, 0.24), wash: rgba(h, 0.12), line: rgba(h, 0.55), faint: rgba(h, 0.4) }
        if (unix) return { h: h, ink: mix(h, "#1F2330", 0.45), mid: mix(h, "#8A8F9E", 0.35), deep: mix(h, "#1F2330", 0.5), soft: mix(h, "#D3D6DE", 0.78), wash: mix(h, "#D3D6DE", 0.88), line: "#5E6373", faint: mix(h, "#D3D6DE", 0.6) }
        if (gray) return { h: h, ink: mix(h, "#000000", 0.35), mid: mix(h, "#808080", 0.15), deep: mix(h, "#000000", 0.45), soft: mix(h, "#FFFFFF", 0.8), wash: mix(h, "#FFFFFF", 0.9), line: "#888888", faint: mix(h, "#FFFFFF", 0.6) }
        return { h: h, ink: mix(h, "#0F172A", 0.3), mid: h, deep: mix(h, "#0F172A", 0.4), soft: mix(h, "#FFFFFF", 0.85), wash: mix(h, "#FFFFFF", 0.93), line: mix(h, "#FFFFFF", 0.55), faint: mix(h, "#FFFFFF", 0.6) }
    }
    // An event's block: washed, or deep when picked
    function ev(h, picked) {
        const x = hue(h)
        if (picked) return { bg: mono ? "#000000" : (dark ? h : (classic ? x.deep : h)), ink: "#FFFFFF", border: mono ? "#000000" : (dark ? Qt.rgba(1, 1, 1, 0.4) : x.deep) }
        return { bg: x.soft, ink: x.ink, border: x.line }
    }
    // A calendar's little square (filled when shown)
    function dot(h) { return mono ? "#000000" : (classic && unix ? mix(h, "#2A2D38", 0.2) : h) }
    // A deep card in a colour (Next up)
    function deep(h) {
        if (mono) return { a: "#000000", b: "#000000", text: "#FFFFFF", muted: "#FFFFFF", border: "#000000" }
        if (unix) return { a: mix(h, "#2A2D38", 0.5), b: mix(h, "#2A2D38", 0.6), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.85), border: "#2A2D38" }
        if (gray) return { a: mix(h, "#000000", 0.35), b: mix(h, "#000000", 0.4), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.85), border: "#000000" }
        if (dark) return { a: mix(h, "#18181B", 0.25), b: mix(h, "#18181B", 0.62), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.78), border: Qt.rgba(1, 1, 1, 0.14) }
        return { a: mix(h, "#0F172A", 0.08), b: mix(h, "#0F172A", 0.45), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.82), border: "transparent" }
    }
    // Status words on a soft chip
    function tone(kind) {
        if (mono) return { ink: "#000000", fill: "#000000", soft: "#FFFFFF", line: "#000000" }
        const base = ({ ok: "#16A34A", warn: "#D97706", bad: "#DC2626", info: String(c.accent), none: "#64748B" })[kind] || "#64748B"
        const x = hue(base)
        return { ink: kind === "info" ? accent : x.ink, fill: base, soft: x.soft, line: x.line }
    }
    // People's monograms
    readonly property var faceHues: ["#0EA5E9", "#DB2777", "#7C3AED", "#16A34A", "#2563EB", "#F59E0B", "#D97706", "#0D9488", "#E11D48", "#475569"]
    function faceOf(key) {
        let h = 0
        const s = String(key || "")
        for (let i = 0; i < s.length; i++) h = (h * 31 + s.charCodeAt(i)) & 0x7fffffff
        const base = faceHues[h % faceHues.length]
        return mono ? "#000000" : (classic ? mix(base, "#000000", 0.15) : base)
    }
    function initials(name) {
        const words = String(name || "").replace(/[<>@].*$/, "").split(/\s+/).filter(w => w.length)
        if (!words.length) return "?"
        return (words[0][0] + (words.length > 1 ? words[words.length - 1][0] : "")).toUpperCase()
    }

    // Line icons (24-unit paths)
    readonly property var icons: ({
        plus: "M12 5v14 M5 12h14",
        left: "M15 18l-6-6 6-6",
        right: "M9 18l6-6-6-6",
        search: "M11 18a7 7 0 1 0 0-14a7 7 0 1 0 0 14z M16.5 16.5L21 21",
        globe: "M12 21a9 9 0 1 0 0-18a9 9 0 1 0 0 18z M3 12h18 M12 3c2.5 2.6 3.8 5.6 3.8 9s-1.3 6.4-3.8 9c-2.5-2.6-3.8-5.6-3.8-9s1.3-6.4 3.8-9z",
        refresh: "M20 11a8 8 0 0 0-14.6-4.5L4 8 M4 4v4h4 M4 13a8 8 0 0 0 14.6 4.5L20 16 M20 20v-4h-4",
        clock: "M12 21a9 9 0 1 0 0-18a9 9 0 1 0 0 18z M12 7v5l3 2",
        people: "M9 11a4 4 0 1 0 0-8a4 4 0 1 0 0 8z M2 21c0-3.9 3.1-7 7-7s7 3.1 7 7 M17 4a3 3 0 0 1 0 6 M19 14c1.8.7 3 2.5 3 4.6",
        pin: "M12 21s-7-6.2-7-11.5a7 7 0 0 1 14 0C19 14.8 12 21 12 21z M12 12a2.5 2.5 0 1 0 0-5a2.5 2.5 0 1 0 0 5z",
        bell: "M6 16V11a6 6 0 0 1 12 0v5l1.5 2h-15z M10 20.5a2 2 0 0 0 4 0",
        note: "M5 4h14v16H5z M8 9h8 M8 13h8 M8 17h5",
        video: "M3.5 7.5h11v9h-11z M14.5 10.8l6-3.3v9l-6-3.3z",
        trash: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13 M10 11v6 M14 11v6",
        edit: "M4 20h4L19 9l-4-4L4 16z M13 7l4 4",
        calendar: "M4 6h16v14H4z M4 10h16 M8 3v5 M16 3v5",
        check: "M5 12.5l4.5 4.5L19 7",
        close: "M6 6l12 12 M18 6L6 18",
        repeat: "M17 2l4 4-4 4 M3 11V9a3 3 0 0 1 3-3h15 M7 22l-4-4 4-4 M21 13v2a3 3 0 0 1-3 3H3",
        warn: "M12 3l10 18H2z M12 10v5 M12 18h.01",
        mail: "M3 5h18v14H3z M3 6l9 7 9-7",
        file: "M6 3h9l4 4v14H6z M14 3v5h5",
        export: "M12 3v12 M7 8l5-5 5 5 M5 15v5h14v-5",
        cake: "M4 21h16 M5 21v-8h14v8 M5 16c2 1.5 3.5 1.5 5 0s3.5-1.5 5 0 3 1.5 4 0 M12 13V9 M12 6.5a1.5 1.5 0 0 0 1.5-1.5c0-1-1.5-2.5-1.5-2.5S10.5 4 10.5 5A1.5 1.5 0 0 0 12 6.5z",
        flag: "M5 21V4 M5 4h12l-2 4 2 4H5",
        link: "M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1 M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1",
        lock: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z"
    })
}
