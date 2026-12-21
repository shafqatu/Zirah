import QtQuick
import QtQuick.Shapes
import Zirah.Ui

// One of the print sheet's picture choices (one side / book / notepad, pages
// on a sheet, the turn of the paper): a small line drawing over its name, a
// ring when chosen. The drawing is an SVG path in a box (56 × 40 by default).
Rectangle {
    id: tile
    property string label: ""
    property string d: ""
    property size box: Qt.size(56, 40)
    property size drawn: Qt.size(56, 40)
    property bool on: false
    property bool enabled: true
    property real lineWidth: 1.8
    property color swatch: "transparent"        // a colour dot instead of a drawing (ink)
    property var swatchGradient: null           // [stops] for Colour's wheel
    property bool showLabel: label !== ""
    property real fontSize: 11
    signal clicked()

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool dark: Theme.dark
    readonly property color acc: mono ? t.cText : t.accent
    function rgba(col, a) { const q = Qt.color(col); return Qt.rgba(q.r, q.g, q.b, a) }

    radius: c.square ? 0 : 8
    color: on ? (mono ? (dark ? "#000000" : "#FFFFFF") : rgba(acc, dark ? 0.18 : 0.10))
              : mouse.containsMouse && enabled ? c.hover
              : dark ? (mono ? "#000000" : Qt.rgba(1, 1, 1, 0.06)) : t.style === "unix" ? "#D3D6DE" : (t.style === "gray" ? "#EEEEEE" : "#FFFFFF")
    border.width: on ? 2 : 1
    border.color: on ? acc : (dark ? (mono ? t.cText : Qt.rgba(1, 1, 1, 0.14)) : mono ? "#000000" : t.style === "unix" ? "#5E6373" : t.style === "gray" ? "#888888" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.12))
    opacity: enabled ? 1 : 0.4
    Accessible.role: Accessible.RadioButton
    Accessible.name: label
    Accessible.checked: on

    Column {
        anchors.centerIn: parent
        spacing: 3
        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: tile.d !== ""
            width: tile.drawn.width; height: tile.drawn.height
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: tile.on ? tile.acc : tile.c.muted
                    strokeWidth: tile.lineWidth * tile.drawn.width / tile.box.width
                    fillColor: "transparent"
                    capStyle: ShapePath.RoundCap
                    joinStyle: ShapePath.RoundJoin
                    scale: Qt.size(tile.drawn.width / tile.box.width, tile.drawn.height / tile.box.height)
                    PathSvg { path: tile.d }
                }
            }
        }
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: tile.d === ""
            width: 24; height: 24
            radius: tile.c.square ? 0 : 12
            color: tile.swatchGradient ? "transparent" : tile.swatch
            border.width: 1
            border.color: tile.mono ? tile.t.cText : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.2)
            // Colour: the wheel as a ring of hues; Grey: light to dark
            HueWheel {
                visible: !!tile.swatchGradient
                anchors.fill: parent; anchors.margins: 1
                radius: parent.radius
                stops: tile.swatchGradient || []
            }
        }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: tile.showLabel
            text: tile.label
            color: tile.t.cText
            font.family: tile.t.font; font.pixelSize: Theme.fs(tile.fontSize); font.weight: tile.on ? Font.DemiBold : Font.Medium
        }
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: tile.enabled
        cursorShape: Qt.PointingHandCursor
        onClicked: tile.clicked()
    }

    // A round swatch with a conic gradient, drawn by a Shape (no Qt5Compat effects)
    component HueWheel: Item {
        id: cg
        property real radius: 0
        property var stops: []
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: "transparent"
                fillGradient: ConicalGradient {
                    centerX: cg.width / 2; centerY: cg.height / 2; angle: 90
                    GradientStop { position: 0.0; color: cg.stops[0] || "#EF4444" }
                    GradientStop { position: 0.17; color: cg.stops[1] || "#F59E0B" }
                    GradientStop { position: 0.34; color: cg.stops[2] || "#22C55E" }
                    GradientStop { position: 0.5; color: cg.stops[3] || "#06B6D4" }
                    GradientStop { position: 0.67; color: cg.stops[4] || "#6366F1" }
                    GradientStop { position: 0.84; color: cg.stops[5] || "#EC4899" }
                    GradientStop { position: 1.0; color: cg.stops[0] || "#EF4444" }
                }
                PathAngleArc { centerX: cg.width / 2; centerY: cg.height / 2; radiusX: cg.width / 2; radiusY: cg.height / 2; startAngle: 0; sweepAngle: 360 }
            }
        }
    }
}
