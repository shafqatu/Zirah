import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// A finger pressing, its tip at the top left corner (the pairing pictures)
Shape {
    id: finger
    width: 32; height: 34
    preferredRendererType: Shape.CurveRenderer
    ShapePath {
        fillColor: Theme.c.mono ? Theme.c.bg : "#C98F6B"
        strokeColor: Theme.c.mono ? Theme.c.text : "#2B2230"; strokeWidth: 2.2; joinStyle: ShapePath.RoundJoin; capStyle: ShapePath.RoundCap
        PathSvg { path: "M6 32c-3.4-9-5.6-16-5.6-28a6.2 6.2 0 0 1 12.4 0v11l17 4.6c6.4 2 9 6.6 8 14" }
    }
}
