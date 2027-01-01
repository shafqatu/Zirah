pragma Singleton
import QtQuick
import Zirah.Ui

// The look a widget is drawn in (src/widgets/CONTRACT.md): Zirah.Ui's Theme
// tokens, turned into a widget's frame as the canvas board WidgetsPlugins
// draws it. Frosted, Glass and Gel: a rounded, see-through card with a soft
// shadow; Unix Classic, Gray Classic and Mono: square, solid, a hard shadow.
// Whoever shows widgets sets Theme (the walled program from the host's
// "look" line); Look only reads it.
QtObject {
    id: look
    readonly property var t: Theme.t
    readonly property string name: Theme.name
    readonly property string style: t.style
    readonly property bool mono: style === "mono"
    readonly property bool unix: style === "unix"
    readonly property bool gray: style === "gray"
    readonly property bool classic: unix || gray
    readonly property bool square: mono || classic
    readonly property bool glass: style === "glass" && dark   // the dark glass: Glass Midnight (Glass was charcoal by day until 0.9.13)
    readonly property bool gel: style === "gel"
    readonly property bool night: Theme.night
    readonly property bool dark: t.dark === true
    readonly property bool rtl: {
        const l = WidgetFeed.look
        if (l && l.rtl !== undefined) return l.rtl === true
        return Qt.application.layoutDirection === Qt.RightToLeft
    }
    readonly property string font: t.font
    readonly property string monoFont: t.monoFont

    // Words and marks
    readonly property color ink: glass ? "#F4F4F5" : (square && !night) ? "#000000" : t.text
    readonly property color muted: glass ? Qt.rgba(244 / 255, 244 / 255, 245 / 255, 0.72)
                                  : mono ? ink : (classic && !night) ? "#3A3A3A" : t.muted
    readonly property color accent: mono ? ink : glass ? "#93C5FD"
                                   : (classic && !night) ? (unix ? "#46508A" : "#000080") : t.accentInk
    // A thin line between parts of a widget
    readonly property color line: mono ? ink : glass ? Qt.rgba(1, 1, 1, 0.13) : t.divider
    // The empty part of a ring or a bar
    readonly property color track: mono ? card : (dark || glass) ? Qt.rgba(1, 1, 1, 0.15) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1)
    readonly property color hover: t.hover

    // The card
    readonly property color card: mono ? (night ? t.popSolid : "#FFFFFF")
                                 : unix ? (night ? t.popSolid : "#D3D6DE")
                                 : gray ? (night ? t.popSolid : "#EEEEEE")
                                 : (gel && !night) ? Qt.rgba(244 / 255, 246 / 255, 249 / 255, 0.9) : t.popBg
    // Gel's card is a little gradient (top, bottom); [] elsewhere
    readonly property var cardStops: gel && !night ? [Qt.rgba(1, 1, 1, 0.92), Qt.rgba(233 / 255, 237 / 255, 243 / 255, 0.88)] : []
    readonly property int radius: square ? 0 : 16
    readonly property color border: mono ? ink : (classic && !night) ? (unix ? "#2A2D38" : "#000000") : t.popBorder
    readonly property int borderWidth: unix ? 2 : 1
    // The classic looks' inset light line along the top and the left
    readonly property bool bevel: classic
    readonly property color bevelLight: night ? Qt.rgba(1, 1, 1, 0.14) : unix ? "#E6E8EE" : "#FFFFFF"
    // Shadows: square looks a hard one, offset; the others a soft one
    readonly property bool hardShadow: square
    readonly property int shadowOffset: gray ? 2 : 3
    readonly property color shadowColor: mono ? ink : Qt.rgba(0, 0, 0, gray ? 0.3 : 0.35)
    readonly property real softShadow: dark ? 0.4 : 0.14

    // Menus inside a widget's card (WidgetWindow's right-click menu)
    readonly property color menuBg: t.popSolid
    readonly property color menuInk: t.text
    // (in the light looks the menu is as white as the card under it: a border that shows, and a shadow)
    readonly property color menuBorder: square ? (mono ? t.text : "#000000") : dark ? t.popBorder : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.16)
    readonly property color menuShadow: Qt.rgba(0, 0, 0, dark ? 0.45 : 0.14)

    function pick(normal, monoValue) { return mono ? monoValue : normal }
}
