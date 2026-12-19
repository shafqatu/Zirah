import QtQuick
import QtQuick.Shapes
import Ferrix.Ui

// A histogram: red, green and blue laid over each other (screen-mixed on a dark
// card), or the light alone in the classic and one-bit themes. `values` is
// 4 × bins numbers 0..1 (red, green, blue, light).
Rectangle {
    id: h
    property var values: []
    property bool clipped: false
    property bool showLabels: true
    readonly property bool colour: !Tokens.mono && !Tokens.classic
    readonly property int bins: values.length >= 4 ? values.length / 4 : 0
    implicitHeight: showLabels ? 78 : 50
    radius: Tokens.ir
    color: colour ? "#16161A" : Tokens.mono ? Tokens.paper : Tokens.tile
    border.width: 1; border.color: Tokens.mono ? Tokens.ink : colour ? Qt.rgba(1, 1, 1, 0.06) : Tokens.ringOff
    function pathFor(ch) {
        if (bins === 0) return ""
        const w = graph.width, ht = graph.height
        let d = "M0 " + ht
        for (let i = 0; i < bins; ++i) {
            const v = Math.sqrt(Math.min(1, values[ch * bins + i] || 0))
            d += " L" + (i * w / (bins - 1)).toFixed(1) + " " + (ht - v * (ht - 2)).toFixed(1)
        }
        return d + " L" + w + " " + ht + " Z"
    }
    Item {
        id: graph
        x: 8; y: 7; width: parent.width - 16; height: h.showLabels ? parent.height - 28 : parent.height - 14
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeWidth: 0; strokeColor: "transparent"
                fillColor: h.colour ? Qt.rgba(0.94, 0.27, 0.27, 0.55) : (Tokens.mono ? Tokens.ink : Tokens.unix ? "#5E6373" : "#777777")
                PathSvg { path: h.colour ? h.pathFor(0) : h.pathFor(3) }
            }
            ShapePath {
                strokeWidth: 0; strokeColor: "transparent"
                fillColor: h.colour ? Qt.rgba(0.13, 0.77, 0.37, 0.5) : "transparent"
                PathSvg { path: h.colour ? h.pathFor(1) : "" }
            }
            ShapePath {
                strokeWidth: 0; strokeColor: "transparent"
                fillColor: h.colour ? Qt.rgba(0.23, 0.51, 0.96, 0.55) : "transparent"
                PathSvg { path: h.colour ? h.pathFor(2) : "" }
            }
        }
    }
    // Shadows and Highlights at the ends; what's clipped in the room between
    Item {
        visible: h.showLabels
        x: 8; width: parent.width - 16; height: lo.implicitHeight
        anchors.bottom: parent.bottom; anchors.bottomMargin: 5
        Text { id: lo; text: qsTr("Shadows"); font.family: Tokens.font; font.pixelSize: Theme.fs(11); color: h.colour ? Qt.rgba(1, 1, 1, 0.65) : Tokens.sideMuted }
        Text {
            anchors.left: lo.right; anchors.right: hi.left; anchors.leftMargin: 6; anchors.rightMargin: 6
            horizontalAlignment: Text.AlignHCenter
            text: h.clipped ? qsTr("Whites clipped") : qsTr("Nothing clipped")
            font.family: Tokens.font; font.pixelSize: Theme.fs(11); color: h.colour ? Qt.rgba(1, 1, 1, 0.65) : Tokens.sideMuted; elide: Text.ElideRight
        }
        Text { id: hi; anchors.right: parent.right; text: qsTr("Highlights"); font.family: Tokens.font; font.pixelSize: Theme.fs(11); color: h.colour ? Qt.rgba(1, 1, 1, 0.65) : Tokens.sideMuted }
    }
}
