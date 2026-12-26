import QtQuick
import Zirah.Ui
import Zirah.Paint
import "PaintIcons.js" as Icons

// Layers, top first: show or hide, a thumbnail, the name with how it mixes,
// locked or not. New, copy, join down and delete above; the chosen layer's
// blend mode and opacity below. Drag a layer up or down to reorder.
Item {
    id: panel
    signal blendClicked(Item from)
    signal action(string id)                      // a command of the window's list
    // Layer › Rename Layer…: the chosen layer's name, ready to type over
    function renameCurrent() { const i = list.findIndex((l) => l.current); if (i >= 0) renaming = i }
    readonly property var list: PaintApp.layers
    readonly property int count: list.length
    readonly property real pitch: 49              // a row and the gap below it
    property int dragFrom: -1                     // list rows (top first)
    property int dragTo: -1
    property int renaming: -1
    readonly property var current: list.find((l) => l.current) || null

    Row {
        id: head
        width: parent.width; height: 24
        spacing: 4
        Text {
            width: parent.width - 4 * 28
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Layers")
            color: Tokens.sideMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        IconButton { width: 24; height: 24; iconSize: 15; lineWidth: 2; color: Tokens.sideText; path: Icons.plus; label: qsTr("New layer"); command: "newLayer"; onClicked: panel.action(command) }
        IconButton { width: 24; height: 24; iconSize: 15; lineWidth: 2; color: Tokens.sideText; path: Icons.copy; label: qsTr("Copy the layer"); command: "copyLayer"; onClicked: panel.action(command) }
        IconButton { width: 24; height: 24; iconSize: 15; lineWidth: 2; color: Tokens.sideText; path: Icons.join; label: qsTr("Join with the layer below"); command: "joinDown"; enabled: PaintApp.currentLayer > 0; onClicked: panel.action(command) }
        IconButton { width: 24; height: 24; iconSize: 15; lineWidth: 2; color: Tokens.sideText; path: Icons.trash; label: qsTr("Delete the layer"); command: "deleteLayer"; enabled: panel.count > 1; onClicked: panel.action(command) }
    }

    ListView {
        id: rows
        anchors.top: head.bottom; anchors.topMargin: 8
        // As long as the layers need, the blend mode and opacity just below
        height: Math.min(contentHeight, panel.height - head.height - 8 - foot.height - 10)
        width: parent.width
        clip: true
        spacing: 6
        interactive: panel.dragFrom < 0 && contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        model: panel.list
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Layers")
        delegate: Item {
            id: row
            required property var modelData
            required property int index
            width: rows.width; height: 43
            opacity: panel.dragFrom === index ? 0.5 : 1
            readonly property bool editing: panel.renaming === index
            onEditingChanged: if (editing) { nameInput.text = modelData.name; nameInput.forceActiveFocus(); nameInput.selectAll() }
            Accessible.role: Accessible.ListItem
            Accessible.name: modelData.name + ", " + modelData.sub + (modelData.locked ? ", " + qsTr("locked") : "")
            Accessible.selected: modelData.current

            Rectangle {
                anchors.fill: parent
                radius: Tokens.ir
                color: row.modelData.current ? Tokens.accSoft : (rowMouse.containsMouse ? Tokens.hover : "transparent")
                border.width: row.modelData.current ? 2 : 0
                border.color: Tokens.ring
            }
            // Shown or hidden
            Item {
                id: eye
                x: 6; width: 22; height: parent.height
                PathIcon {
                    anchors.centerIn: parent
                    size: 15; lineWidth: 2
                    path: row.modelData.visible ? Icons.eye : Icons.eyeOff
                    color: row.modelData.visible ? Tokens.sideText : Tokens.sideMuted
                }
                MouseArea { id: eyeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: PaintApp.setLayerVisible(row.modelData.index, !row.modelData.visible) }
                Accessible.role: Accessible.CheckBox
                Accessible.name: row.modelData.visible ? qsTr("Shown") : qsTr("Hidden")
                Accessible.checked: row.modelData.visible
                HoverTip { target: eye; hovered: eyeMouse.containsMouse; text: row.modelData.visible ? qsTr("Hide the layer") : qsTr("Show the layer") }
            }
            Image {
                id: thumb
                x: 30; anchors.verticalCenter: parent.verticalCenter
                width: 46; height: 29
                sourceSize: Qt.size(92, 58)
                source: "image://paint/layer/" + row.modelData.id + "/" + PaintApp.thumbRev
                cache: false
                Rectangle { anchors.fill: parent; color: "transparent"; border.width: 1; border.color: Tokens.mono ? Tokens.ink : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.15) }
            }
            Column {
                x: thumb.x + thumb.width + 8
                width: parent.width - x - (row.modelData.locked || rowMouse.containsMouse ? 26 : 6)
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text {
                    width: parent.width
                    visible: panel.renaming !== row.index
                    elide: Text.ElideRight
                    text: row.modelData.name
                    color: row.modelData.current && !Tokens.mono ? Tokens.acc : Tokens.sideText
                    font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                }
                Rectangle {
                    visible: panel.renaming === row.index
                    width: parent.width; height: 18
                    color: Tokens.fieldBg; border.width: 1; border.color: Tokens.acc
                    TextInput {
                        id: nameInput
                        anchors.fill: parent; anchors.leftMargin: 3
                        verticalAlignment: TextInput.AlignVCenter
                        color: Tokens.fieldText
                        font.family: Tokens.font; font.pixelSize: Theme.fs(12)
                        selectByMouse: true
                        onAccepted: { PaintApp.renameLayer(row.modelData.index, text); panel.renaming = -1 }
                        onEditingFinished: if (panel.renaming === row.index) { PaintApp.renameLayer(row.modelData.index, text); panel.renaming = -1 }
                        Keys.onEscapePressed: panel.renaming = -1
                    }
                }
                Text {
                    width: parent.width
                    elide: Text.ElideRight
                    text: row.modelData.sub
                    color: Tokens.sideMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(10.5)
                }
            }
            // Locked (the lock shows faintly on a pointer, to lock it)
            Item {
                id: lockButton
                anchors.right: parent.right; anchors.rightMargin: 4
                width: 22; height: parent.height
                PathIcon {
                    anchors.centerIn: parent
                    visible: row.modelData.locked || rowMouse.containsMouse || lockMouse.containsMouse
                    opacity: row.modelData.locked ? 1 : 0.45
                    size: 13; lineWidth: 2
                    path: row.modelData.locked ? Icons.lock : Icons.unlock
                    color: Tokens.sideMuted
                }
                MouseArea { id: lockMouse; anchors.fill: parent; hoverEnabled: true; onClicked: PaintApp.setLayerLocked(row.modelData.index, !row.modelData.locked) }
                Accessible.role: Accessible.CheckBox
                Accessible.name: qsTr("Locked")
                Accessible.checked: row.modelData.locked
                HoverTip { target: lockButton; hovered: lockMouse.containsMouse; text: row.modelData.locked ? qsTr("Unlock the layer") : qsTr("Lock the layer") }
            }
            MouseArea {
                id: rowMouse
                anchors.left: eye.right; anchors.right: parent.right; anchors.rightMargin: 26
                height: parent.height
                hoverEnabled: true
                property real pressY: 0
                onPressed: (e) => { pressY = e.y; PaintApp.selectLayer(row.modelData.index) }
                onPositionChanged: (e) => {
                    if (!pressed) return
                    if (panel.dragFrom < 0 && Math.abs(e.y - pressY) > 6) panel.dragFrom = row.index
                    if (panel.dragFrom >= 0) {
                        const y = mapToItem(rows.contentItem, e.x, e.y).y
                        panel.dragTo = Math.max(0, Math.min(panel.count - 1, Math.floor(y / panel.pitch)))
                    }
                }
                onReleased: {
                    if (panel.dragFrom >= 0 && panel.dragTo >= 0 && panel.dragTo !== panel.dragFrom)
                        PaintApp.moveLayer(panel.count - 1 - panel.dragFrom, panel.count - 1 - panel.dragTo)
                    panel.dragFrom = -1; panel.dragTo = -1
                }
                onCanceled: { panel.dragFrom = -1; panel.dragTo = -1 }
                onDoubleClicked: panel.renaming = row.index
            }
        }
        // Where a dragged layer will go
        Rectangle {
            visible: panel.dragFrom >= 0 && panel.dragTo >= 0 && panel.dragTo !== panel.dragFrom
            y: (panel.dragTo > panel.dragFrom ? panel.dragTo + 1 : panel.dragTo) * panel.pitch - 4 - rows.contentY
            width: rows.width; height: 2
            color: Tokens.acc
        }
    }

    // The chosen layer: how it mixes, and how see-through
    Item {
        id: foot
        anchors.top: rows.bottom; anchors.topMargin: 10
        width: parent.width; height: 26
        Rectangle {
            id: blendButton
            width: blendRow.implicitWidth + 16; height: 26
            radius: Tokens.ir
            color: blendMouse.containsMouse ? Qt.tint(Tokens.fieldBg, Tokens.hover) : Tokens.fieldBg
            border.width: 1; border.color: Tokens.fieldBorder
            Row {
                id: blendRow
                anchors.centerIn: parent
                spacing: 5
                Text { text: panel.current ? panel.current.blendName : ""; color: Tokens.fieldText; font.family: Tokens.font; font.pixelSize: Theme.fs(12) }
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.4; path: Icons.down; color: Tokens.fieldText }
            }
            property string command: "blend"
            MouseArea { id: blendMouse; anchors.fill: parent; hoverEnabled: true; onClicked: panel.blendClicked(blendButton) }
            Accessible.role: Accessible.ButtonMenu
            Accessible.name: qsTr("Blend mode: %1").arg(panel.current ? panel.current.blendName : "")
            HoverTip { target: blendButton; hovered: blendMouse.containsMouse; text: blendButton.Accessible.name }
        }
        Item {
            id: opTrack
            anchors.left: blendButton.right; anchors.leftMargin: 8
            anchors.right: opText.left; anchors.rightMargin: 8
            height: parent.height
            readonly property real frac: panel.current ? panel.current.opacity : 1
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width; height: 4; radius: Tokens.square ? 0 : 2
                color: Tokens.track
                border.width: Tokens.mono ? 1 : 0; border.color: Tokens.trackBorder
                Rectangle { width: parent.width * opTrack.frac; height: parent.height; radius: parent.radius; color: Tokens.accFill }
            }
            Rectangle {   // the knob, where the pointer is
                visible: opMouse.containsMouse || opMouse.pressed
                x: opTrack.width * opTrack.frac - 7; anchors.verticalCenter: parent.verticalCenter
                width: 14; height: 14; radius: Tokens.round ? 7 : 0
                color: "#FFFFFF"; border.width: 2; border.color: Tokens.accFill
            }
            MouseArea {
                id: opMouse
                anchors.fill: parent
                hoverEnabled: true
                function set(mx, done) {
                    if (!panel.current) return
                    PaintApp.setLayerOpacity(panel.current.index, Math.max(0, Math.min(1, Math.round(mx / width * 100) / 100)), done)
                }
                onPressed: (e) => set(e.x, false)
                onPositionChanged: (e) => { if (pressed) set(e.x, false) }
                onReleased: (e) => set(e.x, true)
            }
            Accessible.role: Accessible.Slider
            Accessible.name: qsTr("Opacity")
            HoverTip { target: opTrack; hovered: opMouse.containsMouse && !opMouse.pressed; text: qsTr("Opacity") }
        }
        Text {
            id: opText
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            text: Math.round((panel.current ? panel.current.opacity : 1) * 100) + "%"
            color: Tokens.sideText; font.family: Tokens.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        }
    }
}
