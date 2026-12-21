import QtQuick
import Zirah.Ui
import Zirah.Whiteboard
import "WbIcons.js" as Icons

// The Mermaid button's menu (canvas board WhiteboardMermaid › Insert and
// paste): a new diagram, one from a template, Mermaid text from the
// clipboard, or a .mmd file. Arrows and Return pick; M again starts a new one.
Item {
    id: menu
    property real menuX: 0
    property real menuY: 0
    property int current: 0
    signal chosen(string id)
    signal closed()
    visible: false
    z: 40

    function open(x, y) { menuX = x; menuY = y; current = 0; visible = true; forceActiveFocus() }
    function close() { if (visible) { visible = false; closed() } }
    function pick(id) { visible = false; chosen(id) }

    readonly property var entries: [
        { id: "new", label: qsTr("New diagram"), sub: qsTr("Opens the editor beside the board"), key: "M", icon: Icons.icons.plus },
        { id: "template", label: qsTr("From a template…"), sub: qsTr("Flowchart, sequence, mind map and more"), key: "", icon: Icons.icons.templates },
        { id: "paste", label: qsTr("Paste Mermaid text"), sub: qsTr("Ctrl+V on the board does it too"), key: "Ctrl+Shift+V", icon: Icons.icons.paste },
        { id: "file", label: qsTr("Open a .mmd file…"), sub: qsTr("Or Markdown: one diagram per mermaid block"), key: "", icon: Icons.icons.openFile }
    ]

    Keys.onEscapePressed: close()
    Keys.onUpPressed: current = (current + entries.length - 1) % entries.length
    Keys.onDownPressed: current = (current + 1) % entries.length
    Keys.onReturnPressed: pick(entries[current].id)
    Keys.onEnterPressed: pick(entries[current].id)
    Keys.onPressed: (e) => { if (e.key === Qt.Key_M && e.modifiers === Qt.NoModifier) { pick("new"); e.accepted = true } }

    // A click elsewhere closes it
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: menu.close() }

    Popover {
        x: Math.max(8, Math.min(menu.menuX, menu.width - width - 8))
        y: menu.menuY
        width: 340
        padding: 6
        spacing: 2
        Repeater {
            model: menu.entries
            delegate: Rectangle {
                id: row
                required property var modelData
                required property int index
                readonly property bool on: menu.current === index
                width: parent.width; height: 46
                radius: Tokens.btnRadius
                color: on ? Tokens.toolOnBg : "transparent"
                PathIcon {
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    size: 18; lineWidth: 1.9
                    path: row.modelData.icon
                    color: row.on ? Tokens.toolOnFg : Tokens.text
                }
                Column {
                    x: 38; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 48 - keyText.implicitWidth
                    spacing: 1
                    Text {
                        text: row.modelData.label
                        color: row.on ? Tokens.toolOnFg : Tokens.text
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: Tokens.keys(row.modelData.sub)
                        color: row.on ? Tokens.toolOnFg : Tokens.text; opacity: 0.8
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Text {
                    id: keyText
                    anchors.right: parent.right; anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    text: Tokens.keys(row.modelData.key)
                    color: row.on ? Tokens.toolOnFg : Tokens.text; opacity: 0.8
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
                MouseArea {
                    anchors.fill: parent
                    hoverEnabled: true
                    onEntered: menu.current = row.index
                    onClicked: menu.pick(row.modelData.id)
                }
                Accessible.role: Accessible.MenuItem
                Accessible.name: modelData.label
            }
        }
    }
}
