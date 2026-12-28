import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "icons.js" as I

// A piece: its colour, its shape on it, a dashed ring when it can move, and a
// small robot when the computer plays it. r: its radius in pixels.
Item {
    id: tok
    property int colour: 0
    property real r: 15
    property var lu
    property bool ring: false
    property bool robot: false
    property bool lit: false   // the piece the keys or the pointer are on
    width: 2 * r + 14
    height: width
    readonly property real k: r / 15
    readonly property var col: lu ? lu[colour] : ({})

    Rectangle {
        x: tok.width / 2 - tok.r; y: tok.height / 2 - tok.r + 2.5 * tok.k
        width: 2 * tok.r; height: width; radius: tok.r
        color: tok.lu ? tok.lu.tokShadow : "transparent"
    }
    Rectangle {
        id: body
        x: tok.width / 2 - tok.r; y: tok.height / 2 - tok.r
        width: 2 * tok.r; height: width; radius: tok.r
        color: tok.col.tok || "#888888"
        border.color: tok.col.tokLine || "#333333"
        border.width: Math.max(1, 2 * tok.k)
    }
    Glyph {
        anchors.centerIn: body
        colour: tok.colour
        fill: tok.col.glyph || "#FFFFFF"
        s: tok.r
    }
    Shape {
        anchors.fill: parent
        visible: tok.ring
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: tok.lu ? tok.lu.hi : "black"
            strokeWidth: (tok.lit ? 3.4 : 2.6) * tok.k
            fillColor: "transparent"
            strokeStyle: tok.lit ? ShapePath.SolidLine : ShapePath.DashLine
            dashPattern: [1.5, 1.2]
            PathSvg {
                readonly property real rr: tok.r + 5 * tok.k
                path: "M" + (tok.width / 2 - rr) + " " + tok.height / 2 + "a" + rr + " " + rr + " 0 1 0 " + (2 * rr) + " 0a" + rr + " " + rr + " 0 1 0 " + (-2 * rr) + " 0z"
            }
        }
    }
    Rectangle {
        visible: tok.robot
        width: 17 * tok.k; height: width; radius: width / 2
        x: tok.width / 2 + tok.r * 0.78 - width / 2
        y: tok.height / 2 - tok.r * 0.78 - height / 2
        color: tok.lu ? tok.lu.badge : "black"
        border.width: tok.lu && tok.lu.mono ? 1.4 : 0
        border.color: tok.lu ? tok.lu.badgeLine : "transparent"
        PathIcon {
            anchors.centerIn: parent
            size: Math.max(8, Math.round(12 * tok.k))
            path: I.P.robot
            color: tok.lu ? tok.lu.badgeInk : "white"
            lineWidth: 2.6
        }
    }
}
