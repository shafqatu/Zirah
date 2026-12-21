import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// Someone else's pointer on a shared board (share.h): an arrow in their
// colour, its tip at (0, 0), and their name beside it.
Item {
    id: mark
    property string name: ""
    property color colour: "#2563EB"
    property color ink: "#FFFFFF"      // the words on the colour, and the arrow's edge
    width: 1; height: 1
    Accessible.role: Accessible.Indicator
    Accessible.name: qsTr("%1's pointer").arg(name)

    Shape {
        x: -1.5 * scale; y: -1.5 * scale
        width: 18; height: 22
        scale: 1.3
        transformOrigin: Item.TopLeft
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: mark.colour
            strokeColor: mark.ink
            strokeWidth: 1.5
            joinStyle: ShapePath.RoundJoin
            startX: 1.5; startY: 1.5
            PathLine { x: 1.5; y: 17.5 }
            PathLine { x: 5.8; y: 13.6 }
            PathLine { x: 8.8; y: 20.4 }
            PathLine { x: 11.9; y: 19 }
            PathLine { x: 9; y: 12.4 }
            PathLine { x: 14.8; y: 12.4 }
            PathLine { x: 1.5; y: 1.5 }
        }
    }
    Rectangle {
        x: 16; y: 22
        width: label.implicitWidth + 14; height: label.implicitHeight + 6
        radius: Tokens.square ? 0 : height / 2
        color: mark.colour
        border.width: 1; border.color: Qt.rgba(1, 1, 1, Tokens.mono ? 0 : 0.6)
        Text {
            id: label
            anchors.centerIn: parent
            text: mark.name
            color: mark.ink
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        }
    }
}
