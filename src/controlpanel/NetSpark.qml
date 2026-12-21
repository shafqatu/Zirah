import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// A small line chart: what went through the tunnel or the hotspot, a step
// per point. A second series (`values2`, dashed) shares the first's scale.
Item {
    id: spark
    property var values: []
    property var values2: []
    property real max: 0                 // 0: the values' own highest
    property color line: Theme.c.accent
    property color line2: Theme.c.muted
    property color fill: "transparent"
    property real lineWidth: 2
    readonly property real peak: max > 0 ? max : Math.max(1, Math.max.apply(null, (values || []).concat(values2 || [], [0])))
    function points(vals) {
        const n = (vals || []).length
        if (n === 0) return [Qt.point(0, height - 2), Qt.point(width, height - 2)]
        if (n === 1) return [Qt.point(0, y1(vals[0])), Qt.point(width, y1(vals[0]))]
        return vals.map((v, i) => Qt.point(i * width / (n - 1), y1(v)))
    }
    function y1(v) { return height - 2 - Math.max(0, Number(v) || 0) / peak * (height - 6) }
    readonly property var pts: points(values)
    readonly property var pts2: points(values2)
    Accessible.role: Accessible.Graphic

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: "transparent"
            fillColor: spark.fill
            PathPolyline { path: spark.pts.concat([Qt.point(spark.width, spark.height), Qt.point(0, spark.height)]) }
        }
        ShapePath {
            strokeColor: (spark.values2 || []).length ? spark.line2 : "transparent"
            strokeWidth: 1.6
            fillColor: "transparent"
            strokeStyle: ShapePath.DashLine
            dashPattern: [2.5, 2.5]
            joinStyle: ShapePath.RoundJoin
            PathPolyline { path: spark.pts2 }
        }
        ShapePath {
            strokeColor: spark.line
            strokeWidth: spark.lineWidth
            fillColor: "transparent"
            joinStyle: ShapePath.RoundJoin
            capStyle: ShapePath.RoundCap
            PathPolyline { path: spark.pts }
        }
    }
}
