import QtQuick
import Zirah.Ui

// A disk drawn as a bar: its parts side by side, each a share of the whole,
// with a label inside. In Mono, Windows' part is hatched and its label sits
// on white. Painted on a canvas, so the rounded ends stay clean without a GPU.
Item {
    id: bar
    // [{ f: share (0–1), color, label, hatch, pad (left padding) }]
    property var parts: []
    property real radius: Look.dsk.r
    property real labelSize: 11
    implicitHeight: 30
    readonly property real total: {
        let s = 0
        for (const p of parts) s += p.f
        return s > 0 ? s : 1
    }
    // Each part's left edge and width, in pixels
    readonly property var spans: {
        const out = []
        let x = 0
        for (const p of parts) {
            const w = width * p.f / total
            out.push({ x: x, w: w })
            x += w
        }
        return out
    }

    Canvas {
        id: canvas
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const r = Math.min(bar.radius, height / 2, width / 2)
            ctx.save()
            ctx.beginPath()
            ctx.moveTo(r, 0)
            ctx.arcTo(width, 0, width, height, r)
            ctx.arcTo(width, height, 0, height, r)
            ctx.arcTo(0, height, 0, 0, r)
            ctx.arcTo(0, 0, width, 0, r)
            ctx.closePath()
            ctx.clip()
            for (let i = 0; i < bar.parts.length; ++i) {
                const p = bar.parts[i], s = bar.spans[i]
                ctx.fillStyle = p.hatch ? Look.paper : p.color
                ctx.fillRect(s.x, 0, s.w + 0.5, height)
                if (p.hatch) {
                    ctx.save()
                    ctx.beginPath(); ctx.rect(s.x, 0, s.w, height); ctx.clip()
                    ctx.strokeStyle = Look.ink
                    ctx.lineWidth = 1.4
                    for (let x = s.x - height; x < s.x + s.w + height; x += 4) {
                        ctx.beginPath(); ctx.moveTo(x, height); ctx.lineTo(x + height, 0); ctx.stroke()
                    }
                    ctx.restore()
                }
            }
            ctx.restore()
            if (Look.mono) {
                ctx.strokeStyle = Look.ink
                ctx.lineWidth = 1
                ctx.beginPath()
                ctx.moveTo(r + 0.5, 0.5)
                ctx.arcTo(width - 0.5, 0.5, width - 0.5, height - 0.5, r)
                ctx.arcTo(width - 0.5, height - 0.5, 0.5, height - 0.5, r)
                ctx.arcTo(0.5, height - 0.5, 0.5, 0.5, r)
                ctx.arcTo(0.5, 0.5, width - 0.5, 0.5, r)
                ctx.closePath()
                ctx.stroke()
            }
        }
        Connections { target: bar; function onSpansChanged() { canvas.requestPaint() } function onPartsChanged() { canvas.requestPaint() } }
        Connections { target: Look; function onKChanged() { canvas.requestPaint() } }
        onHeightChanged: requestPaint()
    }
    // The labels
    Repeater {
        model: bar.parts
        delegate: Item {
            id: seg
            required property var modelData
            required property int index
            readonly property var span: bar.spans[index] || { x: 0, w: 0 }
            x: span.x; width: span.w; height: bar.height
            clip: true
            visible: (modelData.label || "") !== ""
            Rectangle {
                x: seg.modelData.pad !== undefined ? seg.modelData.pad : 10
                anchors.verticalCenter: parent.verticalCenter
                width: label.implicitWidth + (seg.modelData.hatch ? 8 : 0)
                height: label.implicitHeight + 2
                color: seg.modelData.hatch ? Look.paper : "transparent"
                Text {
                    id: label
                    anchors.centerIn: parent
                    text: seg.modelData.label || ""
                    color: Look.mono ? (seg.modelData.hatch ? Look.ink : Look.paper) : Look.dsk.winInk
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(bar.labelSize); font.weight: Font.DemiBold
                }
            }
        }
    }
}
