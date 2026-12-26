import QtQuick
import Zirah.Ui
import Zirah.Audio

// The equalizer's ten bands as handles on the curve they make (the
// filters' real response, from the player); drag a handle up or down.
Rectangle {
    id: eq
    property var player: AudioApp.player
    readonly property var bands: player.eqBands
    readonly property var freqs: player.eqFrequencies
    readonly property real topPad: 8
    readonly property real bottomPad: 22
    readonly property real span: height - topPad - bottomPad
    implicitHeight: 96
    radius: Tokens.square ? 0 : 8
    color: Tokens.sideCard
    border.width: 1; border.color: Tokens.sideCardBorder
    opacity: player.eqEnabled ? 1 : 0.5

    function xOf(f) { return 10 + (width - 20) * Math.log(f / 20) / Math.log(1000) }
    function yOf(db) { return topPad + span / 2 - Math.max(-12, Math.min(12, db)) / 12 * (span / 2) }

    // 0 dB, and a line for each band
    Rectangle { x: 10; width: parent.width - 20; y: eq.yOf(0); height: 1; color: Tokens.sideLine }
    Repeater {
        model: eq.freqs
        Rectangle {
            required property int index
            required property var modelData
            x: eq.xOf(modelData); y: eq.topPad; width: 1; height: eq.span
            color: Tokens.sideLine
        }
    }
    Canvas {
        id: curve
        anchors.fill: parent
        renderStrategy: Canvas.Immediate
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const pts = eq.player.eqCurve
            if (!pts || pts.length === 0) return
            ctx.beginPath()
            ctx.moveTo(eq.xOf(pts[0].f), eq.yOf(0))
            for (let i = 0; i < pts.length; ++i) ctx.lineTo(eq.xOf(pts[i].f), eq.yOf(pts[i].db))
            ctx.lineTo(eq.xOf(pts[pts.length - 1].f), eq.yOf(0))
            ctx.closePath()
            ctx.fillStyle = Tokens.mono ? "rgba(0,0,0,0.12)" : Qt.rgba(Tokens.sideAccent.r, Tokens.sideAccent.g, Tokens.sideAccent.b, 0.14)
            ctx.fill()
            ctx.beginPath()
            for (let i = 0; i < pts.length; ++i) {
                if (i === 0) ctx.moveTo(eq.xOf(pts[i].f), eq.yOf(pts[i].db))
                else ctx.lineTo(eq.xOf(pts[i].f), eq.yOf(pts[i].db))
            }
            ctx.lineWidth = 2
            ctx.strokeStyle = Tokens.sideAccent
            ctx.stroke()
        }
        Connections { target: eq.player; function onEqChanged() { curve.requestPaint() } }
        Component.onCompleted: requestPaint()
        onWidthChanged: requestPaint()
    }
    Repeater {
        model: eq.freqs
        Item {
            id: band
            required property int index
            required property var modelData
            x: eq.xOf(modelData) - 8
            y: eq.yOf(eq.bands[index] || 0) - 8
            width: 16; height: 16
            readonly property real db: eq.bands[index] || 0
            Accessible.role: Accessible.Slider
            Accessible.name: qsTr("%1 Hz").arg(modelData)
            // Its band and how much it lifts or lowers it
            HoverTip { target: band; hovered: bandMouse.containsMouse && !bandMouse.pressed; text: qsTr("%1 Hz").arg(band.modelData) + " · " + (band.db > 0 ? "+" : "") + band.db + " dB" }
            Rectangle {
                anchors.centerIn: parent
                width: 12; height: 12; radius: Tokens.square ? 0 : 6
                color: "#FFFFFF"
                border.width: 2; border.color: Tokens.sideAccent
            }
            MouseArea {
                id: bandMouse
                anchors.fill: parent
                anchors.margins: -4
                hoverEnabled: true
                cursorShape: Qt.SizeVerCursor
                enabled: eq.player.eqEnabled
                onPositionChanged: (e) => {
                    if (!pressed) return
                    const p = mapToItem(eq, e.x, e.y)
                    const db = Math.round(((eq.topPad + eq.span / 2 - p.y) / (eq.span / 2) * 12) * 2) / 2
                    eq.player.setEqBand(band.index, Math.max(-12, Math.min(12, db)))
                }
                onDoubleClicked: eq.player.setEqBand(band.index, 0)
            }
        }
    }
    Repeater {
        model: eq.freqs
        Text {
            required property var modelData
            x: eq.xOf(modelData) - width / 2
            y: eq.height - 17
            text: modelData >= 1000 ? (modelData / 1000) + "k" : modelData
            color: Tokens.sideMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(9.5)
        }
    }
}
