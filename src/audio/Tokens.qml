pragma Singleton
import QtQuick
import Zirah.Ui

// Zirah Audio's own colours on top of the theme, as Zirah Video has them:
// the Now playing stage is black in every theme, and what floats (the playing
// bar, the cards) is dark glass in Frosted, Glass and Gel, the theme's own
// solid bar in the two classic themes, and black on white in Mono. The
// library's panels take the theme's content colours.
QtObject {
    readonly property var t: Theme.t
    readonly property string style: t.style
    readonly property bool mono: style === "mono"
    readonly property bool unix: style === "unix"
    readonly property bool gray: style === "gray"
    readonly property bool classic: unix || gray
    readonly property bool square: t.appRadius === 0

    readonly property var c: Theme.c

    // The stage under the cover (Now playing)
    readonly property color stage: "#000000"
    readonly property real stageRadius: square ? 0 : t.panelRadius

    // The control bar and other things over the video
    readonly property color barBg: mono ? "#FFFFFF" : unix ? "#B4B8C5" : gray ? "#DDDDDD" : Qt.rgba(0.07, 0.07, 0.09, 0.66)
    readonly property color barInk: mono || classic ? "#000000" : "#FFFFFF"
    readonly property color barMuted: mono ? "#000000" : unix ? "#2F3440" : gray ? "#3A3A3A" : Qt.rgba(1, 1, 1, 0.72)
    readonly property color barBorder: mono ? "#000000" : unix ? "#2A2D38" : gray ? "#000000" : Qt.rgba(1, 1, 1, 0.16)
    readonly property real barRadius: square ? 0 : 14
    readonly property color hover: mono ? "#D4D4D4" : classic ? Qt.rgba(0, 0, 0, 0.1) : Qt.rgba(1, 1, 1, 0.12)
    // A lit button: Mono outlines it heavily instead of filling it
    readonly property color onBg: mono ? "#FFFFFF" : unix ? "#9EA3B2" : gray ? "#BBBBBB" : Qt.rgba(1, 1, 1, 0.2)
    readonly property color onInk: mono ? "#000000" : classic ? "#000000" : "#FFFFFF"
    readonly property real onBorder: mono ? 2 : 0
    // The accent on the dark bar: lighter than the theme's, to read on black
    readonly property color accent: mono ? "#000000" : unix ? "#5D6F99" : gray ? "#4A4AC4" : style === "glass" ? "#60A5FA" : "#6EA8FF"
    readonly property color playBg: mono ? "#000000" : classic ? accent : "#FFFFFF"
    readonly property color playInk: mono || classic ? "#FFFFFF" : "#0B0F19"
    readonly property color track: mono ? "#FFFFFF" : classic ? "#8A8F9E" : Qt.rgba(1, 1, 1, 0.24)
    readonly property color trackBorder: mono ? "#000000" : "transparent"
    readonly property color buffered: mono ? "#BBBBBB" : classic ? "#6E7385" : Qt.rgba(1, 1, 1, 0.42)
    readonly property color loop: mono ? "#000000" : "#F59E0B"
    readonly property color loopInk: mono ? "#FFFFFF" : "#1F1300"

    // Cards over the video (resume, next, toasts)
    readonly property color cardBg: mono ? "#FFFFFF" : unix ? "#B4B8C5" : gray ? "#EEEEEE" : Qt.rgba(0.08, 0.08, 0.1, 0.82)
    readonly property color cardInk: barInk
    readonly property color cardMuted: barMuted
    readonly property color cardBorder: barBorder

    // Text over the video itself (the title at the top)
    readonly property color overInk: "#FFFFFF"
    readonly property color overMuted: Qt.rgba(1, 1, 1, 0.75)
    readonly property color badgeBg: mono ? "#FFFFFF" : Qt.rgba(0, 0, 0, 0.5)
    readonly property color badgeInk: mono ? "#000000" : "#FFFFFF"
    readonly property color badgeBorder: mono ? "#000000" : Qt.rgba(1, 1, 1, 0.3)

    // In the side panel
    readonly property color sideText: t.sideText
    readonly property color sideMuted: t.sideMuted
    readonly property color sideCard: mono ? "#FFFFFF" : t.dark ? Qt.rgba(1, 1, 1, 0.06) : unix ? "#C3C7D2" : gray ? "#EEEEEE" : Qt.rgba(1, 1, 1, 0.7)
    readonly property color sideCardBorder: mono ? "#000000" : t.dark ? Qt.rgba(1, 1, 1, 0.1) : unix ? "#5E6373" : gray ? "#888888" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.09)
    readonly property color sideAccent: mono ? "#000000" : t.dark ? "#60A5FA" : t.accent
    readonly property color sideAccentSoft: mono ? "#FFFFFF" : t.dark ? Qt.rgba(96 / 255, 165 / 255, 250 / 255, 0.16) : Qt.rgba(37 / 255, 99 / 255, 235 / 255, 0.1)
    readonly property color sideLine: mono ? "#000000" : t.dark ? Qt.rgba(1, 1, 1, 0.1) : classic ? "#8A8F9E" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1)
    readonly property real r: square ? 0 : 8
    readonly property real smallR: square ? 0 : 6
    // The library's panels
    readonly property color ink: c.text
    readonly property color muted: c.muted
    readonly property color link: mono ? c.text : c.accent
    readonly property color rowHover: c.hover
    readonly property color rowOn: mono ? "#000000" : t.dark ? Qt.rgba(96 / 255, 165 / 255, 250 / 255, 0.16) : Qt.rgba(37 / 255, 99 / 255, 235 / 255, 0.1)
    readonly property color rowOnInk: mono ? "#FFFFFF" : t.dark ? "#93C5FD" : c.accent
    readonly property color line: c.divider
    readonly property color heart: mono ? c.text : "#E11D48"
    // Quality and loudness tags (lilac), and the badge on a cover
    readonly property color tagBg: mono ? "#FFFFFF" : t.dark ? Qt.rgba(167 / 255, 139 / 255, 250 / 255, 0.18) : "#EDE7FE"
    readonly property color tagInk: mono ? "#000000" : t.dark ? "#C4B5FD" : "#6D28D9"
    readonly property color tagBorder: mono ? "#000000" : "transparent"
    readonly property color coverBadgeBg: mono ? "#000000" : Qt.rgba(0, 0, 0, 0.62)
    readonly property color coverBadgeInk: "#FFFFFF"
    readonly property real coverR: square ? 0 : 8
    // Chips (sort, speed, presets)
    readonly property color chipBg: mono ? "#FFFFFF" : t.dark ? Qt.rgba(1, 1, 1, 0.07) : unix ? "#C3C7D2" : gray ? "#E4E4E4" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05)
    readonly property color chipInk: mono ? "#000000" : c.text
    readonly property color chipOnBg: mono ? "#000000" : t.dark ? Qt.rgba(96 / 255, 165 / 255, 250 / 255, 0.2) : classic ? t.accent : Qt.rgba(37 / 255, 99 / 255, 235 / 255, 0.1)
    readonly property color chipOnInk: mono ? "#FFFFFF" : t.dark ? "#93C5FD" : classic ? "#FFFFFF" : c.accent
    readonly property color chipOnBorder: mono ? "#000000" : t.dark ? Qt.rgba(96 / 255, 165 / 255, 250 / 255, 0.5) : classic ? "#000000" : Qt.rgba(37 / 255, 99 / 255, 235 / 255, 0.45)
    readonly property color chipBorder: mono ? "#000000" : classic ? "#5E6373" : "transparent"
    readonly property real chipR: square ? 0 : 12
    // Buttons on a page: Play is the accent, the others the theme's own
    readonly property color primaryBg: mono ? "#000000" : t.pBg !== "" ? t.pBg : t.accent
    readonly property color primaryInk: mono ? "#FFFFFF" : t.pText
    readonly property color secondaryBg: c.sBg
    readonly property color secondaryInk: c.sText
    readonly property color secondaryBorder: c.sBorder

    readonly property color warn: mono ? "#000000" : t.dark ? "#FBBF24" : "#B45309"
    readonly property color warnSoft: mono ? "#FFFFFF" : t.dark ? Qt.rgba(251 / 255, 191 / 255, 36 / 255, 0.14) : Qt.rgba(245 / 255, 158 / 255, 11 / 255, 0.13)
    readonly property color bad: mono ? "#000000" : t.dark ? "#F87171" : "#DC2626"
    readonly property color badSoft: mono ? "#FFFFFF" : t.dark ? Qt.rgba(248 / 255, 113 / 255, 113 / 255, 0.12) : Qt.rgba(220 / 255, 38 / 255, 38 / 255, 0.07)
    readonly property color ok: mono ? "#000000" : t.dark ? "#4ADE80" : "#15803D"
    readonly property color okSoft: mono ? "#FFFFFF" : t.dark ? Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0.14) : Qt.rgba(22 / 255, 163 / 255, 74 / 255, 0.11)
}
