import QtQuick
import Zirah.Ui
import Zirah.Shell

// The next event as a small pill in the top bar (the design's board
// "Top bar"): "Zirah review in 15 min" from 15 minutes before (Control Panel
// › Desktop & Dock › Top bar › Next event: off, 15 minutes or an hour), then
// "35 min left" while it lasts, in the calendar's colour; gone the rest of
// the day. A click opens the clock's panel with today; the camera end joins
// the call when the event has a link. Drawn like CastLight.qml's capsules.
Row {
    id: light
    property var sz: ({ cap: 26, font: 13 })
    signal act(string action)
    spacing: 5
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray"
    readonly property bool night: t.night === true
    readonly property var p: Agenda.pill
    readonly property string text: p && p.words ? p.words : ""
    readonly property color hue: p && p.color ? p.color : "#7C3AED"
    readonly property color fill: mono ? (night ? "#FFFFFF" : "#000000")
                                : t.style === "unix" ? Qt.darker(hue, 1.3) : t.style === "gray" ? Qt.darker(hue, 1.15)
                                : Qt.rgba(hue.r, hue.g, hue.b, night || t.style === "glass" ? 0.42 : 0.16)
    readonly property color ink: mono ? (night ? "#000000" : "#FFFFFF") : square ? "#FFFFFF"
                               : (night || t.style === "glass" ? "#FFFFFF" : Qt.darker(hue, 1.6))

    Item {
        id: cap
        visible: light.text !== ""
        width: visible ? Math.min(inner.implicitWidth + 16, 300) : 0
        height: light.sz.cap
        Accessible.role: Accessible.Button
        Accessible.name: light.text

        Rectangle {
            anchors.fill: parent
            radius: light.square ? 0 : light.mono ? 3 : height / 2
            color: light.fill
            border.width: light.mono || light.square ? 1 : 1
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
            onClicked: light.act("clock")
        }
        HoverTip { target: area; hovered: area.containsMouse; text: light.text }
        Row {
            id: inner
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            // The calendar's own dot, then the words
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 8; height: 8; radius: light.square || light.mono ? 0 : 4
                color: light.mono ? light.ink : light.square ? "#FFFFFF" : light.hue
                // A gentle beat in the last minute
                SequentialAnimation on opacity {
                    running: !!light.p.words && !light.p.started && (light.p.start - Date.now() / 1000) < 60 && !Theme.reduceMotion
                    loops: Animation.Infinite
                    NumberAnimation { from: 1; to: 0.3; duration: Theme.durBreath }
                    NumberAnimation { from: 0.3; to: 1; duration: Theme.durBreath }
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, 250)
                elide: Text.ElideRight
                text: light.text
                color: light.ink
                font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 1); font.weight: Font.DemiBold
            }
        }
    }
}
