import QtQuick
import Zirah.Ui

// A browser's made-up letter tile (no real logos): its letter on a rounded
// square of its colour, lighter above; Mono: black on white, ringed
Rectangle {
    id: tile
    property string letter: ""
    property color hue: "#475569"
    property int size: 40
    width: size; height: size
    radius: Look.square ? 0 : Math.round(size * 0.26)
    border.width: Look.mono ? 2 : 0
    border.color: Look.ink
    gradient: Gradient {
        GradientStop { position: 0; color: Look.mono ? Look.paper : Qt.tint(tile.hue, Qt.rgba(1, 1, 1, 0.25)) }
        GradientStop { position: 1; color: Look.mono ? Look.paper : Qt.tint(tile.hue, Qt.rgba(0, 0, 0, 0.15)) }
    }
    // the light along the top edge
    Rectangle {
        visible: !Look.mono
        x: tile.radius / 2; y: 1
        width: parent.width - tile.radius; height: 1
        color: Qt.rgba(1, 1, 1, 0.35)
    }
    Text {
        anchors.centerIn: parent
        text: tile.letter
        color: Look.mono ? Look.ink : "#FFFFFF"
        font.family: Theme.t.brandFont || Theme.t.font
        font.pixelSize: Math.round(tile.size * 0.46)
        font.weight: Font.Bold
    }
}
