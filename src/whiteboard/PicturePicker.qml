import QtQuick
import Zirah.Ui
import Zirah.Whiteboard

// The Picture tool: pictures from Screenshots, Pictures, the Desktop,
// Downloads and Documents, newest first. A click puts one on the board.
Sheet {
    id: sheet
    property BoardCanvas canvas
    title: qsTr("Add a picture")
    subtitle: qsTr("You can also paste or drop pictures on the board")
    cardWidth: 760
    cardTop: 30
    property var folders: []
    property string folder: ""
    property var pictures: []
    onVisibleChanged: if (visible) {
        folders = WhiteboardApp.pictureFolders()
        if (!folder && folders.length) folder = folders[0].path
        pictures = WhiteboardApp.picturesIn(folder)
    }
    onFolderChanged: pictures = WhiteboardApp.picturesIn(folder)

    Flow {
        width: parent.width
        spacing: 6
        Repeater {
            model: sheet.folders
            delegate: Item {
                id: chip
                required property var modelData
                readonly property bool on: sheet.folder === modelData.path
                width: chipText.implicitWidth + 24; height: 28
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.pillRadius
                    color: chip.on ? Tokens.toolOnBg : (chipMouse.containsMouse ? Tokens.hover : "transparent")
                    border.width: 1
                    border.color: chip.on ? Tokens.hi : Tokens.line
                }
                Text {
                    id: chipText
                    anchors.centerIn: parent
                    text: chip.modelData.name
                    color: chip.on ? Tokens.toolOnFg : Tokens.text
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                }
                MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; onClicked: sheet.folder = chip.modelData.path }
                Accessible.role: Accessible.RadioButton
                Accessible.name: modelData.name
                Accessible.checked: on
            }
        }
    }
    GridView {
        id: grid
        width: parent.width
        height: 420
        clip: true
        cellWidth: Math.floor(width / 5); cellHeight: 132
        boundsBehavior: Flickable.StopAtBounds
        model: sheet.pictures
        delegate: Item {
            id: cell
            required property var modelData
            width: grid.cellWidth; height: grid.cellHeight
            Rectangle {
                anchors.fill: parent; anchors.margins: 4
                radius: Tokens.square ? 0 : 6
                color: cellMouse.containsMouse ? Tokens.hover : "transparent"
                border.width: cellMouse.containsMouse ? 2 : 0
                border.color: Tokens.hi
            }
            Image {
                x: 10; y: 10; width: parent.width - 20; height: 92
                fillMode: Image.PreserveAspectFit
                asynchronous: true
                sourceSize: Qt.size(240, 180)
                source: cell.modelData.url
            }
            Text {
                x: 8; y: 106; width: parent.width - 16
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideMiddle
                text: cell.modelData.name
                color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
            }
            MouseArea {
                id: cellMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: { if (sheet.canvas.addPictureFile(cell.modelData.path)) sheet.close() }
            }
            Accessible.role: Accessible.Button
            Accessible.name: modelData.name
        }
        Text {
            visible: grid.count === 0
            anchors.centerIn: parent
            text: qsTr("No pictures in this folder.")
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Item {
        width: parent.width; height: 32
        PushButton {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Cancel")
            onClicked: sheet.close()
        }
    }
}
