import QtQuick
import Zirah.Ui

// A line icon on a small washed square (the tiles' icons)
Rectangle {
    id: box
    property string path: ""
    property color ink: Look.k.text
    property int iconSize: 18
    implicitWidth: 34; implicitHeight: 34
    radius: Look.k.rowR
    border.width: Look.mono ? 1 : 0
    border.color: Look.ink
    PathIcon {
        anchors.centerIn: parent
        size: box.iconSize
        lineWidth: 2
        path: box.path
        color: box.ink
    }
}
