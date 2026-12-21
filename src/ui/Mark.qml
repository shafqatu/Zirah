import QtQuick
import QtQuick.Window

// The Zirah mark: the door shield (21 Dec 2026), today's vault door set in a
// riveted shield. finish "blueSteel" (or metal: true) is the shiny steel shield
// for large sizes, "rust" the rusted-iron look; otherwise the flat shield in
// ink with the door in accent, drawn to the size given (the files are made
// by branding/mark.py). "steelGold", the old vault door's finish, now gives
// the steel shield.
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
        source: !mark.metallic ? "" : (mark.finish === "rust" ? "file:///usr/share/zirah/zirah-mark-rust.svg"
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
            const k = width < 26 ? 1.55 : (width < 50 ? 1.2 : 1)
            // The shield's outline (branding/mark.py's OUT), drawn a little
            // inside so the stroke stays within the square
            ctx.lineWidth = 6.5 * k
            ctx.lineJoin = "round"
            ctx.strokeStyle = mark.ink
            ctx.beginPath()
            ctx.moveTo(50, 5 + 2.5 * k); ctx.lineTo(87 - 2.5 * k, 15.5 + 1.5 * k); ctx.lineTo(87 - 2.5 * k, 46)
            ctx.bezierCurveTo(87 - 2.5 * k, 70.5, 70.5, 86.5 - 1.5 * k, 50, 96 - 3 * k)
            ctx.bezierCurveTo(29.5, 86.5 - 1.5 * k, 13 + 2.5 * k, 70.5, 13 + 2.5 * k, 46)
            ctx.lineTo(13 + 2.5 * k, 15.5 + 1.5 * k); ctx.closePath(); ctx.stroke()
            // Six bolts around the door (only when there is room)
            if (width >= 40) {
                ctx.fillStyle = mark.ink
                for (let i = 0; i < 6; i++) {
                    const a = (-90 + i * 60) * Math.PI / 180
                    ctx.beginPath(); ctx.arc(50 + 19 * Math.cos(a), 48 + 19 * Math.sin(a), 2.2, 0, Math.PI * 2); ctx.fill()
                }
            }
            // The door, with the handle cut out of it when there is room
            const r = width >= 40 ? 12.5 : 18
            ctx.fillStyle = mark.accent
            ctx.beginPath(); ctx.arc(50, 48, r, 0, Math.PI * 2); ctx.fill()
            ctx.globalCompositeOperation = "destination-out"
            ctx.lineCap = "round"
            ctx.strokeStyle = "#000"
            ctx.fillStyle = "#000"
            const h = r / 25                       // the handle, scaled to the door
            ctx.lineWidth = 5 * k * h
            for (const deg of [-90, 30, 150]) {
                const a = deg * Math.PI / 180
                ctx.beginPath(); ctx.moveTo(50 + 5 * h * Math.cos(a), 48 + 5 * h * Math.sin(a)); ctx.lineTo(50 + 15 * h * Math.cos(a), 48 + 15 * h * Math.sin(a)); ctx.stroke()
                ctx.beginPath(); ctx.arc(50 + 17 * h * Math.cos(a), 48 + 17 * h * Math.sin(a), 4 * h * Math.max(1, k * 0.8), 0, Math.PI * 2); ctx.fill()
            }
            ctx.beginPath(); ctx.arc(50, 48, 4.5 * h * Math.max(1, k * 0.8), 0, Math.PI * 2); ctx.fill()
            ctx.globalCompositeOperation = "source-over"
        }
        Connections { target: mark; function onInkChanged() { flat.requestPaint() } function onAccentChanged() { flat.requestPaint() } }
        onWidthChanged: requestPaint()
    }
}
