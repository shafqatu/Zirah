import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// The actions, grouped by the app that offers them, as chips: drag one onto
// the board (or click it to add it after the picked box). A dot says what
// it takes.
Item {
    id: pal
    readonly property var t: Theme.t
    property string find: ""

    Field {
        id: search
        width: parent.width
        placeholder: qsTr("Find an action")
        onEdited: pal.find = text.toLowerCase()
    }
    Text {
        id: hint
        y: search.height + 8
        text: qsTr("Drag one onto the board.")
        color: pal.t.sideMuted; font.pixelSize: Theme.fs(11.5); font.family: pal.t.font
    }
    Flickable {
        id: list
        y: hint.y + hint.height + 8
        width: parent.width; height: parent.height - y
        contentHeight: groups.height
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: groups
            width: list.width
            spacing: 10
            Repeater {
                model: Workflows.catalog
                delegate: Column {
                    id: group
                    required property var modelData
                    readonly property var shown: modelData.actions.filter((a) => pal.find === "" || a.title.toLowerCase().indexOf(pal.find) >= 0)
                    visible: shown.length > 0
                    width: groups.width
                    spacing: 5
                    Row {
                        spacing: 6
                        FxIcon { visible: group.modelData.fx !== ""; iconId: group.modelData.fx; size: 18 }
                        PathIcon { visible: group.modelData.fx === ""; path: Icons.diamond; size: 16; color: pal.t.sideText; anchors.verticalCenter: parent.verticalCenter }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: group.modelData.name; color: pal.t.sideText; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold; font.family: pal.t.font }
                    }
                    Flow {
                        width: parent.width
                        spacing: 4
                        Repeater {
                            model: group.shown
                            delegate: Rectangle {
                                id: chip
                                required property var modelData
                                readonly property string action: modelData.id
                                width: chipRow.width + 14; height: 24
                                radius: Tokens.square ? 0 : 6
                                color: Tokens.mono ? Tokens.paper : (Tokens.dark ? Qt.rgba(1, 1, 1, 0.06) : Tokens.unix ? "#D3D6DE" : "#FFFFFF")
                                border.width: 1
                                border.color: modelData.advanced ? Tokens.stripeA : (Tokens.mono ? Tokens.ink : (Tokens.dark ? Qt.rgba(1, 1, 1, 0.12) : Theme.c.divider))
                                Row {
                                    id: chipRow
                                    x: 5; anchors.verticalCenter: parent.verticalCenter
                                    spacing: 5
                                    PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Icons.grip; size: 12; color: pal.t.sideMuted; lineWidth: 2.6 }
                                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: Tokens.square ? 0 : 4; color: Tokens.kind(chip.modelData.in || "files"); border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink }
                                    Text { anchors.verticalCenter: parent.verticalCenter; text: chip.modelData.title; color: pal.t.sideText; font.pixelSize: Theme.fs(11.5); font.family: pal.t.font }
                                }
                                MouseArea {
                                    id: chipMouse
                                    anchors.fill: parent
                                    drag.target: ghost
                                    drag.threshold: 4
                                    cursorShape: Qt.OpenHandCursor
                                    readonly property bool moving: chipMouse.drag.active
                                    onMovingChanged: ghost.dragging = moving
                                    onPressed: (m) => { ghost.action = chip.action; ghost.title = chip.modelData.title; const p = chip.mapToItem(ghost.parent, 0, 0); ghost.x = p.x; ghost.y = p.y }
                                    onReleased: { if (ghost.dragging) ghost.Drag.drop(); ghost.dragging = false }
                                    onClicked: Workflows.editor.selected !== ""
                                               ? Workflows.editor.addAfter(Workflows.editor.selected, 0, chip.action, 0, 0) || Workflows.editor.addNode(chip.action, 300, 300)
                                               : Workflows.editor.addNode(chip.action, 300, 300)
                                    Accessible.role: Accessible.Button
                                    Accessible.name: qsTr("Add %1").arg(chip.modelData.title)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    ScrollBar { flickable: list; anchors.right: list.right; y: list.y; height: list.height }

    // What follows the pointer while dragging an action onto the board
    Rectangle {
        id: ghost
        parent: pal.Window.contentItem
        property string action: ""
        property string title: ""
        property bool dragging: false
        visible: dragging
        width: ghostText.implicitWidth + 24; height: 28
        radius: Tokens.square ? 0 : 6
        color: Tokens.node
        border.width: 1; border.color: Tokens.mono ? Tokens.ink : pal.t.accent
        opacity: 0.92
        z: 100
        Drag.active: dragging
        Drag.keys: ["zirah-action"]
        Drag.hotSpot.x: 12; Drag.hotSpot.y: 14
        Text { id: ghostText; anchors.centerIn: parent; text: ghost.title; color: Theme.c.text; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: pal.t.font }
    }
}
