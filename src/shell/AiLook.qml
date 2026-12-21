pragma Singleton
import QtQuick
import Zirah.Ui

// The assistant's purple on the shell's panels and cards, per theme, as the
// AI boards draw it (ai-common.js): ink, a soft wash, a line, a solid; and
// the small tiles and lines its panel uses. On the shell's surfaces (Theme.t's
// pop tokens), dark in Glass and the night versions.
QtObject {
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool dark: t.dark === true
    readonly property bool unix: t.style === "unix"
    readonly property bool gray: t.style === "gray"
    readonly property bool square: t.popRadius === 0
    function rgba(h, a) { const x = Qt.color(h); return Qt.rgba(x.r, x.g, x.b, a) }
    readonly property color hue: "#9333EA"
    readonly property color ink: mono ? t.text : dark ? "#D8B4FE" : unix ? "#5B21B6" : gray ? "#5B1FA0" : "#7E22CE"
    readonly property color soft: mono ? t.popSolid : dark ? Qt.rgba(192 / 255, 132 / 255, 252 / 255, 0.16) : unix ? Qt.tint("#D3D6DE", rgba(hue, 0.2)) : rgba(hue, 0.09)
    readonly property color line: mono ? t.text : dark ? Qt.rgba(192 / 255, 132 / 255, 252 / 255, 0.45) : rgba(hue, 0.35)
    readonly property color mid: mono ? t.text : dark ? Qt.lighter(hue, 1.25) : unix ? Qt.tint("#8A8F9E", rgba(hue, 0.65)) : gray ? Qt.tint("#808080", rgba(hue, 0.85)) : hue
    readonly property color tile: mono ? t.popSolid : dark ? Qt.rgba(1, 1, 1, 0.06) : unix ? "#D3D6DE" : gray ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.7)
    readonly property color tileBorder: mono ? t.text : dark ? Qt.rgba(1, 1, 1, 0.10) : unix ? "#5E6373" : gray ? "#888888" : rgba("#0F172A", 0.10)
    readonly property color divider: mono ? t.text : dark ? Qt.rgba(1, 1, 1, 0.12) : rgba("#0F172A", 0.10)
    readonly property color track: mono ? t.popSolid : dark ? Qt.rgba(1, 1, 1, 0.12) : rgba("#0F172A", 0.08)
    readonly property color okInk: mono ? t.text : dark ? "#4ADE80" : unix ? "#2F7D32" : gray ? "#1E7B1E" : "#15803D"
    readonly property string sparkle: "M12 3l1.8 5.2L19 10l-5.2 1.8L12 17l-1.8-5.2L5 10l5.2-1.8z M19 16l.8 2.2L22 19l-2.2.8L19 22l-.8-2.2L16 19l2.2-.8z"
    readonly property string sparkFill: "M12 3l1.8 5.2L19 10l-5.2 1.8L12 17l-1.8-5.2L5 10l5.2-1.8z"
}
