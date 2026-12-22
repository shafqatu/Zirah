import QtQuick
import QtQuick.Window

// The Zirah mark: E, the round steel shield of a zirah (0.9.7, the user's "E
// with F"; before it the door shield). finish "blueSteel" (or metal: true) is
// the steel shield, as chosen from 40 px up and the shield made for small
// sizes below that (the files are made by branding/mark.py); otherwise the
// flat shield, drawn to the size given: a ring in ink, the field in accent
// with eight rays cut out of it, and the centre boss in ink.
Item {
    id: mark
    property int size: 24
    property bool metal: false
    property string finish: metal ? "blueSteel" : "flat"
    readonly property bool metallic: finish !== "flat"
    property color ink: "#0F172A"
    property color accent: "#2563EB"
    width: size; height: size

    Image {
        visible: mark.metallic
        anchors.fill: parent
        source: !mark.metallic ? "" : (mark.size < 40 ? "file:///usr/share/zirah/zirah-mark-small.svg"
                                                      : "file:///usr/share/zirah/zirah-mark-metal.svg")
        sourceSize: Qt.size(mark.size * Math.max(2, Screen.devicePixelRatio), mark.size * Math.max(2, Screen.devicePixelRatio))
        smooth: true
    }

    Canvas {
        id: flat
        visible: !mark.metallic
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d")
            const s = width / 100
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            ctx.scale(s, s)
            // (branding/mark.py's e_flat; a thicker ring when small)
            const ring = width < 26 ? 11 : (width < 50 ? 9.5 : 8)
            ctx.strokeStyle = mark.ink
            ctx.lineWidth = ring
            ctx.beginPath(); ctx.arc(50, 50, 48 - ring / 2, 0, Math.PI * 2); ctx.stroke()
            // The field, with the rays and a ring round the boss cut out of it
            const field = 48 - ring - (width < 26 ? 5 : 6)
            ctx.fillStyle = mark.accent
            ctx.beginPath(); ctx.arc(50, 50, field, 0, Math.PI * 2); ctx.fill()
            ctx.globalCompositeOperation = "destination-out"
            ctx.fillStyle = "#000"
            const tip = field - 3, half = width < 26 ? 6.5 : 5.4
            for (let k = 0; k < 8; k++) {
                const a = k * Math.PI / 4, r = k % 2 ? tip * 0.855 : tip   // the diagonals shorter
                const c = Math.cos(a), sn = Math.sin(a)
                ctx.beginPath()
                ctx.moveTo(50 + r * sn, 50 - r * c)
                ctx.lineTo(50 + half * c, 50 + half * sn)
                ctx.lineTo(50 - half * c, 50 - half * sn)
                ctx.closePath(); ctx.fill()
            }
            ctx.beginPath(); ctx.arc(50, 50, 10, 0, Math.PI * 2); ctx.fill()
            ctx.globalCompositeOperation = "source-over"
            // The centre boss
            ctx.fillStyle = mark.ink
            ctx.beginPath(); ctx.arc(50, 50, width < 26 ? 7 : 5.5, 0, Math.PI * 2); ctx.fill()
        }
        Connections { target: mark; function onInkChanged() { flat.requestPaint() } function onAccentChanged() { flat.requestPaint() } }
        onWidthChanged: requestPaint()
    }
}
