import QtQuick
import Zirah.Ui

// A card washed in a colour (Before you start, Repair): a soft gradient, its
// edge, the classic themes' bevel and Mono's hard shadow
Item {
    id: hero
    property color hue: Look.t.accent
    default property alias content: inner.data
    readonly property var h: Look.hero(hue)
    readonly property real radius: Look.k.heroR

    Rectangle {   // Mono's hard shadow
        visible: Look.mono
        x: 2; y: 2; width: parent.width; height: parent.height
        color: Look.ink
    }
    Rectangle {
        id: face
        anchors.fill: parent
        radius: hero.radius
        border.width: 1
        border.color: hero.h.border
        gradient: Gradient {
            orientation: hero.h.vertical ? Gradient.Vertical : Gradient.Horizontal
            GradientStop { position: 0; color: hero.h.stops[0] }
            GradientStop { position: 0.55; color: hero.h.stops[1] }
            GradientStop { position: 1; color: hero.h.stops[2] }
        }
    }
    // The classic themes' bevel; Gel's light top edge
    Rectangle { visible: Look.classic; x: 1; y: 1; width: parent.width - 2; height: 1; color: Look.t.bevelLight }
    Rectangle { visible: Look.classic; x: 1; y: 1; width: 1; height: parent.height - 2; color: Look.t.bevelLight }
    Rectangle { visible: Look.unix; x: 1; y: parent.height - 2; width: parent.width - 2; height: 1; color: Look.t.bevelDark }
    Rectangle { visible: Look.unix; x: parent.width - 2; y: 1; width: 1; height: parent.height - 2; color: Look.t.bevelDark }
    Rectangle { visible: Look.gel && !Look.dk; x: hero.radius; y: 1; width: parent.width - 2 * hero.radius; height: 1; color: Qt.rgba(1, 1, 1, 0.8) }
    Item {
        id: inner
        anchors.fill: parent
    }
}
