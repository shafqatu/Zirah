import QtQuick
import QtQuick.Shapes

// A filled play triangle (the board's "M8 5l12 7-12 7z"), in a 24-unit box
// like Zirah.Ui's PathIcon, which only draws lines.
Shape {
    preferredRendererType: Shape.CurveRenderer
    id: glyph
    // (play points the way time runs, to the right, in every language: src/language)
    property bool upright: true
    property color color: "#FFFFFF"
    property int size: 16
    implicitWidth: size
    implicitHeight: size
    ShapePath {
        fillColor: glyph.color
        strokeColor: glyph.color
        strokeWidth: 1.5 * glyph.size / 24
        joinStyle: ShapePath.RoundJoin
        scale: Qt.size(glyph.size / 24, glyph.size / 24)
        PathSvg { path: "M8 5L20 12L8 19Z" }
    }
}
