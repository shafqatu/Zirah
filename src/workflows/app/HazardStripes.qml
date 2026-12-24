import QtQuick
import QtQuick.Shapes

// Run a command's warning: amber and dark stripes (black and white in Mono).
// Shapes, not a Canvas: many of these sit in lists that are rebuilt, and a
// canvas has crashed when one went away with a paint still to do
Rectangle {
    id: s
    property color a: Tokens.stripeA
    property color b: Tokens.stripeB
    color: b
    clip: true
    Repeater {
        model: Math.ceil((s.width + 2 * s.height) / 12) + 1
        delegate: Shape {
            required property int index
            readonly property real x0: -s.height + index * 12
            ShapePath {
                strokeWidth: -1
                fillColor: s.a
                startX: x0; startY: s.height
                PathLine { x: x0 + 6; y: s.height }
                PathLine { x: x0 + 6 + s.height; y: 0 }
                PathLine { x: x0 + s.height; y: 0 }
                PathLine { x: x0; y: s.height }
            }
        }
    }
}
