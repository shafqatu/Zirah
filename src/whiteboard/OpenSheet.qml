import QtQuick
import Zirah.Ui
import Zirah.Whiteboard

// Open a board: every board in Documents › Boards (and recent ones kept
// elsewhere), newest first, with a search.
Sheet {
    id: sheet
    title: qsTr("Open a board")
    cardWidth: 560
    cardTop: 40
    property var boards: []
    property string search: ""
    onVisibleChanged: if (visible) { boards = WhiteboardApp.allBoards(); search = ""; field.text = ""; field.input.forceActiveFocus() }

    Field {
        id: field
        width: parent.width
        placeholder: qsTr("Search boards")
        name: qsTr("Search boards")
        onEdited: sheet.search = text.toLowerCase()
        onAccepted: { const first = list.itemAtIndex(0); if (first) first.open() }
        Keys.onEscapePressed: sheet.close()
    }
    ListView {
        id: list
        width: parent.width
        height: Math.min(380, Math.max(60, count * 46))
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: sheet.boards.filter((b) => sheet.search === "" || b.name.toLowerCase().indexOf(sheet.search) >= 0)
        delegate: Item {
            id: row
            required property var modelData
            width: list.width; height: 46
            function open() { WhiteboardApp.openBoard(modelData.path); sheet.close() }
            Rectangle {
                anchors.fill: parent
                radius: Tokens.square ? 0 : 7
                color: row.modelData.current ? Theme.c.selBg : (rowMouse.containsMouse ? Tokens.hover : "transparent")
            }
            Column {
                x: 10; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 140
                spacing: 2
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: row.modelData.name
                    color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                }
                Text {
                    text: row.modelData.current ? qsTr("Open now") : row.modelData.when
                    color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: row.open()
            }
            Text {
                anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                text: Tokens.showInFiles
                visible: rowMouse.containsMouse || showMouse.containsMouse
                color: Tokens.hi; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                MouseArea { id: showMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; onClicked: WhiteboardApp.showInFiles(row.modelData.path) }
            }
            Accessible.role: Accessible.Button
            Accessible.name: modelData.name
        }
        Text {
            visible: list.count === 0
            anchors.centerIn: parent
            text: sheet.boards.length === 0 ? qsTr("No boards yet.") : qsTr("No board by that name.")
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Item {
        width: parent.width; height: 32
        PushButton {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Show the Boards folder")
            onClicked: WhiteboardApp.showInFiles(WhiteboardApp.boardsFolder)
        }
        PushButton {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Cancel")
            onClicked: sheet.close()
        }
    }
}
