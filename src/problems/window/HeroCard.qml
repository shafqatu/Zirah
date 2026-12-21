import QtQuick
import Zirah.Ui

// A card washed in a colour, with the classic looks' bevel and Mono's hard shadow.
Item {
    id: hero
    property color hue: Look.coat
    default property alias content: inner.data
    readonly property var h: Look.hero(hue)
    readonly property real radius: Look.heroR
    Rectangle { visible: Look.mono; x: 2; y: 2; width: parent.width; height: parent.height; color: Look.ink }
    Rectangle {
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
    Rectangle { visible: Look.classic; x: 1; y: 1; width: parent.width - 2; height: 1; color: Theme.t.bevelLight }
    Rectangle { visible: Look.classic; x: 1; y: 1; width: 1; height: parent.height - 2; color: Theme.t.bevelLight }
    Item { id: inner; anchors.fill: parent; anchors.margins: 1; clip: true }
}
