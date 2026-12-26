import QtQuick
import Zirah.Ui
import Zirah.Clouds

// Cloud drives in the top bar (src/clouds): a small capsule only while
// something goes up, or something needs the person (a file changed in two
// places, a sign-in that ran out, as iCloud's does every 30 days, or a drive
// that's full). Hidden otherwise. A click opens its panel (CloudsPanel.qml).
// Drawn like CastLight.qml's and NextEventLight.qml's capsules.
Row {
    id: light
    property var sz: ({ cap: 26, font: 13 })
    signal act(string action)
    spacing: 5
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray"
    readonly property bool night: t.night === true

    // What there is to say
    readonly property var counts: {
        let up = 0, needs = 0
        for (const d of Clouds.drives) {
            if (!d.on) continue
            up += (d.queue || []).length
            needs += (d.conflicts || []).length
            if (d.status === "needs" || d.status === "error") needs += 1
            const q = d.quota || {}
            if (q.total > 0 && ((q.free !== undefined ? q.free : q.total - (q.used || 0)) < 200e6)) needs += 1
        }
        return { up: up, needs: needs }
    }
    readonly property bool needsYou: counts.needs > 0
    readonly property bool shown: counts.up > 0 || needsYou
    readonly property string text: needsYou ? (counts.needs === 1 ? qsTr("1 needs you") : qsTr("%1 need you").arg(counts.needs))
                                            : (Clouds.paused || Clouds.metered || !Clouds.online) ? qsTr("%1 waiting").arg(counts.up) : String(counts.up)
    readonly property color hue: needsYou ? "#D97706" : "#2563EB"
    readonly property color fill: mono ? (night ? "#FFFFFF" : "#000000")
                                : t.style === "unix" ? Qt.darker(hue, 1.3) : t.style === "gray" ? Qt.darker(hue, 1.15)
                                : Qt.rgba(hue.r, hue.g, hue.b, night || t.style === "glass" ? 0.42 : 0.16)
    readonly property color ink: mono ? (night ? "#000000" : "#FFFFFF") : square ? "#FFFFFF"
                               : (night || t.style === "glass" ? "#FFFFFF" : Qt.darker(hue, 1.6))

    Item {
        id: cap
        visible: light.shown
        width: visible ? Math.min(inner.implicitWidth + 16, 220) : 0
        height: light.sz.cap
        Accessible.role: Accessible.Button
        Accessible.name: light.needsYou ? qsTr("Cloud drives: %1").arg(light.text) : qsTr("Cloud drives: %1 files going up").arg(light.counts.up)

        Rectangle {
            anchors.fill: parent
            radius: light.square ? 0 : light.mono ? 3 : height / 2
            color: light.fill
            border.width: 1
            border.color: light.mono ? (light.night ? "#FFFFFF" : "#000000") : light.square ? "#5E6373" : Qt.rgba(light.hue.r, light.hue.g, light.hue.b, 0.45)
            Rectangle {
                visible: light.t.style === "gel"
                anchors.fill: parent; anchors.margins: 1
                radius: Math.max(0, parent.radius - 1)
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 0.45) }
                    GradientStop { position: 0.55; color: Qt.rgba(1, 1, 1, 0) }
                }
            }
            Rectangle {
                visible: area.containsMouse
                anchors.fill: parent; radius: parent.radius
                color: Qt.alpha(light.ink, 0.12)
            }
        }
        MouseArea {
            id: area
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: light.act("clouds")
        }
        HoverTip { target: area; hovered: area.containsMouse; text: cap.Accessible.name }
        Row {
            id: inner
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 5
            // A cloud, with an arrow up or a "!"
            PathIcon {
                anchors.verticalCenter: parent.verticalCenter
                size: 15; lineWidth: 1.9
                path: "M7 17.5a3.6 3.6 0 0 1-.5-7.2A5.4 5.4 0 0 1 16.8 9a4 4 0 0 1 .8 8.5z"
                color: light.ink
            }
            PathIcon {
                id: arrow
                anchors.verticalCenter: parent.verticalCenter
                size: 12; lineWidth: 2.2
                path: light.needsYou ? "M12 6v8 M12 18h.01" : "M12 19V6 M6.5 11.5L12 6l5.5 5.5"
                color: light.ink
                // Pulses only while files really go up and the capsule is on screen:
                // not while they wait ("N waiting": paused, metered, offline), which
                // can last for hours, and an animation running keeps the bar redrawing
                SequentialAnimation on opacity {
                    running: !light.needsYou && cap.visible && !Clouds.paused && !Clouds.metered && Clouds.online && !Theme.reduceMotion
                    loops: Animation.Infinite
                    NumberAnimation { from: 1; to: 0.35; duration: Theme.durBreath }
                    NumberAnimation { from: 0.35; to: 1; duration: Theme.durBreath }
                    onRunningChanged: if (!running) arrow.opacity = 1
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, 160)
                elide: Text.ElideRight
                text: light.text
                color: light.ink
                font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 1); font.weight: Font.DemiBold
            }
        }
    }
}
