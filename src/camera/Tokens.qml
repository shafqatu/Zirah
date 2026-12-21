pragma Singleton
import QtQuick
import Zirah.Ui

// Zirah Camera's colours on top of the theme, as the canvas board "Zirah
// Camera" draws them: the picture on its own content panel with the controls
// under it, today's shots on the side panel beside it. What lies on the
// picture (chips, the timer, the code's frame) is dark glass with white
// writing; black on white in Mono.
QtObject {
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property string style: t.style
    readonly property bool mono: style === "mono"
    readonly property bool unix: style === "unix"
    readonly property bool gray: style === "gray"
    readonly property bool classic: unix || gray
    readonly property bool square: t.appRadius === 0
    readonly property bool dark: t.dark === true
    readonly property color monoInk: dark ? "#FFFFFF" : "#000000"
    readonly property color monoBg: dark ? "#000000" : "#FFFFFF"

    // The panels' writing
    readonly property color ink: c.text
    readonly property color muted: c.muted
    readonly property color sideInk: t.sideText
    readonly property color sideMuted: t.sideMuted
    readonly property color accent: mono ? monoInk : c.accent
    readonly property color onAccent: mono ? monoBg : t.onAccent
    readonly property color card: mono ? monoBg : c.card
    readonly property color cardBorder: mono ? monoInk : c.cardBorder
    readonly property color line: mono ? monoInk : c.divider
    readonly property real r: square ? 0 : 9
    readonly property real smallR: square ? 0 : 6

    // The picture
    readonly property real picR: square ? 0 : 12
    readonly property color picBg: "#000000"
    readonly property color ovBg: mono ? monoBg : Qt.rgba(0.05, 0.06, 0.09, 0.62)
    readonly property color ovInk: mono ? monoInk : "#FFFFFF"
    readonly property color ovBorder: mono ? monoInk : Qt.rgba(1, 1, 1, 0.18)
    readonly property real ovR: square ? 0 : 12
    readonly property color recDot: mono ? monoInk : "#EF4444"
    readonly property color codeInk: mono ? monoInk : "#22C55E"
    readonly property color codeChipInk: mono ? monoBg : "#FFFFFF"
    readonly property color gridLine: Qt.rgba(1, 1, 1, 0.45)
    readonly property color offBg: mono ? monoBg : unix ? "#2A2D38" : gray ? "#333333" : "#1E2433"
    readonly property color offInk: mono ? monoInk : "#FFFFFF"
    readonly property color offSlash: mono ? monoInk : "#F87171"

    // The mode switch and the tools
    readonly property color segBg: mono ? monoBg : c.segBg
    readonly property color segBorder: mono ? monoInk : c.segBorder
    readonly property color segOn: mono ? monoInk : c.segSelBg
    readonly property color segOnInk: mono ? monoBg : c.segSelText
    readonly property color segInk: mono ? monoInk : c.segText
    readonly property real segR: square ? 0 : 15
    readonly property color toolBg: mono ? monoBg : dark ? Qt.rgba(1, 1, 1, 0.06) : classic ? c.card : Qt.rgba(1, 1, 1, 0.75)
    readonly property color toolBorder: mono ? monoInk : dark ? Qt.rgba(1, 1, 1, 0.12) : classic ? "#5E6373" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.12)
    readonly property color toolOnBg: mono ? monoInk : Qt.rgba(Qt.color(accent).r, Qt.color(accent).g, Qt.color(accent).b, dark ? 0.24 : 0.14)
    readonly property color toolOnInk: mono ? monoBg : accent
    readonly property real toolR: square ? 0 : 19

    // The shutter
    readonly property color shutterRing: mono ? monoInk : dark ? Qt.rgba(1, 1, 1, 0.85) : classic ? "#2A2D38" : "#FFFFFF"
    readonly property color shutterFill: mono ? monoInk : unix ? "#5D6F99" : gray ? "#4A4AC4" : c.accent
    readonly property color shutterRec: mono ? monoInk : dark ? "#F87171" : unix ? "#9B2335" : gray ? "#CC0000" : "#DC2626"
    readonly property color shutterShadow: mono || classic ? "transparent" : dark ? Qt.rgba(0, 0, 0, 0.5) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.22)

    // The walls note and the kinds of things
    readonly property color wallBg: mono ? monoBg : dark ? Qt.rgba(34 / 255, 197 / 255, 94 / 255, 0.12) : classic ? c.card : Qt.rgba(22 / 255, 163 / 255, 74 / 255, 0.09)
    readonly property color wallBorder: mono ? monoInk : dark ? Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0.25) : classic ? "#5E6373" : Qt.rgba(22 / 255, 163 / 255, 74 / 255, 0.22)
    readonly property color wallInk: mono ? monoInk : dark ? "#4ADE80" : "#15803D"
    readonly property color good: mono ? monoInk : c.ok
    readonly property color warn: mono ? monoInk : c.warn
    readonly property color bad: mono ? monoInk : c.bad
    readonly property color on: mono ? monoInk : dark ? "#4ADE80" : "#16A34A"
    readonly property color onSoft: mono ? monoBg : Qt.rgba(22 / 255, 163 / 255, 74 / 255, dark ? 0.2 : 0.12)
    readonly property color teal: mono ? monoInk : "#0EA5E9"
    readonly property color hover: c.hover
}
