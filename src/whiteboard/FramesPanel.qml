import QtQuick
import Zirah.Ui
import Zirah.Whiteboard
import "WbIcons.js" as Icons

// The Frames list (board WhiteboardMore › Frames): the slides in the order
// they play. Drag one to move it; click to go to it; double-click its name to
// rename it.
Popover {
    id: panel
    property BoardCanvas canvas
    property Board board
    signal present()
    width: 232
    padding: 12
    spacing: 10
    fixedHeight: true

    readonly property var frames: board ? board.frames : []
    property int dragFrom: -1
    property int dragTo: -1

    Item {
        width: parent.width; height: 18
        Text {
            text: qsTr("Frames")
            color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        Text {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            text: panel.frames.length > 1 ? qsTr("Drag to reorder") : ""
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
        }
    }

    ListView {
        id: list
        width: parent.width
        height: panel.height - 2 * panel.padding - 18 - 46 - 2 * panel.spacing
        clip: true
        spacing: 8
        model: panel.frames
        boundsBehavior: Flickable.StopAtBounds
        interactive: panel.dragFrom < 0
        delegate: Item {
            id: entry
            required property var modelData
            required property int index
            readonly property bool on: panel.canvas.selection.indexOf(modelData.id) >= 0
            width: list.width
            height: 154
            opacity: panel.dragFrom === index ? 0.5 : 1
            // Where a dragged frame would land
            Rectangle {
                visible: panel.dragTo === entry.index && panel.dragFrom >= 0 && panel.dragFrom !== entry.index
                width: parent.width; height: 3; radius: 1.5
                y: panel.dragFrom > entry.index ? -5 : parent.height + 2
                color: Tokens.hi
            }
            Rectangle {
                anchors.fill: parent
                radius: Tokens.square ? 0 : 8
                color: entry.on ? (Tokens.mono ? Tokens.card : Theme.c.selBg) : "transparent"
                border.width: 2
                border.color: entry.on ? Tokens.hi : "transparent"
            }
            Text {
                id: label
                visible: !rename.visible
                x: 8; y: 6
                width: parent.width - 16
                elide: Text.ElideRight
                text: entry.modelData.name ? qsTr("%1 · %2").arg(entry.modelData.number).arg(entry.modelData.name) : entry.modelData.number
                color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
            Field {
                id: rename
                visible: false
                x: 6; y: 2; width: parent.width - 12; height: 24
                onAccepted: { panel.canvas.renameFrame(entry.modelData.id, text); visible = false }
                input.onActiveFocusChanged: if (!input.activeFocus && visible) { panel.canvas.renameFrame(entry.modelData.id, text); visible = false }
                Keys.onEscapePressed: visible = false
            }
            Rectangle {
                x: 8; y: 26
                width: parent.width - 16; height: 120
                color: Tokens.dark ? "#171D29" : "#FFFFFF"
                border.width: 1
                border.color: Tokens.line
                BoardThumb {
                    anchors.fill: parent
                    anchors.margins: 1
                    board: panel.board
                    frameId: entry.modelData.id
                    padding: 4
                    darkPaper: Tokens.dark
                    normalFont: Theme.t.font
                    handFont: WhiteboardApp.handFont
                }
            }
            MouseArea {
                anchors.fill: parent
                property real pressY: 0
                property bool dragging: false
                onPressed: (e) => { pressY = e.y; dragging = false }
                onPositionChanged: (e) => {
                    if (!pressed) return
                    if (!dragging && Math.abs(e.y - pressY) > 8 && panel.frames.length > 1) { dragging = true; panel.dragFrom = entry.index }
                    if (dragging) {
                        const p = mapToItem(list.contentItem, e.x, e.y)
                        panel.dragTo = Math.max(0, Math.min(panel.frames.length - 1, Math.floor(p.y / (entry.height + list.spacing))))
                    }
                }
                onReleased: {
                    if (dragging && panel.dragTo >= 0) panel.canvas.moveFrame(entry.modelData.id, panel.dragTo)
                    else panel.canvas.focusFrame(entry.modelData.id)
                    dragging = false
                    panel.dragFrom = -1
                    panel.dragTo = -1
                }
                onDoubleClicked: (e) => {
                    if (e.y < 26) {
                        rename.text = entry.modelData.name
                        rename.visible = true
                        rename.input.forceActiveFocus()
                        rename.input.selectAll()
                    }
                }
            }
            Accessible.role: Accessible.ListItem
            Accessible.name: label.text
        }
        Text {
            visible: list.count === 0
            width: list.width
            anchors.top: parent.top; anchors.topMargin: 8
            wrapMode: Text.WordWrap
            lineHeight: 1.3
            text: qsTr("No frames yet. Draw one with the Frame tool, or press + Frame. Each frame is a slide when you present.")
            color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    Rectangle { width: parent.width; height: 1; color: Tokens.line }
    Item {
        width: parent.width
        height: 32
        PushButton {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("+ Frame")
            padding: 12
            onClicked: panel.canvas.addFrame()
        }
        PushButton {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            primary: true
            text: qsTr("Present")
            padding: 14
            onClicked: panel.present()
        }
    }
}
