import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// A workflow's diagram as the Gallery's cards draw it: each box a small
// tile with its app's icon (the start in the workflow's colour, an If as a
// diamond, Run a command dark), joined by curves; a "didn't work" join red
// and dashed, an If's no dashed.
Item {
    id: mf
    property var mini: ({})
    property string hue: "#0F766E"
    property real tile: 26
    // The mini's own space is 206 × 52 (templates.cpp miniOf)
    readonly property real sx: width / 206
    readonly property real sy: height / 52
    function cx(b) { return (b.x + b.w / 2) * sx }
    function cy(b) { return (b.y + b.h / 2) * sy }

    // The joins: from the right of one tile to the left of the next, as
    // curves (Shapes, not a Canvas: see HazardStripes.qml)
    Repeater {
        model: mf.mini.lines || []
        delegate: Shape {
            required property var modelData
            readonly property var l: modelData
            readonly property real x1: (l.x1 - 15) * mf.sx + mf.tile / 2
            readonly property real y1: l.y1 * mf.sy
            readonly property real x2: (l.x2 + 15) * mf.sx - mf.tile / 2
            readonly property real y2: l.y2 * mf.sy
            readonly property real dx: Math.max(6, (x2 - x1) / 2)
            anchors.fill: parent
            ShapePath {
                strokeWidth: 1.8
                strokeColor: l.err ? (Tokens.mono ? Tokens.ink : Tokens.bad) : Tokens.miniLine(mf.hue)
                strokeStyle: l.err || l.no ? ShapePath.DashLine : ShapePath.SolidLine
                dashPattern: [1.7, 1.7]
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                startX: x1; startY: y1
                PathCubic { control1X: x1 + dx; control1Y: y1; control2X: x2 - dx; control2Y: y2; x: x2; y: y2 }
            }
        }
    }
    Repeater {
        model: mf.mini.boxes || []
        delegate: Rectangle {
            required property var modelData
            readonly property var b: modelData
            x: mf.cx(b) - width / 2; y: mf.cy(b) - height / 2
            width: mf.tile; height: mf.tile
            radius: Tokens.square ? 0 : (b.start ? 7 : 6)
            color: b.start ? Tokens.deep(mf.hue) : b.hazard ? Tokens.hazardHead : Tokens.node
            border.width: b.start ? 0 : (Tokens.mono ? 1.5 : 1)
            border.color: b.hazard ? Tokens.stripeA : b.tell ? (Tokens.mono ? Tokens.ink : Tokens.mix("#F43F5E", "#FFFFFF", 0.45)) : Tokens.nodeEdge
            // A soft shadow under the tile
            Rectangle {
                z: -1
                visible: !Tokens.classic && !Tokens.mono
                x: 0; y: 2; width: parent.width; height: parent.height; radius: parent.radius
                color: Tokens.nodeShadow
            }
            HazardStripes { visible: b.hazard === true; width: parent.width; height: 4 }
            PathIcon {
                anchors.centerIn: parent
                visible: b.start || b.isIf || (b.fx || "") === ""
                path: b.start ? Icons.starter(mf.mini.starter || "start") : b.isIf ? Icons.diamond : Icons.bell
                size: mf.tile * 0.58
                lineWidth: 2.2
                color: b.start ? Tokens.deepInk : b.isIf ? Theme.c.text : Tokens.headInk("#F43F5E")
            }
            FxIcon {
                anchors.centerIn: parent
                visible: !b.start && !b.isIf && (b.fx || "") !== ""
                iconId: b.fx || ""
                size: mf.tile * 0.7
            }
        }
    }
}
