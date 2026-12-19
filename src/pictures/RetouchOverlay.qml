import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.Pictures

// Retouch on the picture (board step Retouch): a brush ring that follows the
// pointer; Heal and Clone paint a stroke, Red eye takes a click per eye;
// Ctrl-click sets where Clone copies from. Fixes done show as dashed rings.
Item {
    id: ov
    required property PictureView view
    property var ed: PicturesApp.editor
    property string mode: "heal"
    property real size: 0.03            // the brush's radius, a fraction of the picture's width
    property real softness: 0.6
    property var source: null           // Clone: where it copies from (fractions)
    property var stroke: []
    readonly property rect pic: view.pictureRect
    readonly property real radiusPx: size * pic.width
    property point mouse: Qt.point(-100, -100)

    // Fixes so far
    Repeater {
        model: ov.ed.recipe.spots || []
        delegate: Rectangle {
            required property var modelData
            readonly property var at: modelData.at
            x: ov.pic.x + (at.x ?? at[0]) * ov.pic.width - width / 2
            y: ov.pic.y + (at.y ?? at[1]) * ov.pic.height - height / 2
            width: 2 * modelData.radius * ov.pic.width; height: width
            radius: width / 2
            color: "transparent"; border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.7)
        }
    }
    // The stroke being painted
    Shape {
        preferredRendererType: Shape.CurveRenderer
        anchors.fill: parent
        visible: ov.stroke.length > 1
        // Solid, then see-through as a whole: a see-through stroke is brighter
        // wherever its pieces overlap (spokes in every bend)
        opacity: 0.28; layer.enabled: visible
        ShapePath {
            strokeWidth: ov.radiusPx * 2; strokeColor: "#FFFFFF"; fillColor: "transparent"
            capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
            PathPolyline { path: ov.stroke.map((p) => Qt.point(ov.pic.x + p.x * ov.pic.width, ov.pic.y + p.y * ov.pic.height)) }
        }
    }
    // Clone's source
    Item {
        visible: ov.mode === "clone" && ov.source !== null
        x: ov.source ? ov.pic.x + ov.source.x * ov.pic.width - 10 : 0
        y: ov.source ? ov.pic.y + ov.source.y * ov.pic.height - 10 : 0
        width: 20; height: 20
        Rectangle { x: 9; width: 2; height: 20; color: "#FFFFFF" }
        Rectangle { y: 9; width: 20; height: 2; color: "#FFFFFF" }
    }
    // The brush
    Rectangle {
        visible: area.containsMouse
        x: ov.mouse.x - width / 2; y: ov.mouse.y - height / 2
        width: Math.max(6, ov.radiusPx * 2); height: width; radius: width / 2
        color: "transparent"; border.width: 2; border.color: "#FFFFFF"
        Rectangle { anchors.fill: parent; anchors.margins: -1; radius: width / 2; color: "transparent"; border.width: 1; border.color: Qt.rgba(0, 0, 0, 0.5) }
    }
    Rectangle {
        visible: ov.mode === "clone" && ov.source === null
        anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 16
        width: hint.implicitWidth + 24; height: 28; radius: Tokens.square ? 0 : 14
        color: Tokens.hud; border.width: Tokens.mono || Tokens.classic ? 1 : 0; border.color: Tokens.ink
        Text { id: hint; anchors.centerIn: parent; text: qsTr("Ctrl-click where to copy from"); font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.hudInk }
    }

    function frac(x, y) { return Qt.point((x - pic.x) / pic.width, (y - pic.y) / pic.height) }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        cursorShape: Qt.BlankCursor
        onPositionChanged: (m) => {
            ov.mouse = Qt.point(m.x, m.y)
            if (pressed && ov.mode !== "redeye" && ov.stroke.length > 0) {
                const last = ov.stroke[ov.stroke.length - 1]
                const f = ov.frac(m.x, m.y)
                if (Math.hypot((f.x - last.x) * ov.pic.width, (f.y - last.y) * ov.pic.height) > ov.radiusPx * 0.35) ov.stroke = ov.stroke.concat([f])
            }
        }
        onPressed: (m) => {
            const f = ov.frac(m.x, m.y)
            if (f.x < 0 || f.y < 0 || f.x > 1 || f.y > 1) return
            if (ov.mode === "clone" && (m.modifiers & Qt.ControlModifier)) { ov.source = f; return }
            if (ov.mode === "clone" && ov.source === null) return
            ov.stroke = [f]
        }
        onReleased: {
            if (ov.stroke.length === 0) return
            const first = ov.stroke[0]
            const spot = { kind: ov.mode, at: [first.x, first.y], radius: ov.size, softness: ov.softness }
            if (ov.mode === "clone") spot.from = [ov.source.x, ov.source.y]
            if (ov.stroke.length > 1 && ov.mode !== "redeye") spot.path = ov.stroke.map((p) => [p.x, p.y])
            ov.ed.addSpot(spot)
            // Clone carries on from where the stroke ended, as people expect
            if (ov.mode === "clone" && ov.source) {
                const last = ov.stroke[ov.stroke.length - 1]
                ov.source = Qt.point(ov.source.x + last.x - first.x, ov.source.y + last.y - first.y)
            }
            ov.stroke = []
        }
    }
}
