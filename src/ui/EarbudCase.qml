import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "earbud.js" as E

// The earbuds' case: shut, or open with both buds in it. In a box of
// 170 x 130, as high as `tall`. `back`: from behind, with its button.
Item {
    id: box
    property bool opened: false
    property string shape: "stem"
    property real tall: 130
    property bool night: Theme.t.dark === true
    property bool light: true           // the little light on its front
    property bool back: false
    readonly property var ink: E.inks(Theme.t, Theme.c, night)
    readonly property real unit: tall / 130
    implicitWidth: 170 * unit
    implicitHeight: tall

    component Piece: Shape {
        id: piece
        property string path
        property color fill: "transparent"
        property color line: box.ink.line
        property real thick: 2
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            scale: Qt.size(box.unit, box.unit)
            fillColor: piece.fill
            strokeColor: piece.thick > 0 ? piece.line : "transparent"
            strokeWidth: piece.thick > 0 ? Math.max(1, piece.thick * box.unit) : -1
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: piece.path }
        }
    }
    function slab(x, y, w, h, r) {
        return "M" + (x + r) + " " + y + "h" + (w - 2 * r) + "a" + r + " " + r + " 0 0 1 " + r + " " + r + "v" + (h - 2 * r) + "a" + r + " " + r + " 0 0 1 -" + r + " " + r
             + "h-" + (w - 2 * r) + "a" + r + " " + r + " 0 0 1 -" + r + " -" + r + "v-" + (h - 2 * r) + "a" + r + " " + r + " 0 0 1 " + r + " -" + r + "z"
    }

    Item {
        visible: !box.opened
        anchors.fill: parent
        Piece { path: box.slab(5, 14, 160, 112, 40); fill: box.ink.body }
        Piece { path: "M5 56h160" }
    }
    Item {
        visible: box.opened
        anchors.fill: parent
        Piece { path: box.slab(12, 1, 146, 62, 26); fill: box.ink.shade }
        Piece { visible: !box.back; path: box.slab(22, 9, 126, 46, 19); fill: box.ink.dark; thick: 0; opacity: 0.85 }
        Earbud { visible: !box.back; x: 24 * box.unit; y: 22 * box.unit; tall: 71 * box.unit; shape: box.shape === "headset" ? "stem" : box.shape; night: box.night }
        Earbud { visible: !box.back; x: 94 * box.unit; y: 22 * box.unit; tall: 71 * box.unit; shape: box.shape === "headset" ? "stem" : box.shape; mirrored: true; night: box.night }
        Piece { path: "M5 66h160v29a34 34 0 0 1-34 34H39A34 34 0 0 1 5 95z"; fill: box.ink.body }
        Piece { visible: box.back; path: box.slab(61, 59, 48, 13, 4); fill: box.ink.tip }
    }
    Rectangle {
        visible: box.light && !box.back
        x: 85 * box.unit - width / 2; y: (box.opened ? 90 : 76) * box.unit - height / 2
        width: Math.max(3, 9 * box.unit); height: width; radius: width / 2
        color: box.ink.led
    }
}
