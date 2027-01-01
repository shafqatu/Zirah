pragma Singleton
import QtQuick
import Zirah.Ui

// Ask Professor's colours in each theme, from the boards (AIDesktop, AIRecords;
// ai-common.js): the assistant's purple (#9333EA, FxIcon "ai") as ink, a soft
// wash and a line; the question bubble in the theme's main button colour; the
// dashed suggestion box; the amber warning. Mono stays one bit: black, white
// and outlines.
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
    readonly property color paper: mono ? c.bg : (dark ? "#1E1E21" : "#FFFFFF")

    // Corners
    readonly property real r: square ? 0 : 10
    readonly property real ir: square ? 0 : 8
    readonly property real rowR: square ? 0 : 6
    readonly property real pillR: square ? 0 : 10

    function rgba(h, a) { const x = Qt.color(h); return Qt.rgba(x.r, x.g, x.b, a) }
    function mix(a, b, f) {
        const x = Qt.color(a), y = Qt.color(b)
        return Qt.rgba(x.r + (y.r - x.r) * f, x.g + (y.g - x.g) * f, x.b + (y.b - x.b) * f, 1)
    }

    // ---- the assistant's purple ----
    readonly property color ai: "#9333EA"
    readonly property color aiInk: mono ? ink : dark ? "#D8B4FE" : unix ? "#5B21B6" : gray ? "#5B1FA0" : "#7E22CE"
    readonly property color aiSoft: mono ? paper : dark ? Qt.rgba(192 / 255, 132 / 255, 252 / 255, 0.16) : unix ? mix(ai, "#D3D6DE", 0.8) : rgba(ai, 0.09)
    readonly property color aiLine: mono ? ink : dark ? Qt.rgba(192 / 255, 132 / 255, 252 / 255, 0.45) : rgba(ai, 0.35)
    // A solid purple (the launcher's tile, bars, the drop's dashes)
    readonly property color aiMid: mono ? ink : dark ? mix(ai, "#FFFFFF", 0.12) : unix ? mix(ai, "#8A8F9E", 0.35) : gray ? mix(ai, "#808080", 0.15) : ai

    // ---- the page ----
    readonly property color line: mono ? ink : (dark ? Qt.rgba(1, 1, 1, 0.10) : (unix ? "#8A8F9E" : (gray ? "#AAAAAA" : rgba("#0F172A", 0.10))))
    readonly property color tile: mono ? paper : (dark ? Qt.rgba(1, 1, 1, 0.06) : (unix ? "#D3D6DE" : "#FFFFFF"))
    readonly property color tileBorder: mono ? ink : (dark ? Qt.rgba(1, 1, 1, 0.10) : (unix ? "#5E6373" : (gray ? "#888888" : rgba("#0F172A", 0.10))))
    readonly property color card: mono ? paper : (dark ? Qt.rgba(1, 1, 1, 0.05) : (unix ? "#C3C7D2" : (gray ? "#EEEEEE" : Qt.rgba(1, 1, 1, 0.82))))
    readonly property color cardBorder: mono ? ink : (dark ? Qt.rgba(1, 1, 1, 0.10) : (unix ? "#5E6373" : (gray ? "#888888" : rgba("#0F172A", 0.09))))
    readonly property color track: mono ? paper : (dark ? Qt.rgba(1, 1, 1, 0.12) : (unix ? "#9EA3B2" : (gray ? "#CCCCCC" : rgba("#0F172A", 0.08))))
    readonly property color dashed: mono ? ink : (dark ? Qt.rgba(1, 1, 1, 0.22) : rgba("#0F172A", 0.22))
    // The professor's code (0.9.8): its words in colours on the quote's wash;
    // Mono's one colour has its keywords in bold. Comments are slanted (codecolours.h)
    readonly property var code: mono ? ({ keyword: ink, string: ink, comment: muted, number: ink, type: ink, func: ink, bold: true })
        : dark ? ({ keyword: "#D8B4FE", string: "#86EFAC", comment: muted, number: "#FDBA74", type: "#67E8F9", func: "#93C5FD", bold: false })
        : unix ? ({ keyword: "#5B21B6", string: "#14532D", comment: muted, number: "#9A3412", type: "#155E75", func: "#1E3A8A", bold: false })
        : gray ? ({ keyword: "#5B1FA0", string: "#166534", comment: muted, number: "#9A3412", type: "#155E75", func: "#1E40AF", bold: false })
        : ({ keyword: "#7E22CE", string: "#15803D", comment: muted, number: "#C2410C", type: "#0E7490", func: "#1D4ED8", bold: false })
    readonly property color quote: mono ? paper : (dark ? Qt.rgba(1, 1, 1, 0.06) : (unix ? "#C3C7D2" : (gray ? "#EEEEEE" : rgba("#0F172A", 0.05))))
    readonly property color hover: c.hover
    readonly property color accent: mono ? ink : (unix && !dark ? Qt.darker(c.accent, 1.5) : c.accent)

    // The question's bubble: the theme's main button colour, white words
    // (Gel's button is a light-topped gloss: its accent instead)
    readonly property color qBg: mono ? ink : (dark ? "#3B82F6" : (unix ? "#5D6F99" : (gray ? "#5A5A5A" : (gel || String(t.pBg) === "" ? c.accent : t.pBg))))
    readonly property color qInk: mono ? paper : "#FFFFFF"

    // Status: warn (the handed-text card), bad (errors), ok
    function tone(kind) {
        if (mono) return { ink: ink, fill: ink, soft: paper, line: ink }
        const m = {
            ok: { ink: dark ? "#4ADE80" : (unix ? "#2F7D32" : (gray ? "#1E7B1E" : "#15803D")), base: "#16A34A" },
            warn: { ink: dark ? "#FBBF24" : "#B45309", base: "#F59E0B" },
            bad: { ink: dark ? "#F87171" : (unix ? "#9B2335" : "#DC2626"), base: unix ? "#9B2335" : "#DC2626" },
            none: { ink: muted, base: "#64748B" }
        }[kind] || { ink: muted, base: "#64748B" }
        return { ink: m.ink, fill: m.base, soft: rgba(m.base, dark ? 0.14 : 0.12), line: rgba(m.base, dark ? 0.45 : 0.45) }
    }

    // Line icons (24-unit SVG paths, as on the boards)
    readonly property var icons: ({
        sparkle: "M12 3l1.8 5.2L19 10l-5.2 1.8L12 17l-1.8-5.2L5 10l5.2-1.8z M19 16l.8 2.2L22 19l-2.2.8L19 22l-.8-2.2L16 19l2.2-.8z",
        sparkFill: "M12 3l1.8 5.2L19 10l-5.2 1.8L12 17l-1.8-5.2L5 10l5.2-1.8z",
        send: "M4 12l16-8-6 16-2.5-6.5z",
        stop: "M7 7h10v10H7z",
        clip: "M20 11.5l-7.8 7.8a5 5 0 0 1-7-7l8.5-8.5a3.3 3.3 0 0 1 4.7 4.7l-8.5 8.5a1.7 1.7 0 0 1-2.4-2.4l7.8-7.8",
        copy: "M8 8h11v11H8z M5 16V5h11",
        text: "M5 6h14 M5 10h14 M5 14h10 M5 18h7",
        file: "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6",
        drop: "M12 4v10 M8 10l4 4 4-4 M4 16v4h16v-4",
        click: "M9 9l11 4-5 1.5L13.5 20z M5 3v3 M1.5 6.5l2 1.5 M3 11l2.5-1 M10 2.5L9 5",
        lock: "M6 11V8a6 6 0 0 1 12 0v3 M5 11h14v10H5z",
        warn: "M12 4l9 16H3z M12 10v4 M12 17h.01",
        x: "M6 6l12 12 M18 6L6 18",
        history: "M4 12a8 8 0 1 0 2.3-5.6 M4 4v4.5h4.5 M12 8v4l3 2",
        plus: "M12 5v14 M5 12h14",
        chat: "M4 5h16v11H9l-5 4z",
        search: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 1 0 0-13z M15.5 15.5L20 20",
        trash: "M4 7h16 M9 7V4h6v3 M6 7l1 13h10l1-13",
        gear: "M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M12 2v3 M12 19v3 M4.9 4.9l2.1 2.1 M17 17l2.1 2.1 M2 12h3 M19 12h3 M4.9 19.1L7 17 M17 7l2.1-2.1",
        sliders: "M4 7h10 M18 7h2 M4 17h4 M12 17h8 M14 4v6 M8 14v6",
        hand: "M8 11V5.5a1.5 1.5 0 0 1 3 0V11 M11 10V4.5a1.5 1.5 0 0 1 3 0V11 M14 10.5V6.5a1.5 1.5 0 0 1 3 0V14c0 4-2.5 7-6.5 7-3 0-4.5-1.5-6-4l-2-3.5a1.5 1.5 0 0 1 2.6-1.5L8 14V8",
        pause: "M8 5v14 M16 5v14",
        info: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 11v5 M12 7.5h.01",
        check: "M5 12.5l4.5 4.5L19 7.5",
        back: "M15 5l-7 7 7 7",
        open: "M14 4h6v6 M20 4l-9 9 M18 14v6H4V6h6",
        power: "M12 3v8 M6.4 6.4a8 8 0 1 0 11.2 0",
        // The chat window (0.9.6)
        doc: "M7 3h7l4 4v14H7z M14 3v4h4",
        image: "M4 5h16v14H4z M4 16l5-5 4 4 2-2 5 5 M15 9.5a1 1 0 1 0 0 .01",
        notes: "M7 3h7l4 4v14H7z M14 3v4h4 M10 12h5 M10 16h5",
        code: "M9 8l-4 4 4 4 M15 8l4 4-4 4 M13 6l-2 12",
        sheet: "M4 5h16v14H4z M4 10h16 M4 15h16 M10 5v14",
        slides: "M4 5h16v11H4z M12 16v4 M8 20h8",
        folder: "M3 6h6l2 2h10v11H3z",
        star: "M12 3.5l2.6 5.3 5.9.9-4.3 4.1 1 5.8-5.2-2.7-5.2 2.7 1-5.8-4.3-4.1 5.9-.9z",
        edit: "M4 20h4L19 9l-4-4L4 16z M13.5 6.5l4 4",
        bulb: "M9 18h6 M10 21h4 M12 3a6 6 0 0 0-3.5 10.9c.6.5 1 1.2 1 2.1h5c0-.9.4-1.6 1-2.1A6 6 0 0 0 12 3z",
        down: "M6 9l6 6 6-6",
        up: "M6 15l6-6 6 6",
        right: "M9 6l6 6-6 6",
        left: "M15 6l-6 6 6 6",
        export: "M12 15V4 M8 8l4-4 4 4 M5 13v7h14v-7",
        save: "M12 4v11 M8 11l4 4 4-4 M5 20h14",
        print: "M7 9V4h10v5 M5 9h14v8h-3 M8 17H5 M8 14h8v6H8z",
        sheetPanel: "M4 5h16v14H4z M14 5v14",
        sidebar: "M4 5h16v14H4z M9 5v14",
        more: "M6 12h.01 M12 12h.01 M18 12h.01",
        again: "M4 12a8 8 0 0 1 14-5.3 M18 3v4h-4 M20 12a8 8 0 0 1-14 5.3 M6 21v-4h4",
        shield: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M9 12l2 2 4-4",
        cal: "M4 6h16v14H4z M4 10h16 M8 3v5 M16 3v5",
        user: "M12 4a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M4 21c1-4 4.5-6 8-6s7 2 8 6",
        palette: "M12 3a9 9 0 1 0 0 18c1.5 0 2-1 2-2s-1-1.5-1-2.5 1-1.5 2-1.5h2a4 4 0 0 0 4-4c0-4.4-4-8-9-8z M7.5 11.5h.01 M10 7.5h.01 M14.5 7.5h.01",
        translate: "M4 5h9 M8.5 3v2 M11 5c-1 4-3.5 7-6.5 8.5 M6.5 8.5c1.3 2 3.5 3.6 5.5 4.5 M13 21l4-9 4 9 M14.5 18h5",
        wifiOff: "M3 3l18 18 M8.5 16.5a5 5 0 0 1 7 0 M5 12.5a10 10 0 0 1 4.5-2.5 M14.5 10a10 10 0 0 1 4.5 2.5 M2 9a15 15 0 0 1 4-2.6 M11 5a15 15 0 0 1 11 4 M12 20h.01",
        chip: "M7 7h10v10H7z M10 10h4v4h-4z M10 3v4 M14 3v4 M10 17v4 M14 17v4 M3 10h4 M3 14h4 M17 10h4 M17 14h4",
        alarm: "M12 6a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M12 9v4l2.5 2 M4 4l3 2.5 M20 4l-3 2.5",
        mortarboard: "M2 9.5L12 5l10 4.5L12 14z M6 11.5v4.2c0 1.5 2.7 2.8 6 2.8s6-1.3 6-2.8v-4.2 M22 9.5v5"
    })

    // A handed file's colour and icon, by its kind (board AIWindow "Files")
    function kindLook(f) {
        const n = String((f && (f.name || f.label)) || "").toLowerCase()
        const ext = n.indexOf(".") >= 0 ? n.slice(n.lastIndexOf(".") + 1) : ""
        let hue = "#64748B", icon = icons.doc
        if (f && f.kind === "text" && !f.path) { hue = "#9333EA"; icon = icons.text }
        else if (ext === "pdf") { hue = "#DC2626"; icon = icons.doc }
        else if ((f && f.kind === "photo") || ["png", "jpg", "jpeg", "webp", "tif", "tiff", "bmp", "gif", "heic"].includes(ext)) { hue = "#0891B2"; icon = icons.image }
        else if (["md", "markdown"].includes(ext)) { hue = "#7C3AED"; icon = icons.notes }
        else if (["docx", "docm", "dotx", "odt", "rtf"].includes(ext)) { hue = "#2563EB"; icon = icons.doc }
        else if (["xlsx", "xlsm", "ods", "csv", "tsv"].includes(ext)) { hue = "#16A34A"; icon = icons.sheet }
        else if (["pptx", "ppsx", "odp"].includes(ext)) { hue = "#EA580C"; icon = icons.slides }
        else if (ext === "epub") { hue = "#B45309"; icon = icons.doc }
        else if ((f && f.kind === "code") || ["py", "js", "ts", "c", "cpp", "h", "rs", "go", "java", "sh", "qml", "json", "html", "css"].includes(ext)) { hue = "#0F766E"; icon = icons.code }
        else if (f && f.kind === "text") { hue = "#64748B"; icon = icons.notes }
        const ink = mono ? look.ink : dark ? mix(hue, "#FFFFFF", 0.45) : unix ? mix(hue, "#000000", 0.25) : hue
        return { hue: hue, ink: ink, icon: icon, soft: mono ? paper : rgba(hue, dark ? 0.2 : 0.1) }
    }
    // The project's dot colours, in the order new projects take them
    readonly property var hues: ["#16A34A", "#D97706", "#7C3AED", "#2563EB", "#DB2777", "#0891B2", "#DC2626", "#65A30D"]
    // Their names, for tips and screen readers
    function hueName(h) {
        const names = { "#16A34A": qsTr("Green"), "#D97706": qsTr("Orange"), "#7C3AED": qsTr("Purple"), "#2563EB": qsTr("Blue"),
                        "#DB2777": qsTr("Pink"), "#0891B2": qsTr("Cyan"), "#DC2626": qsTr("Red"), "#65A30D": qsTr("Lime") }
        return names[String(h).toUpperCase()] || String(h)
    }
    function hueInk(h) { return mono ? ink : dark ? mix(h, "#FFFFFF", 0.45) : mix(h, "#0F172A", 0.2) }

    // The side panel's words and rows (the sidebar's chats)
    readonly property color sideText: t.sideText
    readonly property color sideMuted: t.sideMuted
    readonly property color sideHover: t.sideHover
    readonly property color sideSel: t.selBg
    readonly property color sideSelText: t.selText
    // Primary buttons: the theme's accent (blue), not the assistant's purple
    readonly property color primary: mono ? ink : (dark ? "#3B82F6" : (unix ? "#5D6F99" : (gray ? "#4A4AC4" : c.accent)))
    readonly property color primaryInk: mono ? paper : "#FFFFFF"
    // Popovers: the theme's solid popover colour
    readonly property color pop: t.popSolid
    readonly property color popBorder: mono ? ink : t.popBorder
    readonly property real popR: square ? 0 : 12
}
