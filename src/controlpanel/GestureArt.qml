import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import "Paint.js" as Paint

// A trackpad from above with fingertips doing a gesture (Keyboard & Mouse ›
// Trackpad gestures): they land, move and lift, over and over; with Reduce
// motion they stay still mid-way. A dashed path with an arrowhead shows where
// each goes.
// kind: up, down, sideways, pinch, spread, drag. A pinch and a spread are the
// thumb and three fingers; the swipes three or four fingers (`fingers`).
Item {
    id: art
    property string kind: "up"
    property int fingers: 3
    property bool running: true
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool moving: running && visible && !Theme.reduceMotion
    implicitWidth: 126; implicitHeight: 82

    // Where in the gesture: 0 the fingers land, 1 they lift; and how much of
    // them shows (they fade in as they land, out as they lift)
    property real p: 0.62
    property real fade: 1
    SequentialAnimation {
        running: art.moving
        loops: Animation.Infinite
        PropertyAction { target: art; property: "p"; value: 0 }
        NumberAnimation { target: art; property: "fade"; from: 0; to: 1; duration: 200 }
        NumberAnimation { target: art; property: "p"; from: 0; to: 1; duration: art.kind === "sideways" ? 1800 : 1150; easing.type: art.kind === "sideways" ? Easing.Linear : Easing.InOutCubic }
        PauseAnimation { duration: 180 }
        NumberAnimation { target: art; property: "fade"; from: 1; to: 0; duration: 240 }
        PauseAnimation { duration: 320 }
    }
    onMovingChanged: if (!moving) { p = 0.62; fade = 1 }
    readonly property real ink: !moving ? 1 : c.mono ? (fade > 0.5 ? 1 : 0) : fade      // (Mono: no greys, so no fading)

    // The fingertips: where each starts ([x, y] of the pad, 0..1) and how far it goes
    readonly property bool swipe: kind === "up" || kind === "down" || kind === "sideways"
    readonly property var tips: {
        const out = []
        if (swipe || kind === "drag") {
            const n = kind === "drag" ? 3 : fingers
            for (let i = 0; i < n; ++i) {
                const off = i - (n - 1) / 2
                // A hand's arch: the middle fingers a little higher
                const y = 0.5 - 0.05 * (1 - Math.abs(off) / Math.max(1, (n - 1) / 2)) + (n === 4 && Math.abs(off) > 1 ? 0.05 : 0)
                out.push({ x: 0.5 + off * (n === 4 ? 0.13 : 0.15), y: y, thumb: false })
            }
        } else {
            // A thumb low on the left, three fingers above it
            out.push({ x: 0.28, y: 0.8, thumb: true })
            out.push({ x: 0.39, y: 0.27, thumb: false })
            out.push({ x: 0.57, y: 0.17, thumb: false })
            out.push({ x: 0.75, y: 0.27, thumb: false })
        }
        return out
    }
    // Where a fingertip is at q (0..1 of the gesture)
    function at(tip, q) {
        if (kind === "up") return { x: tip.x, y: tip.y + 0.2 - 0.4 * q }
        if (kind === "down") return { x: tip.x, y: tip.y - 0.2 + 0.4 * q }
        if (kind === "sideways") return { x: tip.x + 0.17 * Math.sin(2 * Math.PI * q), y: tip.y }
        if (kind === "drag") return { x: tip.x - 0.13 + 0.26 * q, y: tip.y + 0.12 - 0.24 * q }
        const cx = 0.53, cy = 0.48
        const k = kind === "pinch" ? 0.62 * q : 0.62 * (1 - q)
        return { x: tip.x + (cx - tip.x) * k, y: tip.y + (cy - tip.y) * k }
    }

    readonly property color padFill: c.mono ? c.bg : t.bevel ? c.sBg : t.dark ? "#3A3A40" : "#FFFFFF"
    readonly property color padFill2: c.mono ? c.bg : t.bevel ? c.sBg : t.dark ? "#2C2C31" : "#E8ECF2"
    readonly property color padEdge: c.mono ? c.text : t.bevel ? t.bevelDark : t.dark ? "#121214" : "#A9B2C0"
    readonly property color tipFill: c.mono ? c.text : c.accent
    readonly property color tipRing: c.mono ? c.bg : t.dark ? "#1B1B1F" : "#FFFFFF"

    readonly property color guide: c.mono ? c.text : Paint.alpha(c.accent, t.dark ? 0.6 : 0.45)

    // The pad, a little shadow under it
    Rectangle {
        visible: !art.c.mono && !art.t.bevel
        x: 0; y: 2; width: parent.width; height: parent.height
        radius: pad.radius
        color: Paint.alpha("#000000", art.t.dark ? 0.35 : 0.07)
    }
    Rectangle {
        id: pad
        anchors.fill: parent
        radius: art.c.square ? 0 : 10
        border.width: art.c.mono ? 1.5 : 1
        border.color: art.padEdge
        gradient: Gradient {
            GradientStop { position: 0; color: art.padFill }
            GradientStop { position: 1; color: art.padFill2 }
        }
        // The classic themes' bevel
        Rectangle {
            visible: art.t.bevel === true && !art.c.mono
            anchors.fill: parent; anchors.margins: 1
            color: "transparent"; border.width: 1; border.color: art.t.bevelLight
        }
    }

    // Each fingertip's path, dashed, with an arrowhead where it goes (left or
    // right: one arrow both ways, under the fingers): drawn all along, so the
    // picture says the gesture between the fingertips' passes and with Reduce motion
    Repeater {
        model: art.kind === "sideways" ? [{ x: 0.5, y: 0.78, both: true }] : art.tips
        delegate: Shape {
            id: path
            required property var modelData
            readonly property bool both: modelData.both === true
            readonly property var a: both ? { x: 0.2, y: modelData.y } : art.at(modelData, 0)
            readonly property var b: both ? { x: 0.8, y: modelData.y } : art.at(modelData, 1)
            readonly property real ax: a.x * pad.width
            readonly property real ay: a.y * pad.height
            readonly property real bx: b.x * pad.width
            readonly property real by: b.y * pad.height
            readonly property real len: Math.max(0.001, Math.sqrt((bx - ax) * (bx - ax) + (by - ay) * (by - ay)))
            readonly property real ux: (bx - ax) / len
            readonly property real uy: (by - ay) / len
            readonly property real hl: 5            // the arrowhead's size
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: art.guide; strokeWidth: 1.4; fillColor: "transparent"
                strokeStyle: ShapePath.DashLine; dashPattern: [2.2, 2.6]
                capStyle: ShapePath.RoundCap
                startX: path.ax; startY: path.ay
                PathLine { x: path.bx; y: path.by }
            }
            ShapePath {
                strokeColor: art.guide; strokeWidth: 1.6; fillColor: "transparent"
                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                startX: path.bx - path.hl * (path.ux - path.uy); startY: path.by - path.hl * (path.uy + path.ux)
                PathLine { x: path.bx; y: path.by }
                PathLine { x: path.bx - path.hl * (path.ux + path.uy); y: path.by - path.hl * (path.uy - path.ux) }
            }
            ShapePath {
                strokeColor: path.both ? art.guide : "transparent"; strokeWidth: 1.6; fillColor: "transparent"
                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                startX: path.ax + path.hl * (path.ux + path.uy); startY: path.ay + path.hl * (path.uy - path.ux)
                PathLine { x: path.ax; y: path.ay }
                PathLine { x: path.ax + path.hl * (path.ux - path.uy); y: path.ay + path.hl * (path.uy + path.ux) }
            }
        }
    }

    // Drag: the window the three fingers carry
    Rectangle {
        visible: art.kind === "drag"
        readonly property var here: art.at({ x: 0.5, y: 0.5 }, art.p)
        width: pad.width * 0.42; height: pad.height * 0.4
        x: here.x * pad.width - width / 2; y: here.y * pad.height - height * 1.05
        radius: art.c.square ? 0 : 3
        color: art.c.mono ? art.c.bg : Paint.mix(art.padFill, art.c.accent, 0.12)
        border.width: 1; border.color: art.c.mono ? art.c.text : Paint.alpha(art.c.accent, 0.6)
        Rectangle { width: parent.width; height: 5; radius: parent.radius; color: art.c.mono ? art.c.text : Paint.alpha(art.c.accent, 0.5) }
    }

    // The fingertips
    Repeater {
        model: art.tips
        delegate: Rectangle {
            required property var modelData
            readonly property var now: art.at(modelData, art.p)
            readonly property real d: modelData.thumb ? 16 : 14
            x: now.x * pad.width - d / 2; y: now.y * pad.height - d / 2
            width: d; height: d; radius: d / 2      // a fingertip: round in every theme
            color: art.tipFill
            border.width: 2; border.color: art.tipRing
            opacity: art.ink
        }
    }
}
