import QtQuick
import QtQuick.Shapes

// One colour's shape, on its pieces, its lane and its yard (L7): red a
// circle, green a square, yellow a triangle, blue a diamond. s: the shape's
// size as the board draws it.
Item {
    id: g
    property int colour: 0
    property color fill: "black"
    property real s: 20
    implicitWidth: s * 1.4
    implicitHeight: s * 1.4
    width: implicitWidth
    height: implicitHeight
    readonly property string d: {
        const cx = width / 2, cy = height / 2, s = g.s
        if (colour === 0) {
            const r = s * 0.5
            return "M" + (cx - r) + " " + cy + "a" + r + " " + r + " 0 1 0 " + (2 * r) + " 0a" + r + " " + r + " 0 1 0 " + (-2 * r) + " 0z"
        }
        if (colour === 1) {
            const a = s * 0.44
            return "M" + (cx - a) + " " + (cy - a) + "h" + (2 * a) + "v" + (2 * a) + "h" + (-2 * a) + "z"
        }
        if (colour === 2)
            return "M" + cx + " " + (cy - s * 0.6) + "L" + (cx + s * 0.6) + " " + (cy + s * 0.44) + "L" + (cx - s * 0.6) + " " + (cy + s * 0.44) + "z"
        return "M" + cx + " " + (cy - s * 0.66) + "L" + (cx + s * 0.54) + " " + cy + "L" + cx + " " + (cy + s * 0.66) + "L" + (cx - s * 0.54) + " " + cy + "z"
    }
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: "transparent"
            strokeWidth: 0
            fillColor: g.fill
            PathSvg { path: g.d }
        }
    }
}
