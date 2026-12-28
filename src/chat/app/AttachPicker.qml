import QtQuick
import Zirah.Ui
import Zirah.Chat

// Choosing a file to send (or a picture for you), drawn by Chat itself (from
// Mail's): places on the left, the folder's contents on the right.
Item {
    id: picker
    required property var host
    anchors.fill: parent
    visible: false
    z: 90
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    property string folder: ""
    property var entries: []
    property var chosen: []
    property var callback: null
    readonly property bool solidSel: ["unix", "gray", "mono", "gel"].indexOf(t.style) >= 0

    function open(done, heading, button) {
        callback = done
        title = heading || qsTr("Send a file")
        action = button || qsTr("Send")
        chosen = []
        if (folder === "") folder = Chat.places()[0].path
        entries = Chat.listFolder(folder)
        visible = true
        list.forceActiveFocus()
    }
    function go(path) {
        folder = path
        entries = Chat.listFolder(path)
        list.contentY = 0
    }
    function up() {
        const i = folder.lastIndexOf("/")
        if (i > 0) go(folder.slice(0, i))
        else if (folder !== "/") go("/")
    }
    // One file at a time: a chat message carries one
    property string title: qsTr("Send a file")
    property string action: qsTr("Send")
    function toggle(path) { chosen = chosen.indexOf(path) >= 0 ? [] : [path] }
    function close() { visible = false; callback = null }
    function finish() {
        const f = callback
        const files = chosen
        close()
        if (f && files.length) f(files)
    }

    Rectangle { anchors.fill: parent; color: picker.t.ovBg; MouseArea { anchors.fill: parent; onClicked: picker.close() } }

    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(640, parent.width - 40)
        height: Math.min(480, parent.height - 40)
        Accessible.role: Accessible.Dialog
        Accessible.name: picker.title
        Keys.onEscapePressed: picker.close()
        MouseArea { anchors.fill: parent }

        Text {
            id: heading
            x: 16; y: 14
            text: picker.title
            color: picker.t.text
            font.family: picker.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
        }
        Column {
            id: places
            x: 10; anchors.top: heading.bottom; anchors.topMargin: 12
            width: 150
            spacing: 1
            Repeater {
                model: picker.visible ? Chat.places() : []
                delegate: Rectangle {
                    id: place
                    required property var modelData
                    width: places.width; height: 28
                    radius: picker.t.popRadius > 0 ? 5 : 0
                    readonly property bool on: picker.folder === modelData.path
                    color: on ? (picker.solidSel ? picker.t.cSelBg : picker.t.hover) : (pm.containsMouse ? picker.t.hover : "transparent")
                    Text {
                        x: 8; anchors.verticalCenter: parent.verticalCenter
                        text: place.modelData.label
                        color: place.on && picker.solidSel ? picker.t.cSelText : picker.t.text
                        font.family: picker.t.font; font.pixelSize: Theme.fs(13)
                    }
                    MouseArea { id: pm; anchors.fill: parent; hoverEnabled: true; onClicked: picker.go(place.modelData.path) }
                }
            }
        }
        Rectangle {
            id: pane
            anchors.left: places.right; anchors.leftMargin: 10
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.top: heading.bottom; anchors.topMargin: 12
            anchors.bottom: footer.top; anchors.bottomMargin: 10
            radius: picker.c.itemRadius
            color: picker.c.fieldBg
            border.width: 1
            border.color: picker.c.fieldBorder
            clip: true
            Item {
                id: pathBar
                width: parent.width; height: 32
                PushButton { x: 4; anchors.verticalCenter: parent.verticalCenter; implicitHeight: 24; padding: 8; fontSize: 12; text: qsTr("Up"); enabled: picker.folder !== "/"; onClicked: picker.up() }
                Text {
                    x: 56; width: parent.width - 64
                    anchors.verticalCenter: parent.verticalCenter
                    text: picker.folder
                    elide: Text.ElideLeft
                    color: picker.c.fieldText
                    font.family: picker.t.font; font.pixelSize: Theme.fs(12)
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: picker.c.divider }
            }
            ListView {
                id: list
                anchors.top: pathBar.bottom; anchors.bottom: parent.bottom
                width: parent.width
                clip: true
                model: picker.entries
                boundsBehavior: Flickable.StopAtBounds
                delegate: Rectangle {
                    id: entry
                    required property var modelData
                    readonly property bool on: picker.chosen.indexOf(modelData.path) >= 0
                    width: list.width; height: 28
                    color: on ? picker.c.selBg : (em.containsMouse ? picker.c.hover : "transparent")
                    PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 14; path: entry.modelData.isDir ? Look.icons.folder : Look.icons.file; color: on ? picker.c.selText : picker.c.fieldText }
                    Text {
                        x: 32; width: parent.width - 32 - sizeText.width - 20
                        anchors.verticalCenter: parent.verticalCenter
                        text: entry.modelData.name
                        elide: Text.ElideMiddle
                        color: entry.on ? picker.c.selText : picker.c.fieldText
                        font.family: picker.t.font; font.pixelSize: Theme.fs(13)
                    }
                    Text {
                        id: sizeText
                        anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                        text: entry.modelData.size
                        color: entry.on ? picker.c.selText : picker.c.muted
                        font.family: picker.t.font; font.pixelSize: Theme.fs(11)
                    }
                    MouseArea {
                        id: em
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: entry.modelData.isDir ? picker.go(entry.modelData.path) : picker.toggle(entry.modelData.path)
                        onDoubleClicked: if (!entry.modelData.isDir) { if (!entry.on) picker.toggle(entry.modelData.path); picker.finish() }
                    }
                    Accessible.role: Accessible.ListItem
                    Accessible.name: entry.modelData.name
                }
            }
            ScrollBar { flickable: list; anchors.right: list.right; anchors.top: list.top; anchors.bottom: list.bottom }
        }
        Item {
            id: footer
            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
            anchors.margins: 12
            height: 32
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: picker.chosen.length ? picker.chosen[0].split("/").pop() : qsTr("Click a file to pick it.")
                color: picker.t.muted
                font.family: picker.t.font; font.pixelSize: Theme.fs(12)
            }
            Row {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                PushButton { text: qsTr("Cancel"); onClicked: picker.close() }
                PushButton { primary: true; text: picker.action; enabled: picker.chosen.length > 0; onClicked: picker.finish() }
            }
        }
    }
}
