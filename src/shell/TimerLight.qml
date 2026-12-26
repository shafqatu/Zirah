import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// A timer in the top bar (Zirah Clocks' board "Timer in the bar"): a running
// timer gets a pill with a ring that empties, counting down ("Pasta 6:42");
// with several, the one that ends first. Ringing: the pill glows amber until
// you answer ("Pasta 0:00"). Only if no timer runs: the stopwatch, in the
// same style. A click opens the timers' panel (TimersPanel.qml). Drawn like
// NextEventLight.qml's capsule.
Row {
    id: light
    property var sz: ({ cap: 26, font: 13 })
    signal act(string action)
    spacing: 5
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray"
    readonly property bool night: t.night === true
    readonly property var p: Clocks.pill
    readonly property bool ringing: p.ringing === true
    // Again every second (Clocks emits changed while the pill shows)
    readonly property double now: (Clocks.pill, Date.now())
    readonly property string time: {
        if (!p.kind) return ""
        if (p.kind === "stopwatch") {
            const ms = (p.base || 0) + Math.max(0, now - (p.runFrom || now))
            const s = Math.floor(ms / 1000)
            return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0")
        }
        const left = p.ringing ? 0 : p.paused ? p.left : Math.max(0, p.endsAt - now)
        const s = Math.ceil(left / 1000), h = Math.floor(s / 3600), m = Math.floor(s % 3600 / 60)
        return h > 0 ? h + ":" + String(m).padStart(2, "0") + ":" + String(s % 60).padStart(2, "0") : m + ":" + String(s % 60).padStart(2, "0")
    }
    readonly property real frac: p.kind === "timer" && p.seconds > 0 ? (p.ringing ? 0 : (p.paused ? p.left : Math.max(0, p.endsAt - now)) / (p.seconds * 1000)) : 1
    readonly property color hue: ringing ? "#D97706" : "#0F766E"
    readonly property color fill: mono ? (night ? "#FFFFFF" : "#000000")
                                : t.style === "unix" ? Qt.darker(hue, 1.3) : t.style === "gray" ? Qt.darker(hue, 1.15)
                                : Qt.rgba(hue.r, hue.g, hue.b, ringing ? 0.85 : (night || t.style === "glass" ? 0.42 : 0.16))
    readonly property color ink: mono ? (night ? "#000000" : "#FFFFFF") : square || ringing ? "#FFFFFF"
                               : (night || t.style === "glass" ? "#FFFFFF" : Qt.darker(hue, 1.5))

    Item {
        id: cap
        visible: light.time !== ""
        width: visible ? inner.implicitWidth + 16 : 0
        height: light.sz.cap
        Accessible.role: Accessible.Button
        Accessible.name: (light.p.name || "") + " " + light.time

        Rectangle {
            anchors.fill: parent
            radius: light.square ? 0 : light.mono ? 3 : height / 2
            color: light.fill
            border.width: 1
            border.color: light.mono ? (light.night ? "#FFFFFF" : "#000000") : light.square ? "#5E6373" : Qt.rgba(light.hue.r, light.hue.g, light.hue.b, 0.45)
            // The glow while it rings
            SequentialAnimation on opacity {
                running: light.ringing && !Theme.reduceMotion
                loops: Animation.Infinite
                NumberAnimation { from: 1; to: 0.55; duration: Theme.durBreath }
                NumberAnimation { from: 0.55; to: 1; duration: Theme.durBreath }
            }
            Rectangle {
                visible: area.containsMouse
                anchors.fill: parent; radius: parent.radius
                color: Qt.alpha(light.ink, 0.12)
            }
        }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: light.act("timers") }
        HoverTip { target: area; hovered: area.containsMouse; text: cap.Accessible.name }
        Row {
            id: inner
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            // A small ring that empties (the stopwatch: a full one)
            Shape {
                width: 13; height: 13
                anchors.verticalCenter: parent.verticalCenter
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: Qt.alpha(light.ink, 0.35); strokeWidth: 2; fillColor: "transparent"
                    PathAngleArc { centerX: 6.5; centerY: 6.5; radiusX: 5.5; radiusY: 5.5; startAngle: 0; sweepAngle: 360 }
                }
                ShapePath {
                    strokeColor: light.ink; strokeWidth: 2; fillColor: "transparent"; capStyle: ShapePath.FlatCap
                    PathAngleArc { centerX: 6.5; centerY: 6.5; radiusX: 5.5; radiusY: 5.5; startAngle: -90; sweepAngle: 360 * light.frac }
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, 110)
                elide: Text.ElideRight
                text: light.p.name || ""
                color: light.ink
                font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 1); font.weight: Font.DemiBold
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: light.time
                color: light.ink
                font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 1); font.weight: Font.DemiBold
                font.features: { "tnum": 1 }
            }
        }
    }
}
