pragma Singleton
import QtQuick
import Zirah.Ui

// Zirah Recorder's colours on top of the theme, as the canvas board
// "Recorder" draws them, in Zirah Video's look: the stage is black in the
// glassy themes (the classic ones' own dark, white in Mono), what floats on
// it (the control bar, cards) is dark glass, the classic themes' solid bar,
// or black on white in Mono.
QtObject {
    readonly property var t: Theme.t
    readonly property string style: t.style
    readonly property bool mono: style === "mono"
    readonly property bool unix: style === "unix"
    readonly property bool gray: style === "gray"
    readonly property bool classic: unix || gray
    readonly property bool square: t.appRadius === 0
    readonly property bool dark: t.dark === true
    // Mono is black on white, or white on black in its dark version
    readonly property color monoInk: dark ? "#FFFFFF" : "#000000"
    readonly property color monoBg: dark ? "#000000" : "#FFFFFF"

    // The stage
    readonly property color stage: mono ? monoBg : unix ? "#2A2D38" : gray ? "#333333" : "#000000"
    readonly property real stageRadius: square ? 0 : t.panelRadius
    readonly property color stageInk: mono ? monoInk : "#FFFFFF"
    readonly property color stageMuted: mono ? monoInk : gray ? Qt.rgba(1, 1, 1, 0.75) : Qt.rgba(1, 1, 1, 0.72)
    readonly property color stageDim: mono ? monoInk : classic ? Qt.rgba(1, 1, 1, 0.45) : Qt.rgba(1, 1, 1, 0.42)
    readonly property color stageLine: mono ? monoInk : unix ? Qt.rgba(1, 1, 1, 0.2) : gray ? Qt.rgba(1, 1, 1, 0.25) : Qt.rgba(1, 1, 1, 0.16)
    readonly property color stageBorder: mono || classic ? t.panelBorder : Qt.rgba(1, 1, 1, 0.14)

    // Recording
    readonly property color rec: mono ? monoInk : dark ? "#F87171" : unix ? "#9B2335" : gray ? "#CC0000" : "#EF4444"
    readonly property color pause: mono ? monoInk : "#F59E0B"
    readonly property color pauseInk: mono ? monoBg : "#1F1300"
    readonly property color readyBg: mono ? monoBg : Qt.rgba(1, 1, 1, 0.14)

    // Waveforms
    readonly property color wave: mono ? monoInk : "#FFFFFF"
    readonly property color waveOld: mono ? monoInk : Qt.rgba(1, 1, 1, 0.55)
    readonly property color waveDim: mono ? Qt.rgba(Qt.color(monoInk).r, Qt.color(monoInk).g, Qt.color(monoInk).b, 0.35) : Qt.rgba(1, 1, 1, 0.3)
    readonly property color before: mono ? monoInk : Qt.rgba(1, 1, 1, 0.35)
    readonly property color after: mono ? monoInk : "#60A5FA"
    readonly property color sel: mono ? Qt.rgba(Qt.color(monoInk).r, Qt.color(monoInk).g, Qt.color(monoInk).b, 0.18) : (dark || !classic ? Qt.rgba(96 / 255, 165 / 255, 250 / 255, 0.28) : Qt.rgba(Qt.color(t.accent).r, Qt.color(t.accent).g, Qt.color(t.accent).b, 0.28))
    readonly property color selLine: mono ? monoInk : "#60A5FA"
    readonly property color quiet: mono ? Qt.rgba(Qt.color(monoInk).r, Qt.color(monoInk).g, Qt.color(monoInk).b, 0.18) : Qt.rgba(245 / 255, 158 / 255, 11 / 255, 0.3)
    readonly property color flag: mono ? monoInk : "#F59E0B"
    readonly property color flagInk: mono ? monoBg : "#1F1300"
    readonly property color centerLine: mono ? monoInk : Qt.rgba(1, 1, 1, 0.25)

    // The level meter
    readonly property color meterGreen: mono ? monoInk : "#22C55E"
    readonly property color meterAmber: mono ? monoInk : "#F59E0B"
    readonly property color meterRed: mono ? monoInk : "#EF4444"
    readonly property color meterOff: mono ? monoBg : Qt.rgba(1, 1, 1, 0.14)

    // The control bar floating on the stage
    readonly property color barBg: mono ? monoBg : unix ? "#C3C7D2" : gray ? "#EEEEEE" : Qt.rgba(14 / 255, 14 / 255, 18 / 255, 0.64)
    readonly property color barInk: mono ? monoInk : classic ? "#000000" : "#FFFFFF"
    readonly property color barMuted: mono ? monoInk : unix ? "#2F3440" : gray ? "#333333" : Qt.rgba(1, 1, 1, 0.7)
    readonly property color barBorder: mono ? monoInk : unix ? "#2A2D38" : gray ? "#000000" : Qt.rgba(1, 1, 1, 0.16)
    readonly property real barRadius: square ? 0 : 14
    readonly property real btnRadius: square ? 0 : 8
    readonly property color btnBorder: mono ? monoInk : unix ? "#2A2D38" : gray ? "#000000" : Qt.rgba(1, 1, 1, 0.2)
    readonly property color hover: mono ? "#D4D4D4" : classic ? Qt.rgba(0, 0, 0, 0.1) : Qt.rgba(1, 1, 1, 0.12)
    readonly property color onBg: mono ? monoInk : unix ? "#9EA3B2" : gray ? "#CCCCCC" : Qt.rgba(1, 1, 1, 0.18)
    readonly property color onInk: mono ? monoBg : classic ? "#000000" : "#FFFFFF"
    readonly property real onBorder: 0
    readonly property color accent: mono ? monoInk : unix ? "#5D6F99" : gray ? "#4A4AC4" : style === "glass" ? "#60A5FA" : "#6EA8FF"
    readonly property color playBg: mono ? monoInk : unix ? "#5D6F99" : gray ? t.accent : "#FFFFFF"
    readonly property color playInk: mono ? monoBg : classic ? "#FFFFFF" : "#0F172A"

    // Cards (the computer-sound question, notes)
    readonly property color cardBg: t.popSolid
    readonly property color cardBorder: t.popBorder
    readonly property real cardRadius: square ? 0 : 14
    readonly property color toastBg: mono ? monoBg : unix ? "#B4B8C5" : gray ? "#EEEEEE" : Qt.rgba(0.08, 0.08, 0.1, 0.86)
    readonly property color toastInk: barInk

    // Badges on the stage ("Voice · Opus 24 kbit/s")
    readonly property color badgeInk: stageInk
    readonly property color badgeBorder: mono ? monoInk : Qt.rgba(1, 1, 1, 0.3)

    // In the side panels and the list
    readonly property color sideText: t.sideText
    readonly property color sideMuted: t.sideMuted
    readonly property color sideCard: mono ? monoBg : dark ? Qt.rgba(1, 1, 1, 0.06) : unix ? "#C3C7D2" : gray ? "#EEEEEE" : Qt.rgba(1, 1, 1, 0.7)
    readonly property color sideCardBorder: mono ? monoInk : dark ? Qt.rgba(1, 1, 1, 0.1) : unix ? "#5E6373" : gray ? "#888888" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.09)
    readonly property color sideAccent: mono ? monoInk : dark ? "#60A5FA" : t.accent
    readonly property color sideAccentSoft: mono ? monoBg : dark ? Qt.rgba(96 / 255, 165 / 255, 250 / 255, 0.16) : Qt.rgba(37 / 255, 99 / 255, 235 / 255, 0.1)
    readonly property color sideLine: mono ? monoInk : dark ? Qt.rgba(1, 1, 1, 0.1) : classic ? "#8A8F9E" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1)
    readonly property color rowOn: mono ? monoInk : dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(37 / 255, 99 / 255, 235 / 255, 0.1)
    readonly property color rowOnInk: mono ? monoBg : t.sideText
    readonly property color thumbInk: mono ? monoInk : dark ? Qt.rgba(1, 1, 1, 0.5) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.35)
    readonly property color track: mono ? monoBg : dark ? Qt.rgba(1, 1, 1, 0.12) : classic ? "#9EA3B2" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1)
    readonly property color levelInk: mono ? monoInk : "#22C55E"
    readonly property real r: square ? 0 : 8
    readonly property real smallR: square ? 0 : 6
    readonly property color warn: mono ? monoInk : dark ? "#FBBF24" : "#B45309"
    readonly property color warnSoft: mono ? monoBg : dark ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.14) : Qt.rgba(245 / 255, 158 / 255, 11 / 255, 0.16)
    readonly property color teal: mono ? monoInk : dark ? "#2DD4BF" : "#0F766E"
    readonly property color tealSoft: mono ? monoBg : dark ? Qt.rgba(45 / 255, 212 / 255, 191 / 255, 0.1) : Qt.rgba(13 / 255, 148 / 255, 136 / 255, 0.08)
    readonly property color tealBorder: mono ? monoInk : dark ? Qt.rgba(45 / 255, 212 / 255, 191 / 255, 0.3) : Qt.rgba(13 / 255, 148 / 255, 136 / 255, 0.25)
    readonly property color bad: mono ? monoInk : dark ? "#F87171" : "#DC2626"
    readonly property color ok: mono ? monoInk : dark ? "#4ADE80" : "#15803D"
}
