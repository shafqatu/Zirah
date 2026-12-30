import QtQuick
import QtQuick.Shapes
import Zirah.Ui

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
        visible: !Theme.softwareDrawing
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

    // Drawn without a graphics card (virtual machines: Theme.softwareDrawing), Qt
    // doesn't cut a Shape off at the edge of a list or panel, so the icons of rows
    // scrolled out of a list showed over what's next to it. There the same lines
    // go on a Canvas, which is cut off like everything else.
    Loader {
        anchors.fill: parent
        active: Theme.softwareDrawing
        sourceComponent: Canvas {
            readonly property var drawn: [icon.path, icon.color, icon.lineWidth, icon.size]
            onDrawnChanged: requestPaint()
            onPaint: {
                const g = getContext("2d")
                g.reset()
                g.clearRect(0, 0, width, height)
                if (icon.path === "") return
                g.scale(icon.size / 24, icon.size / 24)
                g.lineWidth = icon.lineWidth
                g.lineCap = "round"
                g.lineJoin = "round"
                g.strokeStyle = icon.color
                g.path = icon.path
                g.stroke()
            }
        }
    }
}
