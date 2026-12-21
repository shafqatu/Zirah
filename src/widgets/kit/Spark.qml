import QtQuick
import QtQuick.Shapes

// A line with the area under it: values (numbers, oldest first), max (0:
// the largest of them), color. Time runs to the right, or to the left in
// right-to-left languages.
Item {
    id: spark
    property var values: []
    property real max: 0
    property color color: Look.accent
    implicitWidth: 168
    implicitHeight: 46

    readonly property var numbers: {
        const out = []
        const v = values
        if (v) for (let i = 0; i < v.length; ++i) out.push(Number(v[i]) || 0)
        return out
    }
    readonly property real ceiling: max > 0 ? max : Math.max(1, ...numbers)
    readonly property var points: {
        const n = numbers.length
        if (n < 2) return []
        const out = []
        for (let i = 0; i < n; ++i)
            out.push(Qt.point(i * width / (n - 1), height - 1 - Math.max(0, Math.min(1, numbers[i] / ceiling)) * (height - 2)))
        return out
    }

    Shape {
        anchors.fill: parent
        visible: spark.points.length > 1
        preferredRendererType: Shape.CurveRenderer
        transform: Scale { origin.x: spark.width / 2; xScale: Look.rtl ? -1 : 1 }
        ShapePath {
            strokeWidth: -1
            strokeColor: "transparent"
            // (Mono has no tints: just the line)
            fillColor: Look.mono ? "transparent" : Qt.rgba(spark.color.r, spark.color.g, spark.color.b, 0.18)
            PathPolyline {
                path: spark.points.length > 1 ? spark.points.concat([Qt.point(spark.width, spark.height), Qt.point(0, spark.height)]) : []
            }
        }
        ShapePath {
            strokeColor: spark.color
            strokeWidth: Look.mono ? 2 : 1.6
            fillColor: "transparent"
            joinStyle: ShapePath.RoundJoin
            capStyle: ShapePath.RoundCap
            PathPolyline { path: spark.points }
        }
    }
}
