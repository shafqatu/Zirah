pragma Singleton
import QtQuick
import Zirah.Ui

// The Whiteboard's own colours over the theme's, from the design's renderVals:
// the cards that float over the board, the accent for selections, chips.
QtObject {
    readonly property var t: Theme.t
    // Keys and places as this computer names them: "Ctrl+Shift+Z" is ⇧⌘Z on a
    // Mac (Qt's Ctrl is its ⌘ there), and Files is the Finder
    readonly property bool mac: Qt.platform.os === "osx"
    function keys(text) {
        if (!mac) return text
        return text.replace(/((?:Ctrl|Shift|Alt)\+)+/g, (m) => (m.indexOf("Alt") >= 0 ? "⌥" : "") + (m.indexOf("Shift") >= 0 ? "⇧" : "") + (m.indexOf("Ctrl") >= 0 ? "⌘" : ""))
                   .replace(/\bDel\b/, "⌫")
    }
    readonly property string showInFiles: mac ? qsTr("Show in Finder") : qsTr("Show in Files")
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool glass: t.style === "glass"
    readonly property bool unix: t.style === "unix"
    readonly property bool gray: t.style === "gray"
    readonly property bool square: c.square
    readonly property bool dark: Theme.dark
    // Selection, handles, joining points
    readonly property color hi: mono ? (dark ? "#FFFFFF" : "#000000") : (glass && !dark ? "#2563EB" : t.accent)
    // Cards over the board
    readonly property color card: dark ? t.popSolid : mono ? "#FFFFFF" : unix ? "#D3D6DE" : gray ? "#F4F4F4" : "#FFFFFF"
    readonly property color cardBorder: dark ? (mono ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.16))
                                      : mono ? "#000000" : unix ? "#5E6373" : gray ? "#888888" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1)
    readonly property color text: dark ? t.text : (glass ? "#0F172A" : t.cText)
    readonly property color muted: dark ? t.muted : (glass ? "#475569" : t.cMuted)
    readonly property color line: dark ? Qt.rgba(1, 1, 1, 0.14) : (glass ? Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1) : t.divider)
    readonly property color hover: dark ? Qt.rgba(1, 1, 1, 0.08) : (glass ? Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.06) : c.hover)
    readonly property real radius: square ? 0 : 10
    readonly property real btnRadius: square ? 0 : 6
    readonly property real pillRadius: square ? 0 : 12
    readonly property bool hardShadow: square
    // Dark chips: "Rectangle · Keep as drawn"
    readonly property color chip: mono ? (dark ? "#FFFFFF" : "#000000") : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.86)
    readonly property color chipText: mono && dark ? "#000000" : "#FFFFFF"
    // Tools
    readonly property color toolOnBg: mono ? (dark ? "#FFFFFF" : "#000000") : (glass && !dark ? Qt.rgba(37 / 255, 99 / 255, 235 / 255, 0.12) : c.selBg)
    readonly property color toolOnFg: mono ? (dark ? "#000000" : "#FFFFFF") : (glass && !dark ? "#0F172A" : c.selText)
    readonly property color toolFg: t.cText
    readonly property string font: t.font

    // The Mermaid editor (canvas board WhiteboardMermaid): code, marks, colours of the text
    readonly property color ink: mono ? (dark ? "#FFFFFF" : "#000000") : (dark ? "#E2E8F0" : "#0F172A")
    readonly property color codeBg: mono ? (dark ? "#000000" : "#FFFFFF") : dark ? "#0B1220" : unix ? "#EEF0F4" : "#F8FAFC"
    readonly property color numFg: mono ? ink : dark ? "#64748B" : unix ? "#3F4555" : "#64748B"
    readonly property color curLine: mono ? "transparent" : (dark ? Qt.rgba(96 / 255, 165 / 255, 250 / 255, 0.1) : Qt.rgba(37 / 255, 99 / 255, 235 / 255, 0.07))
    readonly property color err: mono ? ink : dark ? "#F87171" : "#DC2626"
    readonly property color ok: mono ? ink : dark ? "#4ADE80" : "#15803D"     // verified, done
    readonly property color errBg: mono ? (dark ? "#000000" : "#FFFFFF") : dark ? Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.13) : "#FEF2F2"
    readonly property color errBorder: mono ? ink : dark ? Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.4) : "#FECACA"
    readonly property color errText: mono ? ink : dark ? "#FCA5A5" : "#991B1B"
    readonly property color warn: mono ? ink : dark ? "#FBBF24" : "#B45309"
    readonly property color warnBg: mono ? (dark ? "#000000" : "#FFFFFF") : dark ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.1) : "#FFFBEB"
    readonly property color warnBorder: mono ? ink : dark ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.4) : "#FDE68A"
    readonly property color warnText: mono ? ink : dark ? "#FCD34D" : "#92400E"
    readonly property color okInk: mono ? ink : dark ? "#4ADE80" : "#15803D"
    readonly property color laterBg: mono ? (dark ? "#000000" : "#FFFFFF") : dark ? Qt.rgba(1, 1, 1, 0.08) : "#F1F5F9"
    readonly property color laterFg: mono ? ink : dark ? "#CBD5E1" : "#475569"
    readonly property var codeColours: mono ? {
        keyword: dark ? "#FFFFFF" : "#000000", direction: dark ? "#FFFFFF" : "#000000", arrow: dark ? "#FFFFFF" : "#000000",
        label: dark ? "#FFFFFF" : "#000000", name: dark ? "#FFFFFF" : "#000000", punctuation: dark ? "#FFFFFF" : "#000000",
        comment: dark ? "#FFFFFF" : "#000000" }
      : dark ? { keyword: "#C4B5FD", direction: "#FDBA74", arrow: "#93C5FD", label: "#6EE7B7", name: "#E2E8F0", punctuation: "#94A3B8", comment: "#94A3B8" }
      : { keyword: "#6D28D9", direction: "#9A3412", arrow: "#1D4ED8", label: "#047857", name: "#0F172A", punctuation: "#475569",
          comment: unix ? "#3F4555" : "#64748B" }
}
