import QtQuick
import Zirah.Ui

// A card washed in a colour, with the classic looks' bevel and Mono's hard shadow.
Item {
    id: hero
    property color hue: WeekLook.coat
    default property alias content: inner.data
    readonly property var h: WeekLook.hero(hue)
    readonly property real radius: WeekLook.heroR
    Rectangle { visible: WeekLook.mono; x: 2; y: 2; width: parent.width; height: parent.height; color: WeekLook.ink }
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
    Rectangle { visible: WeekLook.classic; x: 1; y: 1; width: parent.width - 2; height: 1; color: Theme.t.bevelLight }
    Rectangle { visible: WeekLook.classic; x: 1; y: 1; width: 1; height: parent.height - 2; color: Theme.t.bevelLight }
    Item { id: inner; anchors.fill: parent; anchors.margins: 1; clip: true }
}
