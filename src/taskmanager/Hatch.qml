import QtQuick

// Mono's hatching: thin diagonal lines of ink, as the design's
// repeating-linear-gradient(135deg, ink 0 1px, paper 1px 4px)
Canvas {
    id: hatch
    property color color: "black"
    property real step: 4
    onColorChanged: requestPaint()
    onWidthChanged: requestPaint()
    onHeightChanged: requestPaint()
    onPaint: {
        const g = getContext("2d")
        g.reset()
        g.strokeStyle = hatch.color
        g.lineWidth = 1
        g.beginPath()
        for (let d = -height; d < width + height; d += step) {
            g.moveTo(d, 0)
            g.lineTo(d + height, height)
        }
        g.stroke()
    }
}
