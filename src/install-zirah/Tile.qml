import QtQuick
import Zirah.Ui

// A card on the page: the theme's card colour and edge, the classic themes'
// light inner edge, Mono's outline. Children go inside, clipped.
Rectangle {
    id: tile
    default property alias content: inner.data
    property bool dashed: false
    property bool big: false                 // a card (radius r), not a tile (tileR)
    property color edge: Look.k.cardBorder
    property real edgeWidth: 1
    radius: big ? Look.k.r : Look.k.tileR
    color: dashed ? "transparent" : Look.k.card
    border.width: dashed ? 0 : edgeWidth
    border.color: edge
    // The classic themes' light inner edge (top and left)
    Rectangle { visible: Look.classic && !tile.dashed; x: tile.edgeWidth; y: tile.edgeWidth; width: parent.width - 2 * tile.edgeWidth; height: 1; color: Look.k.cardBevel }
    Rectangle { visible: Look.classic && !tile.dashed; x: tile.edgeWidth; y: tile.edgeWidth; width: 1; height: parent.height - 2 * tile.edgeWidth; color: Look.k.cardBevel }
    // A dashed edge (what isn't there yet)
    Canvas {
        id: dash
        visible: tile.dashed
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.strokeStyle = Look.k.dashed
            ctx.lineWidth = Look.mono ? 1 : 1.5
            ctx.setLineDash(Look.mono ? [3, 3] : [4, 3])
            const r = tile.radius, w = width - 1, h = height - 1
            ctx.beginPath()
            ctx.moveTo(0.75 + r, 0.75)
            ctx.lineTo(w - r, 0.75); if (r) ctx.arcTo(w, 0.75, w, 0.75 + r, r)
            ctx.lineTo(w, h - r); if (r) ctx.arcTo(w, h, w - r, h, r)
            ctx.lineTo(0.75 + r, h); if (r) ctx.arcTo(0.75, h, 0.75, h - r, r)
            ctx.lineTo(0.75, 0.75 + r); if (r) ctx.arcTo(0.75, 0.75, 0.75 + r, 0.75, r)
            ctx.stroke()
        }
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
        Connections { target: Look; function onKChanged() { dash.requestPaint() } }
    }
    Item {
        id: inner
        anchors.fill: parent
    }
}
