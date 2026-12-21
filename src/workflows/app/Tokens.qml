pragma Singleton
import QtQuick
import Zirah.Ui

// Zirah Workflows' colours on top of the theme, as the canvas boards
// "Workflows" and "WorkflowsDesktop" draw them: boxes on a dotted board,
// plugs and wires coloured by what they carry, the start box in the
// workflow's colour, Run a command striped. Mono is black on white; the
// classic themes keep their bevels and square corners.
QtObject {
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property string style: t.style
    readonly property bool mono: style === "mono"
    readonly property bool unix: style === "unix"
    readonly property bool gray: style === "gray"
    readonly property bool gel: style === "gel"
    readonly property bool classic: unix || gray
    readonly property bool square: t.appRadius === 0
    readonly property bool dark: t.dark === true
    readonly property color ink: mono ? (dark ? "#FFFFFF" : "#000000") : c.text
    readonly property color paper: mono ? (dark ? "#000000" : "#FFFFFF") : c.bg

    function rgba(hex, a) { const q = Qt.color(hex); return Qt.rgba(q.r, q.g, q.b, a) }
    function mix(a, b, f) { const x = Qt.color(a), y = Qt.color(b); return Qt.rgba(x.r + (y.r - x.r) * f, x.g + (y.g - x.g) * f, x.b + (y.b - x.b) * f, 1) }

    // What a plug carries
    readonly property var kindHue: ({ pictures: "#DB2777", pdf: "#EA580C", files: "#2563EB", text: "#0891B2", any: "#64748B" })
    function kind(k) {
        const h = kindHue[k] || kindHue.files
        if (mono) return ink
        if (dark) return mix(h, "#FFFFFF", 0.3)
        if (classic) return mix(h, "#000000", 0.15)
        return h
    }
    function kindName(k) { return ({ pictures: qsTr("Pictures"), pdf: qsTr("PDFs"), files: qsTr("Any file"), text: qsTr("Text") })[k] || qsTr("Any file") }

    // The board
    readonly property color board: dark ? Qt.rgba(0, 0, 0, 0.18) : unix ? "#C9CCD6" : gray ? "#F4F4F4" : mono ? paper : gel ? "#F3F6FA" : Qt.rgba(241 / 255, 245 / 255, 249 / 255, 0.7)
    readonly property color dot: dark ? Qt.rgba(1, 1, 1, 0.13) : mono ? ink : classic ? Qt.rgba(0, 0, 0, 0.22) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.16)
    readonly property color boardEdge: c.cardBorder

    // Boxes
    readonly property color node: dark ? "#323237" : unix ? "#D3D6DE" : mono ? paper : "#FFFFFF"
    readonly property color nodeEdge: dark ? Qt.rgba(1, 1, 1, 0.14) : unix ? "#5E6373" : (gray || mono) ? ink : gel ? "#B9C6DA" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.12)
    readonly property color nodeShadow: mono ? ink : dark ? Qt.rgba(0, 0, 0, 0.45) : classic ? "transparent" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.10)
    readonly property bool hardShadow: mono
    readonly property real nodeRadius: square ? 0 : 8
    readonly property color line: mono ? ink : c.divider
    function head(hex) {
        if (mono) return paper
        if (dark) return rgba(hex, 0.22)
        if (unix) return mix(hex, "#D3D6DE", 0.78)
        return mix(hex, "#FFFFFF", 0.93)
    }
    function headInk(hex) { return mono ? ink : dark ? mix(hex, "#FFFFFF", 0.45) : classic ? mix(hex, "#000000", 0.35) : mix(hex, "#0F172A", 0.3) }
    // The start: the workflow's colour, deep, white text
    function deep(hex) { return mono ? ink : unix ? mix(hex, "#2A2D38", 0.55) : gray ? mix(hex, "#000000", 0.35) : dark ? mix(hex, "#18181B", 0.3) : mix(hex, "#0F172A", 0.18) }
    readonly property color deepInk: mono ? paper : "#FFFFFF"
    readonly property color workflowHue: "#0F766E"

    // Run a command: stripes
    readonly property color stripeA: mono ? ink : "#F59E0B"
    readonly property color stripeB: mono ? paper : "#1F2937"
    readonly property color hazardHead: mono ? ink : "#1F2937"

    // Results
    readonly property color ok: mono ? ink : c.ok
    readonly property color warn: mono ? ink : c.warn
    readonly property color bad: mono ? ink : c.bad
    function soft(tone) {
        if (mono) return paper
        const h = tone === "bad" ? "#DC2626" : tone === "warn" ? "#F59E0B" : tone === "ok" ? "#16A34A" : "#64748B"
        return rgba(h, dark ? 0.16 : 0.10)
    }
    function toneInk(tone) { return tone === "bad" ? bad : tone === "warn" ? (mono ? ink : dark ? "#FBBF24" : "#B45309") : tone === "ok" ? (mono ? ink : dark ? "#4ADE80" : "#15803D") : c.muted }

    // A workflow's own square
    function squareBg(hex) { return mono ? paper : dark ? rgba(hex, 0.3) : mix(hex, "#FFFFFF", 0.85) }
    function squareInk(hex) { return mono ? ink : dark ? mix(hex, "#FFFFFF", 0.55) : mix(hex, "#0F172A", 0.3) }

    // A note on the board
    readonly property color note: mono ? paper : dark ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.13) : classic ? "#FFF7CC" : "#FEF3C7"
    readonly property color noteEdge: mono ? ink : dark ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.4) : classic ? "#888888" : "#FCD34D"
    readonly property color noteInk: mono ? ink : dark ? "#FCD34D" : "#92400E"

    // Sheets
    readonly property color sheet: dark ? "#2C2C30" : unix ? "#C3C7D2" : gray ? "#EEEEEE" : mono ? paper : "#FFFFFF"
    readonly property color dim: mono ? Qt.rgba(0, 0, 0, 0.35) : dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32)
    readonly property real sheetRadius: square ? 0 : 14

    // Mini diagrams on the cards
    function miniLine(hex) { return mono ? ink : dark ? mix(hex, "#FFFFFF", 0.4) : hex }
    function miniWash(hex) { return mono ? paper : dark ? rgba(hex, 0.12) : unix ? mix(hex, "#D3D6DE", 0.88) : mix(hex, "#FFFFFF", 0.93) }
}
