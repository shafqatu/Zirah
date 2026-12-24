import QtQuick
import Zirah.Ui

// An area's icon on its own colour: a soft tile with the line icon in the
// area's ink (speed, space, safety, disk, updates, net, heat, log…).
Rectangle {
    id: tile
    property string area: ""
    property string icon: ""               // a PathIcon path; the area's own by default
    property int size: 30
    readonly property var hue: DoctorLook.hue(area)
    width: size; height: size
    radius: DoctorLook.square ? 0 : Math.round(size * 0.27)
    color: hue.soft
    border.width: DoctorLook.mono || DoctorLook.classic ? 1 : 0
    border.color: DoctorLook.mono ? DoctorLook.ink : hue.line
    PathIcon {
        anchors.centerIn: parent
        size: Math.round(tile.size * 0.6)
        lineWidth: 2
        color: tile.hue.ink
        path: tile.icon !== "" ? tile.icon : DoctorLook.iconOf(tile.area)
    }
}
