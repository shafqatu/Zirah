import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// A line of numbers over time (a sparkline): `values` between `low` and
// `high`, drawn left to right, washed below when `wash` is set.
Item {
    id: spark
    property var values: []
    property real low: 0
    property real high: 100
    property color color: DoctorLook.accent
    property color wash: "transparent"
    property real lineWidth: 2
    property bool dashed: false
    implicitWidth: 220; implicitHeight: 50
    readonly property var points: {
        const n = values.length
        if (n < 2) return []
        const out = []
        for (let i = 0; i < n; ++i) {
            const v = Math.max(low, Math.min(high, Number(values[i]) || 0))
            out.push(Qt.point(i * width / (n - 1), height - lineWidth - (v - low) / Math.max(0.0001, high - low) * (height - 2 * lineWidth)))
        }
        return out
    }
    Shape {
        anchors.fill: parent
        visible: spark.points.length > 1
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeWidth: 0; strokeColor: "transparent"
            fillColor: spark.wash
            startX: 0; startY: spark.height
            PathPolyline { path: spark.points }
            PathLine { x: spark.width; y: spark.height }
            PathLine { x: 0; y: spark.height }
        }
        ShapePath {
            strokeWidth: spark.lineWidth; strokeColor: spark.color
            fillColor: "transparent"
            strokeStyle: spark.dashed ? ShapePath.DashLine : ShapePath.SolidLine
            dashPattern: [2, 1.5]
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            startX: spark.points.length ? spark.points[0].x : 0
            startY: spark.points.length ? spark.points[0].y : 0
            PathPolyline { path: spark.points }
        }
    }
}
