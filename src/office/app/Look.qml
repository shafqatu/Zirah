pragma Singleton
import QtQuick
import Zirah.Ui

// Zirah Office's colours in each theme, from the design's boards (the same
// rules as Calendar's, whose Look this started from): each kind of file has
// its hue (documents blue, sheets green, slides orange), washed on cards and
// deep when picked; Mono stays one bit, black and white.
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

    // Each kind's hue (the DocumentsIcon board)
    function kindHue(kind) { return kind === "sheet" ? "#16A34A" : kind === "slides" ? "#EA580C" : "#2563EB" }
    function kindWord(kind) { return kind === "sheet" ? qsTr("Spreadsheet") : kind === "slides" ? qsTr("Presentation") : qsTr("Document") }
    function formatWord(f) {
        return ({ docx: qsTr("Word document"), docm: qsTr("Word document with macros"), doc: qsTr("Word 97–2003 document"), dotx: qsTr("Word template"),
                  odt: qsTr("OpenDocument text"), ott: qsTr("OpenDocument template"), rtf: qsTr("Rich text"),
                  xlsx: qsTr("Excel workbook"), xlsm: qsTr("Excel workbook with macros"), xls: qsTr("Excel 97–2003 workbook"), ods: qsTr("OpenDocument spreadsheet"),
                  pptx: qsTr("PowerPoint presentation"), pptm: qsTr("PowerPoint with macros"), ppt: qsTr("PowerPoint 97–2003"), odp: qsTr("OpenDocument presentation") })[f] || f.toUpperCase()
    }

    // Line icons (24-unit paths)
    readonly property var icons: ({
        plus: "M12 5v14 M5 12h14",
        left: "M15 18l-6-6 6-6",
        right: "M9 18l6-6-6-6",
        search: "M11 18a7 7 0 1 0 0-14a7 7 0 1 0 0 14z M16.5 16.5L21 21",
        home: "M3 11l9-7 9 7 M5 10v10h14V10 M10 20v-6h4v6",
        clock: "M12 21a9 9 0 1 0 0-18a9 9 0 1 0 0 18z M12 7v5l3 2",
        templates: "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M13 13h7v7h-7z",
        folder: "M3 6h7l2 2h9v11H3z",
        desktop: "M3 4h18v12H3z M9 20h6 M12 16v4",
        download: "M12 3v12 M7 10l5 5 5-5 M5 20h14",
        mail: "M3 5h18v14H3z M3 6l9 7 9-7",
        doc: "M6 3h9l4 4v14H6z M14 3v5h5 M9 12h7 M9 16h7",
        sheet: "M4 4h16v16H4z M4 10h16 M4 15h16 M10 4v16",
        slides: "M3 5h18v11H3z M12 16v4 M8 20h8 M7 9h6",
        shield: "M12 3l8 3v6c0 4.5-3.4 8-8 9-4.6-1-8-4.5-8-9V6z M8.5 12l2.5 2.5 4.5-5",
        print: "M7 9V3h10v6 M5 9h14v8H5z M7 14h10v7H7z",
        pdf: "M6 3h9l4 4v14H6z M14 3v5h5 M9 17v-5h2a1.5 1.5 0 0 1 0 3H9",
        edit: "M4 20h4L19 9l-4-4L4 16z M13 7l4 4",
        code: "M8 8l-5 4 5 4 M16 8l5 4-5 4 M14 5l-4 14",
        picture: "M3 5h18v14H3z M3 16l5-5 4 4 3-3 6 6 M15.5 9.5a1.5 1.5 0 1 0 0-.1",
        link: "M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1 M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1",
        eye: "M2 12s3.5-7 10-7 10 7 10 7-3.5 7-10 7S2 12 2 12z M12 15a3 3 0 1 0 0-6a3 3 0 1 0 0 6z",
        check: "M5 12.5l4.5 4.5L19 7",
        close: "M6 6l12 12 M18 6L6 18",
        lock: "M7 11V8a5 5 0 0 1 10 0v3 M5 11h14v10H5z",
        globe: "M12 21a9 9 0 1 0 0-18a9 9 0 1 0 0 18z M3 12h18 M12 3c2.5 2.6 3.8 5.6 3.8 9s-1.3 6.4-3.8 9c-2.5-2.6-3.8-5.6-3.8-9s1.3-6.4 3.8-9z",
        drive: "M4 14h16v5H4z M6 14l2-9h8l2 9 M7.5 16.5h.01",
        info: "M12 21a9 9 0 1 0 0-18a9 9 0 1 0 0 18z M12 11v6 M12 7.5h.01",
        warn: "M12 3l10 18H2z M12 10v5 M12 18h.01",
        cloudoff: "M3 3l18 18 M7 18h10a4 4 0 0 0 1.6-7.7A6 6 0 0 0 8.3 7.3 M5.3 9.2A4.5 4.5 0 0 0 7 18",
        files: "M4 4h10l4 4v12H4z M14 4v4h4",
        refresh: "M20 11a8 8 0 0 0-14.6-4.5L4 8 M4 4v4h4 M4 13a8 8 0 0 0 14.6 4.5L20 16 M20 20v-4h-4",
        box: "M3 7l9-4 9 4v10l-9 4-9-4z M3 7l9 4 9-4 M12 11v10"
    })
}
