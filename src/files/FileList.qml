import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Files

// The folder as a list: name, size, kind and date in columns; a column's
// heading sorts by it (again: the other way round). Drag on the empty
// space to choose several; drop files on a folder to move them in.
Item {
    id: root
    required property var host
    property bool active: true
    readonly property alias view: list
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool square: t.appRadius === 0
    readonly property bool mono: t.style === "mono"
    readonly property int rowHeight: Math.max(30, Theme.fs(13) + 19)

    // Columns, right to left; Kind and then Size give way in a narrow window
    readonly property real inset: 8
    readonly property real modW: Math.round(Theme.fs(12) * 11.5)
    readonly property real kindW: width < 560 ? 0 : Math.round(Theme.fs(12) * 11)
    readonly property real sizeW: width < 440 ? 0 : Math.round(Theme.fs(12) * 6.5)
    readonly property real rowW: width - 2 * inset - 8
    readonly property real nameW: rowW - modW - kindW - sizeW - 12
    readonly property real modX: inset + rowW - modW - 6
    readonly property real kindX: modX - kindW
    readonly property real sizeX: kindX - sizeW - 12

    // ---- headings ----
    Item {
        id: header
        width: parent.width; height: Math.round(Theme.fs(12) * 1.3 + 16)
        Rectangle { anchors.bottom: parent.bottom; x: root.inset; width: root.rowW; height: 1; color: root.c.divider }
        component Heading: Item {
            id: heading
            property string key: ""
            property string label: ""
            property bool alignRight: false
            readonly property bool on: root.host.folderModel.sortKey === key
            height: header.height
            clip: true
            Accessible.role: Accessible.ColumnHeader
            Accessible.name: label
            Rectangle {
                anchors.fill: parent; anchors.topMargin: 4; anchors.bottomMargin: 4
                radius: root.square ? 0 : 5
                color: headMouse.containsMouse ? root.host.hoverFill : "transparent"
            }
            Row {
                anchors.verticalCenter: parent.verticalCenter
                x: heading.alignRight ? parent.width - width - 6 : 8
                spacing: 4
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: heading.label
                    color: heading.on ? root.c.text : root.c.muted
                    font.family: root.t.font; font.pixelSize: Theme.fs(12)
                    font.weight: heading.on ? Font.DemiBold : Font.Medium
                }
                PathIcon {
                    visible: heading.on
                    anchors.verticalCenter: parent.verticalCenter
                    size: 11; lineWidth: 2.6
                    path: root.host.folderModel.sortDescending ? "M6 9l6 6l6-6" : "M6 15l6-6l6 6"
                    color: root.c.text
                }
            }
            MouseArea { id: headMouse; anchors.fill: parent; hoverEnabled: true; onClicked: root.host.sortBy(heading.key) }
        }
        Heading { x: root.inset + 30; width: root.nameW - 24; key: "name"; label: qsTr("Name") }
        Heading { visible: root.sizeW > 0; x: root.sizeX; width: root.sizeW + 8; key: "size"; label: qsTr("Size"); alignRight: true }
        Heading { visible: root.kindW > 0; x: root.kindX; width: root.kindW; key: "kind"; label: root.host.folderModel.isTrash ? qsTr("Came From") : qsTr("Kind") }
        Heading { x: root.modX; width: root.modW; key: "modified"; label: root.host.folderModel.isTrash ? qsTr("Deleted") : qsTr("Modified") }
    }

    // Empty space: clear, band, menu (as in the icons)
    MouseArea {
        id: background
        anchors.top: header.bottom; anchors.bottom: parent.bottom
        width: parent.width
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        property real fromY: 0
        property bool banding: false
        property var before: []
        property real lastY: 0
        function contentY(y) { return list.contentItem.mapFromItem(background, 0, y).y }
        onPressed: (e) => {
            list.forceActiveFocus()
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
            fromY = contentY(e.y)
            band.x = root.inset; band.y = fromY; band.width = root.rowW; band.height = 0
            banding = true
        }
        onPositionChanged: (e) => { if (banding) update(e.y) }
        onReleased: { banding = false; band.visible = false; autoScroll.stop() }
        onCanceled: { banding = false; band.visible = false; autoScroll.stop() }
        function update(y) {
            lastY = y
            const p = contentY(Math.max(-40, Math.min(height + 40, y)))
            band.y = Math.min(fromY, p); band.height = Math.abs(p - fromY)
            band.visible = band.height > 3
            if (y < 14 || y > height - 14) autoScroll.start(); else autoScroll.stop()
            if (!band.visible) return
            const rows = []
            const r0 = Math.max(0, Math.floor(band.y / root.rowHeight)), r1 = Math.min(list.count - 1, Math.floor((band.y + band.height) / root.rowHeight))
            for (let r = r0; r <= r1; ++r) rows.push(r)
            root.host.setSelection(before)
            root.host.selectRows(rows, true)
        }
        Timer {
            id: autoScroll
            interval: 30; repeat: true
            onTriggered: {
                const step = background.lastY < 14 ? -12 : (background.lastY > background.height - 14 ? 12 : 0)
                if (!step) { stop(); return }
                list.contentY = Math.max(list.originY - list.topMargin, Math.min(list.originY + list.contentHeight - list.height + list.bottomMargin, list.contentY + step))
                background.update(background.lastY)
            }
        }
    }

    ListView {
        id: list
        anchors.top: header.bottom; anchors.bottom: parent.bottom
        width: parent.width
        topMargin: 4; bottomMargin: 10
        clip: true
        focus: root.active
        interactive: false
        model: root.active ? root.host.folderModel : null
        currentIndex: -1
        keyNavigationEnabled: false
        highlightFollowsCurrentItem: false
        boundsBehavior: Flickable.StopAtBounds
        reuseItems: true
        cacheBuffer: 600
        Accessible.role: Accessible.List
        Accessible.name: root.host.folderModel.title
        Keys.onPressed: (e) => root.host.viewKey(e)

        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 66
                list.contentY = Math.max(list.originY - list.topMargin, Math.min(list.originY + list.contentHeight - list.height + list.bottomMargin, list.contentY - dy))
            }
        }

        Rectangle {
            id: band
            parent: list.contentItem
            z: 10
            visible: false
            radius: root.square ? 0 : 4
            color: root.mono ? "transparent" : root.host.alpha(root.t.accent, 0.1)
            border.width: 1
            border.color: root.mono ? root.t.cText : root.host.alpha(root.t.accent, 0.7)
        }

        delegate: Item {
            id: row
            objectName: index === root.host.guideRow ? "guideFile" : ""      // (his ring goes here)
            required property int index
            required property string name
            required property string path
            required property string kind
            required property string kindLabel
            required property string sizeText
            required property string modifiedText
            required property string icon
            required property string appId
            required property string where
            required property string sub
            required property bool badge
            required property bool faded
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
            readonly property color ink: selected ? root.host.selStrongText : root.c.text
            readonly property color faint: selected ? root.host.selStrongText : root.c.muted
            width: list.width; height: root.rowHeight
            opacity: (faded && !selected) ? 0.55 : (hidden ? 0.62 : 1)
            Accessible.role: Accessible.ListItem
            Accessible.name: name
            Accessible.selected: selected

            Rectangle {
                id: face
                x: root.inset; width: root.rowW; height: parent.height
                radius: root.square ? 0 : 7
                // Selected rows next to each other join into one band
                readonly property bool joinUp: row.selected && row.index > 0 && root.host.selected[root.host.folderModel.pathAt(row.index - 1)] === true
                color: rowDrop.ok ? root.host.alpha(root.t.accent, 0.18)
                     : row.selected ? root.host.selStrong
                     : rowMouse.containsMouse ? root.host.hoverFill
                     : (row.index % 2 === 1 && !root.mono ? (root.t.dark ? Qt.rgba(1, 1, 1, 0.025) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.022)) : "transparent")
                border.width: rowDrop.ok ? 2 : (row.current && root.host.keyboardMoved && list.activeFocus ? 1.5 : 0)
                border.color: rowDrop.ok ? root.t.accent : (row.selected ? root.host.selStrongText : root.host.selRing)
                Rectangle {   // squares off the corners where two selected rows meet
                    visible: face.joinUp && face.radius > 0
                    width: parent.width; height: parent.radius; color: parent.color
                }
                Rectangle {
                    visible: face.joinUp && !root.square
                    x: 12; width: parent.width - 24; height: 1; y: 0
                    color: root.host.alpha(root.host.selStrongText, 0.18)
                }
            }

            ItemIcon {
                id: picture
                x: root.inset + 6; anchors.verticalCenter: parent.verticalCenter
                width: 24; height: 22
                kind: row.kind
                path: row.path
                thumb: row.thumb
                modified: row.modified
                iconSource: row.icon
                appId: row.appId
                badge: row.badge
                cloud: row.cloud
                web: row.web
                glyph: row.isDir ? (root.host.placeGlyphs[row.path] || "") : ""
            }
            Row {
                visible: !row.renaming
                x: root.inset + 38; anchors.verticalCenter: parent.verticalCenter
                width: root.nameW - 32
                spacing: 8
                clip: true
                Text {
                    id: nameText
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, parent.width - (whereText.visible ? Math.min(whereText.implicitWidth, parent.width * 0.45) + 8 : 0) - (row.tags.length ? row.tags.length * 7 + 14 : 0))
                    elide: Text.ElideMiddle
                    text: row.name
                    color: row.ink
                    font.family: root.t.font; font.pixelSize: Theme.fs(13)
                    font.weight: row.selected ? Font.Medium : Font.Normal
                }
                Row {   // colour tags, after the name
                    visible: row.tags.length > 0
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: -3
                    Repeater {
                        model: row.tags
                        delegate: Rectangle {
                            required property string modelData
                            width: 10; height: 10; radius: 5
                            color: root.host.mono ? root.t.cText : root.host.tagColor(modelData)
                            border.width: 1.5; border.color: root.c.bg || "#FFFFFF"
                        }
                    }
                }
                Text {   // a search result from a folder inside: where it is
                    id: whereText
                    visible: row.where !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, parent.width - nameText.width - 8)
                    elide: Text.ElideLeft
                    text: row.where
                    color: row.faint; opacity: 0.85
                    font.family: root.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Text {
                visible: root.sizeW > 0
                x: root.sizeX; width: root.sizeW; anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
                text: row.kind === "app" ? "" : row.sizeText
                color: row.faint
                font.family: root.t.font; font.pixelSize: Theme.fs(12)
                font.features: { "tnum": 1 }
            }
            Text {
                visible: root.kindW > 0
                x: root.kindX + 8; width: root.kindW - 12; anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: root.host.folderModel.isTrash ? row.sub.replace(/^From /, "") : row.kindLabel
                color: row.faint
                font.family: root.t.font; font.pixelSize: Theme.fs(12)
            }
            Text {
                x: root.modX + 8; width: root.modW - 12; anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                text: row.modifiedText
                color: row.faint
                font.family: root.t.font; font.pixelSize: Theme.fs(12)
                font.features: { "tnum": 1 }
            }

            // Renaming
            Rectangle {
                visible: row.renaming
                x: root.inset + 34; anchors.verticalCenter: parent.verticalCenter
                width: Math.min(root.nameW - 26, 360); height: root.rowHeight - 4
                color: root.c.fieldBg
                border.width: 2; border.color: root.mono ? root.t.cText : root.t.accent
                radius: root.square ? 0 : 5
                TextInput {
                    id: renameInput
                    anchors.fill: parent; anchors.leftMargin: 6; anchors.rightMargin: 6
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    color: root.c.fieldText; selectionColor: root.t.accent; selectedTextColor: root.t.onAccent
                    font.family: root.t.font; font.pixelSize: Theme.fs(13)
                    Keys.onReturnPressed: root.host.finishRename(row.path, text)
                    Keys.onEnterPressed: root.host.finishRename(row.path, text)
                    Keys.onEscapePressed: { root.host.renamingPath = ""; root.host.focusView() }
                    onActiveFocusChanged: if (!activeFocus && root.host.renamingPath === row.path) root.host.finishRename(row.path, text)
                    Accessible.name: qsTr("New name")
                }
                function startEdit() {
                    renameInput.text = row.name
                    renameInput.forceActiveFocus()
                    const dot = row.name.lastIndexOf(".")
                    renameInput.select(0, dot > 0 && !row.isDir ? dot : row.name.length)
                }
                onVisibleChanged: if (visible) startEdit()
                Component.onCompleted: if (visible) startEdit()
            }

            MouseArea {
                id: rowMouse
                x: face.x; width: face.width; height: parent.height
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                drag.target: root.host.folderModel.isTrash || row.renaming ? null : root.host.dragCarrier
                drag.threshold: 10
                drag.onActiveChanged: root.host.dragCarrier.dragging = drag.active
                preventStealing: true
                onPressed: (e) => {
                    list.forceActiveFocus()
                    root.host.keyboardMoved = false
                    if (e.button === Qt.RightButton) {
                        if (!row.selected) root.host.selectRow(row.index, 0)
                        const p = mapToItem(root.host.popupMenu, e.x, e.y)
                        root.host.itemMenu(p.x, p.y)
                    } else {
                        if (!(row.selected && e.modifiers === Qt.NoModifier)) root.host.selectRow(row.index, e.modifiers)
                        else root.host.currentRow = row.index
                        root.host.dragCarrier.prepare(picture, row.appId, row.selected ? root.host.selection : [row.path])
                    }
                }
                onReleased: (e) => {
                    if (!drag.active && e.button === Qt.LeftButton && e.modifiers === Qt.NoModifier && root.host.selection.length > 1)
                        root.host.selectRow(row.index, 0)
                }
                onDoubleClicked: (e) => { if (e.button === Qt.LeftButton) root.host.openRow(row.index) }
            }
            DropArea {
                id: rowDrop
                anchors.fill: face
                enabled: row.isDir && !root.host.folderModel.isTrash && !root.host.folderModel.isApps
                keys: ["text/uri-list"]
                property bool ok: false
                onEntered: (drag) => { ok = FileOps.canTransfer(FileOps.localPaths(drag.urls), row.path); if (!ok) drag.accepted = false }
                onExited: ok = false
                onDropped: (drop) => { ok = false; if (root.host.dropInto(drop.urls, row.path)) drop.accept(Qt.MoveAction) }
            }
        }
    }

    ScrollBar {
        flickable: list
        anchors.right: parent.right; anchors.rightMargin: 2
        y: list.y + 2; height: list.height - 4
    }
}
