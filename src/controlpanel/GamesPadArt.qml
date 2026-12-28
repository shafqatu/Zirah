import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "Paint.js" as Paint

// A game controller with nobody's marks (the Gaming board's drawing): plain
// round buttons, a cross, two sticks. style "x" sticks apart, "p" both low
// with a touch pad, "n" darker. The button test lights what's pressed and
// moves the sticks (lit: names; sticks: x and y from -1 to 1).
Item {
    id: art
    property string style: "x"
    property color hue: "#DC2626"
    property var lit: ({})                 // { south, east, north, west, lb, rb, up, down, left, right, select, start, home, ls, rs }
    property real lx: 0; property real ly: 0
    property real rx: 0; property real ry: 0
    readonly property var c: Theme.c
    readonly property var p: Paint.hue(hue, Theme.t, c)
    readonly property bool mono: c.mono
    readonly property real k: width / 200
    readonly property color line: mono ? c.text : (Theme.dark ? Qt.lighter(c.text, 1.0) : Paint.mix(c.text, hue, 0.15))
    readonly property color body: mono ? c.bg : style === "p" ? (Theme.dark ? "#3A3F4B" : "#F1F5F9") : style === "n" ? (Theme.dark ? "#2A2D34" : "#475569") : (Theme.dark ? "#34383F" : "#E2E8F0")
    readonly property color dark: mono ? c.bg : style === "n" ? (Theme.dark ? "#16181C" : "#1E293B") : (Theme.dark ? "#1E2126" : "#94A3B8")
    readonly property color litColor: mono ? c.text : p.mid
    readonly property var dp: style === "p" ? Qt.point(60, 56) : Qt.point(78, 86)
    readonly property var fc: Qt.point(140, 56)
    readonly property var lsAt: style === "p" ? Qt.point(78, 88) : Qt.point(60, 54)
    readonly property var rsAt: style === "p" ? Qt.point(122, 88) : Qt.point(122, 86)
    implicitWidth: 200; implicitHeight: 130
    height: width * 0.65
    Accessible.role: Accessible.Graphic
    Accessible.name: qsTr("A game controller")

    function on(name) { return !!art.lit[name] }

    Shape {
        anchors.fill: parent
        preferredRendererType: Shape.CurveRenderer
        // the bumpers
        ShapePath {
            strokeColor: art.on("lb") ? art.litColor : art.line; strokeWidth: (art.on("lb") ? 4 : 2.4) * art.k; fillColor: "transparent"
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            scale: Qt.size(art.k, art.k)
            PathSvg { path: "M44 26c4-9 15-13 27-13h8" }
        }
        ShapePath {
            strokeColor: art.on("rb") ? art.litColor : art.line; strokeWidth: (art.on("rb") ? 4 : 2.4) * art.k; fillColor: "transparent"
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            scale: Qt.size(art.k, art.k)
            PathSvg { path: "M156 26c-4-9-15-13-27-13h-8" }
        }
        // the body
        ShapePath {
            strokeColor: art.line; strokeWidth: 2.4 * art.k; fillColor: art.body
            joinStyle: ShapePath.RoundJoin
            scale: Qt.size(art.k, art.k)
            PathSvg { path: "M50 22h100c22 0 36 14 42 38l8 36c4 18-6 30-20 30-10 0-16-6-22-14l-10-14H52l-10 14c-6 8-12 14-22 14-14 0-24-12-20-30l8-36C14 36 28 22 50 22z" }
        }
        // the touch pad (style p)
        ShapePath {
            strokeColor: art.style === "p" ? art.line : "transparent"; strokeWidth: 1.8 * art.k
            fillColor: art.style === "p" ? art.dark : "transparent"
            scale: Qt.size(art.k, art.k)
            PathSvg { path: "M80 32h40v26H80z" }
        }
        // the cross
        ShapePath {
            strokeColor: art.line; strokeWidth: 1.6 * art.k; fillColor: art.dark
            joinStyle: ShapePath.RoundJoin
            scale: Qt.size(art.k, art.k)
            PathSvg { path: "M" + (art.dp.x - 4) + " " + (art.dp.y - 12) + "h8v8h8v8h-8v8h-8v-8h-8v-8h8z" }
        }
        // select and start
        ShapePath {
            strokeColor: art.line; strokeWidth: 2.4 * art.k; fillColor: "transparent"; capStyle: ShapePath.RoundCap
            scale: Qt.size(art.k, art.k)
            PathSvg { path: art.style === "p" ? "M70 36v6 M130 36v6" : "M86 52h6 M108 52h6" }
        }
    }

    // The cross's four arms, lit
    Repeater {
        model: [{ n: "up", x: -4, y: -12 }, { n: "down", x: -4, y: 4 }, { n: "left", x: -12, y: -4 }, { n: "right", x: 4, y: -4 }]
        Rectangle {
            required property var modelData
            visible: art.on(modelData.n)
            x: (art.dp.x + modelData.x) * art.k; y: (art.dp.y + modelData.y) * art.k
            width: 8 * art.k; height: 8 * art.k
            color: art.litColor; border.width: 1.6 * art.k; border.color: art.line
        }
    }
    // Select and start lit
    Repeater {
        model: [{ n: "select", l: art.style === "p" ? Qt.point(70, 39) : Qt.point(89, 52) }, { n: "start", l: art.style === "p" ? Qt.point(130, 39) : Qt.point(111, 52) }]
        Rectangle {
            required property var modelData
            visible: art.on(modelData.n)
            width: 9 * art.k; height: width; radius: width / 2
            x: modelData.l.x * art.k - width / 2; y: modelData.l.y * art.k - height / 2
            color: art.litColor
        }
    }
    // The four round buttons (no letters, no shapes: nobody's marks)
    Repeater {
        model: [{ n: "north", x: 0, y: -10 }, { n: "west", x: -10, y: 0 }, { n: "east", x: 10, y: 0 }, { n: "south", x: 0, y: 10 }]
        Item {
            required property var modelData
            readonly property bool lit: art.on(modelData.n)
            x: (art.fc.x + modelData.x) * art.k; y: (art.fc.y + modelData.y) * art.k
            Rectangle {
                visible: parent.lit
                width: 20 * art.k; height: width; radius: width / 2
                x: -width / 2; y: -height / 2
                color: "transparent"; border.width: 1.6 * art.k; border.color: art.litColor; opacity: 0.6
            }
            Rectangle {
                width: 11 * art.k; height: width; radius: width / 2
                x: -width / 2; y: -height / 2
                color: parent.lit ? art.litColor : art.dark
                border.width: 1.6 * art.k; border.color: art.line
            }
        }
    }
    // Home
    Rectangle {
        readonly property var at: art.style === "p" ? Qt.point(100, 72) : Qt.point(100, 38)
        width: (art.style === "p" ? 9 : 10) * art.k; height: width; radius: width / 2
        x: at.x * art.k - width / 2; y: at.y * art.k - height / 2
        color: art.on("home") ? art.litColor : art.dark
        border.width: 1.6 * art.k; border.color: art.line
    }
    // The sticks: a well and a cap that moves
    Repeater {
        model: [{ n: "ls", at: art.lsAt, dx: art.lx, dy: art.ly }, { n: "rs", at: art.rsAt, dx: art.rx, dy: art.ry }]
        Item {
            required property var modelData
            readonly property bool moved: Math.abs(modelData.dx) > 0.15 || Math.abs(modelData.dy) > 0.15 || art.on(modelData.n)
            x: modelData.at.x * art.k; y: modelData.at.y * art.k
            Rectangle {
                width: 24 * art.k; height: width; radius: width / 2
                x: -width / 2; y: -height / 2
                color: art.dark; border.width: 1.8 * art.k; border.color: art.line
            }
            Rectangle {
                width: 14 * art.k; height: width; radius: width / 2
                x: -width / 2 + parent.modelData.dx * 6 * art.k; y: -height / 2 + parent.modelData.dy * 6 * art.k
                color: parent.moved ? art.litColor : art.body
                border.width: 1.6 * art.k; border.color: art.line
            }
        }
    }
}
