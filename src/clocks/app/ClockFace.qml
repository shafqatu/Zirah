import QtQuick
import Ferrix.Ui
import Ferrix.Clocks

// A small round clock: white by day, dark at night, two hands (world clocks,
// the clock panel). Drawn with plain shapes, so it's crisp at any size.
Item {
    id: face
    property bool upright: true      // (the hands go round clockwise in every language)
    property int hour: 0
    property int minute: 0
    property bool day: true
    property real size: 34
    width: size; height: size
    readonly property bool mono: Look.mono
    readonly property color bg: mono ? (day ? "#FFFFFF" : "#000000") : (day ? "#FFFFFF" : "#1E1B4B")
    readonly property color hand: mono ? (day ? "#000000" : "#FFFFFF") : (day ? "#0F172A" : "#FFFFFF")
    Rectangle {
        anchors.fill: parent
        radius: Look.square && Look.classic ? 4 : width / 2
        color: face.bg
        border.width: face.mono ? 1.5 : 1
        border.color: face.mono ? "#000000" : (face.day ? Look.rgba("#0F172A", 0.18) : Qt.rgba(1, 1, 1, 0.25))
    }
    // Four ticks
    Repeater {
        model: 4
        delegate: Rectangle {
            required property int index
            width: Math.max(1, face.size / 22); height: face.size * 0.1
            x: face.size / 2 - width / 2; y: face.size * 0.08
            color: face.hand; opacity: 0.5
            transform: Rotation { origin.x: width / 2; origin.y: face.size / 2 - face.size * 0.08; angle: index * 90 }
        }
    }
    // Hour hand, minute hand
    // (origins named by id: inside a Rotation a plain "width" would be the face's)
    Rectangle {
        id: hourHand
        width: Math.max(1.5, face.size / 14); height: face.size * 0.28
        radius: width / 2
        x: face.size / 2 - width / 2; y: face.size / 2 - height
        color: face.hand
        transform: Rotation { origin.x: hourHand.width / 2; origin.y: hourHand.height; angle: (face.hour % 12 + face.minute / 60) * 30 }
    }
    Rectangle {
        id: minuteHand
        width: Math.max(1.2, face.size / 20); height: face.size * 0.4
        radius: width / 2
        x: face.size / 2 - width / 2; y: face.size / 2 - height
        color: face.mono ? face.hand : (face.day ? Look.accentFill : "#FBBF24")
        transform: Rotation { origin.x: minuteHand.width / 2; origin.y: minuteHand.height; angle: face.minute * 6 }
    }
    Rectangle { width: face.size / 9; height: width; radius: width / 2; anchors.centerIn: parent; color: face.hand }
}
