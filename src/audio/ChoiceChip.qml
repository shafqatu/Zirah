import QtQuick
import Zirah.Ui
import Zirah.Audio

// A small rounded choice (a sort, a preset, a speed, a sleep time): lit when on.
Rectangle {
    id: chip
    property string text: ""
    property bool on: false
    property real fontSize: 12
    property real pad: 20
    signal clicked()
    implicitWidth: label.implicitWidth + pad
    implicitHeight: 24
    radius: Tokens.chipR
    color: on ? Tokens.chipOnBg : (mouse.containsMouse ? Tokens.rowHover : Tokens.chipBg)
    border.width: on || Tokens.mono || Tokens.classic ? 1 : 0
    border.color: on ? Tokens.chipOnBorder : Tokens.chipBorder
    Accessible.role: Accessible.Button
    Accessible.name: text
    Text {
        id: label
        anchors.centerIn: parent
        text: chip.text
        color: chip.on ? Tokens.chipOnInk : Tokens.chipInk
        font.family: Theme.t.font; font.pixelSize: Theme.fs(chip.fontSize); font.weight: chip.on ? Font.DemiBold : Font.Medium
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: chip.clicked() }
}
