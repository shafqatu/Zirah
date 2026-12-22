import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "earbud.js" as E

// A listening mode as a picture: the street on the left, the bud in the middle,
// what reaches your ear on the right. `mode`: off, cancel, adaptive or open.
Item {
    id: pic
    property string mode: "off"
    property string shape: "stem"
    property bool night: Theme.t.dark === true
    property bool plain: false          // small (Quick settings): a ring where the bud would be
    property color outside: "#94A3B8"
    property color inside: "#475569"
    implicitWidth: 160; implicitHeight: 56
    readonly property real u: Math.min(width / 160, height / 56)
    Item {
        anchors.centerIn: parent
        width: 160 * pic.u; height: 56 * pic.u
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                scale: Qt.size(pic.u, pic.u)
                fillColor: "transparent"; strokeColor: pic.outside; strokeWidth: 2 * pic.u; joinStyle: ShapePath.RoundJoin
                PathSvg { path: E.noise(4, 66, () => 18) }
            }
            ShapePath {
                scale: Qt.size(pic.u, pic.u)
                fillColor: "transparent"; strokeColor: pic.inside; strokeWidth: 2.4 * pic.u; joinStyle: ShapePath.RoundJoin
                PathSvg { path: E.noise(94, 156, E.heard(pic.mode)) }
            }
        }
        Rectangle {
            visible: pic.plain
            x: 66 * pic.u; y: 14 * pic.u; width: 26 * pic.u; height: width; radius: width / 2
            color: "transparent"; border.width: Math.max(1.5, 3.4 * pic.u); border.color: pic.inside
        }
        Earbud { visible: !pic.plain; x: 62 * pic.u; y: 4 * pic.u; tall: 49 * pic.u; shape: pic.shape; night: pic.night }
    }
}
