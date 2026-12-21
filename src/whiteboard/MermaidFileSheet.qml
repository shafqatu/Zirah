import QtQuick
import Zirah.Ui
import Zirah.Whiteboard

// Open a Mermaid file: .mmd and .mermaid files, and Markdown with mermaid
// blocks (one diagram each), from Documents, Downloads, the Desktop and the
// home folder, newest first, with a search.
Sheet {
    id: sheet
    property MermaidEditor editor
    property var files: []
    property string search: ""
    signal opened(int count)
    title: qsTr("Open a Mermaid file")
    subtitle: qsTr(".mmd, or Markdown with mermaid blocks")
    cardWidth: 600
    cardTop: 40
    onVisibleChanged: if (visible) { files = editor.mermaidFiles(); search = ""; field.text = ""; field.input.forceActiveFocus() }

    function openPath(path) {
        close()
        opened(editor.openFile(path, -1, -1))
    }

    Field {
        id: field
        width: parent.width
        placeholder: qsTr("Search files")
        name: qsTr("Search files")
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
        model: sheet.files.filter((f) => sheet.search === "" || (f.name + " " + f.folder).toLowerCase().indexOf(sheet.search) >= 0)
        delegate: Item {
            id: row
            required property var modelData
            width: list.width; height: 46
            function open() { sheet.openPath(modelData.path) }
            Rectangle {
                anchors.fill: parent
                radius: Tokens.square ? 0 : 7
                color: rowMouse.containsMouse ? Tokens.hover : "transparent"
            }
            Column {
                x: 10; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 130
                spacing: 2
                Text {
                    width: parent.width; elide: Text.ElideMiddle
                    text: row.modelData.name
                    color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                }
                Text {
                    width: parent.width; elide: Text.ElideMiddle
                    text: row.modelData.folder
                    color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Text {
                anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                text: row.modelData.when
                color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: row.open()
            }
            Accessible.role: Accessible.Button
            Accessible.name: modelData.name
        }
        Text {
            visible: list.count === 0
            anchors.centerIn: parent
            width: parent.width - 40
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            text: sheet.files.length === 0 ? qsTr("No Mermaid files in Documents, Downloads or on the Desktop.") : qsTr("No file by that name.")
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Item {
        width: parent.width; height: 32
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Or drop a file on the board.")
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
        PushButton {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Cancel")
            onClicked: sheet.close()
        }
    }
}
