import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Chat

// A small post-office tower: the relay that keeps sealed letters until they're
// fetched (the boards' drawing). lit: its waves, when it's connected.
Item {
    id: art
    property int size: 36
    property bool lit: true
    width: size; height: size
    Accessible.ignored: true
    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        transform: Scale { xScale: art.size / 48; yScale: art.size / 48 }
        ShapePath {
            fillColor: Look.towerFill; strokeColor: Look.towerInk; strokeWidth: 2.2; joinStyle: ShapePath.RoundJoin
            PathSvg { path: "M16 44l4-22h8l4 22z" }
        }
        ShapePath {
            fillColor: "transparent"; strokeColor: Look.towerInk; strokeWidth: 2.2; capStyle: ShapePath.RoundCap
            PathSvg { path: "M12 44h24 M21 30h6 M21 36h6" }
        }
        ShapePath {
            fillColor: Look.towerHead; strokeColor: Look.towerInk; strokeWidth: 2.2; joinStyle: ShapePath.RoundJoin
            PathSvg { path: "M14 10h20v13h-20z" }
        }
        ShapePath {
            fillColor: "transparent"; strokeColor: Look.towerInk; strokeWidth: 2; joinStyle: ShapePath.RoundJoin
            PathSvg { path: "M17 13l7 5 7-5" }
        }
        ShapePath {
            fillColor: "transparent"; strokeColor: art.lit ? Look.towerWave : Look.line; strokeWidth: 2.2; capStyle: ShapePath.RoundCap
            PathSvg { path: "M9 8a17 17 0 0 1 6-4 M39 8a17 17 0 0 0-6-4" }
        }
    }
}
