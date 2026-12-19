import QtQuick
import QtQuick.Shapes

// A top-bar symbol drawn from up to six parts in a 24 × 24 box (see
// barmodel.js): each part { d: SVG path, s: stroke, f: fill, w: width,
// o: opacity, fo: fill opacity, dash: dotted (Mono's faint parts) }.
// measureOnly keeps the size and draws nothing (for fitting the bar).
Item {
    id: icon
    property var parts: []
    property real size: 18
    property bool measureOnly: false
    implicitWidth: size
    implicitHeight: size

    function part(i) { return i < parts.length ? parts[i] : null }
    function strokeOf(p) { return p && p.s !== "transparent" ? Qt.alpha(p.s, p.o) : "transparent" }
    function fillOf(p) { return p && p.f !== "transparent" ? Qt.alpha(p.f, p.fo * p.o) : "transparent" }

    Loader {
        active: !icon.measureOnly && icon.parts.length > 0
        sourceComponent: Shape {
            width: 24; height: 24
            preferredRendererType: Shape.CurveRenderer   // smooth on a graphics card (PathIcon.qml)
            scale: icon.size / 24
            transformOrigin: Item.TopLeft
            ShapePath {
                id: sp0
                readonly property var p: icon.part(0)
                strokeColor: icon.strokeOf(p); fillColor: icon.fillOf(p); strokeWidth: p ? p.w : 0
                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                strokeStyle: p && p.dash ? ShapePath.DashLine : ShapePath.SolidLine; dashPattern: [0.6, 1.4]
                PathSvg { path: sp0.p ? sp0.p.d : "" }
            }
            ShapePath {
                id: sp1
                readonly property var p: icon.part(1)
                strokeColor: icon.strokeOf(p); fillColor: icon.fillOf(p); strokeWidth: p ? p.w : 0
                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                strokeStyle: p && p.dash ? ShapePath.DashLine : ShapePath.SolidLine; dashPattern: [0.6, 1.4]
                PathSvg { path: sp1.p ? sp1.p.d : "" }
            }
            ShapePath {
                id: sp2
                readonly property var p: icon.part(2)
                strokeColor: icon.strokeOf(p); fillColor: icon.fillOf(p); strokeWidth: p ? p.w : 0
                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                strokeStyle: p && p.dash ? ShapePath.DashLine : ShapePath.SolidLine; dashPattern: [0.6, 1.4]
                PathSvg { path: sp2.p ? sp2.p.d : "" }
            }
            ShapePath {
                id: sp3
                readonly property var p: icon.part(3)
                strokeColor: icon.strokeOf(p); fillColor: icon.fillOf(p); strokeWidth: p ? p.w : 0
                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                strokeStyle: p && p.dash ? ShapePath.DashLine : ShapePath.SolidLine; dashPattern: [0.6, 1.4]
                PathSvg { path: sp3.p ? sp3.p.d : "" }
            }
            ShapePath {
                id: sp4
                readonly property var p: icon.part(4)
                strokeColor: icon.strokeOf(p); fillColor: icon.fillOf(p); strokeWidth: p ? p.w : 0
                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                strokeStyle: p && p.dash ? ShapePath.DashLine : ShapePath.SolidLine; dashPattern: [0.6, 1.4]
                PathSvg { path: sp4.p ? sp4.p.d : "" }
            }
            ShapePath {
                id: sp5
                readonly property var p: icon.part(5)
                strokeColor: icon.strokeOf(p); fillColor: icon.fillOf(p); strokeWidth: p ? p.w : 0
                capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                strokeStyle: p && p.dash ? ShapePath.DashLine : ShapePath.SolidLine; dashPattern: [0.6, 1.4]
                PathSvg { path: sp5.p ? sp5.p.d : "" }
            }
        }
    }
}
