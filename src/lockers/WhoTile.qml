import QtQuick
import Zirah.Ui
import Zirah.Lockers

// Who answers a command: a box's letter on its colour, or Zirah's own diamond.
Rectangle {
    id: tile
    property string box: ""               // "" is Zirah
    property var boxes: BoxCommands.boxes
    property int size: 18
    readonly property var info: boxes.find(b => b.name === box) || ({ letter: (box[0] || "?").toUpperCase(), hue: "#64748B" })
    property string letter: info.letter
    property color hue: box === "" ? "#475569" : info.hue
    width: size; height: size
    radius: Look.square ? 0 : Math.round(size * 0.28)
    color: Look.tileBg(hue, false)
    border.width: Look.mono || Look.classic ? 1 : 0
    border.color: Look.tileBorder(hue)
    Text {
        visible: tile.box !== ""
        anchors.centerIn: parent
        text: tile.letter
        color: Look.tileInk(false)
        font.family: Theme.t.font; font.pixelSize: Math.round(tile.size * 0.56); font.weight: Font.Bold
    }
    Rectangle {
        visible: tile.box === ""
        anchors.centerIn: parent
        width: Math.round(tile.size * 0.36); height: width
        rotation: 45
        color: Look.tileInk(false)
    }
}
