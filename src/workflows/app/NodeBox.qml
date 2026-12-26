import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// One box on the board: the app's icon and the action's name in its header,
// one line about its settings, and under it what a try or a run did. Plugs on
// its sides: in on the left, out on the right (an If has yes and no). The
// start is in the workflow's colour; Run a command is striped.
Item {
    id: box
    property var node: ({})
    property var board: null
    property bool selected: false
    property var foot: null          // {text, tone}
    property var badge: null         // {text, tone}
    property string hoverState: ""   // ok | bad: a wire being drawn over it
    property string starterKind: "start"
    property string workflowHue: Tokens.workflowHue
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool isStart: node.isStart === true
    readonly property bool hazard: node.hazard === true
    readonly property bool failed: foot !== null && foot.tone === "bad"
    readonly property color hue: isStart ? workflowHue : (node.group === "pictures" ? "#2563EB" : node.group === "pdf" ? "#DC2626" : node.group === "files" ? "#3B82F6" : node.group === "tell" ? "#F43F5E" : "#64748B")

    // "STARTS WHEN" over the start
    Text {
        visible: box.isStart
        y: -18
        text: qsTr("STARTS WHEN")
        color: box.c.muted; font.pixelSize: Theme.fs(10); font.weight: Font.Bold; font.letterSpacing: 0.6; font.family: box.t.font
    }
    // Shadow
    Rectangle {
        x: Tokens.hardShadow ? 2 : 0; y: Tokens.hardShadow ? 2 : 3
        width: parent.width; height: parent.height
        radius: Tokens.nodeRadius + 1
        color: Tokens.nodeShadow
        opacity: Tokens.hardShadow ? 1 : 0.9
    }
    Rectangle {
        id: body
        anchors.fill: parent
        radius: Tokens.nodeRadius
        color: Tokens.node
        clip: true
        border.width: box.selected || box.hoverState !== "" || box.failed || box.hazard ? 2 : 1
        border.color: box.hoverState === "ok" ? Tokens.ok : box.hoverState === "bad" ? Tokens.bad : box.selected ? (Tokens.mono ? Tokens.ink : box.t.accent)
                    : box.failed ? Tokens.bad : box.hazard ? Tokens.warn : Tokens.nodeEdge

        HazardStripes { visible: box.hazard; width: parent.width; height: 6 }
        Rectangle {
            id: head
            y: box.hazard ? 6 : 0
            width: parent.width; height: Math.max(30, titleText.implicitHeight + 10)
            color: box.isStart ? Tokens.deep(box.workflowHue) : box.hazard ? Tokens.hazardHead : Tokens.head(box.hue)
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Tokens.line }
            Row {
                x: 8; anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                FxIcon { visible: !box.isStart && (box.node.fx || "") !== ""; anchors.verticalCenter: parent.verticalCenter; iconId: box.node.fx || ""; size: 18 }
                PathIcon {
                    visible: box.isStart || (box.node.fx || "") === ""
                    anchors.verticalCenter: parent.verticalCenter
                    path: box.isStart ? Icons.starter(box.starterKind) : box.node.isIf ? Icons.diamond : Icons.bell
                    size: 15; lineWidth: 2.2
                    color: box.isStart || box.hazard ? Tokens.deepInk : Tokens.headInk(box.hue)
                }
                Text {
                    id: titleText
                    anchors.verticalCenter: parent.verticalCenter
                    width: box.width - 42
                    wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                    text: box.node.title || ""
                    color: box.isStart || box.hazard ? Tokens.deepInk : box.c.text
                    font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: box.t.font; lineHeight: 1.05
                }
            }
        }
        Text {
            x: 9; y: head.y + head.height + 6
            width: parent.width - 18
            height: parent.height - y - (box.foot ? 22 : 6)
            wrapMode: Text.Wrap; elide: Text.ElideRight
            text: box.node.sub || ""
            color: box.c.muted; font.pixelSize: Theme.fs(11); font.family: box.hazard ? box.t.font : box.t.font; lineHeight: 1.1
        }
        Row {
            visible: box.foot !== null
            x: 9; anchors.bottom: parent.bottom; anchors.bottomMargin: 7
            width: parent.width - 18
            spacing: 4
            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: box.foot && (box.foot.tone === "bad" || box.foot.tone === "warn") ? Icons.warn : box.foot && box.foot.tone === "ok" ? Icons.check : Icons.chevron; size: 12; lineWidth: 2.4; color: Tokens.toneInk(box.foot ? box.foot.tone : "none") }
            Text { anchors.verticalCenter: parent.verticalCenter; width: parent.width - 16; elide: Text.ElideRight; text: box.foot ? box.foot.text : ""; color: Tokens.toneInk(box.foot ? box.foot.tone : "none"); font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; font.family: box.t.font }
        }
    }

    // Moving it, picking it
    MouseArea {
        id: mover
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: pressed ? Qt.ClosedHandCursor : Qt.PointingHandCursor
        property point grab
        property bool moved: false
        onPressed: (m) => { grab = Qt.point(m.x, m.y); moved = false; box.board.editor.selected = box.node.id; box.board.cancelPick() }
        onPositionChanged: (m) => {
            if (!pressed || box.board.editor.viewOnly) return
            const p = mapToItem(box.parent, m.x, m.y)
            const nx = Math.max(0, Math.round((p.x - grab.x) / 10) * 10), ny = Math.max(0, Math.round((p.y - grab.y) / 10) * 10)
            if (!moved && Math.abs(nx - box.x) + Math.abs(ny - box.y) < 4) return
            moved = true
            const live = Object.assign({}, box.board.live)
            live[box.node.id] = { x: nx, y: ny }
            box.board.live = live
        }
        onReleased: {
            if (!moved) return
            const p = box.board.live[box.node.id]
            box.board.editor.moveNode(box.node.id, p.x, p.y)
            Qt.callLater(() => { const live = Object.assign({}, box.board.live); delete live[box.node.id]; box.board.live = live })
        }
        Accessible.role: Accessible.Button
        Accessible.name: (box.node.title || "") + ", " + (box.node.sub || "")
    }

    // Plugs: in on the left, out on the right
    Repeater {
        model: box.node.ins || []
        delegate: Rectangle {
            required property string modelData
            x: -7; y: 54 - 7
            width: 14; height: 14; radius: Tokens.square ? 0 : 7
            color: Tokens.kind(modelData)
            border.width: 2; border.color: box.hoverState === "ok" ? Tokens.ok : Tokens.node
        }
    }
    Repeater {
        model: box.node.outs || []
        delegate: Item {
            id: plug
            required property var modelData
            required property int index
            x: box.width - 12; y: modelData.y - 12
            width: 24; height: 24
            Rectangle {
                anchors.centerIn: parent
                width: plugMouse.containsMouse ? 16 : 14; height: width; radius: Tokens.square ? 0 : width / 2
                color: Tokens.kind(plug.modelData.kind)
                border.width: 2; border.color: Tokens.node
            }
            Text {
                visible: plug.modelData.label !== ""
                x: 18; y: plug.index === 0 ? -6 : 18
                text: plug.modelData.label
                color: box.c.muted; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold; font.family: box.t.font
            }
            MouseArea {
                id: plugMouse
                anchors.fill: parent
                hoverEnabled: true
                preventStealing: true
                cursorShape: Qt.CrossCursor
                onPressed: (m) => box.board.beginWire(box.node, plug.index)
                onPositionChanged: (m) => { if (pressed) box.board.moveWire(mapToItem(box.parent, m.x, m.y)) }
                onReleased: (m) => box.board.endWire(mapToItem(box.parent, m.x, m.y))
                Accessible.role: Accessible.Button
                Accessible.name: plug.modelData.label === "" ? qsTr("Plug out of %1").arg(box.node.title) : qsTr("%1 out of %2").arg(plug.modelData.label).arg(box.node.title)
            }
            HoverTip { target: plug; hovered: plugMouse.containsMouse && !plugMouse.pressed && box.board !== null && box.board.wire === null && !box.board.editor.viewOnly; text: qsTr("Drag to another box to join them") }
        }
    }

    // The red plug under it: where what didn't work goes (0.9.7). Shown
    // when the box is picked or hovered, or when it's wired
    Item {
        id: errPlug
        visible: box.node.errPlug === true && (box.node.errWired === true || box.selected || mover.containsMouse || errMouse.containsMouse)
                 && !(box.board && box.board.editor.viewOnly && box.node.errWired !== true)
        x: box.width / 2 - 12; y: box.height - 12
        width: 24; height: 24
        Rectangle {
            anchors.centerIn: parent
            width: errMouse.containsMouse ? 16 : 14; height: width
            radius: Tokens.square ? 0 : width / 2
            color: Tokens.mono ? Tokens.paper : Tokens.bad
            border.width: 2; border.color: Tokens.mono ? Tokens.ink : Tokens.node
            PathIcon { anchors.centerIn: parent; visible: Tokens.mono; path: Icons.cross; size: 8; lineWidth: 2.6; color: Tokens.ink }
        }
        HoverTip { target: errPlug; hovered: errMouse.containsMouse && !errMouse.pressed && box.board !== null && box.board.wire === null; text: qsTr("If it didn’t work") }
        MouseArea {
            id: errMouse
            anchors.fill: parent
            hoverEnabled: true
            preventStealing: true
            cursorShape: Qt.CrossCursor
            enabled: box.board !== null && !box.board.editor.viewOnly
            onPressed: (m) => box.board.beginWire(box.node, box.board.errPort)
            onPositionChanged: (m) => { if (pressed) box.board.moveWire(mapToItem(box.parent, m.x, m.y)) }
            onReleased: (m) => box.board.endWire(mapToItem(box.parent, m.x, m.y))
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("If %1 didn’t work").arg(box.node.title || "")
        }
    }
    // Tries again: how many times, on the box
    Rectangle {
        id: triesBadge
        visible: (box.node.tries || 0) > 0
        x: 8; y: box.height - 10
        width: triesRow.width + 10; height: 18
        radius: Tokens.square ? 0 : 9
        color: Tokens.node
        border.width: 1; border.color: Tokens.nodeEdge
        Row {
            id: triesRow
            anchors.centerIn: parent
            spacing: 3
            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Icons.refresh; size: 10; lineWidth: 2.4; color: box.c.muted }
            Text { anchors.verticalCenter: parent.verticalCenter; text: "×" + (box.node.tries || 0); color: box.c.muted; font.pixelSize: Theme.fs(10); font.weight: Font.Bold; font.family: box.t.font }
        }
        HoverHandler { id: triesHover }
        HoverTip { target: triesBadge; hovered: triesHover.hovered; text: qsTr("Tries again: %1").arg(box.node.tries || 0) }
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("Tries again: %1").arg(box.node.tries || 0)
    }

    // What a run counted
    Rectangle {
        visible: box.badge !== null
        anchors.right: parent.right; anchors.rightMargin: -9; y: -10
        width: Math.max(22, badgeText.implicitWidth + 12); height: 20
        radius: Tokens.square ? 0 : 10
        color: box.badge && box.badge.tone === "bad" ? Tokens.bad : Tokens.ok
        border.width: 2; border.color: Tokens.node
        Text { id: badgeText; anchors.centerIn: parent; text: box.badge ? box.badge.text : ""; color: Tokens.mono ? Tokens.paper : "#FFFFFF"; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.family: box.t.font }
    }
}
