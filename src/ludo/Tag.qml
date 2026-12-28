import QtQuick
import Zirah.Ui

// A small pill in one of the board's tints: Now, Joined, Encrypted, 2 seats open
Rectangle {
    id: tag
    property string text: ""
    property string hue: "stone"
    property string icon: ""
    property var lu
    readonly property var fx: lu && lu.fx ? lu.fx[hue] : ({ wash: "transparent", line: "grey", ink: "black" })
    implicitWidth: row.implicitWidth + 18
    implicitHeight: 22
    width: implicitWidth
    height: implicitHeight
    radius: Theme.c.square ? 0 : Theme.c.chipRadius
    color: fx.wash
    border.color: fx.line
    border.width: 1
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 4
        PathIcon { visible: tag.icon !== ""; size: 12; path: tag.icon; color: tag.fx.ink; lineWidth: 2.4; anchors.verticalCenter: parent.verticalCenter }
        Text {
            text: tag.text
            font.family: Theme.t.font
            font.pixelSize: Theme.fs(11.5)
            font.weight: Font.Bold
            color: tag.fx.ink
            anchors.verticalCenter: parent.verticalCenter
        }
    }
}
