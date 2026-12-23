import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// The time left as a brass ring (the Lent card): full at the start, from the top.
// With no end time: a full ring and the key
Item {
    id: ring
    property real value: 1
    property string big: ""
    property string small: ""
    property bool key: false
    property int size: 86
    readonly property real r: size * 36 / 86
    readonly property real stroke: size * 8 / 86
    width: size; height: size

    Shape {
        anchors.fill: parent
        ShapePath {
            strokeColor: LendLook.mono ? "transparent" : LendLook.track
            strokeWidth: ring.stroke
            fillColor: "transparent"
            PathAngleArc { centerX: ring.size / 2; centerY: ring.size / 2; radiusX: ring.r; radiusY: ring.r; startAngle: 0; sweepAngle: 360 }
        }
        // (Mono: the track's two edges in ink)
        ShapePath {
            strokeColor: LendLook.mono ? LendLook.pen : "transparent"
            strokeWidth: 1
            fillColor: "transparent"
            PathAngleArc { centerX: ring.size / 2; centerY: ring.size / 2; radiusX: ring.r + ring.stroke / 2; radiusY: ring.r + ring.stroke / 2; startAngle: 0; sweepAngle: 360 }
        }
        ShapePath {
            strokeColor: LendLook.mono ? LendLook.pen : "transparent"
            strokeWidth: 1
            fillColor: "transparent"
            PathAngleArc { centerX: ring.size / 2; centerY: ring.size / 2; radiusX: ring.r - ring.stroke / 2; radiusY: ring.r - ring.stroke / 2; startAngle: 0; sweepAngle: 360 }
        }
        ShapePath {
            strokeColor: ring.value > 0.001 ? LendLook.fill : "transparent"
            strokeWidth: ring.stroke
            fillColor: "transparent"
            capStyle: LendLook.square || ring.value >= 0.999 ? ShapePath.FlatCap : ShapePath.RoundCap
            PathAngleArc {
                centerX: ring.size / 2; centerY: ring.size / 2; radiusX: ring.r; radiusY: ring.r
                startAngle: -90; sweepAngle: 360 * Math.max(0, Math.min(1, ring.value))
            }
        }
    }
    PathIcon {
        visible: ring.key
        anchors.centerIn: parent
        size: Math.round(ring.size * 0.34)
        lineWidth: 2.2
        color: LendLook.ink
        path: LendLook.keyPath
    }
    Column {
        visible: !ring.key
        anchors.centerIn: parent
        spacing: -2
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: ring.big
            color: LendLook.ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(24); font.weight: Font.Bold
            font.features: { "tnum": 1 }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: ring.small
            color: Theme.c.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
        }
    }
}
