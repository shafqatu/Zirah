pragma Singleton
import QtQuick
import Zirah.Ui

// Zirah Weather's colours in each theme, from the design's board "Weather"
// (canvas v178): the sky-coloured card, chart colours that hold up in every
// theme, the weather pictures' paints, the warning levels. Mono stays one
// bit: black and white, patterns, no colours.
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
    readonly property string deep: "#0369A1"       // Weather's own colour

    readonly property real ir: square ? 0 : 8
    readonly property real heroR: square ? 0 : 12
    readonly property real rowR: square ? 0 : 6
    readonly property real dotR: square ? 0 : 4

    function rgba(h, a) { const x = Qt.color(h); return Qt.rgba(x.r, x.g, x.b, a) }
    function mix(a, b, f) {
        const x = Qt.color(a), y = Qt.color(b)
        return Qt.rgba(x.r + (y.r - x.r) * f, x.g + (y.g - x.g) * f, x.b + (y.b - x.b) * f, 1)
    }

    readonly property color line: mono ? ink : (dark ? c.divider : (classic ? c.divider : rgba("#0F172A", 0.10)))
    readonly property color card: mono ? paper : (dark ? Qt.rgba(1, 1, 1, 0.05) : (unix ? "#C3C7D2" : (gray ? "#EEEEEE" : Qt.rgba(1, 1, 1, 0.82))))
    readonly property color cardSolid: mono ? paper : (dark ? "#27272B" : (unix ? "#D3D6DE" : "#FFFFFF"))
    readonly property color cardBorder: mono ? ink : (dark ? Qt.rgba(1, 1, 1, 0.10) : (unix ? "#5E6373" : (gray ? "#888888" : rgba("#0F172A", 0.09))))
    readonly property color tile: mono ? paper : (dark ? Qt.rgba(1, 1, 1, 0.06) : (unix ? "#C9CCD6" : (gray ? "#F2F2F2" : Qt.rgba(1, 1, 1, 0.7))))
    readonly property color accent: mono ? ink : (unix && !dark ? Qt.darker(c.accent, 1.5) : c.accent)
    readonly property color accentFill: mono ? ink : c.accent
    readonly property color accentSoft: mono ? paper : rgba(c.accent, dark ? 0.18 : 0.10)
    readonly property color link: mono ? ink : (dark ? "#60A5FA" : (unix ? "#2B4A80" : (gray ? "#0000CC" : "#2563EB")))
    readonly property color selBg: mono ? "#000000" : (dark ? Qt.rgba(1, 1, 1, 0.14) : (t.selBg ? t.selBg : rgba(t.accent, 0.13)))
    readonly property color selFg: mono ? "#FFFFFF" : (dark ? "#FFFFFF" : (t.selBg ? t.selText : t.sideText))

    // Chart colours that hold up in every theme
    readonly property var chart: ({
        line: mono ? "#000000" : dark ? "#FBBF24" : unix ? "#9A4A14" : gray ? "#CC3300" : "#EA580C",
        area: mono ? "transparent" : dark ? rgba("#FBBF24", 0.14) : unix ? rgba("#9A4A14", 0.12) : rgba("#EA580C", 0.10),
        rain: mono ? "#000000" : dark ? "#60A5FA" : unix ? "#3E5C8A" : gray ? "#0000CC" : "#3B82F6",
        rainSoft: mono ? "transparent" : dark ? rgba("#60A5FA", 0.22) : unix ? rgba("#3E5C8A", 0.22) : gray ? rgba("#0000CC", 0.16) : rgba("#3B82F6", 0.16),
        gust: mono ? "transparent" : dark ? rgba("#94A3B8", 0.25) : rgba("#64748B", 0.18),
        wind: mono ? "#000000" : dark ? "#E4E4E7" : unix ? "#1F2330" : "#334155",
        now: mono ? "#000000" : dark ? "#F4F4F5" : "#0F172A",
        night: mono ? "transparent" : dark ? Qt.rgba(0, 0, 0, 0.28) : unix ? rgba("#2A2D38", 0.10) : rgba("#0F172A", 0.05),
        past: mono ? "transparent" : dark ? Qt.rgba(1, 1, 1, 0.08) : rgba("#0F172A", 0.07),
        cold: mono ? "#000000" : "#60A5FA", warm: mono ? "#000000" : "#F59E0B",
        band: mono ? "transparent" : dark ? rgba("#FBBF24", 0.12) : rgba("#EA580C", 0.08)
    })

    // The weather pictures' paints, on a light or a dark ground
    function wxCol(onDark) {
        if (mono && onDark) return { sun: "#000000", sunLine: "#FFFFFF", ray: "#FFFFFF", cloud: "#000000", cloudLine: "#FFFFFF", rain: "#FFFFFF", moon: "#000000", moonLine: "#FFFFFF", bolt: "#FFFFFF", sw: 1.5 }
        if (mono) return { sun: "#FFFFFF", sunLine: "#000000", ray: "#000000", cloud: "#FFFFFF", cloudLine: "#000000", rain: "#000000", moon: "#FFFFFF", moonLine: "#000000", bolt: "#000000", sw: 1.5 }
        if (onDark && !classic) return { sun: "#FBBF24", sunLine: "transparent", ray: "#FBBF24", cloud: Qt.rgba(1, 1, 1, 0.94), cloudLine: "transparent", rain: "#7DD3FC", moon: "#FDE68A", moonLine: "transparent", bolt: "#FBBF24", sw: 1 }
        if (unix) return { sun: "#D9A441", sunLine: "#2A2D38", ray: "#9A6A14", cloud: "#E6E8EE", cloudLine: "#2A2D38", rain: "#3E5C8A", moon: "#E9D9A6", moonLine: "#2A2D38", bolt: "#9A6A14", sw: 1.3 }
        if (gray) return { sun: "#FFCC00", sunLine: "#000000", ray: "#000000", cloud: "#FFFFFF", cloudLine: "#000000", rain: "#0000CC", moon: "#FFFF99", moonLine: "#000000", bolt: "#CC9900", sw: 1.3 }
        if (dark) return { sun: "#FBBF24", sunLine: "transparent", ray: "#FBBF24", cloud: Qt.rgba(1, 1, 1, 0.9), cloudLine: "transparent", rain: "#7DD3FC", moon: "#FDE68A", moonLine: "transparent", bolt: "#FBBF24", sw: 1 }
        return { sun: "#F59E0B", sunLine: "transparent", ray: "#F59E0B", cloud: "#FFFFFF", cloudLine: "#94A3B8", rain: "#3B82F6", moon: "#FBBF24", moonLine: "transparent", bolt: "#F59E0B", sw: 1.2 }
    }

    // The deep, sky-coloured card for "now"; Mono: white with a hard shadow
    function sky(kind) {
        if (mono) return { a: "#FFFFFF", b: "#FFFFFF", text: "#000000", muted: "#000000", border: "#000000", track: Qt.rgba(0, 0, 0, 0.25), fill: "#000000", onDark: false, shadow: true }
        const h = kind === "rain" || kind === "sleet" || kind === "thunder" ? "#3E5A7A" : kind === "night" || kind === "nightCloud" ? "#1E2A5A" : kind === "sun" ? "#0B78C2" : kind === "snow" ? "#5A7A9E" : "#4A6A8E"
        if (unix) return { a: mix(h, "#2A2D38", 0.55), b: mix(h, "#2A2D38", 0.55), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.85), border: "#2A2D38", track: Qt.rgba(1, 1, 1, 0.22), fill: "#FFFFFF", onDark: true }
        if (gray) return { a: mix(h, "#000000", 0.35), b: mix(h, "#000000", 0.35), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.85), border: "#000000", track: Qt.rgba(1, 1, 1, 0.22), fill: "#FFFFFF", onDark: true }
        if (dark) return { a: mix(h, "#18181B", 0.3), b: mix(h, "#18181B", 0.68), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.78), border: Qt.rgba(1, 1, 1, 0.14), track: Qt.rgba(1, 1, 1, 0.16), fill: "#FFFFFF", onDark: true }
        return { a: mix(h, "#0F172A", 0.18), b: mix(h, "#0F172A", 0.55), text: "#FFFFFF", muted: Qt.rgba(1, 1, 1, 0.8), border: "transparent", track: Qt.rgba(1, 1, 1, 0.2), fill: "#FFFFFF", onDark: true }
    }

    // A warning level: its colour, the words on it, its washed ground
    function level(name) {
        const col = ({ yellow: "#FACC15", orange: "#F97316", red: "#DC2626" })[name] || "#FACC15"
        if (mono) return { fill: name === "red" ? "#000000" : "#FFFFFF", on: name === "red" ? "#FFFFFF" : "#000000", bg: "#FFFFFF", ink: "#000000", border: "#000000", shade: Qt.rgba(0, 0, 0, 0.12), hatch: name === "orange" }
        return { fill: col, on: name === "yellow" ? "#422006" : "#FFFFFF", bg: rgba(col, dark ? 0.22 : 0.18),
                 ink: dark ? mix(col, "#FFFFFF", 0.4) : mix(col, "#000000", 0.55), border: "transparent", shade: rgba(col, 0.28), hatch: false }
    }

    // A status: ok, warn, bad, info
    function tone(kind) {
        if (mono) return { ink: ink, fill: ink, soft: paper, line: ink }
        const map = {
            ok: { ink: dark ? "#4ADE80" : (unix ? "#2F7D32" : "#15803D"), base: "#16A34A" },
            warn: { ink: dark ? "#FBBF24" : "#B45309", base: "#F59E0B" },
            bad: { ink: dark ? "#F87171" : (unix ? "#9B2335" : "#DC2626"), base: "#DC2626" },
            info: { ink: accent, base: String(c.accent) }
        }
        const m = map[kind] || map.info
        return { ink: m.ink, fill: m.base, soft: rgba(m.base, dark ? 0.16 : 0.12), line: rgba(m.base, 0.45) }
    }

    // Line icons, 24-unit grid (the board's)
    readonly property var icons: ({
        cloud: "M7 19h10.5a4 4 0 0 0 .6-7.95a5.5 5.5 0 0 0-10.6-1.2A4.6 4.6 0 0 0 7 19z",
        warn: "M12 3.5l9.5 16.5h-19z M12 10v4.5 M12 17.5v.01",
        sun: "M12 8a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M12 2.5v2 M12 19.5v2 M2.5 12h2 M19.5 12h2 M5.3 5.3l1.4 1.4 M17.3 17.3l1.4 1.4 M5.3 18.7l1.4-1.4 M17.3 6.7l1.4-1.4",
        plus: "M12 5v14 M5 12h14",
        home: "M4 11l8-7 8 7v9H4z M10 20v-5h4v5",
        pin: "M12 21s-6.5-6.2-6.5-11.2a6.5 6.5 0 0 1 13 0C18.5 14.8 12 21 12 21z M12 7.3a2.5 2.5 0 1 0 0 5a2.5 2.5 0 1 0 0-5z",
        code: "M8 7l-5 5 5 5 M16 7l5 5-5 5",
        cross: "M6 6l12 12 M18 6L6 18",
        check: "M5 12.5l4.5 4.5L19 7.5",
        clock: "M12 3.5a8.5 8.5 0 1 0 0 17a8.5 8.5 0 1 0 0-17z M12 7.5V12l3 2",
        search: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20",
        refresh: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4.5h-4.5",
        gear: "M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M12 2.5v3 M12 18.5v3 M2.5 12h3 M18.5 12h3 M5.3 5.3l2.1 2.1 M16.6 16.6l2.1 2.1 M5.3 18.7l2.1-2.1 M16.6 7.4l2.1-2.1",
        wind: "M3 9h11a3 3 0 1 0-3-3 M3 14h15a3 3 0 1 1-3 3 M3 19h7",
        drop: "M12 3.5c3.5 4.5 6 7.6 6 10.5a6 6 0 0 1-12 0c0-2.9 2.5-6 6-10.5z",
        offline: "M3 3l18 18 M8.5 16.5a5 5 0 0 1 7 0 M5 13a10 10 0 0 1 5-2.7 M14 10.3a10 10 0 0 1 5 2.7 M2 9.5a15 15 0 0 1 4.5-3 M12 20h.01",
        link: "M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1 M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1",
        trash: "M5 7h14 M10 7V5h4v2 M7 7l1 13h8l1-13",
        up: "M12 19V5 M6 11l6-6 6 6",
        down: "M12 5v14 M6 13l6 6 6-6",
        arrow: "M12 3l5 16-5-4-5 4z"
    })
}
