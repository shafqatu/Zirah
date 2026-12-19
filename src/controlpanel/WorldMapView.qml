import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import "WorldMap.js" as World
import "Paint.js" as Paint

// The world map for Language & Region and the time zone picker: the land,
// where it's night right now (moving with the clock), and pins. `onDark`
// paints it for a dark card (the theme's dialogs in Glass).
Rectangle {
    id: map
    property var pins: []              // [{x, y, on}] in the map's 450 x 175 units
    property bool onDark: false
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    readonly property real k: width / World.width
    property string nightPath: World.night(new Date())
    Timer { interval: 60000; repeat: true; running: map.visible; onTriggered: map.nightPath = World.night(new Date()) }

    implicitHeight: Math.round(width * World.height / World.width)
    radius: c.square ? 0 : 6
    clip: true
    color: mono ? c.bg : onDark ? Qt.rgba(1, 1, 1, 0.07) : t.style === "unix" ? "#B9C3D6" : t.style === "gray" ? "#C9CCEB"
         : Paint.isDark(c) ? Paint.mix(c.bg, "#3B82F6", 0.12) : "#E3ECF8"
    border.width: 1
    border.color: mono ? c.text : onDark ? Qt.rgba(1, 1, 1, 0.2) : c.divider

    Item {
        width: World.width; height: World.height
        scale: map.k
        transformOrigin: Item.TopLeft
        Shape {
            anchors.fill: parent
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                fillColor: map.mono ? map.c.bg : map.onDark ? Qt.rgba(1, 1, 1, 0.34) : map.t.style === "unix" ? "#8F96A8" : map.t.style === "gray" ? "#9A9A9A"
                         : Paint.isDark(map.c) ? Paint.mix(map.c.bg, "#94A3B8", 0.35) : "#B8C6DA"
                strokeColor: map.mono ? map.c.text : "transparent"
                strokeWidth: map.mono ? 1 / map.k : 0
                PathSvg { path: World.land }
            }
        }
        // Night: a dark veil (Mono: a fine dither of lines)
        Shape {
            preferredRendererType: Shape.CurveRenderer
            anchors.fill: parent
            ShapePath {
                fillColor: map.mono ? "transparent" : map.onDark ? Qt.rgba(0, 0, 0, 0.38) : Qt.rgba(0.06, 0.09, 0.16, 0.26)
                strokeColor: map.mono ? map.c.text : "transparent"
                strokeWidth: map.mono ? 1.2 / map.k : 0
                strokeStyle: map.mono ? ShapePath.DashLine : ShapePath.SolidLine
                PathSvg { path: map.nightPath }
            }
        }
    }
    Repeater {
        model: map.pins
        delegate: Rectangle {
            required property var modelData
            readonly property int size: modelData.on ? 13 : 8
            x: modelData.x * map.k - size / 2; y: modelData.y * map.k - size / 2
            width: size; height: size; radius: size / 2
            color: modelData.on ? (map.mono ? map.c.text : map.onDark ? "#93C5FD" : map.c.accent) : (map.mono ? map.c.bg : map.onDark ? Qt.rgba(1, 1, 1, 0.85) : "#475569")
            border.width: modelData.on ? 3 : 1.5
            border.color: map.mono ? map.c.text : "#FFFFFF"
        }
    }
}
