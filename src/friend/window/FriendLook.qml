pragma Singleton
import QtQuick
import Zirah.Ui

// The colours of "Get help from a friend" in each look, from its boards
// (HelpGet, HelpGive): washed cards, the friend's green and the person's blue,
// and the pictures' own colours.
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

    readonly property color teal: "#0F766E"       // the friend
    readonly property color blue: "#2563EB"       // the person at this computer
    readonly property color red: "#DC2626"
    readonly property color amber: "#B45309"
    readonly property color green: "#15803D"
    readonly property color violet: "#7C3AED"
    readonly property color slate: "#475569"

    function mix(a, b, f) { a = Qt.color(a); b = Qt.color(b); return Qt.rgba(a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, 1) }
    function alpha(a, x) { a = Qt.color(a); return Qt.rgba(a.r, a.g, a.b, x) }
    function w(x) { return Qt.rgba(1, 1, 1, x) }
    function n(x) { return Qt.rgba(15 / 255, 23 / 255, 42 / 255, x) }
    function hex(a) { return String(Qt.color(a)).slice(-6) }

    /** A name someone else chose, for the shared pieces that would read marks in it (titles, buttons). */
    function plain(s) { return String(s || "").replace(/</g, "‹") }

    readonly property real cardR: square ? 0 : 10
    readonly property real boxR: square ? 0 : 8
    readonly property real heroR: square ? 0 : 12

    readonly property color card: mono ? paper : classic || gel ? t.cardBg : dk ? w(0.05) : Qt.rgba(1, 1, 1, 0.82)
    readonly property color cardBorder: mono ? ink : classic || gel ? t.cardBorder : dk ? w(0.10) : n(0.09)
    readonly property color tile: mono ? paper : unix || (gel && dk) ? c.bg : dk ? w(0.06) : "#FFFFFF"
    readonly property color tileBorder: mono ? ink : classic || (gel && dk) ? t.cardBorder : dk ? w(0.10) : n(0.10)
    readonly property color line: mono ? ink : classic ? (dk ? t.divider : unix ? "#8A8F9E" : "#AAAAAA") : gel && dk ? t.divider : dk ? w(0.10) : n(0.10)
    readonly property color track: mono ? paper : classic ? (dk ? mix(t.text, c.bg, 0.72) : unix ? "#9EA3B2" : "#CCCCCC") : dk ? w(0.12) : n(0.08)
    readonly property color accent: mono ? ink : unix && !dk ? Qt.darker(c.accent, 1.5) : c.accent
    readonly property color ringOff: mono ? ink : classic ? t.cardBorder : dk ? w(0.14) : n(0.12)
    readonly property color dashed: mono ? ink : dk ? w(0.22) : n(0.22)

    readonly property color okInk: mono ? ink : dk ? (classic ? t.okDot : "#4ADE80") : unix ? "#2F7D32" : gray ? "#1E7B1E" : "#15803D"
    readonly property color warnInk: mono ? ink : dk ? "#FBBF24" : "#B45309"
    readonly property color warnSoft: mono ? paper : dk ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.14) : Qt.rgba(245 / 255, 158 / 255, 11 / 255, 0.14)
    readonly property color warnLine: mono ? ink : dk ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.45) : Qt.rgba(217 / 255, 119 / 255, 6 / 255, 0.45)
    readonly property color badInk: mono ? ink : dk ? (classic ? t.danger : "#F87171") : t.danger

    // A colour of the page, finished for the look
    function hue(h) {
        if (mono) return { ink: ink, mid: ink, soft: paper, wash: paper, line: ink, faint: paper }
        if (dk) return { ink: mix(h, "#FFFFFF", 0.45), mid: mix(h, "#FFFFFF", 0.14), soft: alpha(h, 0.24), wash: alpha(h, 0.12), line: alpha(h, 0.55), faint: alpha(h, 0.4) }
        if (unix) return { ink: mix(h, "#1F2330", 0.45), mid: mix(h, "#8A8F9E", 0.35), soft: mix(h, "#D3D6DE", 0.78), wash: mix(h, "#D3D6DE", 0.88), line: "#5E6373", faint: mix(h, "#D3D6DE", 0.6) }
        if (gray) return { ink: mix(h, "#000000", 0.35), mid: mix(h, "#808080", 0.15), soft: mix(h, "#FFFFFF", 0.8), wash: mix(h, "#FFFFFF", 0.9), line: "#888888", faint: mix(h, "#FFFFFF", 0.6) }
        return { ink: mix(h, "#0F172A", 0.3), mid: h, soft: mix(h, "#FFFFFF", 0.85), wash: mix(h, "#FFFFFF", 0.93), line: mix(h, "#FFFFFF", 0.55), faint: mix(h, "#FFFFFF", 0.6) }
    }
    // The code's number: in Mono's own type a 2 is hard to tell from an 8
    readonly property string numberFont: mono ? t.monoFont : t.font
    /** The colour itself, full strength: a person's shirt, the friend's pointer. */
    function full(h) { return mono ? ink : hue(h).mid }
    readonly property color samInk: hue(teal).ink
    readonly property color samFill: full(teal)
    readonly property color meInk: hue(blue).ink
    readonly property color meFill: full(blue)
    readonly property color onFill: mono ? paper : "#FFFFFF"     // words on a full colour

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
        paper: mono ? paper : dk ? "#E4E4E7" : "#FFFFFF",
        mark: mono ? ink : dk ? "#52525B" : "#1E293B",          // what's drawn on the paper
        me: mono ? paper : dk ? mix(blue, "#FFFFFF", 0.1) : hue(blue).mid,
        sam: samFill,
        pane: mono ? paper : dk ? "#BFCEF3" : hue(blue).soft,   // a window on the paper
        skin: mono ? paper : "#E8B98F", skin2: mono ? paper : "#B9825A",
        hair: mono ? ink : "#4B3425", hair2: mono ? ink : "#1F2937",
        desk: mono ? paper : dk ? "#7A5A3C" : "#C79A6B",
        glow: mono ? paper : "#FBBF24",
        thin: mono ? ink : dk ? w(0.45) : "#94A3B8",
        post: mono ? paper : dk ? "#B45309" : classic ? hue(amber).mid : "#D97706"
    })

    /** One of the 256 pictures, in this look's colours. */
    function picture(id) {
        if (!id) return ""
        const h = Pictures.hue(id)
        const fill = mono ? ink : dk ? mix(h, "#FFFFFF", 0.16) : classic ? hue(h).mid : h
        const edge = mono ? ink : mix(h, dk ? "#FFFFFF" : "#0F172A", 0.5)
        return "image://friendpicture/" + id + "/" + hex(fill) + "/" + hex(mono ? paper : "#FCD34D") + "/" + hex(edge)
    }

    /** 564 → "9:24", in the digits the person reads */
    function clock(seconds) { const s = Math.max(0, Math.floor(seconds)); return Say.digits(Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0")) }

    readonly property var icons: ({
        phone: "M6 3h4l2 5-2.5 2a12 12 0 0 0 4.5 4.5l2-2.5 5 2v4a2 2 0 0 1-2 2A17 17 0 0 1 4 5a2 2 0 0 1 2-2z",
        display: "M3 4h18v12H3z M8 20h8 M12 16v4",
        lock: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z",
        key: "M8 14a4 4 0 1 1 3.5-6h9.5v3h-2v3h-3v-3h-4.5A4 4 0 0 1 8 14z",
        shield: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z",
        bell: "M6 16V11a6 6 0 0 1 12 0v5l2 2H4z M10 21h4",
        power: "M12 3v8 M6.4 6.4a8 8 0 1 0 11.2 0",
        bank: "M3 9l9-5 9 5z M5 9v8 M10 9v8 M14 9v8 M19 9v8 M3 20h18",
        hand: "M6 3l13 10-6 1-3 6z",
        pen: "M4.5 19.5l4-1 10.5-10.5-3-3L5.5 15.5z",
        chat: "M4 5h16v11H9.5L4 20z",
        file: "M6 3h8l4 4v14H6z M14 3v4h4",
        keys: "M3 7h18v10H3z M7 11h.01 M11 11h.01 M15 11h.01 M8 14h8",
        eye: "M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7-10-7-10-7z M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z",
        pause: "M8 5v14 M16 5v14",
        check: "M5 12.5l4.5 4.5L19 7.5",
        cross: "M6 6l12 12 M18 6L6 18",
        clock: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3 2",
        warn: "M12 4l9 16H3z M12 10v4 M12 17h.01",
        info: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v6 M12 7.5h.01",
        refresh: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4.5h-4.5",
        network: "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01",
        people: "M9 11a3.5 3.5 0 1 0 0-7a3.5 3.5 0 1 0 0 7z M3 20c.5-3.5 3-5.5 6-5.5s5.5 2 6 5.5 M16 4.5a3.5 3.5 0 0 1 0 6.5 M18 14.8c1.7.7 2.8 2.4 3 5.2",
        home: "M4 11l8-7 8 7v9H4z M10 20v-5h4v5",
        restart: "M4 12a8 8 0 1 0 2.3-5.6 M4 4v4.5h4.5",
        wall: "M4 5h16v14H4z M4 9.7h16 M4 14.3h16 M12 5v4.7 M8 9.7v4.6 M16 9.7v4.6 M12 14.3V19",
        // the scams' stories, and who's responsible
        virus: "M12 7a5 5 0 1 0 0 10a5 5 0 1 0 0-10z M12 2v5 M12 17v5 M2 12h5 M17 12h5 M5 5l3.5 3.5 M15.5 15.5L19 19 M19 5l-3.5 3.5 M8.5 15.5L5 19",
        badge: "M12 2l2.4 2.6 3.5-.4.4 3.5L21 10l-2.2 2.8.8 3.4-3.4.9-1.7 3.1L12 18.6 8.5 20.2l-1.7-3.1-3.4-.9.8-3.4L2 10l2.7-2.3.4-3.5 3.5.4z",
        gift: "M4 10h16v10H4z M3 7h18v3H3z M12 7v13 M12 7c-1-3-5-4-5-1s5 1 5 1 M12 7c1-3 5-4 5-1s-5 1-5 1",
        parcel: "M4 8l8-4 8 4v8l-8 4-8-4z M4 8l8 4 8-4 M12 12v8 M8 6l8 4",
        chart: "M4 20h16 M6 16l4-5 3 3 5-7 M15 7h3v3",
        mouse: "M8 4h8v12a4 4 0 0 1-8 0z M12 4v5",
        doc: "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6",
        scale: "M12 4v16 M7 20h10 M5 7h14 M5 7l-3 6a3 3 0 0 0 6 0z M19 7l-3 6a3 3 0 0 0 6 0z"
    })
}
