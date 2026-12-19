import QtQuick
import QtQuick.Shapes
import Ferrix.Ui

// Before you start's picture: the stick, a dashed arc into a laptop whose
// screen shows Ferrix being installed (the board's 250 × 140 drawing)
Item {
    id: pic
    width: 250; height: 140
    readonly property var p: Look.pic
    readonly property real lw: Look.mono ? 1.5 : 0

    Rectangle { x: 58; y: 6; width: 156; height: 102; radius: 8; color: pic.p.frame; border.width: pic.lw; border.color: pic.p.frameLine }
    Rectangle { x: 64; y: 12; width: 144; height: 88; radius: 3; color: pic.p.screen; border.width: pic.lw; border.color: pic.p.frameLine }
    Shape {
        preferredRendererType: Shape.CurveRenderer
        anchors.fill: parent
        ShapePath {
            fillColor: pic.p.base
            strokeColor: Look.mono ? pic.p.frameLine : "transparent"
            strokeWidth: pic.lw
            PathSvg { path: "M40 110h192l-12 14H52z" }
        }
        ShapePath {
            fillColor: "transparent"
            strokeColor: pic.p.dash
            strokeWidth: 2
            strokeStyle: ShapePath.DashLine
            dashPattern: [2, 2]
            PathSvg { path: "M18 104 C 18 64, 30 42, 56 40" }
        }
        ShapePath {
            fillColor: "transparent"
            strokeColor: pic.p.dash
            strokeWidth: 2
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: "M50 34l7 6-8 4" }
        }
    }
    Rectangle { x: 118; y: 110; width: 36; height: 3; color: pic.p.frame }
    Rectangle { x: 104; y: 84; width: 64; height: 4; radius: 2; color: pic.p.track }
    Rectangle { x: 104; y: 84; width: 30; height: 4; radius: 2; color: pic.p.fill }
    // The stick, plugged in at the left
    Rectangle { x: 2; y: 111; width: 32; height: 13; radius: 3; color: pic.p.stick; border.width: pic.lw; border.color: pic.p.frameLine }
    Rectangle { x: 2; y: 111; width: 9; height: 13; radius: 2; color: pic.p.stickCap }
    Rectangle { x: 34; y: 113.5; width: 8; height: 8; color: pic.p.metal; border.width: pic.lw; border.color: pic.p.frameLine }
    MarkPic { x: 114; y: 24; size: 44; light: Look.mono ? false : false }
}
