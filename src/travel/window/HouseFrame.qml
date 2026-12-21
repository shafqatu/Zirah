import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// The house around what stays: roof, chimney, walls.
Item {
    id: house
    default property alias content: inside.data
    Shape {
        width: parent.width; height: 70
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: TravelLook.homeLine; strokeColor: "transparent"; strokeWidth: -1
            startX: house.width * 0.784; startY: 8
            PathLine { x: house.width * 0.86; y: 8 }
            PathLine { x: house.width * 0.86; y: 52 }
            PathLine { x: house.width * 0.784; y: 52 }
        }
        ShapePath {
            fillColor: TravelLook.homeLine; strokeColor: "transparent"; strokeWidth: -1
            startX: house.width / 2; startY: 4
            PathLine { x: house.width; y: 68 }
            PathLine { x: 0; y: 68 }
        }
    }
    Rectangle {
        x: 12; y: 64; width: parent.width - 24; height: parent.height - 64
        color: VirusLook.dk ? Qt.tint(Theme.c.bg, TravelLook.homeFill) : TravelLook.homeFill
        border.width: 4; border.color: TravelLook.homeLine
        Item { id: inside; anchors { fill: parent; leftMargin: 20; rightMargin: 20; topMargin: 18; bottomMargin: 16 } }
    }
}
