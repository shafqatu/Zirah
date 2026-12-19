import QtQuick
import QtQuick.Shapes

// A line icon from an SVG path in a 24-unit box, like the design's icons.
Item {
    id: icon
    property string path: ""
    property color color: "black"
    property real lineWidth: 1.8      // in the 24-unit box
    property int size: 16
    implicitWidth: size
    implicitHeight: size

    Shape {
        anchors.fill: parent
        // Smooth edges on a graphics card too (Qt's other way has none there;
        // without a card it's all smooth, so test machines don't show it)
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: icon.color
            strokeWidth: icon.lineWidth * icon.size / 24
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            scale: Qt.size(icon.size / 24, icon.size / 24)
            PathSvg { path: icon.path }
        }
    }
}
