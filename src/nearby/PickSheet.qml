import QtQuick
import Zirah.Ui
import Zirah.Nearby
import "Glyphs.js" as G

// Choosing files and folders to send, drawn by Nearby Share in the theme:
// places on the left, the folder's contents with a tick for each, Add.
Sheet {
    id: sheet
    title: win.pickFor !== "" ? qsTr("Files to send") : qsTr("Add files")
    sheetWidth: 760
    property string folder: ""
    property var entries: []
    property var chosen: ({})
    readonly property int count: Object.keys(chosen).length
    signal picked(var paths)
    onVisibleChanged: if (visible) { chosen = ({}); go(folder !== "" ? folder : Nearby.places()[0].path) }
    function go(path) { folder = path; entries = Nearby.listFolder(path) }
    function up() { const i = folder.lastIndexOf("/"); if (i > 0) go(folder.slice(0, i)) }
    function toggle(path) {
        const copy = Object.assign({}, chosen)
        if (copy[path]) delete copy[path]; else copy[path] = true
        chosen = copy
    }

    Row {
        width: parent.width; height: 360
        spacing: 12
        // Places
        Column {
            width: 150
            spacing: 2
            Repeater {
                model: Nearby.places()
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool on: sheet.folder === modelData.path
                    width: 150; height: 30; radius: Theme.c.itemRadius
                    color: on ? Theme.c.selBg : (placeMouse.containsMouse ? Theme.c.hover : "transparent")
                    PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; size: 15; path: modelData.icon === "home" ? G.home : G.folder; color: parent.on ? Theme.c.selText : Theme.c.text }
                    Text { x: 30; anchors.verticalCenter: parent.verticalCenter; text: modelData.name; color: parent.on ? Theme.c.selText : Theme.c.text
                           font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                    MouseArea { id: placeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: sheet.go(modelData.path) }
                }
            }
        }
        // The folder
        Rectangle {
            width: parent.width - 162; height: parent.height
            radius: Theme.c.itemRadius
            color: Theme.c.fieldBg; border.width: 1; border.color: Theme.c.fieldBorder
            clip: true
            Row {
                x: 8; y: 6; height: 28; spacing: 8
                FButton { text: qsTr("Up"); padding: 10; onClicked: sheet.up() }
                Text { anchors.verticalCenter: parent.verticalCenter; text: Nearby.homeRelative(sheet.folder) || qsTr("Home")
                       color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
            }
            ListView {
                id: list
                x: 4; y: 40; width: parent.width - 8; height: parent.height - 44
                clip: true
                model: sheet.entries
                boundsBehavior: Flickable.StopAtBounds
                delegate: Rectangle {
                    required property var modelData
                    readonly property bool on: !!sheet.chosen[modelData.path]
                    width: list.width; height: 32; radius: Theme.c.itemRadius
                    color: on ? win.soft("accent") : (rowMouse.containsMouse ? Theme.c.hover : "transparent")
                    Rectangle {
                        x: 8; anchors.verticalCenter: parent.verticalCenter
                        width: 16; height: 16; radius: Theme.c.square ? 0 : 4
                        color: parent.on ? win.fill("accent") : "transparent"
                        border.width: parent.on && !win.mono ? 0 : 1.5; border.color: Qt.alpha(Theme.c.text, 0.45)
                        PathIcon { anchors.centerIn: parent; visible: parent.parent.on; size: 12; lineWidth: 3; path: G.check; color: win.mono ? Theme.c.bg : "#FFFFFF" }
                    }
                    PathIcon { x: 34; anchors.verticalCenter: parent.verticalCenter; size: 16; path: G.fileGlyph(modelData.mime, modelData.dir); color: Theme.c.text }
                    Text { x: 58; anchors.verticalCenter: parent.verticalCenter; width: parent.width - x - 90; elide: Text.ElideMiddle
                           text: modelData.name; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
                    Text { anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                           text: modelData.dir ? "" : Nearby.sizeWords(modelData.size); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent; hoverEnabled: true
                        onClicked: (m) => { if (modelData.dir && m.x > 30) sheet.go(modelData.path); else sheet.toggle(modelData.path) }
                        onDoubleClicked: if (!modelData.dir) { sheet.chosen = ({}); sheet.toggle(modelData.path); sheet.picked(Object.keys(sheet.chosen)) }
                    }
                }
            }
            Text {
                visible: sheet.entries.length === 0
                anchors.centerIn: parent; text: qsTr("This folder is empty")
                color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }
    Item {
        width: parent.width; height: 34
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: sheet.count === 0 ? qsTr("Tick files or folders (a click on a folder's name opens it).") : qsTr("%n chosen", "", sheet.count)
            color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            FButton {
                id: cancelButton
                text: qsTr("Cancel"); onClicked: sheet.dismissed()
                HoverHandler { id: cancelButtonHover }
                HoverTip { target: cancelButton; hovered: cancelButtonHover.hovered; text: qsTr("Cancel") + " (Esc)" }
            }
            FButton { text: win.pickFor !== "" ? qsTr("Send") : qsTr("Add"); primary: true; enabled: sheet.count > 0; onClicked: sheet.picked(Object.keys(sheet.chosen)) }
        }
    }
}
