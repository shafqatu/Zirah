import QtQuick
import Zirah.Ui
import Zirah.Recorder

// A small choice in a side panel ("Medium", "Opus · smallest", "1.25×"):
// lit when chosen. `dark` puts it on the stage instead.
Rectangle {
    id: chip
    property string text: ""
    property bool on: false
    property bool onStage: false
    signal clicked()
    implicitWidth: label.implicitWidth + 18
    implicitHeight: onStage ? 24 : 26
    radius: Tokens.square ? 0 : height / 2
    color: on ? (onStage ? Tokens.onBg : Tokens.sideAccentSoft) : (mouse.containsMouse ? (onStage ? Tokens.hover : Theme.t.sideHover) : (onStage ? "transparent" : Tokens.sideCard))
    border.width: on ? (Tokens.mono ? 2 : 1) : 1
    border.color: on ? (onStage ? Tokens.stageInk : Tokens.sideAccent) : (onStage ? Tokens.stageLine : Tokens.sideCardBorder)
    Accessible.role: Accessible.RadioButton
    Accessible.name: text
    Accessible.checked: on
    Text {
        id: label
        anchors.centerIn: parent
        text: chip.text
        color: chip.onStage ? Tokens.stageInk : (chip.on ? Tokens.sideAccent : Tokens.sideText)
        font.family: Theme.t.font; font.pixelSize: Theme.fs(chip.onStage ? 11.5 : 12); font.weight: chip.on ? Font.Bold : Font.Medium
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: chip.clicked() }
}
