import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// A phone's battery as a ring with its number (the sidebar's phone card)
Item {
    id: ring
    property int level: -1          // -1: not known (an iPhone says nothing of it)
    property bool charging: false
    property bool away: false
    property color ink: Theme.t.text
    property color okColor: "#16A34A"
    property int size: 34
    width: size; height: size
    readonly property real frac: level < 0 ? 0 : level / 100
    readonly property color arc: away ? Qt.alpha(ink, 0.35) : level >= 0 && level <= 15 ? Theme.c.bad : level >= 0 && level <= 30 ? Theme.c.warn : okColor
    Accessible.role: Accessible.Indicator
    Accessible.name: level < 0 ? qsTr("Battery not known") : qsTr("Battery %1%").arg(level)
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: Qt.alpha(ring.ink, 0.15); strokeWidth: 3.5; fillColor: "transparent"
            PathAngleArc { centerX: ring.size / 2; centerY: ring.size / 2; radiusX: ring.size / 2 - 2.5; radiusY: radiusX; startAngle: 0; sweepAngle: 360 }
        }
        ShapePath {
            strokeColor: ring.arc; strokeWidth: 3.5; fillColor: "transparent"; capStyle: ShapePath.RoundCap
            PathAngleArc { centerX: ring.size / 2; centerY: ring.size / 2; radiusX: ring.size / 2 - 2.5; radiusY: radiusX; startAngle: -90; sweepAngle: 360 * ring.frac }
        }
    }
    Text {
        anchors.centerIn: parent
        text: ring.level < 0 ? (ring.away ? "–" : "") : ring.level + "%"
        color: ring.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(ring.size > 40 ? 13 : 9.5); font.weight: Font.DemiBold
    }
    PathIcon {
        visible: ring.level < 0 && !ring.away
        anchors.centerIn: parent; size: 14; lineWidth: 2; color: ring.ink
        path: "M8 2.5h8a2 2 0 0 1 2 2v15a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2v-15a2 2 0 0 1 2-2z M11 18.5h2"
    }
}
