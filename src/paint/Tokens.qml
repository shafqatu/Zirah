pragma Singleton
import QtQuick
import Zirah.Ui

// Paint's colours and shapes over the theme's, from the design's tokens (the
// boards' k and w): tiles, chips, sliders, the picture's surround. Light in
// every theme but Glass and the dark versions, where they follow the dark content.
QtObject {
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool glass: t.style === "glass" && t.dark === true   // the dark glass: Glass Midnight (Glass was charcoal by day until 0.9.13)
    readonly property bool gel: t.style === "gel"
    readonly property bool unix: t.style === "unix"
    readonly property bool gray: t.style === "gray"
    readonly property bool classic: unix || gray
    readonly property bool dark: Theme.dark
    readonly property bool square: c.square
    function rgba(hex, a) { const q = Qt.color(hex); return Qt.rgba(q.r, q.g, q.b, a) }
    function w(a) { return Qt.rgba(1, 1, 1, a) }
    function slate(a) { return Qt.rgba(15 / 255, 23 / 255, 42 / 255, a) }

    // Shapes: square in the classic and one-bit themes
    readonly property real r: square ? 0 : 10
    readonly property real ir: square ? 0 : 8
    readonly property real tileR: square ? 0 : 10
    readonly property real pillR: square ? 0 : 10
    readonly property real boxR: square ? 0 : 4
    readonly property real heroR: square ? 0 : 12
    readonly property bool round: !square           // dots and knobs are circles

    // One-bit ink and paper (white on black in Mono's dark version)
    readonly property color ink: mono ? (dark ? "#FFFFFF" : "#000000") : t.cText
    readonly property color paper: mono ? (dark ? "#000000" : "#FFFFFF") : "#FFFFFF"

    readonly property color text: t.cText
    readonly property color muted: t.cMuted
    readonly property color sideText: t.sideText
    readonly property color sideMuted: t.sideMuted
    readonly property color acc: mono ? ink : t.accent
    readonly property color accFill: mono ? ink : (dark && (glass || t.style === "frosted") ? "#3B82F6" : t.accent)
    readonly property color accSoft: mono ? paper : rgba(acc, dark ? 0.16 : 0.10)
    readonly property color ring: acc                                   // 2 px, a chosen tile
    readonly property color ringOff: dark ? (mono ? ink : w(0.14)) : mono ? ink : unix ? "#5E6373" : gray ? "#888888" : slate(0.12)
    readonly property color line: dark ? (mono ? ink : w(0.10)) : mono ? ink : unix ? "#8A8F9E" : gray ? "#AAAAAA" : slate(0.10)
    readonly property color track: dark ? (mono ? paper : w(0.12)) : mono ? paper : unix ? "#9EA3B2" : gray ? "#CCCCCC" : slate(0.08)
    readonly property color trackBorder: mono ? ink : "transparent"
    readonly property color tile: dark ? (mono ? paper : w(0.06)) : unix ? "#D3D6DE" : "#FFFFFF"
    readonly property color iconBg: dark ? (mono ? paper : w(0.08)) : mono ? paper : slate(0.05)
    readonly property color iconRing: mono ? ink : "transparent"
    readonly property color hover: dark ? w(0.08) : mono ? "#D4D4D4" : slate(0.06)
    readonly property color fieldBg: c.fieldBg
    readonly property color fieldBorder: c.fieldBorder
    readonly property color fieldText: c.fieldText
    readonly property color pop: t.popSolid
    readonly property color popBorder: mono ? ink : (dark ? w(0.16) : (classic ? t.popBorder : slate(0.1)))
    readonly property color popText: t.text
    readonly property color popMuted: t.muted
    readonly property color popLine: dark ? w(0.12) : mono ? ink : slate(0.1)
    readonly property color hiShadow: rgba(dark ? "#60A5FA" : (mono ? "#000000" : t.accent), 0.12)   // a chosen tile's glow
    // Around the picture
    readonly property color around: mono ? paper : dark ? Qt.rgba(0, 0, 0, 0.25) : unix ? "#9EA3B2" : gray ? "#BDBDBD" : gel ? "#DCE3EC" : slate(0.06)
    // A status: done
    readonly property color okInk: mono ? ink : dark ? "#4ADE80" : unix ? "#2F7D32" : gray ? "#1E7B1E" : "#15803D"
    // Switches
    readonly property color switchOff: t.tOff
    readonly property color switchOffBorder: mono ? ink : t.tOffBorder
    readonly property color knobLine: mono ? ink : classic ? "#2A2D38" : "transparent"
    readonly property string font: t.font
}
