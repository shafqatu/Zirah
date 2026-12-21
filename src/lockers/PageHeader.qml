import QtQuick
import Zirah.Ui

// A page's title, the line under it, and its buttons on the right. Back is
// at the left of every page that was come to from another (Main.qml's trail).
Item {
    id: head
    property string title: ""
    property string sub: ""
    property bool showTile: false
    property string letter: ""
    property color hue: "#64748B"
    property bool box: false
    property bool backButton: win.canGoBack
    default property alias buttons: buttonRow.data
    implicitHeight: 44
    height: 44

    Row {
        anchors.left: parent.left
        anchors.right: buttonRow.left; anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 12
        IconButton {
            visible: head.backButton
            anchors.verticalCenter: parent.verticalCenter
            icon: "back"; label: qsTr("Back")
            command: "back"; commands: win.commandList
            onClicked: win.run(command)
        }
        Tile {
            visible: head.showTile
            anchors.verticalCenter: parent.verticalCenter
            size: 38; letter: head.letter; hue: head.hue; box: head.box
        }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - (head.showTile ? 50 : 0) - (head.backButton ? 40 : 0)
            spacing: 2
            Text {
                width: parent.width; elide: Text.ElideRight
                text: head.title
                color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width; elide: Text.ElideRight
                visible: head.sub !== ""
                text: head.sub
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }
    Row {
        id: buttonRow
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
    }
}
