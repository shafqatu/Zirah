import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// An AI app at work on the board (aibridge.h): a robot's mark with the app's
// name where it last worked, its tip at (0, 0). Violet, the AI's colour,
// in every theme but the one-bit one.
Item {
    id: mark
    property string name: ""
    property string step: ""
    readonly property color colour: Tokens.mono ? Tokens.ink : "#7C3AED"
    readonly property color ink: Tokens.mono && Tokens.dark ? "#000000" : "#FFFFFF"
    width: 1; height: 1
    Accessible.role: Accessible.Indicator
    Accessible.name: qsTr("%1 is changing the board").arg(name)

    // The pointer
    Shape {
        x: -2; y: -2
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
    // The bot and its name
    Rectangle {
        x: 16; y: 22
        width: row.implicitWidth + 14; height: 24
        radius: Tokens.square ? 0 : height / 2
        color: mark.colour
        border.width: 1; border.color: Qt.rgba(1, 1, 1, Tokens.mono ? 0 : 0.6)
        Row {
            id: row
            anchors.centerIn: parent
            spacing: 5
            BotFace { anchors.verticalCenter: parent.verticalCenter; colour: mark.ink; size: 14 }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: mark.name
                color: mark.ink
                font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            }
        }
    }

    // A small robot's face, drawn so it's the same in every theme
    component BotFace: Shape {
        property color colour: "white"
        property real size: 14
        width: size; height: size
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: colour; strokeWidth: 1.4; fillColor: "transparent"
            joinStyle: ShapePath.RoundJoin; capStyle: ShapePath.RoundCap
            scale: Qt.size(size / 16, size / 16)
            // head
            startX: 3; startY: 5.5
            PathLine { x: 13; y: 5.5 }
            PathArc { x: 14.5; y: 7; radiusX: 1.5; radiusY: 1.5 }
            PathLine { x: 14.5; y: 12.5 }
            PathArc { x: 13; y: 14; radiusX: 1.5; radiusY: 1.5 }
            PathLine { x: 3; y: 14 }
            PathArc { x: 1.5; y: 12.5; radiusX: 1.5; radiusY: 1.5 }
            PathLine { x: 1.5; y: 7 }
            PathArc { x: 3; y: 5.5; radiusX: 1.5; radiusY: 1.5 }
            // antenna
            PathMove { x: 8; y: 5.5 }
            PathLine { x: 8; y: 2.5 }
        }
        ShapePath {
            strokeColor: "transparent"; fillColor: colour
            scale: Qt.size(size / 16, size / 16)
            // eyes and the antenna's tip
            PathAngleArc { centerX: 5.5; centerY: 9.6; radiusX: 1.3; radiusY: 1.3; startAngle: 0; sweepAngle: 360 }
            PathAngleArc { centerX: 10.5; centerY: 9.6; radiusX: 1.3; radiusY: 1.3; startAngle: 0; sweepAngle: 360 }
            PathAngleArc { centerX: 8; centerY: 2; radiusX: 1.2; radiusY: 1.2; startAngle: 0; sweepAngle: 360 }
        }
    }
}
