import QtQuick
import Zirah.Ui

// The + menu's list: recent files the professor can read from Documents,
// Downloads and the Desktop, to hand over (or, for Add a model, .gguf model
// files there and in a models folder), drawn in the theme (no GTK dialog).
// Any other file can be dropped on the window.
Item {
    id: picker
    anchors.fill: parent
    visible: false
    z: 50
    property var files: []
    property string kind: ""                 // "" or "model"
    signal picked(string path)

    function open(what) {
        kind = what || ""
        files = Ask.findFiles(kind)
        visible = true
        list.forceActiveFocus()
    }
    function close() { visible = false }

    function when(secs) {
        const d = new Date(secs * 1000), today = new Date()
        if (d.toDateString() === today.toDateString()) return Qt.formatTime(d, "hh:mm")
        return Qt.formatDate(d, "d MMM")
    }

    MouseArea { objectName: "closePicker"; anchors.fill: parent; onClicked: picker.close() }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(parent.width - 28, 400)
        height: Math.min(parent.height - 80, col.implicitHeight + 24)
        MouseArea { anchors.fill: parent }   // clicks on the card stay on it
        Column {
            id: col
            x: 12; y: 12
            width: parent.width - 24
            spacing: 8
            Text {
                text: picker.kind === "model" ? qsTr("Add a model file") : qsTr("Hand it a file")
                color: Look.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: picker.kind === "model" ? qsTr(".gguf files in Downloads, Documents, the Desktop and a models folder. Another can be dropped on this window.")
                      : qsTr("Recent documents, PDFs, spreadsheets, slides, pictures, text and code from Documents, Downloads and the Desktop. Any other can be dropped on this window.")
                color: Look.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
            }
            Text {
                visible: picker.files.length === 0
                width: parent.width
                wrapMode: Text.Wrap
                topPadding: 8; bottomPadding: 8
                text: picker.kind === "model" ? qsTr("No .gguf files there.") : qsTr("No files there yet.")
                color: Look.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
            ListView {
                id: list
                width: parent.width
                height: Math.min(contentHeight, Math.max(120, card.parent.height - 200))
                clip: true
                model: picker.files
                boundsBehavior: Flickable.StopAtBounds
                keyNavigationWraps: false
                Keys.onEscapePressed: picker.close()
                Keys.onReturnPressed: if (currentIndex >= 0) picker.picked(picker.files[currentIndex].path)
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    width: list.width; height: 40
                    Rectangle {
                        anchors.fill: parent
                        radius: Look.rowR
                        color: rowMouse.containsMouse || list.currentIndex === row.index && list.activeFocus ? Look.t.hover : "transparent"
                    }
                    PathIcon {
                        x: 8; anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 1.8
                        readonly property var look: Look.kindLook({ name: row.modelData.name, kind: "" })
                        color: picker.kind === "model" || Look.mono ? Look.ink : look.ink
                        path: picker.kind === "model" ? Look.icons.chip : look.icon
                    }
                    Column {
                        x: 34; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 42
                        Text { width: parent.width; elide: Text.ElideMiddle; text: row.modelData.name; color: Look.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
                        Text { width: parent.width; elide: Text.ElideMiddle; text: Ask.bytes(row.modelData.bytes) + " · " + row.modelData.folder + " · " + picker.when(row.modelData.when)
                               color: Look.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    MouseArea {
                        id: rowMouse
                        objectName: "pickFile"
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: picker.picked(row.modelData.path)
                    }
                }
            }
        }
    }
}
