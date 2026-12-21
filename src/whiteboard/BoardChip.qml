import QtQuick
import Zirah.Ui

// A dark pill over the board: "Rectangle · Keep as drawn",
// "Joins Build images · moves with it", "New frame · 320 × 200".
Rectangle {
    id: chip
    property string text: ""
    property string sub: ""
    property string action: ""          // an optional link at the end ("Show in Files")
    signal actionClicked()
    implicitWidth: row.implicitWidth + 20
    implicitHeight: 26
    radius: Tokens.pillRadius
    color: Tokens.chip
    Accessible.role: Accessible.StaticText
    Accessible.name: sub ? text + ", " + sub : text
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 6
        Text {
            text: chip.text
            color: Tokens.chipText
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        }
        Text {
            visible: chip.sub !== ""
            text: Tokens.keys(chip.sub)
            color: Tokens.chipText; opacity: 0.8
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
        Text {
            visible: chip.action !== ""
            text: chip.action
            color: Tokens.chipText
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.underline: true
            MouseArea { anchors.fill: parent; anchors.margins: -6; onClicked: chip.actionClicked() }
        }
    }
}
