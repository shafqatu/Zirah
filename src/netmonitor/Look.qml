pragma Singleton
import QtQuick
import Zirah.Ui

// Network Monitor's colours in each theme, from the design's board: the map,
// its lines and labels, the switches and the app tiles. The window's content
// follows Theme.c like the other apps (Glass's content is white, so greens,
// ambers and links there are the darker light-page ones).
QtObject {
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool glass: t.style === "glass" && t.dark === true   // the dark glass: Glass Midnight (Glass was charcoal by day until 0.9.13)
    readonly property bool mono: t.style === "mono"
    readonly property bool dark: t.dark === true
    // Mono's ink and paper: black on white, or white on black in Mono Inverted
    readonly property color monoInk: c.text
    readonly property color monoPaper: c.bg
    readonly property bool square: t.appRadius === 0

    // Corners: cards and rows 8, tiles 6, switches round; none in the square themes
    readonly property real ir: square ? 0 : 8
    readonly property real miniR: square ? 0 : 6
    readonly property bool roundSwitch: !square

    function ink(r, g, b, a) { return Qt.rgba(r / 255, g / 255, b / 255, a) }

    // Lines between rows and under the toolbar
    readonly property color line: glass || dark ? c.divider : (mono ? monoInk : ink(15, 23, 42, 0.10))
    // The map
    // Glass: a solid charcoal map, a step darker than Glass's charcoal panels
    readonly property color mapBg: glass ? "#141416" : (mono ? monoPaper : t.cardBg)
    readonly property color mapBorder: mono ? monoInk : c.cardBorder
    readonly property color dotInk: glass || (dark && !mono) ? ink(255, 255, 255, 0.24) : (mono ? monoInk : ink(15, 23, 42, 0.2))
    readonly property color labelInk: glass ? ink(255, 255, 255, 0.85) : t.cText
    // The map's colour as it shows on the window (behind labels, as a halo)
    readonly property color mapSolid: {
        const f = Qt.color(mapBg), b = Qt.color(c.bg)
        return Qt.rgba(f.r * f.a + b.r * (1 - f.a), f.g * f.a + b.g * (1 - f.a), f.b * f.a + b.b * (1 - f.a), 1)
    }
    readonly property color homeInk: mono ? monoInk : t.accent
    readonly property color pinRing: glass ? ink(3, 10, 24, 0.9) : (mono ? monoPaper : "#FFFFFF")
    readonly property color legendInk: glass ? ink(255, 255, 255, 0.78) : t.cMuted
    readonly property color legendOk: mono ? monoInk : legendInk
    // Lines and pins on the map, and states in the sidebar
    readonly property color blocked: mono ? monoInk : t.danger
    readonly property color waiting: mono ? monoInk : t.warnDot
    // Answers, links and notes on the window's content
    readonly property color ok: mono ? monoInk : c.ok
    readonly property color bad: mono ? monoInk : c.bad
    readonly property color warn: mono ? monoInk : c.warn
    // (Unix Classic's slate accent is too light for text on its grey cards)
    readonly property color link: mono ? monoInk : (t.style === "unix" && !dark ? Qt.darker(c.accent, 1.5) : c.accent)
    // Switches: Quiet mode in the accent, blocklists in green
    readonly property color quietOn: mono ? monoInk : c.accent
    readonly property color listOn: mono ? monoInk : c.ok
    readonly property color switchOff: mono ? monoPaper : (dark ? ink(255, 255, 255, 0.18) : ink(15, 23, 42, 0.2))
    // The selected app in the sidebar
    readonly property color selBg: glass ? ink(255, 255, 255, 0.18) : t.selBg
    readonly property color selFg: glass ? "#FFFFFF" : t.selText
    // The site whose "What is this?" is open
    readonly property color rowMark: mono ? t.cHover : Qt.rgba(Qt.color(c.accent).r, Qt.color(c.accent).g, Qt.color(c.accent).b, 0.09)
}
