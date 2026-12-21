pragma Singleton
import QtQuick
import Zirah.Ui

// The Installer's tones for each theme: amber (who made it), the box's own
// colour (the Debian apps box's red, the Fedora box's blue), good and bad,
// teal for "the other way". Mono: ink on paper (white on black at night); dark themes: soft tints.
QtObject {
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    readonly property bool dark: t.dark === true
    readonly property color ink: c.text      // Mono's two colours, swapped at night
    readonly property color paper: c.bg

    function alpha(col, a) { const k = Qt.color(col); return Qt.rgba(k.r, k.g, k.b, a) }
    function mix(a, b, f) { const x = Qt.color(a), y = Qt.color(b); return Qt.rgba(x.r + (y.r - x.r) * f, x.g + (y.g - x.g) * f, x.b + (y.b - x.b) * f, 1) }

    // A hue as a soft card: { bg, border, ink, text }
    function hue(h) {
        if (mono) return { bg: c.bg, border: c.text, ink: c.text, text: c.text, solid: c.text }
        if (dark) return { bg: alpha(h, 0.14), border: alpha(mix(h, "#FFFFFF", 0.3), 0.4), ink: mix(h, "#FFFFFF", 0.35), text: mix(h, "#FFFFFF", 0.75), solid: h }
        return { bg: mix(h, "#FFFFFF", 0.93), border: mix(h, "#FFFFFF", 0.72), ink: h, text: mix(h, "#000000", 0.45), solid: h }
    }
    readonly property var amber: mono ? { bg: c.bg, border: c.text, ink: c.text, text: c.text }
                               : dark ? { bg: alpha("#FBBF24", 0.12), border: alpha("#FBBF24", 0.4), ink: "#FBBF24", text: "#FDE68A" }
                               : { bg: "#FEF3C7", border: "#FCD34D", ink: "#B45309", text: "#422006" }
    readonly property color ok: mono ? c.text : dark ? "#4ADE80" : "#15803D"
    readonly property color okFill: mono ? c.text : "#16A34A"
    readonly property color bad: mono ? c.text : dark ? "#F87171" : "#DC2626"
    readonly property color accent: mono ? c.text : c.accent
    readonly property color accentSoft: mono ? c.bg : alpha(c.accent, dark ? 0.16 : 0.08)
    readonly property color ring: mono ? c.text : alpha(c.accent, 0.55)
    readonly property color line: c.divider
    readonly property color track: mono ? c.bg : dark ? Qt.rgba(1, 1, 1, 0.1) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)

    readonly property var icons: ({
        check: "M5 12l5 5l9-10",
        hourglass: "M7 3h10 M7 21h10 M8 3c0 4.5 8 4.5 8 9s-8 4.5-8 9 M16 3c0 4.5-8 4.5-8 9s8 4.5 8 9",
        cross: "M6 6l12 12 M18 6L6 18",
        warn: "M12 3l9.5 17h-19z M12 10v4.5 M12 17.5h.01",
        folder: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z",
        refresh: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4h-4",
        info: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v6 M12 7.5h.01",
        lock: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3",
        box: "M3 7l9-4 9 4v10l-9 4-9-4z M3 7l9 4 9-4 M12 11v10",
        apps: "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M13 13h7v7h-7z",
        arrow: "M5 12h14 M13 6l6 6l-6 6",
        trash: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13",
        shield: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z",
        down: "M12 4v12 M7 11l5 5 5-5 M5 20h14",
        chip: "M8 8h8v8H8z M5 5h14v14H5z M9 2v3 M15 2v3 M9 19v3 M15 19v3 M2 9h3 M2 15h3 M19 9h3 M19 15h3",
        gear: "M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M19.4 15a1.7 1.7 0 0 0 .3 1.8l.1.1a2 2 0 1 1-2.8 2.8l-.1-.1a1.7 1.7 0 0 0-1.8-.3 1.7 1.7 0 0 0-1 1.5V21a2 2 0 1 1-4 0v-.1a1.7 1.7 0 0 0-1.1-1.5 1.7 1.7 0 0 0-1.8.3l-.1.1a2 2 0 1 1-2.8-2.8l.1-.1a1.7 1.7 0 0 0 .3-1.8 1.7 1.7 0 0 0-1.5-1H3a2 2 0 1 1 0-4h.1a1.7 1.7 0 0 0 1.5-1.1 1.7 1.7 0 0 0-.3-1.8l-.1-.1a2 2 0 1 1 2.8-2.8l.1.1a1.7 1.7 0 0 0 1.8.3H9a1.7 1.7 0 0 0 1-1.5V3a2 2 0 1 1 4 0v.1a1.7 1.7 0 0 0 1 1.5 1.7 1.7 0 0 0 1.8-.3l.1-.1a2 2 0 1 1 2.8 2.8l-.1.1a1.7 1.7 0 0 0-.3 1.8V9a1.7 1.7 0 0 0 1.5 1H21a2 2 0 1 1 0 4h-.1a1.7 1.7 0 0 0-1.5 1z",
        key: "M15 7a4 4 0 1 0-3.9 5l-7.1 7v2h3v-2h2v-2h2l1.1-1.1A4 4 0 0 0 15 7z M16 8h.01",
        window: "M4 5h16v14H4z M4 9h16",
        globe: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.5 3.5 5.5 3.5 9s-1 6.5-3.5 9 M12 3c-2.5 2.5-3.5 5.5-3.5 9s1 6.5 3.5 9",
        sound: "M4 10v4h4l5 4V6L8 10z M16 9a4 4 0 0 1 0 6",
        eyeOff: "M3 3l18 18 M10.6 6.1A9.8 9.8 0 0 1 12 6c6 0 9.5 6 9.5 6a17 17 0 0 1-3 3.6 M6.6 6.6A17 17 0 0 0 2.5 12S6 18 12 18c1.6 0 3-.4 4.3-1",
        vpn: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M9 12h6 M12 9v6",
        printer: "M7 8V3h10v5 M5 8h14a2 2 0 0 1 2 2v6h-4 M3 16v-6a2 2 0 0 1 2-2 M7 14h10v7H7z",
        drivers: "M14.7 6.3a4 4 0 0 0-5.4 5.4L3 18v3h3l6.3-6.3a4 4 0 0 0 5.4-5.4l-2.6 2.6-2.4-.6-.6-2.4z"
    })
}
