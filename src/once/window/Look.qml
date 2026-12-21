pragma Singleton
import QtQuick
import Zirah.Ui

// The tones of "Open it just this once"'s windows in each look (the canvas
// boards OnceOpen and OnceKinds).
QtObject {
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    readonly property bool dark: t.dark === true
    // Mono is ink on paper: black on white, white on black at night
    readonly property color ink: c.text
    readonly property color paper: c.bg
    readonly property real rowRadius: c.square ? 0 : 10
    readonly property real pillRadius: c.square ? 0 : 999

    function alpha(col, a) { const k = Qt.color(col); return Qt.rgba(k.r, k.g, k.b, a) }
    function mix(a, b, f) { const x = Qt.color(a), y = Qt.color(b); return Qt.rgba(x.r + (y.r - x.r) * f, x.g + (y.g - x.g) * f, x.b + (y.b - x.b) * f, 1) }

    // The once chip: dashed, in the accent's own tone
    readonly property color onceInk: mono ? ink : dark ? "#BFDBFE" : mix(c.accent, "#0F172A", 0.3)
    readonly property color onceBg: mono ? paper : dark ? alpha("#60A5FA", 0.18) : alpha(c.accent, 0.1)
    readonly property color onceLine: mono ? ink : dark ? alpha("#60A5FA", 0.6) : alpha(c.accent, 0.55)

    readonly property color okInk: mono ? ink : dark ? "#4ADE80" : "#15803D"
    readonly property color okBg: mono ? paper : dark ? alpha("#22C55E", 0.16) : "#DCFCE7"
    readonly property color warnInk: mono ? ink : dark ? "#FBBF24" : "#B45309"
    readonly property color noneBg: mono ? paper : dark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05)
    readonly property color accentSoft: mono ? paper : alpha(c.accent, dark ? 0.16 : 0.08)

    // A file's tile: a hue, softly
    function tile(h) {
        if (mono) return { bg: paper, ink: ink, border: ink }
        if (dark) return { bg: alpha(h, 0.22), ink: mix(h, "#FFFFFF", 0.5), border: "transparent" }
        return { bg: mix(h, "#FFFFFF", 0.86), ink: h, border: "transparent" }
    }

    readonly property var icons: ({
        hourglass: "M7 3h10 M7 21h10 M8 3c0 4.5 8 4.5 8 9s-8 4.5-8 9 M16 3c0 4.5-8 4.5-8 9s8 4.5 8 9",
        doc: "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6",
        sheet: "M4 4h16v16H4z M4 10h16 M4 15h16 M10 4v16",
        zip: "M6 3h12v18H6z M11 3v2h2v2h-2v2h2v2h-2",
        picture: "M4 5h16v14H4z M4 16l4.5-4.5 4 4 2.5-2.5 5 5",
        box: "M3 7l9-4 9 4v10l-9 4-9-4z M3 7l9 4 9-4 M12 11v10",
        apps: "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M13 13h7v7h-7z",
        link: "M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1 M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1",
        play: "M8 5l11 7-11 7z",
        warn: "M12 3l9.5 17h-19z M12 10v4.5 M12 17.5h.01",
        check: "M5 12l5 5l9-10"
    })
    function kindTile(kind, type) {
        if (kind === "windows") return { path: icons.apps, tone: tile("#2563EB") }
        if (kind === "linux") return { path: icons.box, tone: tile("#EA580C") }
        if (kind === "link") return { path: icons.link, tone: tile("#7C3AED") }
        const m = type || ""
        if (m.startsWith("image/")) return { path: icons.picture, tone: tile("#0891B2") }
        if (m.startsWith("audio/") || m.startsWith("video/")) return { path: icons.play, tone: tile("#DB2777") }
        if (m.indexOf("pdf") >= 0) return { path: icons.doc, tone: tile("#DC2626") }
        if (m.indexOf("sheet") >= 0 || m.indexOf("excel") >= 0 || m.indexOf("csv") >= 0) return { path: icons.sheet, tone: tile("#16A34A") }
        if (/zip|tar|rar|7z|gzip|xz|zstd|compressed/.test(m)) return { path: icons.zip, tone: tile("#B45309") }
        return { path: icons.doc, tone: tile("#1D4ED8") }
    }
}
