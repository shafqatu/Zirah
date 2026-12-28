pragma Singleton
import QtQuick
import Zirah.Ui

// Zirah Chat's colours in each theme, from the design's boards ChatStart,
// ChatMain, ChatAdd (canvas, 28 Dec 2026): your messages in the theme's
// accent, theirs on white (or the dark glass), the relay's little post-office
// tower, sealed-letter notes in green. Mono stays black and white.
QtObject {
    id: look
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool gel: t.style === "gel"
    readonly property bool unix: t.style === "unix"
    readonly property bool gray: t.style === "gray"
    readonly property bool classic: unix || gray
    readonly property bool dark: t.dark === true
    readonly property bool square: t.appRadius === 0
    readonly property color ink: c.text
    readonly property color paper: mono ? c.bg : (dark ? "#1E1E21" : "#FFFFFF")
    readonly property string hue: "#4F46E5"          // Chat's own colour (its icon)
    readonly property color accent: mono ? ink : c.accent

    function rgba(h, a) { const x = Qt.color(h); return Qt.rgba(x.r, x.g, x.b, a) }
    function mix(a, b, f) {
        const x = Qt.color(a), y = Qt.color(b)
        return Qt.rgba(x.r + (y.r - x.r) * f, x.g + (y.g - x.g) * f, x.b + (y.b - x.b) * f, 1)
    }

    readonly property real ir: square ? 0 : 8
    readonly property real bR: square ? 0 : 14
    readonly property real photoR: square ? 0 : 11
    readonly property real pillR: square ? 0 : 11
    readonly property real fieldR: square ? 0 : 18

    readonly property color cardSolid: unix ? "#C3C7D2" : gray ? "#EEEEEE" : dark ? "#27272B" : "#FFFFFF"
    readonly property color card: mono ? c.bg : dark ? Qt.rgba(1, 1, 1, 0.06) : classic ? cardSolid : Qt.rgba(1, 1, 1, 0.86)
    readonly property color cardBorder: mono ? ink : dark ? Qt.rgba(1, 1, 1, 0.10) : unix ? "#5E6373" : gray ? "#888888" : rgba("#0F172A", 0.09)
    readonly property color sideCard: mono ? c.bg : dark ? Qt.rgba(1, 1, 1, 0.06) : classic ? cardSolid : Qt.rgba(1, 1, 1, 0.55)
    readonly property color line: mono ? ink : (dark || classic ? c.divider : rgba("#0F172A", 0.10))

    // The chat list
    readonly property color selBg: mono ? "#000000" : (dark ? Qt.rgba(1, 1, 1, 0.14) : (t.selBg ? t.selBg : rgba(t.accent, 0.13)))
    readonly property color selText: mono ? "#FFFFFF" : (dark ? "#FFFFFF" : (t.selBg ? t.selText : t.sideText))
    readonly property color selMuted: mono ? "#FFFFFF" : rgba(String(selText), 0.7)
    readonly property color unreadBg: mono ? ink : c.accent
    readonly property color unreadInk: mono ? paper : (t.onAccent || "#FFFFFF")
    readonly property color okInk: mono ? ink : dark ? "#86EFAC" : classic ? "#14532D" : "#15803D"
    readonly property color warnInk: mono ? ink : dark ? "#FBBF24" : "#B45309"
    readonly property color badInk: mono ? ink : dark ? "#F87171" : "#DC2626"

    // Bubbles
    readonly property color mineBg: mono ? ink : classic ? (unix ? "#5D6F99" : "#4A4AC4") : dark ? mix(c.accent, "#0B1220", 0.38) : c.accent
    readonly property color mineBg2: gel && !dark ? mix(c.accent, "#FFFFFF", 0.25) : mineBg
    readonly property color mineInk: mono ? paper : "#FFFFFF"
    readonly property color mineMuted: mono ? paper : Qt.rgba(1, 1, 1, 0.78)
    readonly property color mineLine: mono ? ink : "transparent"
    readonly property color theirsBg: mono ? paper : dark ? Qt.rgba(1, 1, 1, 0.09) : classic ? (unix ? "#D5D8E0" : "#FFFFFF") : "#FFFFFF"
    readonly property color theirsLine: mono ? ink : dark ? Qt.rgba(1, 1, 1, 0.08) : classic ? (unix ? "#5E6373" : "#888888") : rgba("#0F172A", 0.06)
    readonly property color reactBg: mono ? paper : dark ? "#2A2E37" : classic ? cardSolid : "#FFFFFF"
    readonly property color reactLine: mono ? ink : dark ? Qt.rgba(1, 1, 1, 0.12) : rgba("#0F172A", 0.12)
    readonly property color wallA: mono ? c.bg : dark ? rgba("#6366F1", 0.10) : classic ? (unix ? "#CDD0D9" : "#F2F2F2") : rgba(hue, 0.07)
    readonly property color wallB: mono ? c.bg : dark ? rgba("#0EA5E9", 0.08) : classic ? (unix ? "#CDD0D9" : "#F2F2F2") : rgba("#0EA5E9", 0.07)
    readonly property color dayBg: mono ? c.bg : dark ? Qt.rgba(1, 1, 1, 0.08) : classic ? (unix ? "#B9BDC9" : "#E4E4E4") : rgba("#0F172A", 0.06)
    readonly property color noteBg: mono ? c.bg : dark ? rgba("#86EFAC", 0.08) : classic ? (unix ? "#C9D6CB" : "#E8F0E8") : rgba("#15803D", 0.06)
    readonly property color noteLine: mono ? ink : dark ? rgba("#86EFAC", 0.2) : rgba("#15803D", 0.15)
    readonly property color composerBg: mono ? c.bg : dark ? Qt.rgba(1, 1, 1, 0.02) : classic ? cardSolid : Qt.rgba(1, 1, 1, 0.6)
    readonly property color fileBg: mono ? ink : "#DC2626"
    readonly property color fileInk: mono ? paper : "#FFFFFF"
    readonly property color quoteBar: mono ? ink : c.accent

    // The relay's tower, Chat's hue, the sealed letter
    readonly property color towerFill: mono ? paper : dark ? "#3B4252" : "#E2E8F0"
    readonly property color towerHead: mono ? paper : dark ? "#4C566A" : "#FFFFFF"
    readonly property color towerInk: mono ? ink : dark ? "#CBD5E1" : "#334155"
    readonly property color towerWave: mono ? ink : c.accent
    readonly property color hueSoft: mono ? c.bg : rgba(hue, dark ? 0.22 : 0.1)
    readonly property color hueInk: mono ? ink : dark ? mix(hue, "#FFFFFF", 0.45) : mix(hue, "#000000", 0.2)
    readonly property color hueFill: mono ? ink : hue
    readonly property color sealFill: mono ? ink : "#DC2626"
    readonly property color envFill: mono ? paper : dark ? "#E2E8F0" : "#FFFFFF"

    // A person's colour as the core gives it ("#rrggbb"), softened for the face
    function faceBg(col) {
        if (mono) return paper
        const h = col && String(col).length === 7 ? col : "#64748B"
        return dark ? rgba(h, 0.45) : classic ? mix(h, String(cardSolid), 0.35) : mix(h, "#FFFFFF", 0.15)
    }
    function faceInk(col) { return mono ? ink : "#FFFFFF" }

    // Line icons, 24-unit grid (the boards')
    readonly property var icons: ({
        plus: "M12 5v14 M5 12h14",
        search: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20",
        send: "M4 12l16-8-6 16-2.5-6.5z M11.5 13.5L20 4",
        clip: "M20 11.5l-7.8 7.8a5 5 0 0 1-7.1-7.1l8.5-8.5a3.3 3.3 0 0 1 4.7 4.7l-8.5 8.5a1.7 1.7 0 0 1-2.4-2.4l7.8-7.8",
        smile: "M12 3.5a8.5 8.5 0 1 0 0 17a8.5 8.5 0 1 0 0-17z M8.5 14a4.5 4.5 0 0 0 7 0 M9 9.5v.01 M15 9.5v.01",
        more: "M5 12h.01 M12 12h.01 M19 12h.01",
        lock: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3",
        check: "M5 12.5l4.5 4.5L19 7.5",
        checks: "M2.5 12.5l4.5 4.5L16 8 M9.5 16l1 1L20 7.5",
        clock: "M12 3.5a8.5 8.5 0 1 0 0 17a8.5 8.5 0 1 0 0-17z M12 7.5V12l3 2",
        warn: "M12 3.5l9.5 16.5h-19z M12 10v4.5 M12 17.5v.01",
        cross: "M6 6l12 12 M18 6L6 18",
        reply: "M10 8L5 12.5 10 17 M5 12.5h9a5 5 0 0 1 5 5V19",
        edit: "M4 20h4L19 9l-4-4L4 16z M13.5 6.5l4 4",
        trash: "M5 7h14 M10 7V5h4v2 M7 7l1 13h8l1-13",
        copy: "M9 9h11v11H9z M5 15H4V4h11v1",
        pin: "M9 4h6 M10 4v6l-3 3h10l-3-3V4 M12 13v7",
        people: "M9 11a3.5 3.5 0 1 0 0-7a3.5 3.5 0 1 0 0 7z M2.5 20a6.5 6.5 0 0 1 13 0 M16 4.5a3.5 3.5 0 0 1 0 6.5 M18 14.5a6.5 6.5 0 0 1 3.5 5.5",
        person: "M12 11a4 4 0 1 0 0-8a4 4 0 1 0 0 8z M4.5 21a7.5 7.5 0 0 1 15 0",
        qr: "M4 4h6v6H4z M14 4h6v6h-6z M4 14h6v6H4z M14 14h2 M18 14h2v2 M14 18h2v2 M18 18v2h2",
        link: "M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1 M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1",
        phone: "M5 4h4l2 5-2.5 1.5a11 11 0 0 0 5 5L15 13l5 2v4a1 1 0 0 1-1 1A16 16 0 0 1 4 5a1 1 0 0 1 1-1z",
        laptop: "M5 5h14v10H5z M2.5 19h19",
        mobile: "M7.5 3h9v18h-9z M11 18h2",
        bell: "M6 16V11a6 6 0 0 1 12 0v5l1.5 2h-15z M10 20a2 2 0 0 0 4 0",
        belloff: "M3 3l18 18 M8.5 5.4A6 6 0 0 1 18 11v5 M6 11v5l-1.5 2H16 M10 20a2 2 0 0 0 4 0",
        archive: "M3.5 5h17v4h-17z M5 9v10h14V9 M10 13h4",
        block: "M12 3.5a8.5 8.5 0 1 0 0 17a8.5 8.5 0 1 0 0-17z M6 6l12 12",
        save: "M12 4v11 M7 10.5l5 5 5-5 M5 20h14",
        open: "M14 4h6v6 M20 4l-9 9 M18 14v6H4V6h6",
        file: "M6 3h8l4 4v14H6z M14 3v4h4",
        folder: "M3 6h6l2 2h10v11H3z",
        down: "M12 5v14M6 13l6 6 6-6",
        image: "M4 5h16v14H4z M4 16l5-5 4 4 3-3 4 4 M15.5 8.5v.01",
        refresh: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4.5h-4.5",
        gear: "M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M19.4 13a7.6 7.6 0 0 0 0-2l2-1.6-2-3.4-2.4 1a7 7 0 0 0-1.7-1L15 3.5h-4L10.7 6a7 7 0 0 0-1.7 1l-2.4-1-2 3.4L6.6 11a7.6 7.6 0 0 0 0 2l-2 1.6 2 3.4 2.4-1a7 7 0 0 0 1.7 1l.3 2.5h4l.3-2.5a7 7 0 0 0 1.7-1l2.4 1 2-3.4z",
        tower: "M8 21l3-11h2l3 11 M6 21h12 M7 4h10v6H7z M8.5 5.5l3.5 2.5 3.5-2.5",
        back: "M15 5l-7 7 7 7",
        chev: "M9 5l7 7-7 7",
        leave: "M10 4H4v16h6 M15 8l4 4-4 4 M19 12H9",
        shield: "M12 3l7 3v5.5c0 4.5-3 8-7 9.5-4-1.5-7-5-7-9.5V6z M9 12l2 2 4-4",
        wave: "M3 12h2 M7 8v8 M11 5v14 M15 9v6 M19 11v2"
    })
}
