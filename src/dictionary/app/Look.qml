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
    readonly property string deep: "#9A3412"       // Dictionary's own colour (its icon's binding)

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

    // The reading face: URW's C059 (a Century Schoolbook, the dictionaries'
    // own letter; in the image with fonts-urw-base35); the classic themes and
    // Mono keep the desktop's
    readonly property string serif: classic || mono ? t.font : "C059"
    readonly property color pos: mono ? ink : (dark ? "#FDBA74" : (unix ? "#7A3E12" : (gray ? "#993300" : deep)))
    readonly property color quote: mono ? ink : (dark ? Qt.rgba(1, 1, 1, 0.66) : (classic ? "#3A3D48" : "#475569"))
    readonly property color chip: mono ? paper : (dark ? Qt.rgba(1, 1, 1, 0.08) : (unix ? "#C9CCD6" : (gray ? "#F2F2F2" : rgba(deep, 0.07))))
    readonly property color chipBorder: mono ? ink : (dark ? Qt.rgba(1, 1, 1, 0.14) : (classic ? c.divider : rgba(deep, 0.22)))

    // Line icons, 24-unit grid
    // Urdu, Pashto and English (Zirah's own dictionaries): Urdu in Nastaliq,
    // Pashto in Naskh (its usual print), each language its own soft colour
    function scriptFont(code) { return code === "urd" ? "Zirah Nastaliq" : (code === "pus" ? "Zirah Naskh" : serif) }
    function langTint(code) {
        if (mono) return paper
        const h = code === "urd" ? "#15803D" : (code === "pus" ? "#C2410C" : "#1D4ED8")
        return classic ? mix(c.bg, h, dark ? 0.25 : 0.12) : rgba(h, dark ? 0.20 : 0.09)
    }
    function langInk(code) {
        if (mono) return ink
        if (dark) return code === "urd" ? "#86EFAC" : (code === "pus" ? "#FDBA74" : "#93C5FD")
        return code === "urd" ? "#166534" : (code === "pus" ? "#9A3412" : "#1E40AF")
    }

    readonly property var icons: ({
        search: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20",
        back: "M15 5l-7 7 7 7",
        forward: "M9 5l7 7-7 7",
        speaker: "M4 9.5h3.5L12 5.5v13l-4.5-4H4z M15.5 9a4 4 0 0 1 0 6 M18 6.5a7.5 7.5 0 0 1 0 11",
        copy: "M9 9h10v11H9z M5 15V4h10",
        gear: "M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M12 2.5v3 M12 18.5v3 M2.5 12h3 M18.5 12h3 M5.3 5.3l2.1 2.1 M16.6 16.6l2.1 2.1 M5.3 18.7l2.1-2.1 M16.6 7.4l2.1-2.1",
        clock: "M12 3.5a8.5 8.5 0 1 0 0 17a8.5 8.5 0 1 0 0-17z M12 7.5V12l3 2",
        globe: "M12 3.5a8.5 8.5 0 1 0 0 17a8.5 8.5 0 1 0 0-17z M3.5 12h17 M12 3.5c2.5 2.6 3.5 5.4 3.5 8.5s-1 5.9-3.5 8.5 M12 3.5c-2.5 2.6-3.5 5.4-3.5 8.5s1 5.9 3.5 8.5",
        book: "M5 4.5h9.5a3 3 0 0 1 3 3V20H8a3 3 0 0 1-3-3z M5 17a3 3 0 0 1 3-3h9.5",
        language: "M4 5h9 M8.5 3v2 M6 5c.5 3 2.5 5.5 5.5 7 M11 5c-.5 3-3 6-6.5 7.5 M13 20l3.5-9 3.5 9 M14.2 17h4.6",
        cross: "M6 6l12 12 M18 6L6 18",
        check: "M5 12.5l4.5 4.5L19 7.5",
        plus: "M12 5v14 M5 12h14",
        trash: "M5 7h14 M10 7V5h4v2 M7 7l1 13h8l1-13",
        offline: "M3 3l18 18 M8.5 16.5a5 5 0 0 1 7 0 M5 13a10 10 0 0 1 5-2.7 M14 10.3a10 10 0 0 1 5 2.7 M2 9.5a15 15 0 0 1 4.5-3 M12 20h.01",
        down: "M12 5v14 M6 13l6 6 6-6",
        keyboard: "M3 7h18v11H3z M6.5 10.5h.01 M9.5 10.5h.01 M12.5 10.5h.01 M15.5 10.5h.01 M17.5 10.5h.01 M8 14.5h8"
    })
}
