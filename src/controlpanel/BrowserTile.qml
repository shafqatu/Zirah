import QtQuick
import Zirah.Ui
import "Paint.js" as Paint

// A browser's made-up letter tile (Firefox F, Chrome C…), never its real
// logo: the letter on a gradient of its colour; Mono black on white with an
// outline; square in the square themes.
Rectangle {
    id: tile
    property string letter: ""
    property color hue: "#475569"
    property int size: 32
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    width: size; height: size
    radius: c.square ? 0 : Math.round(size * 0.26)
    color: c.mono ? c.bg : hue
    border.width: c.mono ? (size >= 28 ? 2 : 1.5) : 0
    border.color: c.text
    gradient: c.mono ? null : grad
    Gradient {
        id: grad
        GradientStop { position: 0; color: Paint.mix(tile.hue, "#FFFFFF", 0.25) }
        GradientStop { position: 1; color: Paint.mix(tile.hue, "#000000", 0.15) }
    }
    Accessible.ignored: true
    Text {
        anchors.centerIn: parent
        text: tile.letter
        color: tile.c.mono ? tile.c.text : "#FFFFFF"
        font.family: tile.t.font; font.pixelSize: Math.round(tile.size * 0.5); font.weight: Font.Bold
    }
}
