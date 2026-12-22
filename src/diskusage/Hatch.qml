import QtQuick

// Diagonal lines over a part Disks won't change (a locked one), as the
// design draws them; the dashed edge of empty space (dashed: true); or the
// swap part's dots (dots: true), as the installer draws it
Canvas {
    id: h
    property color line: Qt.rgba(1, 1, 1, 0.35)
    property bool dashed: false
    property bool dots: false
    property real leftRadius: 0          // the ruler's rounded ends
    property real rightRadius: 0
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onLineChanged: requestPaint()
    onDashedChanged: requestPaint()
    onDotsChanged: requestPaint()
    onPaint: {
        const ctx = getContext("2d")
        ctx.reset()
        // Kept inside the block's rounded corners
        const w0 = width, h0 = height, l = Math.min(leftRadius, h0 / 2), r = Math.min(rightRadius, h0 / 2)
        ctx.beginPath()
        ctx.moveTo(l, 0)
        ctx.lineTo(w0 - r, 0)
        if (r > 0) ctx.arcTo(w0, 0, w0, r, r)
        ctx.lineTo(w0, h0 - r)
        if (r > 0) ctx.arcTo(w0, h0, w0 - r, h0, r)
        ctx.lineTo(l, h0)
        if (l > 0) ctx.arcTo(0, h0, 0, h0 - l, l)
        ctx.lineTo(0, l)
        if (l > 0) ctx.arcTo(0, 0, l, 0, l)
        ctx.closePath()
        ctx.clip()
        if (dots) {
            // Rows 4 apart, every other row moved half a step
            ctx.fillStyle = line
            ctx.beginPath()
            for (let y = 2.5, odd = false; y < h0; y += 4, odd = !odd)
                for (let x = odd ? 4.5 : 2.5; x < w0; x += 4) {
                    ctx.moveTo(x + 0.9, y)
                    ctx.arc(x, y, 0.9, 0, 2 * Math.PI)
                }
            ctx.fill()
            return
        }
        ctx.strokeStyle = line
        ctx.beginPath()
        if (dashed) {
            // A dashed rectangle, its dashes 5 on 4 off
            ctx.lineWidth = 1.5
            const w = width - 1, ht = height - 1
            const edges = [[0.75, 0.75, w, 0.75], [w, 0.75, w, ht], [w, ht, 0.75, ht], [0.75, ht, 0.75, 0.75]]
            for (const e of edges) {
                const len = Math.hypot(e[2] - e[0], e[3] - e[1])
                for (let d = 0; d < len; d += 9) {
                    const a = d / len, b = Math.min(len, d + 5) / len
                    ctx.moveTo(e[0] + (e[2] - e[0]) * a, e[1] + (e[3] - e[1]) * a)
                    ctx.lineTo(e[0] + (e[2] - e[0]) * b, e[1] + (e[3] - e[1]) * b)
                }
            }
        } else {
            ctx.lineWidth = 2
            for (let x = -height; x < width + height; x += 6) {
                ctx.moveTo(x, height)
                ctx.lineTo(x + height, 0)
            }
        }
        ctx.stroke()
    }
}
