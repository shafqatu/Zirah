import QtQuick
import Zirah.Ui
import Zirah.Store

// An app in its room, as on the board: what it gets on the left (solid
// green lines), what asks first or stays walled off on the right (dashed
// amber, dotted grey with a red cross at the wall), and holes it would make
// (a thick red line through a gap in the wall). Built from wallsFrom()'s six
// items.
Item {
    id: draw
    property var items: []
    property string appName: ""
    property string icon: ""
    property string appId: ""
    property bool opened: false
    property real roomW: 140
    property real roomH: 176
    property real tagW: Math.min(176, (width - roomW - 70) / 2)
    property real tagH: 42
    readonly property var leftItems: items.filter(i => i.side === "L")
    readonly property var rightItems: items.filter(i => i.side === "R")
    readonly property real roomX: (width - roomW) / 2
    readonly property real roomY: (height - roomH) / 2
    readonly property color wall: Look.mono ? "#000000" : (Look.dark ? "#71717A" : (Look.classic ? "#5E6373" : "#94A3B8"))

    function tagY(i, n) { return n <= 1 ? (height - tagH) / 2 : 2 + i * (height - tagH - 4) / (n - 1) }
    function entryY(i, n) { return n <= 1 ? roomY + roomH / 2 : roomY + 28 + i * (roomH - 56) / (n - 1) }
    function inkOf(kind) {
        if (Look.mono) return "#000000"
        return kind === "ok" ? Look.tone("ok").fill : kind === "ask" ? Look.tone("warn").fill : kind === "open" ? Look.tone("bad").fill : (Look.dark ? Qt.rgba(1, 1, 1, 0.35) : "#94A3B8")
    }

    Canvas {
        id: lines
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d"); ctx.reset()
            const sides = [[draw.leftItems, true], [draw.rightItems, false]]
            for (const [list, isLeft] of sides) {
                for (let i = 0; i < list.length; i++) {
                    const it = list[i]
                    const x0 = isLeft ? draw.tagW : draw.width - draw.tagW
                    const y0 = draw.tagY(i, list.length) + draw.tagH / 2
                    const x1 = isLeft ? draw.roomX : draw.roomX + draw.roomW
                    const y1 = draw.entryY(i, list.length)
                    const mx = (x0 + x1) / 2
                    ctx.beginPath()
                    ctx.strokeStyle = draw.inkOf(it.kind)
                    ctx.lineCap = "round"
                    ctx.lineWidth = it.kind === "open" ? 4 : (it.kind === "no" ? 1.5 : 2)
                    ctx.setLineDash(it.kind === "ask" ? [5, 4] : it.kind === "no" ? [2, 4] : [])
                    ctx.moveTo(x0, y0)
                    const stop = it.kind === "no" ? (isLeft ? x1 - 9 : x1 + 9) : (it.kind === "open" ? (isLeft ? x1 + 10 : x1 - 10) : x1)
                    ctx.bezierCurveTo(mx, y0, mx, y1, stop, y1)
                    ctx.stroke()
                    ctx.setLineDash([])
                    if (it.kind === "no") {   // a red cross at the wall
                        const cx = isLeft ? x1 - 9 : x1 + 9
                        ctx.beginPath()
                        ctx.strokeStyle = Look.mono ? "#000000" : Look.tone("bad").fill
                        ctx.lineWidth = 2.6
                        ctx.moveTo(cx - 4, y1 - 4); ctx.lineTo(cx + 4, y1 + 4)
                        ctx.moveTo(cx + 4, y1 - 4); ctx.lineTo(cx - 4, y1 + 4)
                        ctx.stroke()
                    }
                }
            }
        }
        Connections { target: draw; function onItemsChanged() { lines.requestPaint() } function onWidthChanged() { lines.requestPaint() } function onHeightChanged() { lines.requestPaint() } }
        Connections { target: Theme; function onTChanged() { lines.requestPaint() } }
    }

    // The room: thick walls, with gaps where a hole goes through
    Rectangle {
        id: room
        x: draw.roomX; y: draw.roomY
        width: draw.roomW; height: draw.roomH
        radius: Look.square ? 0 : 16
        color: Look.mono ? "#FFFFFF" : (Look.dark ? "#27272B" : (Look.unix ? "#D3D6DE" : "#FFFFFF"))
        border.width: Look.mono ? 3 : 5
        border.color: draw.wall
        Repeater {
            model: draw.leftItems.map((it, i) => ({ kind: it.kind, i: i, n: draw.leftItems.length, isLeft: true }))
                .concat(draw.rightItems.map((it, i) => ({ kind: it.kind, i: i, n: draw.rightItems.length, isLeft: false })))
                .filter(g => g.kind === "open")
            delegate: Rectangle {
                required property var modelData
                width: 7; height: 12
                x: modelData.isLeft ? -1 : room.width - 6
                y: draw.entryY(modelData.i, modelData.n) - draw.roomY - 6
                color: room.color
            }
        }
        Column {
            anchors.centerIn: parent
            width: parent.width - 16
            spacing: 5
            AppTile { anchors.horizontalCenter: parent.horizontalCenter; size: 44; icon: draw.icon; appId: draw.appId; name: draw.appName }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                   text: draw.appName; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter
                   text: draw.opened ? qsTr("walls opened") : qsTr("in its own walls")
                   color: draw.opened && !Look.mono ? Look.tone("bad").ink : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
        }
    }

    // The tags
    Repeater {
        model: draw.leftItems.map((it, i) => Object.assign({ i: i, n: draw.leftItems.length, isLeft: true }, it))
            .concat(draw.rightItems.map((it, i) => Object.assign({ i: i, n: draw.rightItems.length, isLeft: false }, it)))
        delegate: Rectangle {
            id: tag
            required property var modelData
            x: modelData.isLeft ? 0 : draw.width - draw.tagW
            y: draw.tagY(modelData.i, modelData.n)
            width: draw.tagW; height: draw.tagH
            radius: Look.ir
            readonly property bool hole: modelData.kind === "open"
            color: hole ? (Look.mono ? "#FFFFFF" : Look.tone("warn").soft) : Look.cardSolid
            border.width: hole && Look.mono ? 2 : 1
            border.color: hole ? (Look.mono ? "#000000" : Look.rgba(Look.tone("warn").fill, 0.6)) : Look.cardBorder
            Rectangle {
                id: dot
                x: 8; anchors.verticalCenter: parent.verticalCenter
                width: 22; height: 22; radius: Look.square ? 0 : 11
                readonly property var tone: Look.tone(({ ok: "ok", ask: "warn", open: "warn", no: "none" })[tag.modelData.kind] || "none")
                color: tone.soft
                border.width: Look.mono ? 1 : 0; border.color: "#000000"
                PathIcon {
                    anchors.centerIn: parent
                    size: 12; lineWidth: 2.6
                    color: tag.modelData.kind === "no" ? Theme.c.muted : dot.tone.ink
                    path: ({ ok: Look.icons.check, ask: "M9.5 9a2.5 2.5 0 1 1 3.5 2.3c-.6.3-1 .9-1 1.6V14 M12 17.5h.01", no: Look.icons.x, open: "M12 5v9 M12 18.5h.01" })[tag.modelData.kind]
                }
            }
            Column {
                anchors.left: dot.right; anchors.leftMargin: 8
                anchors.right: parent.right; anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                Text { width: parent.width; elide: Text.ElideRight; text: tag.modelData.label; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                Text { width: parent.width; elide: Text.ElideRight; text: tag.modelData.sub
                       color: tag.hole && !Look.mono ? Look.tone("warn").ink : Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
            }
            Accessible.role: Accessible.StaticText
            Accessible.name: modelData.label + ": " + modelData.sub
        }
    }
}
