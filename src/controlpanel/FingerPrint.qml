import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// A drawn fingerprint (canvas board "Fingerprints"): ridges from the middle
// out; the first `done` of `count` in the accent, the rest faint. It fills in
// ridge by ridge as the reader takes touches. Only a picture: no print is
// ever shown, Zirah never has one.
Item {
    id: fp
    property int count: 13
    property int done: 0
    property color onInk: "#9333EA"
    property color offInk: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.13)
    property real lineWidth: 2.2
    implicitWidth: 236; implicitHeight: 236

    function r1(v) { return Math.round(v * 10) / 10 }
    readonly property var ridges: {
        const cx = width / 2, cy = height * 0.525, s = Math.min(width, height) / 236 * 5.4, n = count
        const P = (rx, ry, a) => [r1(cx + rx * Math.cos(a * Math.PI / 180)), r1(cy + ry * Math.sin(a * Math.PI / 180))]
        const arc = (rx, ry, a1, a2) => { const p1 = P(rx, ry, a1), p2 = P(rx, ry, a2)
            return "M" + p1.join(" ") + " A" + r1(rx) + " " + r1(ry) + " 0 " + (a2 - a1 > 180 ? 1 : 0) + " 1 " + p2.join(" ") }
        const out = []
        for (let i = 0; i < n; i++) {
            const rx = s * (1.3 + i * 1.02), ry = rx * 1.3
            let d
            if (i === 0) d = arc(rx, ry, 180, 360) + " M" + P(rx, ry, 180).join(" ") + " L" + P(rx, ry * 2.2, 140).join(" ")
            else if (i < n * 0.5) {
                const g = 96 + 30 * Math.sin(i * 1.9), gw = 46 + (i % 3) * 16
                const a1 = g + gw / 2, a2 = g - gw / 2 + 360
                if (i % 3 === 1) { const m = 262 + (i % 2 ? 16 : -16); d = arc(rx, ry, a1, m - 6) + " " + arc(rx, ry, m + 6, a2) }
                else d = arc(rx, ry, a1, a2)
            } else {
                const late = i > n * 0.8 ? 14 : 0
                const lo = 160 - (i % 2) * 8, hi = 380 + ((i + 1) % 2) * 8 - late
                if (i % 3 === 0) { const m = 300 - (i % 2) * 40; d = arc(rx, ry, lo + late, m - 5) + " " + arc(rx, ry, m + 5, hi) }
                else d = arc(rx, ry, lo + late, hi)
            }
            out.push(d)
        }
        return out
    }
    Repeater {
        model: fp.ridges.length
        delegate: Shape {
            required property int index
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: index < fp.done ? fp.onInk : fp.offInk
                strokeWidth: fp.lineWidth
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                PathSvg { path: fp.ridges[index] }
            }
        }
    }
}
