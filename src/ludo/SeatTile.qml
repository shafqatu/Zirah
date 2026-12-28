import QtQuick
import Zirah.Ui

// A seat to pick when joining: its colour, and whether it's free
Item {
    id: tile
    property var lu
    property int colour: 0
    property string label: ""
    property string sub: ""
    property bool picked: false
    property bool free: true
    signal chosen()
    implicitWidth: 64
    implicitHeight: box.height + 34
    Accessible.role: Accessible.RadioButton
    Accessible.name: label + ", " + sub
    Accessible.checked: picked
    Rectangle {
        id: box
        width: 58; height: 58
        anchors.horizontalCenter: parent.horizontalCenter
        radius: Theme.c.radius
        color: tile.picked ? Theme.c.selBg : Theme.c.card
        border.color: tile.picked ? Theme.c.accent : Theme.c.cardBorder
        border.width: tile.picked ? 2 : 1
        opacity: tile.free ? 1 : 0.45
        Token { anchors.centerIn: parent; colour: tile.colour; lu: tile.lu; r: 13 }
        MouseArea {
            anchors.fill: parent
            enabled: tile.free
            cursorShape: tile.free ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: tile.chosen()
        }
    }
    Column {
        anchors.top: box.bottom
        anchors.topMargin: 3
        anchors.horizontalCenter: parent.horizontalCenter
        Words { anchors.horizontalCenter: parent.horizontalCenter; text: tile.label; size: 12; weight: Font.DemiBold; wrapMode: Text.NoWrap }
        Words { anchors.horizontalCenter: parent.horizontalCenter; text: tile.sub; size: 11; muted: true; wrapMode: Text.NoWrap }
    }
}
