import QtQuick
import Zirah.Ui

// A disk drawn as a bar: its parts side by side, each a share of the whole,
// with a label inside. In Mono, Windows' part is hatched and its label sits
// on white. Painted on a canvas, so the rounded ends stay clean without a GPU.
// "Choose my own" adds patterns (Look.piece), a line between parts, labels
// in the middle and a padlock on Zirah's sealed copies.
Item {
    id: bar
    // [{ f: share (0–1), color, label, hatch, pad (left padding),
    //    pattern: stripes|lines|vlines|dots|grid (color2 drawn on color; stripes: band, every),
    //    ink (the label's colour), boxed (the label on paper), icon (a line icon before the label) }]
    property var parts: []
    property real radius: Look.dsk.r
    property real labelSize: 11
    property bool separators: false       // a line between parts
    property bool centered: false         // labels in the middle of their part
    readonly property color sepColor: Look.mono ? Look.ink : Look.dk ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(1, 1, 1, 0.9)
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
        // Turned round with the window for Urdu and Pashto, as the labels are
        // (a canvas is otherwise taken for a picture and turned back)
        property bool upright: false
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
                if (p.pattern) {
                    ctx.save()
                    ctx.beginPath(); ctx.rect(s.x, 0, s.w, height); ctx.clip()
                    ctx.strokeStyle = p.color2
                    ctx.fillStyle = p.color2
                    if (p.pattern === "stripes") {
                        ctx.lineWidth = p.band || 2
                        const every = p.every || 8
                        for (let x = s.x - height; x < s.x + s.w + height; x += every) {
                            ctx.beginPath(); ctx.moveTo(x, height); ctx.lineTo(x + height, 0); ctx.stroke()
                        }
                    } else if (p.pattern === "lines") {
                        ctx.lineWidth = 1
                        for (let y = 2.5; y < height; y += 4) { ctx.beginPath(); ctx.moveTo(s.x, y); ctx.lineTo(s.x + s.w, y); ctx.stroke() }
                    } else if (p.pattern === "vlines") {
                        ctx.lineWidth = 1
                        for (let x = s.x + 1.5; x < s.x + s.w; x += 3) { ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, height); ctx.stroke() }
                    } else if (p.pattern === "grid") {
                        ctx.lineWidth = 1
                        for (let y = 2.5; y < height; y += 4) { ctx.beginPath(); ctx.moveTo(s.x, y); ctx.lineTo(s.x + s.w, y); ctx.stroke() }
                        for (let x = s.x + 2.5; x < s.x + s.w; x += 4) { ctx.beginPath(); ctx.moveTo(x, 0); ctx.lineTo(x, height); ctx.stroke() }
                    } else if (p.pattern === "dots") {
                        for (let y = 2.5; y < height; y += 5)
                            for (let x = s.x + 2.5; x < s.x + s.w; x += 5) { ctx.beginPath(); ctx.arc(x, y, 1.1, 0, 2 * Math.PI); ctx.fill() }
                    }
                    ctx.restore()
                }
                if (bar.separators && i < bar.parts.length - 1) {
                    ctx.fillStyle = bar.sepColor
                    ctx.fillRect(s.x + s.w - 0.75, 0, 1.5, height)
                }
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
            readonly property bool boxed: modelData.hatch === true || modelData.boxed === true
            readonly property bool hasIcon: (modelData.icon || "") !== ""
            // A label that doesn't fit isn't cut: the part shows without it
            readonly property real wanted: (bar.centered ? 6 : (modelData.pad !== undefined ? modelData.pad : 10) + 4)
                                           + (hasIcon ? 16 + ((modelData.label || "") !== "" ? 4 : 0) : 0) + label.implicitWidth + (boxed ? 8 : 0)
            visible: ((modelData.label || "") !== "" || hasIcon) && wanted <= span.w
            Rectangle {
                x: bar.centered ? Math.max(0, (seg.width - width) / 2) : seg.modelData.pad !== undefined ? seg.modelData.pad : 10
                anchors.verticalCenter: parent.verticalCenter
                width: (seg.hasIcon ? 16 + (label.text !== "" ? 4 : 0) : 0) + label.implicitWidth + (seg.boxed ? 8 : 0)
                height: Math.max(16, label.implicitHeight + 2)
                color: seg.boxed ? Look.paper : "transparent"
                PathIcon {
                    visible: seg.hasIcon
                    x: seg.boxed ? 4 : 0; anchors.verticalCenter: parent.verticalCenter
                    size: 14; lineWidth: 2.4
                    path: seg.modelData.icon || ""
                    color: label.color
                }
                Text {
                    id: label
                    x: (seg.boxed ? 4 : 0) + (seg.hasIcon ? (text !== "" ? 20 : 16) : 0)
                    anchors.verticalCenter: parent.verticalCenter
                    text: seg.modelData.label || ""
                    color: seg.modelData.ink !== undefined && !seg.boxed ? seg.modelData.ink
                           : Look.mono ? (seg.boxed ? Look.ink : Look.paper) : Look.dsk.winInk
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(bar.labelSize); font.weight: Font.DemiBold
                }
            }
        }
    }
}
