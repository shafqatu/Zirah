pragma Singleton
import QtQuick
import Zirah.Ui

// The problem reports' colours in each look (the boards ReportProblem and ReportsAround),
// taken from the weekly report's: washed cards, tones and line icons.
QtObject {
    id: look
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool unix: t.style === "unix"
    readonly property bool gray: t.style === "gray"
    readonly property bool gel: t.style === "gel"
    readonly property bool classic: unix || gray
    readonly property bool square: c.square
    readonly property bool dk: !mono && t.dark === true
    // Mono is one ink on one paper, whichever way round
    readonly property color ink: c.text
    readonly property color paper: c.bg

    readonly property color coat: "#3A78B8"          // the professor's
    readonly property color red: "#DC2626"
    readonly property color blue: "#2563EB"
    readonly property color amber: "#D97706"
    readonly property color green: "#16A34A"
    readonly property color pink: "#DB2777"
    readonly property color teal: "#0F766E"
    readonly property color brown: "#B45309"
    readonly property color slate: "#64748B"
    // The apps' ribbons, the busiest first
    readonly property var ribbons: ["#EA580C", "#2563EB", "#0F766E", "#7C3AED", "#B45309", "#0891B2", "#BE185D"]

    function mix(a, b, f) { a = Qt.color(a); b = Qt.color(b); return Qt.rgba(a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, 1) }
    function alpha(a, x) { a = Qt.color(a); return Qt.rgba(a.r, a.g, a.b, x) }
    function w(x) { return Qt.rgba(1, 1, 1, x) }
    function n(x) { return Qt.rgba(15 / 255, 23 / 255, 42 / 255, x) }

    readonly property real cardR: square ? 0 : 10
    readonly property real boxR: square ? 0 : 8
    readonly property real heroR: square ? 0 : 12
    readonly property real pillR: square ? 0 : 10

    readonly property color card: mono ? paper : classic || gel ? t.cardBg : dk ? w(0.05) : Qt.rgba(1, 1, 1, 0.82)
    readonly property color cardBorder: mono ? ink : classic || gel ? t.cardBorder : dk ? w(0.10) : n(0.09)
    readonly property color line: mono ? ink : classic ? (dk ? t.divider : unix ? "#8A8F9E" : "#AAAAAA") : gel && dk ? t.divider : dk ? w(0.10) : n(0.10)
    readonly property color track: mono ? paper : classic ? (dk ? mix(t.text, c.bg, 0.72) : unix ? "#9EA3B2" : "#CCCCCC") : dk ? w(0.12) : n(0.08)
    readonly property color accent: mono ? ink : unix && !dk ? Qt.darker(c.accent, 1.5) : c.accent
    readonly property color accentSoft: mono ? paper : alpha(c.accent, dk ? 0.16 : 0.10)
    readonly property color ringOff: mono ? ink : classic ? t.cardBorder : dk ? w(0.14) : n(0.12)

    readonly property color okInk: mono ? ink : dk ? (classic ? t.okDot : "#4ADE80") : unix ? "#2F7D32" : gray ? "#1E7B1E" : "#15803D"
    readonly property color warnInk: mono ? ink : dk ? "#FBBF24" : "#B45309"
    readonly property color badInk: mono ? ink : dk ? (classic ? t.danger : "#F87171") : t.danger
    readonly property color badSoft: mono ? paper : dk ? Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.12) : alpha(unix ? "#9B2335" : "#DC2626", 0.08)
    readonly property color noneSoft: mono ? paper : dk ? w(0.08) : n(0.06)

    // A colour of the page, finished for the look
    function hue(h) {
        if (mono) return { ink: ink, mid: ink, soft: paper, wash: paper, line: ink }
        if (dk) return { ink: mix(h, "#FFFFFF", 0.45), mid: mix(h, "#FFFFFF", 0.14), soft: alpha(h, 0.24), wash: alpha(h, 0.12), line: alpha(h, 0.55) }
        if (unix) return { ink: mix(h, "#1F2330", 0.45), mid: mix(h, "#8A8F9E", 0.35), soft: mix(h, "#D3D6DE", 0.78), wash: mix(h, "#D3D6DE", 0.88), line: "#5E6373" }
        if (gray) return { ink: mix(h, "#000000", 0.35), mid: mix(h, "#808080", 0.15), soft: mix(h, "#FFFFFF", 0.8), wash: mix(h, "#FFFFFF", 0.9), line: "#888888" }
        return { ink: mix(h, "#0F172A", 0.3), mid: h, soft: mix(h, "#FFFFFF", 0.85), wash: mix(h, "#FFFFFF", 0.93), line: mix(h, "#FFFFFF", 0.55) }
    }
    readonly property color heroInk: hue(coat).ink
    // Something worth a look: its strip, its ribbon
    readonly property color oddFill: mono ? ink : dk ? "#FBBF24" : classic ? hue(amber).mid : "#F59E0B"
    readonly property color oddSoft: mono ? paper : dk ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.13) : unix ? "#E2D6B8" : gray ? "#FFF6DC" : "#FDF1DC"
    readonly property color oddLine: mono ? ink : dk ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.45) : unix ? "#8A6A2B" : gray ? "#B08A3C" : "#EBB566"
    readonly property color okSoft: mono ? paper : dk ? Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0.16) : unix ? "#BFD3C3" : gray ? "#DFF0DF" : "#DCF3E4"
    readonly property color noInk: mono ? ink : dk ? "#F87171" : unix ? "#9B2335" : "#DC2626"
    readonly property color wall: mono ? ink : dk ? "#8C99AB" : unix ? "#4B5266" : gray ? "#666666" : "#5B7086"

    // A card washed in a colour
    function hero(h) {
        const p = hue(h)
        return { stops: mono ? [paper, paper, paper] : dk ? [alpha(h, 0.26), alpha(h, 0.10), alpha(h, 0.18)] : classic ? [p.wash, p.wash, p.wash]
                      : gel ? [mix(h, "#FFFFFF", 0.78), mix(h, "#FFFFFF", 0.855), mix(h, "#FFFFFF", 0.93)] : [mix(h, "#FFFFFF", 0.8), mix(h, "#FFFFFF", 0.94), mix(h, "#FFFFFF", 0.86)],
                 vertical: gel, border: mono ? ink : dk ? alpha(h, 0.38) : classic ? t.cardBorder : mix(h, "#FFFFFF", 0.7) }
    }

    readonly property var icons: ({
        globe: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.5 3.5 5.5 3.5 9s-1 6.5-3.5 9 M12 3c-2.5 2.5-3.5 5.5-3.5 9s1 6.5 3.5 9",
        shield: "M12 3l7.5 3v5.5c0 4.5-3 7.9-7.5 9.5c-4.5-1.6-7.5-5-7.5-9.5V6z M8.5 12l2.5 2.5 4.5-4.8",
        camera: "M4 8h3.2l1.6-2.5h6.4L16.8 8H20a1 1 0 0 1 1 1v9a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V9a1 1 0 0 1 1-1z M12 10a3.2 3.2 0 1 0 0 6.4a3.2 3.2 0 1 0 0-6.4z",
        mic: "M12 3a3 3 0 0 1 3 3v5a3 3 0 0 1-6 0V6a3 3 0 0 1 3-3z M6 11a6 6 0 0 0 12 0 M12 17v4 M9 21h6",
        screen: "M3 5h18v11H3z M9 20h6 M12 16v4",
        refresh: "M20 11a8 8 0 0 0-14.2-4.2L4 9 M4 4v5h5 M4 13a8 8 0 0 0 14.2 4.2L20 15 M20 20v-5h-5",
        drive: "M4 5h16v9H4z M4 14v5h16v-5 M8 16.7h.01 M12 16.7h4 M12 2v6 M9.5 6L12 8.5 14.5 6",
        file: "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6",
        disk: "M4 6h16v12H4z M8 14.5h.01 M12 14.5h5 M4 11h16",
        stopped: "M8.3 3h7.4L21 8.3v7.4L15.7 21H8.3L3 15.7V8.3z M12 8v5 M12 16h.01",
        check: "M5 12l5 5l9-10",
        cross: "M6 6l12 12 M18 6L6 18",
        dash: "M7 12h10",
        question: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M9.5 9.5a2.5 2.5 0 1 1 3.5 2.3c-.6.3-1 .9-1 1.6 M12 17h.01",
        back: "M14.5 5l-7 7 7 7",
        sum: "M17 5H7l6 7-6 7h10",
        layers: "M12 3l9 5-9 5-9-5z M3 13l9 5 9-5 M3 17.5l9 5 9-5",
        pen: "M4.5 19.5l4-1 10.5-10.5-3-3L5.5 15.5z",
        clock: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3.5 2",
        lock: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3",
        calendar: "M4 6h16v14H4z M4 10h16 M8 3v5 M16 3v5",
        spark: "M12 3l1.8 5.2L19 10l-5.2 1.8L12 17l-1.8-5.2L5 10l5.2-1.8z M18.5 15.5l.8 2.2 2.2.8-2.2.8-.8 2.2-.8-2.2-2.2-.8 2.2-.8z"
    })
    /** The hue an icon of the report comes in. */
    function hueFor(icon) {
        return ({ globe: blue, shield: green, camera: pink, mic: pink, screen: blue, refresh: teal, drive: brown, file: brown, disk: slate, stopped: amber, check: green, question: amber })[icon] || coat
    }

    // The reports' own line icons
    readonly property var more: ({
        report: "M6 3h8l4 4v14H6z M14 3v4h4 M9 11h6 M9 14.5h6 M9 18h4",
        steps: "M4 6h16 M4 10h12 M4 14h14 M4 18h9",
        log: "M3 5h18v14H3z M6.5 9.5l3 2.5-3 2.5 M11 15h6",
        computer: "M3 4h18v12H3z M8 20h8 M12 16v4",
        bulb: "M9 18h6 M10 21h4 M12 3a6 6 0 0 0-3.5 10.9c.6.5 1 1.2 1 2.1h5c0-.9.4-1.6 1-2.1A6 6 0 0 0 12 3z",
        broken: "M3 5h18v14H3z M3 9h18 M9 13l6 4 M15 13l-6 4",
        slow: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3 2",
        wrong: "M3 5h18v14H3z M6 15l3.5-4 2.5 3 2-2 4 3 M15.5 8.5h.01",
        notworking: "M3 5h18v14H3z M3 9h18 M15 3l6 6 M21 3l-6 6",
        offline: "M3 9a13 13 0 0 1 18 0 M6.5 12.5a8 8 0 0 1 11 0 M10 16a3 3 0 0 1 4 0 M12 19.5h.01 M4 4l16 16",
        hourglass: "M7 3h10 M7 21h10 M8 3c0 4 8 5 8 9s-8 5-8 9 M16 3c0 4-8 5-8 9s8 5 8 9",
        trash: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13",
        hand: "M8 13V5.5a1.5 1.5 0 0 1 3 0V11 M11 11V4.5a1.5 1.5 0 0 1 3 0V11 M14 11V6a1.5 1.5 0 0 1 3 0v8c0 4-3 7-6.5 7S5 18 4.5 15l-1.5-4a1.5 1.5 0 0 1 2.8-1L8 13",
        server: "M4 4h16v6H4z M4 14h16v6H4z M8 7h.01 M8 17h.01 M12 7h5 M12 17h5",
        people: "M9 11a3.5 3.5 0 1 0 0-7a3.5 3.5 0 1 0 0 7z M2.5 20c.5-3.5 3.2-5.5 6.5-5.5s6 2 6.5 5.5 M16 4.5a3.5 3.5 0 0 1 0 6.5 M18 14.6c2 .6 3.3 2.4 3.6 5.4",
        noeye: "M3 3l18 18 M10.5 6.2A9.8 9.8 0 0 1 12 6c5 0 8.5 4 9.5 6-.5 1-1.5 2.4-3 3.7 M6.5 7.6C4.6 8.9 3.2 10.7 2.5 12c1 2 4.5 6 9.5 6 1.8 0 3.3-.5 4.6-1.2",
        wrench: "M14.5 6.5a4 4 0 0 0 5 5L21 13l-3 3-1.5-1.5a4 4 0 0 0-5-5L4 17v3h3l7.5-7.5",
        book: "M4 4.5A1.5 1.5 0 0 1 5.5 3H20v15H5.5A1.5 1.5 0 0 0 4 19.5z M4 19.5A1.5 1.5 0 0 0 5.5 21H20v-3",
        tag: "M3 12V4h8l10 10-8 8z M7.5 7.5h.01",
        kids: "M12 7a2.5 2.5 0 1 0 0-5a2.5 2.5 0 1 0 0 5z M7 22l1-7-3-2 3.5-4h7L19 13l-3 2 1 7"
    })
}
