import QtQuick
import Zirah.Ui

// A line icon in a soft box of its colour.
Rectangle {
    id: box
    property string path: ""
    property color hue: FriendLook.teal
    property int size: 40
    readonly property var h: FriendLook.hue(hue)
    width: size; height: size
    radius: FriendLook.boxR
    color: h.soft
    border.width: FriendLook.mono ? 1 : 0
    border.color: FriendLook.ink
    PathIcon { anchors.centerIn: parent; path: box.path; color: box.h.ink; size: Math.round(box.size * 0.52); lineWidth: 2.2 }
}
