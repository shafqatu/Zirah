import QtQuick
import Zirah.Ui
import "AiPaint.js" as AiPaint

// The assistant in its room, as the boards draw it (AISetup, AIRecords): on
// the left what you can hand it, each through a door in the wall (solid green
// lines); on the right what it can never reach (dotted grey lines that stop
// at the wall with a red cross). The walls are the system's, not settings.
// Control Panel › AI Assistant, Security Center's AI engine card and
// Welcome's step 8 share it.
Item {
    id: walls
    property string inside: ""                // under "The assistant": the model, or Off
    property real roomW: 128
    property real roomH: Math.min(140, height - 8)
    property real tagH: 42
    property real tagW: Math.max(120, Math.min(170, (width - roomW - 52) / 2))
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var ai: AiPaint.ai(t, c)
    readonly property var tone: AiPaint.tones(t, c)
    readonly property var rm: AiPaint.room(t, c)
    readonly property real roomX: Math.round((width - roomW) / 2)
    readonly property real roomY: Math.round((height - roomH) / 2)
    implicitWidth: 500
    implicitHeight: 200

    readonly property var items: [
        { left: true, row: 0, kind: "ok", label: qsTr("What you type"), sub: qsTr("In Ask Professor") },
        { left: true, row: 1, kind: "ok", label: qsTr("What you hand it"), sub: qsTr("Selected text, a file") },
        { left: true, row: 2, kind: "ok", label: qsTr("Security questions"), sub: qsTr("When you ask why") },
        { left: false, row: 0, kind: "no", label: qsTr("The internet"), sub: qsTr("No network at all") },
        { left: false, row: 1, kind: "no", label: qsTr("Your files"), sub: qsTr("Only its model file") },
        { left: false, row: 2, kind: "no", label: qsTr("Other apps"), sub: qsTr("Or your screen") }]
    function tagY(row) { return Math.round(row * (height - tagH) / 2) }
    function doorY(row) { return Math.round(roomY + roomH * (row + 1) / 4) }

    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("The professor’s AI in its own room. It gets what you type, what you hand it and security questions. It can never reach the internet, your files, other apps or your screen.")

    // The lines, from each tag to the wall
    Canvas {
        id: lines
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.lineCap = "round"
            for (const it of walls.items) {
                const cy = walls.tagY(it.row) + walls.tagH / 2
                const dy = walls.doorY(it.row)
                const wx = it.left ? walls.roomX : walls.roomX + walls.roomW
                const x1 = it.left ? walls.tagW : walls.width - walls.tagW
                const x2 = it.kind === "no" ? (it.left ? wx - 16 : wx + 16) : wx
                const c1 = it.left ? x1 + 18 : x1 - 18, c2 = it.left ? x2 - 18 : x2 + 18
                ctx.beginPath()
                ctx.strokeStyle = it.kind === "ok" ? walls.tone.ok.fill : walls.rm.no
                ctx.lineWidth = it.kind === "ok" ? 2 : 1.5
                ctx.setLineDash(it.kind === "ok" ? [] : [1.3, 2.7])
                ctx.moveTo(x1, cy)
                ctx.bezierCurveTo(c1, cy, c2, dy, x2, dy)
                ctx.stroke()
                if (it.kind === "no") {            // a red cross at the wall
                    const cx = it.left ? wx - 9 : wx + 9
                    ctx.setLineDash([])
                    ctx.beginPath()
                    ctx.strokeStyle = walls.c.mono ? walls.c.text : walls.tone.bad.ink
                    ctx.lineWidth = 2.6
                    ctx.moveTo(cx - 4, dy - 4); ctx.lineTo(cx + 4, dy + 4)
                    ctx.moveTo(cx + 4, dy - 4); ctx.lineTo(cx - 4, dy + 4)
                    ctx.stroke()
                }
            }
        }
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        Connections { target: Theme; function onTChanged() { lines.requestPaint() } }
    }

    // The room: thick walls, centred on the room's edge, with a door for
    // each thing that may go in
    Rectangle {
        id: room
        x: walls.roomX - walls.rm.width / 2; y: walls.roomY - walls.rm.width / 2
        width: walls.roomW + walls.rm.width; height: walls.roomH + walls.rm.width
        radius: walls.c.square ? 0 : 18 + walls.rm.width / 2
        color: walls.rm.fill
        border.width: walls.rm.width
        border.color: walls.rm.wall
    }
    Repeater {
        model: walls.items.filter((it) => it.kind === "ok")
        delegate: Rectangle {
            required property var modelData
            readonly property real wx: modelData.left ? walls.roomX : walls.roomX + walls.roomW
            x: wx - walls.rm.width / 2 - 1; y: walls.doorY(modelData.row) - 8
            width: walls.rm.width + 2; height: 16
            color: walls.rm.fill
        }
    }
    Column {
        x: walls.roomX
        width: walls.roomW
        anchors.verticalCenter: room.verticalCenter
        spacing: 6
        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 48; height: 48
            FxIcon { id: pic; anchors.fill: parent; size: 48; iconId: "ai" }
            IconTile { visible: !pic.available; size: 48; path: AiPaint.icons.spark; fg: "#7E22CE"; bg: "#F3E8FF" }
        }
        Text {
            width: parent.width - 8; x: 4; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
            text: qsTr("The AI")
            color: walls.c.text; font.family: walls.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        }
        Text {
            visible: walls.inside !== ""
            width: parent.width - 8; x: 4; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight
            text: walls.inside
            color: walls.c.muted; font.family: walls.t.font; font.pixelSize: Theme.fs(10.5)
        }
    }

    // The tags
    Repeater {
        model: walls.items
        delegate: Rectangle {
            id: tag
            required property var modelData
            x: modelData.left ? 0 : walls.width - walls.tagW
            y: walls.tagY(modelData.row)
            width: walls.tagW; height: walls.tagH
            radius: walls.c.square ? 0 : 8
            color: walls.ai.card
            readonly property bool dashed: walls.c.mono && modelData.kind !== "ok"
            border.width: dashed ? 0 : 1
            border.color: walls.ai.cardBorder
            // Mono: what it can never reach has a dashed edge
            Canvas {
                visible: tag.dashed
                anchors.fill: parent
                onPaint: {
                    const ctx = getContext("2d"); ctx.reset()
                    ctx.strokeStyle = walls.c.text; ctx.lineWidth = 1; ctx.setLineDash([3, 3])
                    ctx.strokeRect(0.5, 0.5, width - 1, height - 1)
                }
            }
            // The classic themes' light inner edge
            Rectangle { visible: walls.ai.classic; x: 1; y: 1; width: parent.width - 2; height: 1; color: walls.t.bevelLight }
            Rectangle {
                id: dot
                x: 8; anchors.verticalCenter: parent.verticalCenter
                width: 22; height: 22; radius: walls.c.square ? 0 : 11
                readonly property bool ok: tag.modelData.kind === "ok"
                color: ok ? walls.tone.ok.soft : walls.tone.none.soft
                border.width: walls.c.mono ? 1 : 0; border.color: walls.c.text
                PathIcon {
                    anchors.centerIn: parent
                    size: 12; lineWidth: 2.6
                    color: dot.ok ? walls.tone.ok.ink : walls.c.muted
                    path: dot.ok ? AiPaint.icons.check : AiPaint.icons.cross
                }
            }
            Column {
                anchors.left: dot.right; anchors.leftMargin: 8
                anchors.right: parent.right; anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                // Narrow tags: the words shrink a little before they're cut
                Text { width: parent.width; fontSizeMode: Text.HorizontalFit; minimumPixelSize: Theme.fs(8.5); elide: Text.ElideRight; text: tag.modelData.label; color: walls.c.text; font.family: walls.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                Text { width: parent.width; fontSizeMode: Text.HorizontalFit; minimumPixelSize: Theme.fs(9); elide: Text.ElideRight; text: tag.modelData.sub; color: walls.c.muted; font.family: walls.t.font; font.pixelSize: Theme.fs(10.5) }
            }
        }
    }
}
