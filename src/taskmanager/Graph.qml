import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// A while of one measurement (the last five minutes): a filled line over a light grid.
Item {
    id: graph
    property var values: []
    property real max: 100
    property color color: "#2563EB"
    property bool grid: true
    property real lineWidth: 2
    property int capacity: 60          // a full graph; fewer values sit at the right, "now"
    // under the line: the line's colour, faint (or the look's own, from Tm.res)
    property color fillColor: Qt.rgba(color.r, color.g, color.b, Theme.c.mono ? 0.0 : 0.18)
    readonly property var c: Theme.c

    readonly property var points: {
        const n = values.length
        const step = width / Math.max(1, capacity - 1)
        const out = []
        for (let i = 0; i < n; ++i)
            out.push(Qt.point(width - (n - 1 - i) * step, height - Math.min(1, Math.max(0, values[i] / Math.max(1e-9, max))) * height))
        return out
    }

    Repeater {
        model: graph.grid ? 3 : 0
        delegate: Rectangle { required property int index; y: (index + 1) * graph.height / 4; width: graph.width; height: 1; color: graph.c.divider }
    }
    Repeater {
        model: graph.grid ? 5 : 0
        delegate: Rectangle { required property int index; x: (index + 1) * graph.width / 6; width: 1; height: graph.height; color: graph.c.divider }
    }
    Shape {
        preferredRendererType: Shape.CurveRenderer
        anchors.fill: parent
        visible: graph.points.length > 1
        ShapePath {
            strokeWidth: 0
            strokeColor: "transparent"
            fillColor: graph.fillColor
            startX: graph.points.length ? graph.points[0].x : 0; startY: graph.height
            PathPolyline { path: graph.points }
            PathLine { x: graph.width; y: graph.height }
            PathLine { x: graph.points.length ? graph.points[0].x : 0; y: graph.height }
        }
        ShapePath {
            strokeWidth: graph.lineWidth
            strokeColor: graph.color
            fillColor: "transparent"
            joinStyle: ShapePath.RoundJoin
            PathPolyline { path: graph.points }
        }
    }
}
