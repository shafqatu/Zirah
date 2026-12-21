import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Clocks

// A ring that empties as a timer runs (the timers' card and the saved tiles)
Item {
    id: ring
    property real value: 1            // 1 full … 0 empty
    property color track: Look.track
    property color fill: Look.accentFill
    property real thickness: 10
    property bool ticks: false
    width: 120; height: 120
    readonly property real r: Math.min(width, height) / 2 - thickness / 2 - 1
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: ring.track; strokeWidth: ring.thickness; fillColor: "transparent"
            PathAngleArc { centerX: ring.width / 2; centerY: ring.height / 2; radiusX: ring.r; radiusY: ring.r; startAngle: 0; sweepAngle: 360 }
        }
        ShapePath {
            strokeColor: ring.fill; strokeWidth: ring.thickness; fillColor: "transparent"
            capStyle: Look.square ? ShapePath.FlatCap : ShapePath.RoundCap
            PathAngleArc {
                centerX: ring.width / 2; centerY: ring.height / 2; radiusX: ring.r; radiusY: ring.r
                startAngle: -90; sweepAngle: 360 * Math.max(0, Math.min(1, ring.value))
            }
        }
    }
    Repeater {
        model: ring.ticks ? 10 : 0
        delegate: Rectangle {
            required property int index
            width: 2; height: 4; color: ring.track
            x: ring.width / 2 - 1; y: ring.height / 2 - ring.r - ring.thickness / 2 - 7
            transform: Rotation { origin.x: 1; origin.y: ring.r + ring.thickness / 2 + 7; angle: index * 36 }
        }
    }
}
