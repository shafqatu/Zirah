import QtQuick
import Zirah.Ui

// A Linux box's letter on its colour, as in Lockers
Rectangle {
    id: tile
    property string letter: "?"
    property string hue: "#475569"
    property int size: 34
    readonly property bool mono: Theme.t.style === "mono"
    readonly property bool square: Theme.t.appRadius === 0
    width: size; height: size
    radius: square ? 0 : Math.round(size * 0.27)
    color: mono ? "#FFFFFF" : hue
    border.width: mono ? 1.5 : square ? 1 : 0
    border.color: mono ? "#000000" : Qt.darker(hue, 1.5)
    Text {
        anchors.centerIn: parent
        text: tile.letter
        color: tile.mono ? "#000000" : "#FFFFFF"
        font.family: Theme.t.font; font.pixelSize: Math.round(tile.size * 0.54); font.weight: Font.Bold
    }
}
