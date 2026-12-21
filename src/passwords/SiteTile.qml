import QtQuick
import Zirah.Ui

// A website's tile: its first letter on a colour from its name. Passwords
// never fetches icons from websites, so nothing is asked of them.
Rectangle {
    id: tile
    property string letter: ""
    property color tint: "#2563EB"
    property int size: 32
    property real cornerRadius: Theme.c.itemRadius
    readonly property bool mono: Theme.c.mono
    width: size; height: size
    radius: cornerRadius
    color: mono ? Theme.t.cBg : tint
    border.width: mono ? 1 : 0
    border.color: Theme.t.cText
    Text {
        anchors.centerIn: parent
        text: tile.letter
        color: tile.mono ? Theme.t.cText : "#FFFFFF"
        font.family: Theme.t.font
        font.pixelSize: Math.round(tile.size * 0.47)
        font.weight: Font.Bold
    }
    Accessible.ignored: true
}
