import QtQuick
import QtQuick.Shapes
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// Arranging the top bar on the bar itself (right-click the bar › Arrange the
// top bar…, or Control Panel › Appearance › Top bar › Arrange on the bar…;
// the canvas board "TopBarYourWay", 21 Dec 2026). Over the real bar lies a
// copy of it (BarZones.qml, arrange) where every item is outlined and can be
// dragged: along the bar, into the middle, or down onto the shelf to take it
// off. Start stays first and Power last (a pin); Security, the network and
// the lights that come and go stay on the bar (a lock). The shelf holds what
// isn't on the bar (drag one up, or click it), three bars to start from,
// and which lights may come and go. Every change is saved at once; Done
// ends, and "Your top bar is saved" offers Undo for a few seconds.
// Keys: Tab picks an item, ← → move it, Delete takes it off, Esc or Enter is Done.
// One window, so dragging never crosses from one surface to another.
Window {
    id: win
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint
    width: Screen.width
    height: 660
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray" || mono
    readonly property int barH: Shell.barHeight
    readonly property bool arranging: Shell.arrangingBar
    readonly property var layout: Shell.topBar.layout || BarItems.preset("own")
    // "Your top bar is saved" with Undo, after Done
    property bool saved: false
    // The bar as it was when arranging began, for Undo
    property var before: null
    property string picked: ""
    readonly property bool shown: arranging || saved

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorLeft | Layer.AnchorRight, -1, Layer.KeyboardNone, "zirah-arrange")
        presence.ready = true
        if (arranging) begin()
        updateInput()
    }
    Presence { id: presence; window: win; shown: win.shown }
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    onArrangingChanged: { if (arranging) begin(); updateInput() }
    onSavedChanged: updateInput()
    onWidthChanged: updateInput()
    function begin() {
        before = BarItems.copy(layout)
        saved = false
        picked = ""
        Qt.callLater(() => keys.forceActiveFocus())
    }
    function updateInput() {
        if (arranging) Layer.setInputRect(win, 0, 0, width, Math.min(height, shelf.y + shelf.height + 8))
        else if (saved) Layer.setInputRect(win, toast.x, toast.y, toast.width, toast.height)
        else Layer.setInputRect(win, 0, 0, 1, 1)
        Layer.setKeyboard(win, arranging ? Layer.KeyboardExclusive : Layer.KeyboardNone)
    }
    function apply(l) { Shell.setTopBar("layout", JSON.stringify(l)) }
    function done() {
        const changed = before !== null && !BarItems.same(before, layout)
        Shell.arrangeBar(false)
        saved = changed
        if (changed) savedTimer.restart()
    }
    function undo() {
        if (before !== null) apply(before)
        saved = false
    }
    Timer { id: savedTimer; interval: 8000; onTriggered: win.saved = false }

    // What isn't on the bar and could be: not a battery without one, nor the
    // professor when he is off
    readonly property var offBar: {
        const all = BarItems.startOwn.concat(BarItems.endOwn, BarItems.extras, Plugins.itemIds)
        return all.filter(k => !BarItems.onBar(layout, k)
                               && !(k === "bat" && Shell.battery.present !== true)
                               && !(k === "professor" && Shell.prefs["professor.show"] === false))
    }
    readonly property string preset: BarItems.presetOf(layout)

    // The items along the bar, for the keyboard (Tab and Shift+Tab), without Start and Power
    readonly property var movable: BarItems.all(layout).filter(k => BarItems.canMove(k))

    Item {
        anchors.fill: parent
        opacity: win.width > 1 && win.height > 1 ? 1 : 0   // see Popup.qml

        // ---- the bar's copy ----
        Item {
            id: barCopy
            visible: win.arranging
            width: parent.width
            height: win.barH
            Glass { kind: "bar"; anchors.fill: parent; shadow: false }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: win.t.barBorder }
            BarZones {
                id: zones
                anchors.fill: parent
                arrange: true
                layout: win.layout
                level: win.width >= 1600 ? 0 : win.width >= 1280 ? 1 : 2
                lifted: drag.moving ? drag.item : ""
                picked: win.picked
                hot: drag.moving && drag.hot !== null && drag.hot.zone !== "off" ? drag.hot : null
            }
        }

        // ---- which part of the bar is which ----
        component ZoneLabel: Rectangle {
            property string text
            property bool lit: false
            // a box to drop into (the middle, when the bar has no room for it)
            property bool target: false
            visible: win.arranging
            y: win.barH + 8
            width: label.implicitWidth + (target ? 64 : 16); height: target ? 26 : 20
            radius: win.square ? 0 : height / 2
            color: lit ? (win.mono ? "#000000" : Theme.c.accent) : (win.mono ? "#FFFFFF" : win.t.popSolid)
            border.width: win.mono || win.square ? 1 : 0
            border.color: "#000000"
            Shape {
                id: dash
                visible: parent.target && !parent.lit
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: win.mono ? "#000000" : Qt.alpha(win.t.text, 0.55)
                    strokeWidth: 1.2
                    strokeStyle: ShapePath.DashLine
                    dashPattern: [4, 3]
                    fillColor: "transparent"
                    PathRectangle { x: 0.6; y: 0.6; width: dash.width - 1.2; height: dash.height - 1.2; radius: win.square ? 0 : dash.height / 2 }
                }
            }
            Text {
                id: label
                anchors.centerIn: parent
                text: parent.text
                color: parent.lit ? "#FFFFFF" : win.t.text
                font.family: win.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
            }
        }
        // (the start is on the right in a language read from the right: its word says so)
        ZoneLabel { x: 10; text: Say.rightToLeft ? qsTr("Right") : qsTr("Left"); lit: drag.moving && drag.hot !== null && drag.hot.zone === "start" }
        ZoneLabel {
            id: midLabel
            target: zones.middleSqueezed
            x: target ? Math.round((win.width - width) / 2) : zones.middleBox.x + zones.middleBox.width / 2 - width / 2
            text: qsTr("Middle"); lit: drag.moving && drag.hot !== null && drag.hot.zone === "middle"
        }
        ZoneLabel { x: win.width - 10 - width; text: Say.rightToLeft ? qsTr("Left") : qsTr("Right"); lit: drag.moving && drag.hot !== null && drag.hot.zone === "end" }

        // ---- the shelf ----
        Item {
            id: shelf
            visible: win.arranging
            width: Math.min(780, win.width - 40)
            height: shelfCol.implicitHeight + 36
            x: Math.round((win.width - width) / 2)
            y: win.barH + 40
            onHeightChanged: win.updateInput()
            readonly property bool dropping: drag.moving && drag.hot !== null && drag.hot.zone === "off"
            Glass { kind: "pop"; anchors.fill: parent }
            Rectangle {
                visible: shelf.dropping
                anchors.fill: parent
                radius: win.t.popRadius
                color: "transparent"
                border.width: 2
                border.color: win.mono ? "#000000" : Theme.c.accent
            }
            Column {
                id: shelfCol
                x: 18; y: 18
                width: parent.width - 36
                spacing: 14

                Column {
                    width: parent.width
                    spacing: 3
                    Text {
                        text: qsTr("Arrange the top bar")
                        color: win.t.text
                        font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        text: qsTr("Drag items along the bar, into the middle, or down here to take them off. Pinned items stay at the ends; locked ones stay on the bar.")
                        color: win.t.muted
                        font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        wrapMode: Text.Wrap
                    }
                    // No room on the bar for everything even at its tightest: the
                    // items that went into its » menu carry a » above (BarZones.qml,
                    // TopBar.movedOff)
                    Text {
                        visible: BarItems.movedOff.length > 0
                        width: parent.width
                        text: qsTr("No room for the items marked »: they’re in the » menu beside the power button.")
                        color: win.t.text
                        font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                    }
                }

                // Three bars to start from, drawn small
                Column {
                    width: parent.width
                    spacing: 6
                    Text { text: qsTr("Start from"); color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Row {
                        spacing: 8
                        Repeater {
                            model: [{ key: "own", label: qsTr("Zirah’s own") }, { key: "clock", label: qsTr("Clock in the middle") }, { key: "basics", label: qsTr("Just the basics") }]
                            delegate: Rectangle {
                                id: tile
                                required property var modelData
                                readonly property bool on: win.preset === modelData.key
                                readonly property var l: BarItems.preset(modelData.key)
                                width: Math.min(170, (shelfCol.width - 16) / 3); height: 60
                                radius: win.square ? 0 : 8
                                color: on ? (win.mono ? "#FFFFFF" : Qt.alpha(Theme.c.accent, 0.12)) : (tileMouse.containsMouse ? win.t.hover : "transparent")
                                border.width: on ? 2 : 1
                                border.color: on ? (win.mono ? "#000000" : Theme.c.accent) : Qt.alpha(win.t.text, win.mono ? 1 : 0.18)
                                Accessible.role: Accessible.RadioButton
                                Accessible.name: modelData.label
                                Accessible.checked: on
                                // The bar in miniature: a block per item, the middle in the middle
                                Rectangle {
                                    id: mini
                                    x: 10; y: 10
                                    width: parent.width - 20; height: 16
                                    radius: win.square ? 0 : 3
                                    color: win.t.barSolid
                                    border.width: 1
                                    border.color: win.mono || win.square ? "#000000" : Qt.alpha(win.t.text, 0.15)
                                    readonly property real unit: (width - 8) / 24
                                    Row {
                                        x: 3; anchors.verticalCenter: parent.verticalCenter
                                        spacing: 1.5
                                        Repeater { model: tile.l.start; delegate: Rectangle { required property string modelData; width: mini.unit; height: 6; radius: 1; color: modelData === "start" ? (win.mono ? "#000000" : Theme.c.accent) : Qt.alpha(win.t.barText, 0.55) } }
                                    }
                                    Row {
                                        anchors.centerIn: parent
                                        spacing: 1.5
                                        Repeater { model: tile.l.middle; delegate: Rectangle { required property string modelData; width: mini.unit * 3; height: 6; radius: 1; color: win.mono ? "#000000" : Theme.c.accent } }
                                    }
                                    Row {
                                        anchors.right: parent.right; anchors.rightMargin: 3; anchors.verticalCenter: parent.verticalCenter
                                        spacing: 1.5
                                        Repeater { model: tile.l.end; delegate: Rectangle { required property string modelData; width: modelData === "clock" ? mini.unit * 2.2 : mini.unit * 0.8; height: 6; radius: 1; color: Qt.alpha(win.t.barText, 0.55) } }
                                    }
                                }
                                Text {
                                    x: 10; y: 34
                                    width: parent.width - 20
                                    text: tile.modelData.label
                                    color: win.t.text
                                    font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: tile.on ? Font.DemiBold : Font.Normal
                                    elide: Text.ElideRight
                                }
                                MouseArea {
                                    id: tileMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: Shell.setTopBar("preset", tile.modelData.key)
                                }
                            }
                        }
                    }
                }

                // What isn't on the bar: drag one up, or click it to put it back where it goes
                Column {
                    width: parent.width
                    spacing: 6
                    Text { text: qsTr("Not on the bar: drag one up"); color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Text {
                        visible: win.offBar.length === 0
                        text: qsTr("Everything is on the bar.")
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Flow {
                        id: tray
                        width: parent.width
                        spacing: 8
                        Repeater {
                            id: trayRep
                            model: win.offBar
                            delegate: Rectangle {
                                id: trayTile
                                required property string modelData
                                readonly property string item: modelData
                                width: 84; height: 64
                                radius: win.square ? 0 : 8
                                color: trayMouse.containsMouse ? win.t.hover : (win.mono ? "#FFFFFF" : Qt.alpha(win.t.text, 0.04))
                                border.width: 1
                                border.color: Qt.alpha(win.t.text, win.mono ? 1 : 0.16)
                                opacity: drag.moving && drag.item === modelData ? 0.35 : 1
                                Accessible.role: Accessible.Button
                                Accessible.name: qsTr("Put %1 on the bar").arg(BarItems.name(modelData))
                                PathIcon {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    y: 10
                                    size: 20
                                    color: win.t.text
                                    path: BarItems.iconOf(trayTile.modelData)
                                }
                                Text {
                                    x: 4; y: 36
                                    width: parent.width - 8
                                    horizontalAlignment: Text.AlignHCenter
                                    text: BarItems.name(trayTile.modelData)
                                    color: win.t.text
                                    font.family: win.t.font; font.pixelSize: Theme.fs(11)
                                    wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                                    lineHeight: 0.9
                                }
                                // (hover only: the drag above takes the press)
                                MouseArea { id: trayMouse; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.NoButton; cursorShape: Qt.OpenHandCursor }
                            }
                        }
                    }
                }

                // Which lights may come and go; the locked ones always show
                Column {
                    width: parent.width
                    spacing: 6
                    Text {
                        width: parent.width
                        text: qsTr("Lights that come and go (they show only while something happens, together in one place)")
                        color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        wrapMode: Text.Wrap
                    }
                    Flow {
                        width: parent.width
                        spacing: 6
                        Repeater {
                            model: BarItems.lights()
                            delegate: Rectangle {
                                id: chip
                                required property var modelData
                                readonly property bool on: modelData.locked || (Shell.topBar.lightsOff || []).indexOf(modelData.id) < 0
                                width: chipRow.implicitWidth + 16; height: 28
                                radius: win.square ? 0 : 14
                                color: chipMouse.containsMouse && !modelData.locked ? win.t.hover : (win.mono ? "#FFFFFF" : Qt.alpha(win.t.text, 0.04))
                                border.width: 1
                                border.color: Qt.alpha(win.t.text, win.mono ? 1 : 0.16)
                                Accessible.role: Accessible.CheckBox
                                Accessible.name: modelData.name + (modelData.locked ? " · " + qsTr("always shows") : "")
                                Accessible.checked: on
                                Row {
                                    id: chipRow
                                    x: 8; anchors.verticalCenter: parent.verticalCenter
                                    spacing: 6
                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 15; height: 15
                                        radius: win.square ? 0 : 4
                                        color: chip.on && !chip.modelData.locked ? (win.mono ? "#000000" : Theme.c.accent) : "transparent"
                                        border.width: chip.on && !chip.modelData.locked ? 0 : 1
                                        border.color: Qt.alpha(win.t.text, win.mono ? 1 : 0.5)
                                        PathIcon {
                                            anchors.centerIn: parent
                                            visible: chip.on
                                            size: 11
                                            lineWidth: 2.6
                                            color: chip.modelData.locked ? win.t.text : "#FFFFFF"
                                            path: chip.modelData.locked ? BarItems.icons.lock : "M5 12.5l4.5 4.5L19 7.5"
                                        }
                                    }
                                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; color: win.t.text; path: chip.modelData.icon }
                                    Text { anchors.verticalCenter: parent.verticalCenter; text: chip.modelData.name; color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
                                }
                                MouseArea {
                                    id: chipMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    enabled: !chip.modelData.locked
                                    cursorShape: Qt.PointingHandCursor
                                    onClicked: Shell.setTopBar("light." + chip.modelData.id, chip.on ? "off" : "on")
                                }
                                // A locked one: what its lock means (its MouseArea is off)
                                HoverHandler { id: chipHover; enabled: chip.modelData.locked }
                                HoverTip { target: chip; hovered: chipHover.hovered && chip.modelData.locked; text: chip.modelData.name + " · " + qsTr("always shows") }
                            }
                        }
                    }
                }

                Item {
                    width: parent.width
                    height: 34
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - buttons.width - 12
                        text: qsTr("Keys: Tab picks · ← → move · Delete takes off · Esc")
                        color: win.t.muted
                        font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
                        elide: Text.ElideRight
                    }
                    Row {
                        id: buttons
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        PushButton { text: qsTr("Back to Zirah’s order"); onClicked: Shell.setTopBar("preset", "own") }
                        PushButton {
                            id: doneButton
                            text: qsTr("Done"); primary: true; onClicked: win.done()
                            HoverHandler { id: doneHover }
                            HoverTip { target: doneButton; hovered: doneHover.hovered; text: qsTr("Done") + " (Esc)" }
                        }
                    }
                }
            }
        }

        // ---- after Done ----
        Item {
            id: toast
            visible: win.saved
            width: Math.min(480, win.width - 40); height: 46
            x: Math.round((win.width - width) / 2)
            y: win.barH + 10
            Glass { kind: "pop"; anchors.fill: parent }
            Text {
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 32 - undoButton.width
                text: qsTr("Your top bar is saved. Only you see it this way.")
                color: win.t.text
                font.family: win.t.font; font.pixelSize: Theme.fs(13)
                elide: Text.ElideRight
            }
            PushButton { id: undoButton; anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Undo"); onClicked: win.undo() }
        }

        // ---- dragging, over everything; a press elsewhere goes through ----
        MouseArea {
            id: drag
            anchors.fill: parent
            enabled: win.arranging
            preventStealing: true
            property string item: ""
            property bool fromShelf: false
            property bool moving: false
            property var hot: null
            property point grab: Qt.point(0, 0)
            property point at: Qt.point(0, 0)
            cursorShape: moving ? Qt.ClosedHandCursor : Qt.ArrowCursor
            function trayAt(x, y) {
                for (let i = 0; i < trayRep.count; ++i) {
                    const tile = trayRep.itemAt(i)
                    if (!tile) continue
                    const q = tile.mapToItem(drag, 0, 0)
                    if (x >= q.x && x < q.x + tile.width && y >= q.y && y < q.y + tile.height) return tile.item
                }
                return ""
            }
            onPressed: (m) => {
                let what = m.y < win.barH ? zones.itemAt(m.x, m.y) : ""
                fromShelf = false
                if (what !== "" && !BarItems.canMove(what)) what = ""
                if (what === "" && m.y >= shelf.y) { what = trayAt(m.x, m.y); fromShelf = what !== "" }
                if (what === "") { m.accepted = false; return }
                item = what
                moving = false
                grab = Qt.point(m.x, m.y)
                at = grab
                if (!fromShelf) win.picked = what
            }
            onPositionChanged: (m) => {
                if (item === "") return
                at = Qt.point(m.x, m.y)
                if (!moving && Math.abs(m.x - grab.x) + Math.abs(m.y - grab.y) < 5) return
                moving = true
                const shelfHit = m.x >= shelf.x && m.x < shelf.x + shelf.width && m.y >= shelf.y - 10 && m.y < shelf.y + shelf.height
                if (midLabel.target && m.x >= midLabel.x - 10 && m.x < midLabel.x + midLabel.width + 10
                        && m.y >= midLabel.y - 6 && m.y < midLabel.y + midLabel.height + 6) hot = { zone: "middle", index: 0 }
                else if (m.y < win.barH + 14) hot = zones.dropAt(m.x)
                else if (shelfHit && !fromShelf && BarItems.canLeave(item)) hot = { zone: "off" }
                else hot = null
            }
            onReleased: {
                if (item !== "") {
                    if (moving && hot !== null) win.apply(BarItems.moved(win.layout, item, hot.zone === "off" ? "" : hot.zone, hot.index || 0))
                    // A click on the shelf puts it back where it goes
                    else if (!moving && fromShelf) Shell.setTopBar("show." + item, "on")
                }
                item = ""; hot = null; moving = false
            }
            onCanceled: { item = ""; hot = null; moving = false }
        }

        // The item following the pointer
        Rectangle {
            visible: drag.moving
            x: drag.at.x - width / 2
            y: drag.at.y - height / 2
            width: ghost.implicitWidth + 8; height: win.barH - 4
            radius: win.square ? 0 : 7
            color: win.t.barSolid
            border.width: 2
            border.color: win.mono ? "#000000" : Theme.c.accent
            BarPicture { id: ghost; anchors.centerIn: parent; item: drag.item; sz: zones.sz }
        }
    }

    // ---- the keys ----
    Item {
        id: keys
        focus: true
        Keys.onEscapePressed: win.done()
        Keys.onReturnPressed: win.done()
        Keys.onEnterPressed: win.done()
        Keys.onTabPressed: {
            const list = win.movable
            if (!list.length) return
            const i = list.indexOf(win.picked)
            win.picked = list[(i + 1) % list.length]
        }
        Keys.onBacktabPressed: {
            const list = win.movable
            if (!list.length) return
            const i = list.indexOf(win.picked)
            win.picked = list[(i <= 0 ? list.length : i) - 1]
        }
        Keys.onLeftPressed: if (win.picked !== "") win.apply(BarItems.stepped(win.layout, win.picked, Say.rightToLeft))
        Keys.onRightPressed: if (win.picked !== "") win.apply(BarItems.stepped(win.layout, win.picked, !Say.rightToLeft))
        Keys.onDeletePressed: if (win.picked !== "" && BarItems.canLeave(win.picked)) { win.apply(BarItems.moved(win.layout, win.picked, "", 0)); win.picked = "" }
    }
}
