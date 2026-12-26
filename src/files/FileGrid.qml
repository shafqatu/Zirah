import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Files

// The folder as icons: big drawings and real previews of pictures, the
// name under each (on the selection colour when chosen). Drag on the empty
// space to choose several; drop files on a folder to move them in.
Item {
    id: root
    required property var host
    property bool active: true
    readonly property alias view: grid
    readonly property int columns: grid.columns
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool square: t.appRadius === 0
    readonly property real nameSize: Theme.fs(12.5)

    // Empty space: a click clears the choice, a drag draws a band that
    // chooses what it touches, a right click asks what to do here
    MouseArea {
        id: background
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        property point from: Qt.point(0, 0)        // where the band started, in the grid's content
        property bool banding: false
        property var before: []
        function contentPoint(x, y) { return grid.contentItem.mapFromItem(background, x, y) }
        onPressed: (e) => {
            grid.forceActiveFocus()
            root.host.keyboardMoved = false
            if (e.button === Qt.RightButton) {
                root.host.setSelection([])
                const p = mapToItem(root.host.popupMenu, e.x, e.y)
                root.host.backgroundMenu(p.x, p.y)
                return
            }
            const add = e.modifiers & (Qt.ControlModifier | Qt.ShiftModifier)
            before = add ? root.host.selection.slice() : []
            if (!add) root.host.setSelection([])
            from = contentPoint(e.x, e.y)
            band.x = from.x; band.y = from.y; band.width = 0; band.height = 0
            banding = true
        }
        onPositionChanged: (e) => { if (banding) update(e.x, e.y) }
        onReleased: { banding = false; band.visible = false; autoScroll.stop() }
        onCanceled: { banding = false; band.visible = false; autoScroll.stop() }
        property real lastX: 0
        property real lastY: 0
        function update(x, y) {
            lastX = x; lastY = y
            const p = contentPoint(x, Math.max(-40, Math.min(height + 40, y)))
            band.x = Math.min(from.x, p.x); band.y = Math.min(from.y, p.y)
            band.width = Math.abs(p.x - from.x); band.height = Math.abs(p.y - from.y)
            band.visible = band.width > 3 || band.height > 3
            if (y < 16 || y > height - 16) autoScroll.start(); else autoScroll.stop()
            if (!band.visible) return
            // The cells the band touches (cells are all the same size)
            const cw = grid.cellWidth, ch = grid.cellHeight, cols = grid.columns
            const rows = []
            const r0 = Math.max(0, Math.floor(band.y / ch)), r1 = Math.floor((band.y + band.height) / ch)
            const c0 = Math.max(0, Math.floor(band.x / cw)), c1 = Math.min(cols - 1, Math.floor((band.x + band.width) / cw))
            for (let r = r0; r <= r1; ++r)
                for (let col = c0; col <= c1; ++col) {
                    const i = r * cols + col
                    if (i >= grid.count) continue
                    // only when it reaches the tile itself, not the gap round it
                    const tx = col * cw + 6, ty = r * ch + 4, tw = cw - 12, th = ch - 8
                    if (band.x < tx + tw && band.x + band.width > tx && band.y < ty + th && band.y + band.height > ty) rows.push(i)
                }
            root.host.setSelection(before)
            root.host.selectRows(rows, true)
        }
        Timer {
            id: autoScroll
            interval: 30; repeat: true
            onTriggered: {
                const step = background.lastY < 16 ? -14 : (background.lastY > background.height - 16 ? 14 : 0)
                if (!step) { stop(); return }
                grid.contentY = Math.max(grid.originY - grid.topMargin,
                                         Math.min(grid.originY + grid.contentHeight - grid.height + grid.bottomMargin, grid.contentY + step))
                background.update(background.lastX, background.lastY)
            }
        }
    }

    GridView {
        id: grid
        anchors.fill: parent
        anchors.leftMargin: 10; anchors.rightMargin: 12
        topMargin: 10; bottomMargin: 14
        clip: true
        focus: root.active
        interactive: false   // the mouse draws bands; the wheel and the bar scroll
        model: root.active ? root.host.folderModel : null
        currentIndex: -1
        keyNavigationEnabled: false
        highlightFollowsCurrentItem: false
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        cacheBuffer: 400
        readonly property int columns: Math.max(1, Math.floor(width / 118))
        cellWidth: Math.floor(width / columns)
        cellHeight: 96 + Math.ceil(root.nameSize * 1.3) * 2 + Theme.fs(11) + 8
        Accessible.role: Accessible.List
        Accessible.name: root.host.folderModel.title
        Keys.onPressed: (e) => root.host.viewKey(e)

        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 72
                grid.contentY = Math.max(grid.originY - grid.topMargin,
                                         Math.min(grid.originY + grid.contentHeight - grid.height + grid.bottomMargin, grid.contentY - dy))
            }
        }

        // The band, in the grid's content (it scrolls with it)
        Rectangle {
            id: band
            parent: grid.contentItem
            z: 10
            visible: false
            radius: root.square ? 0 : 4
            color: root.host.mono ? "transparent" : root.host.alpha(root.t.accent, 0.12)
            border.width: 1
            border.color: root.host.mono ? root.t.cText : root.host.alpha(root.t.accent, 0.7)
        }

        delegate: Item {
            id: cell
            objectName: index === root.host.guideRow ? "guideFile" : ""      // (his ring goes here)
            required property int index
            required property string name
            required property string path
            required property string kind
            required property string sub
            required property string icon
            required property string appId
            required property string where
            required property bool badge
            required property bool faded   // an installed package, no longer needed
            required property bool hidden
            required property bool isDir
            required property bool thumb
            required property real modified
            required property var tags
            required property string cloud
            required property bool web
            readonly property bool selected: root.host.selected[path] === true
            readonly property bool current: root.host.currentRow === index
            readonly property bool renaming: root.host.renamingPath === path
            width: grid.cellWidth; height: grid.cellHeight
            z: renaming ? 10 : 0
            Accessible.role: Accessible.ListItem
            Accessible.name: name
            Accessible.selected: selected

            Rectangle {
                id: tile
                x: 6; y: 4
                width: parent.width - 12; height: parent.height - 8
                radius: root.square ? 0 : 12
                color: cellDrop.ok ? root.host.alpha(root.t.accent, 0.18)
                     : cell.selected ? root.host.selSoft
                     : mouse.containsMouse ? root.host.hoverFill : "transparent"
                border.width: cellDrop.ok ? 2 : ((cell.current && root.host.keyboardMoved && grid.activeFocus) || (cell.selected && root.host.mono) ? (root.host.mono ? 1 : 1.5) : 0)
                border.color: cellDrop.ok ? root.t.accent : root.host.selRing
            }
            opacity: (cell.faded && !cell.selected) ? 0.55 : (cell.hidden ? 0.62 : 1)

            ItemIcon {
                id: picture
                anchors.horizontalCenter: parent.horizontalCenter
                y: 12
                width: 80; height: 68
                kind: cell.kind
                path: cell.path
                thumb: cell.thumb
                modified: cell.modified
                iconSource: cell.icon
                appId: cell.appId
                badge: cell.badge
                cloud: cell.cloud
                web: cell.web
                glyph: cell.isDir ? (root.host.placeGlyphs[cell.path] || "") : ""
            }

            // The name: on the selection colour when chosen
            Rectangle {
                visible: cell.selected && !cell.renaming
                x: nameText.x + (nameText.width - nameText.contentWidth) / 2 - 5
                y: nameText.y - 1
                width: nameText.contentWidth + 10; height: nameText.contentHeight + 2
                radius: root.square ? 0 : 5
                color: root.host.selStrong
            }
            Text {
                id: nameText
                visible: !cell.renaming
                anchors.horizontalCenter: parent.horizontalCenter
                y: picture.y + picture.height + 9
                width: tile.width - 14
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WrapAtWordBoundaryOrAnywhere
                maximumLineCount: 2
                elide: Text.ElideRight
                text: cell.name
                color: cell.selected ? root.host.selStrongText : root.c.text
                font.family: root.t.font; font.pixelSize: root.nameSize
                font.weight: cell.selected ? Font.Medium : Font.Normal
                lineHeight: 1.05
            }
            Text {
                visible: !cell.renaming
                anchors.horizontalCenter: parent.horizontalCenter
                y: nameText.y + nameText.contentHeight + 3
                width: tile.width - 12
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideMiddle
                text: cell.where !== "" ? qsTr("in %1").arg(cell.where) : cell.sub
                color: root.c.muted
                opacity: 0.9
                font.family: root.t.font; font.pixelSize: Theme.fs(11)
            }

            // Colour tags: dots overlapping at the tile's top right
            Row {
                visible: cell.tags.length > 0
                anchors.right: tile.right; anchors.rightMargin: 9
                y: tile.y + 9
                spacing: -4
                Repeater {
                    model: cell.tags
                    delegate: Rectangle {
                        required property string modelData
                        width: 12; height: 12; radius: 6
                        color: root.host.mono ? root.t.cText : root.host.tagColor(modelData)
                        border.width: 2; border.color: root.c.bg || "#FFFFFF"
                    }
                }
            }

            // Renaming: the name becomes a field, the extension left out of the selection
            // (wider than the tile when the name needs it, over its neighbours)
            TextMetrics { id: nameMetrics; text: cell.name; font.family: root.t.font; font.pixelSize: root.nameSize }
            Rectangle {
                visible: cell.renaming
                anchors.horizontalCenter: parent.horizontalCenter
                y: picture.y + picture.height + 7
                width: Math.min(Math.max(tile.width - 6, nameMetrics.advanceWidth + 28), Math.min(grid.width - 8, cell.width * 2.2))
                height: Math.round(root.nameSize * 1.4 + 8)
                color: root.c.fieldBg
                border.width: 2; border.color: root.host.mono ? root.t.cText : root.t.accent
                radius: root.square ? 0 : 6
                TextInput {
                    id: renameInput
                    anchors.fill: parent; anchors.leftMargin: 6; anchors.rightMargin: 6
                    verticalAlignment: TextInput.AlignVCenter
                    horizontalAlignment: TextInput.AlignHCenter
                    clip: true
                    color: root.c.fieldText; selectionColor: root.t.accent; selectedTextColor: root.t.onAccent
                    font.family: root.t.font; font.pixelSize: root.nameSize
                    Keys.onReturnPressed: root.host.finishRename(cell.path, text)
                    Keys.onEnterPressed: root.host.finishRename(cell.path, text)
                    Keys.onEscapePressed: { root.host.renamingPath = ""; root.host.focusView() }
                    onActiveFocusChanged: if (!activeFocus && root.host.renamingPath === cell.path) root.host.finishRename(cell.path, text)
                    Accessible.name: qsTr("New name")
                }
                function startEdit() {
                    renameInput.text = cell.name
                    renameInput.forceActiveFocus()
                    const dot = cell.name.lastIndexOf(".")
                    renameInput.select(0, dot > 0 && !cell.isDir ? dot : cell.name.length)
                }
                onVisibleChanged: if (visible) startEdit()
                Component.onCompleted: if (visible) startEdit()
            }

            MouseArea {
                id: mouse
                x: tile.x; y: tile.y; width: tile.width; height: tile.height
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                // Dragging it out: into a folder, the Trash, another app; an
                // app onto the Trash uninstalls it; a package onto Applications installs it
                drag.target: root.host.folderModel.isTrash || cell.renaming ? null : root.host.dragCarrier
                drag.threshold: 10
                drag.onActiveChanged: root.host.dragCarrier.dragging = drag.active
                preventStealing: true
                onPressed: (e) => {
                    grid.forceActiveFocus()
                    root.host.keyboardMoved = false
                    if (e.button === Qt.RightButton) {
                        if (!cell.selected) root.host.selectRow(cell.index, 0)
                        const p = mapToItem(root.host.popupMenu, e.x, e.y)
                        root.host.itemMenu(p.x, p.y)
                    } else {
                        if (!(cell.selected && e.modifiers === Qt.NoModifier)) root.host.selectRow(cell.index, e.modifiers)
                        else root.host.currentRow = cell.index
                        root.host.dragCarrier.prepare(picture, cell.appId, cell.selected ? root.host.selection : [cell.path])
                    }
                }
                onReleased: (e) => {
                    // A plain click on one of several selected items picks it alone
                    if (!drag.active && e.button === Qt.LeftButton && e.modifiers === Qt.NoModifier && root.host.selection.length > 1)
                        root.host.selectRow(cell.index, 0)
                }
                onDoubleClicked: (e) => { if (e.button === Qt.LeftButton) root.host.openRow(cell.index) }
            }

            // Files dropped on a folder go into it
            DropArea {
                id: cellDrop
                anchors.fill: tile
                enabled: cell.isDir && !root.host.folderModel.isTrash && !root.host.folderModel.isApps
                keys: ["text/uri-list"]
                property bool ok: false
                onEntered: (drag) => { ok = FileOps.canTransfer(FileOps.localPaths(drag.urls), cell.path); if (!ok) drag.accepted = false }
                onExited: ok = false
                onDropped: (drop) => { ok = false; if (root.host.dropInto(drop.urls, cell.path)) drop.accept(Qt.MoveAction) }
            }
        }
    }

    ScrollBar {
        flickable: grid
        anchors.right: parent.right; anchors.rightMargin: 2
        y: 4; height: parent.height - 8
    }
}
