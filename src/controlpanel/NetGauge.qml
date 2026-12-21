import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "Paint.js" as Paint

// An arc gauge: a plan used so far (the boards' "This network" and "Data
// used"), with a tick where the note comes. value and warnAt are 0…1.
Item {
    id: g
    property real value: 0
    property real warnAt: -1
    property color color: Theme.c.accent
    property color track: Paint.alpha(Theme.c.text, 0.12)
    property color tick: Theme.c.bad
    property real thickness: 14
    property real trackWidth: thickness     // Mono: a thin line under the thick one
    readonly property real startAngle: 160
    readonly property real sweep: 220
    readonly property real r: Math.min(width, height * 1.25) / 2 - thickness / 2 - 1
    readonly property real cx: width / 2
    readonly property real cy: r + thickness / 2 + 1
    readonly property real shown: Math.max(0, Math.min(1, value))
    implicitWidth: 200; implicitHeight: 130
    Accessible.role: Accessible.ProgressBar
    Accessible.name: qsTr("%1 percent used").arg(Math.round(shown * 100))

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: g.track
            strokeWidth: g.trackWidth
            fillColor: "transparent"
            capStyle: Theme.c.square ? ShapePath.FlatCap : ShapePath.RoundCap
            PathAngleArc { centerX: g.cx; centerY: g.cy; radiusX: g.r; radiusY: g.r; startAngle: g.startAngle; sweepAngle: g.sweep }
        }
        ShapePath {
            strokeColor: g.shown > 0 ? g.color : "transparent"
            strokeWidth: g.thickness
            fillColor: "transparent"
            capStyle: Theme.c.square ? ShapePath.FlatCap : ShapePath.RoundCap
            PathAngleArc { centerX: g.cx; centerY: g.cy; radiusX: g.r; radiusY: g.r; startAngle: g.startAngle; sweepAngle: Math.max(0.5, g.sweep * g.shown) }
        }
        // Where the note comes
        ShapePath {
            id: tickPath
            strokeColor: g.warnAt > 0 && g.warnAt < 1 ? g.tick : "transparent"
            strokeWidth: 2.5
            fillColor: "transparent"
            readonly property real a: (g.startAngle + g.sweep * g.warnAt) * Math.PI / 180
            startX: g.cx + Math.cos(a) * (g.r - g.thickness / 2 - 2)
            startY: g.cy + Math.sin(a) * (g.r - g.thickness / 2 - 2)
            PathLine { x: g.cx + Math.cos(tickPath.a) * (g.r + g.thickness / 2 + 6); y: g.cy + Math.sin(tickPath.a) * (g.r + g.thickness / 2 + 6) }
        }
    }
}
