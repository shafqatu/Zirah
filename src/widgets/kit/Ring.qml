import QtQuick
import QtQuick.Shapes

// A ring: value 0–1 of it drawn in color, the rest in the look's track; its
// children sit in the middle. It runs clockwise from the top, and the other
// way round in right-to-left languages.
Item {
    id: ring
    property real value: 0
    property color color: Look.accent
    property real thickness: 9
    property int size: 88
    default property alias content: middle.data
    implicitWidth: size
    implicitHeight: size

    readonly property real part: Math.max(0, Math.min(1, isNaN(value) ? 0 : value))
    readonly property real r: (size - thickness) / 2

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        transform: Scale { origin.x: ring.size / 2; xScale: Look.rtl ? -1 : 1 }
        ShapePath {
            strokeColor: Look.track
            strokeWidth: ring.thickness
            fillColor: "transparent"
            capStyle: ShapePath.FlatCap
            PathAngleArc {
                centerX: ring.size / 2; centerY: ring.size / 2
                radiusX: ring.r; radiusY: ring.r
                startAngle: 0; sweepAngle: 360
            }
        }
        // Mono's track is white: its edges are drawn
        ShapePath {
            strokeColor: Look.mono ? Look.ink : "transparent"
            strokeWidth: Look.mono ? 1 : 0
            fillColor: "transparent"
            PathAngleArc {
                centerX: ring.size / 2; centerY: ring.size / 2
                radiusX: ring.size / 2 - 0.5; radiusY: ring.size / 2 - 0.5
                startAngle: 0; sweepAngle: 360
            }
        }
        ShapePath {
            strokeColor: Look.mono ? Look.ink : "transparent"
            strokeWidth: Look.mono ? 1 : 0
            fillColor: "transparent"
            PathAngleArc {
                centerX: ring.size / 2; centerY: ring.size / 2
                radiusX: ring.size / 2 - ring.thickness + 0.5; radiusY: ring.size / 2 - ring.thickness + 0.5
                startAngle: 0; sweepAngle: 360
            }
        }
        ShapePath {
            strokeColor: ring.part > 0 ? ring.color : "transparent"
            strokeWidth: ring.thickness
            fillColor: "transparent"
            capStyle: Look.square ? ShapePath.FlatCap : ShapePath.RoundCap
            PathAngleArc {
                centerX: ring.size / 2; centerY: ring.size / 2
                radiusX: ring.r; radiusY: ring.r
                startAngle: -90; sweepAngle: 360 * ring.part
            }
        }
    }
    Column {
        id: middle
        anchors.centerIn: parent
        spacing: 2
    }
}
