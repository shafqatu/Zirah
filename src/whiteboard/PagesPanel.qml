import QtQuick
import Zirah.Ui
import Zirah.Whiteboard
import "WbIcons.js" as Icons

// The Pages sidebar (board WhiteboardMore › Pages), down the window's left:
// the board's pages in order, each a small picture of it. Click one to show
// it; drag one to move it; double-click its name to rename it; its ⋯ (or a
// right-click) for the rest. Each window shows a page of its own, also on a
// shared board.
Rectangle {
    id: panel
    property Board board
    property bool editable: true
    property bool titled: true                     // false: under the sidebar's tabs, it says how many instead
    signal pick(int key)
    signal add(int index)                          // -1: after the page shown
    signal menuAsked(int key, real x, real y)      // where, in the panel
    width: 188
    color: Theme.t.cBg

    readonly property var pages: board ? board.pages : []
    property int dragFrom: -1
    property int dragTo: -1

    function rename(key) {
        const i = pages.findIndex((p) => p.key === key)
        if (i < 0) return
        list.positionViewAtIndex(i, ListView.Contain)
        const item = list.itemAtIndex(i)
        if (item) item.startRename()
    }

    Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Tokens.line }

    Item {
        id: head
        width: parent.width - 1; height: 40
        Text {
            x: 14; anchors.verticalCenter: parent.verticalCenter
            text: panel.titled ? qsTr("Pages") : qsTr("%n page(s)", "", panel.pages.length)
            color: panel.titled ? Tokens.text : Tokens.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(panel.titled ? 13 : 12); font.weight: panel.titled ? Font.DemiBold : Font.Normal
        }
        ToolButton {
            objectName: "addPage"
            visible: panel.editable
            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
            width: 28; height: 28; iconSize: 15
            icon: Icons.icons.plus
            tip: qsTr("New Page")
            key: "Ctrl+Shift+N"
            onClicked: panel.add(-1)
        }
    }

    ListView {
        id: list
        objectName: "pageList"
        anchors.top: head.bottom; anchors.bottom: parent.bottom
        width: parent.width - 1
        clip: true
        spacing: 6
        bottomMargin: 8
        model: panel.pages
        boundsBehavior: Flickable.StopAtBounds
        interactive: panel.dragFrom < 0
        // The page shown stays in sight
        Connections {
            target: panel.board
            function onPageChanged() { list.positionViewAtIndex(panel.board.pageIndex, ListView.Contain) }
        }

        delegate: Item {
            id: entry
            required property var modelData
            required property int index
            readonly property bool on: panel.board !== null && modelData.key === panel.board.page
            width: list.width
            height: thumb.height + 30
            opacity: panel.dragFrom === index ? 0.5 : 1
            Accessible.role: Accessible.ListItem
            Accessible.name: qsTr("Page %1: %2").arg(modelData.number).arg(modelData.name)
            Accessible.selected: on
            Accessible.onPressAction: panel.pick(modelData.key)

            function startRename() {
                if (!panel.editable) return
                rename.text = modelData.named ? modelData.name : ""
                rename.placeholder = modelData.name
                rename.visible = true
                rename.input.forceActiveFocus()
                rename.input.selectAll()
            }

            // Click, drag to move, right-click for the menu (under the ⋯, which takes its own clicks)
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                property real pressY: 0
                property bool dragging: false
                property bool twice: false      // a double-click's second release: the name field keeps the keys
                onPressed: (e) => { pressY = e.y; dragging = false }
                onPositionChanged: (e) => {
                    if (!pressed || !panel.editable) return
                    if (!dragging && Math.abs(e.y - pressY) > 8 && panel.pages.length > 1) { dragging = true; panel.dragFrom = entry.index }
                    if (dragging) {
                        const p = mapToItem(list.contentItem, e.x, e.y)
                        panel.dragTo = Math.max(0, Math.min(panel.pages.length - 1, Math.floor(p.y / (entry.height + list.spacing))))
                    }
                }
                onReleased: (e) => {
                    // (picking or moving a page can take this entry away: tidy up first)
                    const pan = panel, key = entry.modelData.key, to = pan.dragTo, wasDragging = dragging
                    dragging = false
                    pan.dragFrom = -1
                    pan.dragTo = -1
                    if (twice) twice = false
                    else if (wasDragging && to >= 0) pan.board.movePage(key, to)
                    else if (e.button === Qt.RightButton) {
                        const p = mapToItem(pan, e.x, e.y)
                        pan.menuAsked(key, p.x, p.y)
                    } else pan.pick(key)
                }
                onDoubleClicked: (e) => {
                    if (e.y <= thumb.y + thumb.height) return
                    twice = true
                    entry.startRename()
                }
            }
            // Where a dragged page would land
            Rectangle {
                visible: panel.dragTo === entry.index && panel.dragFrom >= 0 && panel.dragFrom !== entry.index
                x: thumb.x; width: thumb.width; height: 3; radius: 1.5
                y: panel.dragFrom > entry.index ? -4.5 : parent.height + 1.5
                color: Tokens.hi
            }
            Text {
                x: 4; width: 18; y: thumb.y + 3
                horizontalAlignment: Text.AlignRight
                text: entry.modelData.number
                color: entry.on ? Tokens.hi : Tokens.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.features: { "tnum": 1 }
                font.weight: entry.on ? Font.DemiBold : Font.Normal
            }
            Rectangle {
                id: thumb
                x: 28; y: 2
                width: parent.width - 40; height: Math.round(width * 0.66)
                radius: Tokens.square ? 0 : 6
                color: Tokens.dark ? "#171D29" : "#FFFFFF"
                border.width: entry.on ? 2 : 1
                border.color: entry.on ? Tokens.hi : (mouse.containsMouse || moreMouse.containsMouse ? Tokens.muted : Tokens.line)
                BoardThumb {
                    anchors.fill: parent
                    anchors.margins: 2
                    board: panel.board
                    page: entry.modelData.key
                    paper: false
                    padding: 5
                    darkPaper: Tokens.dark
                    normalFont: Theme.t.font
                    handFont: WhiteboardApp.handFont
                }
                Text {
                    visible: entry.modelData.count === 0
                    anchors.centerIn: parent
                    text: qsTr("Empty")
                    color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                }
                Rectangle {
                    id: more
                    objectName: "pageMore"
                    visible: (mouse.containsMouse || moreMouse.containsMouse) && panel.dragFrom < 0
                    anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 5
                    width: 24; height: 20
                    radius: Tokens.btnRadius
                    color: Tokens.card
                    border.width: 1; border.color: moreMouse.containsMouse ? Tokens.muted : Tokens.line
                    PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.8; path: Icons.icons.more; color: Tokens.text }
                    MouseArea {
                        id: moreMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        onClicked: {
                            const p = more.mapToItem(panel, 0, more.height + 4)
                            panel.menuAsked(entry.modelData.key, p.x, p.y)
                        }
                    }
                    HoverTip { target: more; hovered: moreMouse.containsMouse; text: qsTr("More") }
                    Accessible.role: Accessible.ButtonMenu
                    Accessible.name: qsTr("More for %1").arg(entry.modelData.name)
                    Accessible.onPressAction: moreMouse.clicked(null)
                }
            }
            Text {
                visible: !rename.visible
                x: thumb.x + 1; y: thumb.y + thumb.height + 5
                width: thumb.width - 2
                elide: Text.ElideRight
                text: entry.modelData.name
                color: entry.on ? Tokens.text : Tokens.muted
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: entry.on ? Font.DemiBold : Font.Normal
            }
            Field {
                id: rename
                objectName: "pageName"
                visible: false
                x: thumb.x - 2; y: thumb.y + thumb.height + 2
                width: thumb.width + 4; height: 24
                name: qsTr("Page name")
                function done() {
                    if (!visible) return
                    visible = false
                    panel.board.renamePage(entry.modelData.key, text)
                }
                onAccepted: done()
                input.onActiveFocusChanged: if (!input.activeFocus) done()
                Keys.onEscapePressed: visible = false
            }
        }

        // A new page at the end
        footer: Item {
            width: list.width
            height: panel.editable ? 44 : 0
            visible: panel.editable
            Rectangle {
                objectName: "newPageAtEnd"
                x: 28; y: 6
                width: parent.width - 40; height: 30
                radius: Tokens.btnRadius
                color: endMouse.containsMouse ? Tokens.hover : "transparent"
                border.width: 1; border.color: Tokens.line
                Row {
                    anchors.centerIn: parent
                    spacing: 6
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.2; path: Icons.icons.plus; color: Tokens.muted }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("New Page")
                        color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                MouseArea { id: endMouse; anchors.fill: parent; hoverEnabled: true; onClicked: panel.add(panel.pages.length) }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("New Page at the end")
                Accessible.onPressAction: panel.add(panel.pages.length)
            }
        }
    }
}
