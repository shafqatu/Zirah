import QtQuick
import Zirah.Ui

// An image's or a box's tile: its colour and first letter. A box has a
// lighter strip along the top, like a terminal window's bar.
Rectangle {
    id: tile
    property string letter: "?"
    property color hue: "#64748B"
    property bool box: false
    property int size: 30
    width: size; height: size
    radius: Look.square ? 0 : Math.round(size * 0.27)
    color: Look.tileBg(hue, box)
    border.width: Look.mono ? 1.5 : (Look.classic || Look.gel ? 1 : 0)
    border.color: Look.tileBorder(hue)
    clip: true
    gradient: Look.mono || Look.classic ? null : grad
    Gradient {
        id: grad
        GradientStop { position: 0; color: Look.mix(tile.hue, "#FFFFFF", Look.dark ? 0.1 : 0.2) }
        GradientStop { position: 1; color: Look.mix(tile.hue, "#0F172A", Look.dark ? 0.3 : 0.15) }
    }
    Rectangle {
        visible: tile.box
        x: tile.border.width; y: tile.border.width
        width: parent.width - 2 * tile.border.width; height: Math.round(tile.size * 0.2)
        color: Look.mono ? Look.paper : Qt.rgba(1, 1, 1, 0.42)
    }
    Text {
        anchors.centerIn: parent
        anchors.verticalCenterOffset: tile.box ? Math.round(tile.size * 0.07) : 0
        text: tile.letter
        color: Look.tileInk(tile.box)
        font.family: Theme.t.font; font.pixelSize: Math.round(tile.size * 0.46); font.weight: Font.Bold
    }
}
