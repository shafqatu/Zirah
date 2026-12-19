import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.Once

// The once-tone's soft box with its dashed edge, as on a once-window's chip.
Item {
    id: box
    property real radius: Look.rowRadius
    property color fill: Look.onceBg
    property color line: Look.onceLine
    Rectangle { anchors.fill: parent; radius: Math.min(box.radius, height / 2); color: box.fill }
    Shape {
        preferredRendererType: Shape.CurveRenderer
        anchors.fill: parent
        ShapePath {
            strokeColor: box.line; strokeWidth: 1
            fillColor: "transparent"
            strokeStyle: ShapePath.DashLine; dashPattern: [4, 3]
            PathRectangle { x: 0.5; y: 0.5; width: box.width - 1; height: box.height - 1; radius: Math.min(box.radius, box.height / 2) }
        }
    }
}
