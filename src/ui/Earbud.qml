import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "earbud.js" as E

// One earbud, its tip pointing right (mirrored: left): `shape` says which kind,
// stem, round, bean or headset (over the ears, one drawing for both). `hot`
// colours the place you press. In a box of 100 x 136, as high as `tall`.
Item {
    id: bud
    property string shape: "stem"
    property bool mirrored: false
    property real tall: 136
    property string hot: ""             // a colour, or none
    property bool night: Theme.t.dark === true
    readonly property var ink: E.inks(Theme.t, Theme.c, night)
    readonly property real unit: tall / 136
    implicitWidth: 100 * unit
    implicitHeight: tall
    Item {
        width: 100 * bud.unit; height: bud.tall
        transform: Scale { origin.x: 50 * bud.unit; xScale: bud.mirrored && bud.shape !== "headset" ? -1 : 1 }
        Repeater {
            model: E.parts(bud.shape)
            delegate: Shape {
                id: part
                required property var modelData
                anchors.fill: parent
                opacity: modelData[4]
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    scale: Qt.size(bud.unit, bud.unit)
                    fillColor: part.modelData[1] !== "" ? bud.ink[part.modelData[1]] : "transparent"
                    strokeColor: part.modelData[2] !== "" ? bud.ink[part.modelData[2]] : "transparent"
                    strokeWidth: part.modelData[2] !== "" ? Math.max(part.modelData[3] > 2 ? 0 : 1, part.modelData[3] * bud.unit) : -1
                    capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                    PathSvg { path: part.modelData[0] }
                }
            }
        }
        Shape {
            anchors.fill: parent
            visible: bud.hot !== ""
            opacity: 0.9
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                scale: Qt.size(bud.unit, bud.unit)
                fillColor: bud.hot !== "" ? bud.hot : "transparent"
                strokeColor: "transparent"; strokeWidth: -1
                PathSvg { path: E.pressed(bud.shape) }
            }
        }
        Shape {   // the line down the flat part of a stem, where it isn't coloured
            anchors.fill: parent
            visible: bud.hot === "" && bud.shape === "stem"
            opacity: 0.55
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                scale: Qt.size(bud.unit, bud.unit)
                fillColor: "transparent"
                strokeColor: bud.ink.line; strokeWidth: 3 * bud.unit; capStyle: ShapePath.RoundCap
                PathSvg { path: "M37 80v22" }
            }
        }
    }
}
