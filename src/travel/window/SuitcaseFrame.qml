import QtQuick
import Zirah.Ui

// The suitcase around what comes along: its handle, leather and stitching.
Item {
    id: bag
    default property alias content: inside.data
    readonly property real r: VirusLook.square ? 0 : 22
    Rectangle {
        x: (parent.width - width) / 2; y: 24; width: 144; height: 80
        radius: bag.r; color: "transparent"
        border.width: 9; border.color: TravelLook.bagLine
    }
    Rectangle {
        y: 66; width: parent.width; height: parent.height - 66
        radius: bag.r
        color: VirusLook.dk ? Qt.tint(Theme.c.bg, TravelLook.bagFill) : TravelLook.bagFill
        border.width: 4; border.color: TravelLook.bagLine
        // (stitches, drawn once)
        Canvas {
            id: stitches
            anchors.fill: parent; anchors.margins: 9
            readonly property color ink: TravelLook.stitch
            onInkChanged: requestPaint()
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onPaint: {
                const x = getContext("2d")
                x.reset()
                x.strokeStyle = ink; x.lineWidth = 1.5
                x.setLineDash([3, 2.2])
                const r = VirusLook.square ? 0 : 13, w = width - 1.5, h = height - 1.5
                x.beginPath()
                x.moveTo(r + 0.75, 0.75); x.arcTo(w, 0.75, w, h, r); x.arcTo(w, h, 0.75, h, r); x.arcTo(0.75, h, 0.75, 0.75, r); x.arcTo(0.75, 0.75, w, 0.75, r)
                x.closePath(); x.stroke()
            }
        }
        Item { id: inside; anchors.fill: parent; anchors.margins: 20 }
    }
}
