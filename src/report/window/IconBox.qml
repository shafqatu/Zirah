import QtQuick
import Zirah.Ui

// A line icon in a soft box of its colour.
Rectangle {
    id: box
    property string path: ""
    property color hue: WeekLook.coat
    property int size: 40
    readonly property var h: WeekLook.hue(hue)
    width: size; height: size
    radius: WeekLook.boxR
    color: h.soft
    border.width: WeekLook.mono ? 1 : 0
    border.color: WeekLook.ink
    PathIcon { anchors.centerIn: parent; path: box.path; color: box.h.ink; size: Math.round(box.size * 0.52); lineWidth: 2 }
}
