pragma Singleton
import QtQuick
import Zirah.Ui

// The colours of "Check for viruses" in each look, from its boards (VirusCheck,
// VirusAround): washed cards, tones, and the pictures' own colours. Control
// Panel's Viruses page builds it in too.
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

    readonly property color violet: "#4F46E5"
    readonly property color red: "#DC2626"
    readonly property color blue: "#2563EB"
    readonly property color amber: "#B45309"
    readonly property color green: "#15803D"
    readonly property color slate: "#475569"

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
    readonly property color vInk: hue(violet).ink
    readonly property color vFill: hue(violet).mid

    // A card washed in a colour
    function hero(h) {
        const p = hue(h)
        return { stops: mono ? [paper, paper, paper] : dk ? [alpha(h, 0.26), alpha(h, 0.10), alpha(h, 0.18)] : classic ? [p.wash, p.wash, p.wash]
                      : gel ? [mix(h, "#FFFFFF", 0.78), mix(h, "#FFFFFF", 0.855), mix(h, "#FFFFFF", 0.93)] : [mix(h, "#FFFFFF", 0.8), mix(h, "#FFFFFF", 0.94), mix(h, "#FFFFFF", 0.86)],
                 vertical: gel, border: mono ? ink : dk ? alpha(h, 0.38) : classic ? t.cardBorder : mix(h, "#FFFFFF", 0.7) }
    }

    // ---- the pictures ----
    readonly property var art: ({
        line: mono ? ink : dk ? "#D4D4D8" : "#1E293B",
        paper: mono ? paper : dk ? "#3F3F46" : "#FFFFFF",
        v: vFill,
        vSoft: mono ? paper : dk ? "#312E81" : classic ? hue(violet).soft : "#EEF2FF",
        red: mono ? paper : dk ? "#F87171" : classic ? hue(red).mid : "#EF4444",
        no: mono ? ink : dk ? "#F87171" : "#DC2626",
        stick: mono ? paper : dk ? "#6366F1" : classic ? hue("#6366F1").mid : "#818CF8",
        metal: mono ? paper : dk ? "#71717A" : classic ? "#A3A8B5" : "#CBD5E1",
        wall: mono ? ink : dk ? "#A1A1AA" : classic ? "#5E6373" : "#64748B",
        f: mono ? [paper, ink, paper, ink] : dk ? ["#3B82F6", "#22C55E", "#F59E0B", "#EC4899"]
              : classic ? [hue(blue).mid, hue(green).mid, hue(amber).mid, hue("#BE185D").mid] : ["#60A5FA", "#4ADE80", "#FBBF24", "#F472B6"]
    })

    readonly property var icons: ({
        bug: "M12 8a5 5 0 0 1 5 5v2a5 5 0 0 1-10 0v-2a5 5 0 0 1 5-5z M9 8.5a3 3 0 0 1 6 0 M12 11v9 M7 12l-3.5-2 M7 15H3 M7.5 18L4.5 20.5 M17 12l3.5-2 M17 15h4 M16.5 18l3 2.5 M10 5.5L8.5 3.5 M14 5.5l1.5-2",
        hourglass: "M7 3h10 M7 21h10 M8 3c0 4.5 8 4.5 8 9s-8 4.5-8 9 M16 3c0 4.5-8 4.5-8 9s8 4.5 8 9",
        doc: "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6",
        sheet: "M4 4h16v16H4z M4 10h16 M4 15h16 M10 4v16",
        zip: "M6 3h12v18H6z M11 3v2h2v2h-2v2h2v2h-2",
        picture: "M4 5h16v14H4z M4 16l4.5-4.5 4 4 2.5-2.5 5 5",
        play: "M8 5l11 7-11 7z",
        box: "M3 7l9-4 9 4v10l-9 4-9-4z M3 7l9 4 9-4 M12 11v10",
        apps: "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M13 13h7v7h-7z",
        folder: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z",
        usb: "M7 10h10v11H7z M9 10V4h6v6 M11 6.5h.01 M13 6.5h.01",
        down: "M12 4v12 M7 11l5 5 5-5 M5 20h14",
        search: "M11 4a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M16 16l4.5 4.5",
        check: "M5 12l5 5l9-10",
        cross: "M6 6l12 12 M18 6L6 18",
        people: "M9 5a3.5 3.5 0 1 0 0 7a3.5 3.5 0 1 0 0-7z M3 20c0-3.5 2.5-5.5 6-5.5s6 2 6 5.5 M16 5.5a3.2 3.2 0 0 1 0 6 M17.5 14.8c2.2 0.7 3.5 2.5 3.5 5.2",
        globe: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.5 3.5 5.5 3.5 9s-1 6.5-3.5 9 M12 3c-2.5 2.5-3.5 5.5-3.5 9s1 6.5 3.5 9",
        hidden: "M3 3l18 18 M10.6 6.1A9.8 9.8 0 0 1 12 6c6 0 9.5 6 9.5 6a17 17 0 0 1-3 3.6 M6.6 6.6A17 17 0 0 0 2.5 12S6 18 12 18c1.6 0 3-.4 4.3-1 M9.9 9.9a3 3 0 0 0 4.2 4.2",
        clock: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3.5 2",
        lock: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3"
    })

    /** A file's icon box, by its name: { path, hue } */
    function fileIcon(name) {
        const s = String(name).toLowerCase().split(".").pop()
        if (/^(zip|7z|rar|tar|gz|xz|bz2|zst|cab|iso|img|jar)$/.test(s)) return { path: icons.zip, hue: amber }
        if (/^(exe|msi|dll|scr|bat|cmd|ps1|com)$/.test(s)) return { path: icons.apps, hue: blue }
        if (/^(deb|rpm|appimage|flatpak|sh|run|apk|dmg|pkg)$/.test(s)) return { path: icons.box, hue: "#EA580C" }
        if (/^(jpe?g|png|gif|webp|heic|tiff?|svg|bmp|avif|raw|dng)$/.test(s)) return { path: icons.picture, hue: "#0891B2" }
        if (/^(mp3|flac|ogg|opus|wav|m4a|mp4|mkv|webm|mov|avi)$/.test(s)) return { path: icons.play, hue: "#DB2777" }
        if (/^(xlsx?|ods|csv)$/.test(s)) return { path: icons.sheet, hue: green }
        if (s === "pdf") return { path: icons.doc, hue: red }
        return { path: icons.doc, hue: "#1D4ED8" }
    }
}
