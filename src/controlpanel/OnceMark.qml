import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "Paint.js" as Paint

// The once-lockers' own edge, dashed as around their windows (the boards
// OnceOpen and OnceKinds), over the pale of the theme's accent: a box with
// their hourglass, or (`glyph` 0) the ground of a card about the open ones.
Item {
    id: mark
    property int glyph: Math.round(width * 0.53)
    property real radius: Theme.c.square ? 0 : 9
    readonly property var c: Theme.c
    readonly property bool dk: Paint.isDark(c)
    readonly property color ink: c.mono ? c.text : dk ? "#BFDBFE" : Paint.mix(c.accent, "#0F172A", 0.3)
    readonly property string hourglass: "M7 3h10 M7 21h10 M8 3c0 4.5 8 4.5 8 9s-8 4.5-8 9 M16 3c0 4.5-8 4.5-8 9s8 4.5 8 9"
    width: 38; height: 38
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            fillColor: mark.c.mono ? mark.c.bg : Paint.alpha(mark.c.accent, mark.dk ? 0.18 : 0.12)
            strokeColor: mark.c.mono ? mark.c.text : Paint.alpha(mark.c.accent, mark.dk ? 0.6 : 0.55)
            strokeWidth: 1.5; strokeStyle: ShapePath.DashLine; dashPattern: [2.6, 2]
            PathRectangle { x: 1; y: 1; width: mark.width - 2; height: mark.height - 2; radius: mark.radius }
        }
    }
    PathIcon { visible: mark.glyph > 0; anchors.centerIn: parent; size: mark.glyph; lineWidth: 2; path: mark.hourglass; color: mark.ink }
}
