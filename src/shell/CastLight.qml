import QtQuick
import Zirah.Ui
import Zirah.Shell

// The rose light in the top bar while something is cast (canvas board Cast,
// step "Whole screen"): "Casting · Living room TV", or violet "Connecting ·
// Meeting room" while a Miracast display links up. A click opens its card
// (CastingPanel.qml); the square at its end stops casting at once. Drawn
// like CaptureLight.qml's capsules, and like them it can't be hidden.
Row {
    id: light
    property var sz: ({ cap: 26, font: 13 })
    signal act(string action)
    spacing: 5
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray"
    readonly property bool night: t.night === true

    readonly property var live: Cast.sessions.filter(s => s.phase !== "ended" && s.phase !== "not-proven")
    readonly property bool connecting: live.length > 0 && live.every(s => s.phase === "connecting" || s.phase === "launching")
    readonly property string text: live.length === 0 ? ""
                                 : live.length > 1 ? qsTr("Casting · %n screens", "", live.length)
                                 : connecting ? qsTr("Connecting · %1").arg(live[0].screenName)
                                 : qsTr("Casting · %1").arg(live[0].screenName)
    readonly property color fill: mono ? (night ? "#FFFFFF" : "#000000")
                                : connecting && live[0].kind !== "googlecast" ? "#7C3AED"
                                : t.style === "unix" ? Qt.darker("#DB2777", 1.25) : "#DB2777"
    readonly property color ink: mono ? (night ? "#000000" : "#FFFFFF") : "#FFFFFF"

    Item {
        id: cap
        visible: light.text !== ""
        width: visible ? inner.implicitWidth + 14 : 0
        height: light.sz.cap
        Accessible.role: Accessible.Button
        Accessible.name: light.text

        Rectangle {
            anchors.fill: parent
            radius: light.square ? 0 : light.mono ? 3 : height / 2
            color: light.fill
            border.width: light.mono || light.square ? 1 : 0
            border.color: light.mono ? (light.night ? "#FFFFFF" : "#000000") : "#5E6373"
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
                visible: open.containsMouse && !stop.containsMouse
                anchors.fill: parent; radius: parent.radius
                color: Qt.alpha(light.ink, 0.12)
            }
        }
        MouseArea {
            id: open
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: light.act("casting")
        }
        HoverTip { target: open; hovered: open.containsMouse && !stop.containsMouse; text: light.text }
        Row {
            id: inner
            x: 9
            anchors.verticalCenter: parent.verticalCenter
            spacing: 7
            PathIcon {
                anchors.verticalCenter: parent.verticalCenter
                size: 15; color: light.ink
                path: "M3 5h18v12H3z M8 21h8 M12 17v4 M10 8.5l5 2.5-5 2.5z"
                // A gentle beat while it links up
                SequentialAnimation on opacity {
                    running: light.connecting && !Theme.reduceMotion
                    loops: Animation.Infinite
                    NumberAnimation { from: 1; to: 0.35; duration: Theme.durBreath }
                    NumberAnimation { from: 0.35; to: 1; duration: Theme.durBreath }
                    onRunningChanged: if (!running) parent.opacity = 1
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: light.text
                color: light.ink
                font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font); font.weight: Font.DemiBold
            }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: light.sz.cap - 8; height: width
                radius: light.square ? 0 : light.mono ? 2 : width / 2
                color: Qt.alpha(light.ink, stop.containsMouse ? 0.4 : 0.25)
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Stop casting")
                Rectangle { anchors.centerIn: parent; width: 7; height: 7; radius: light.square || light.mono ? 0 : 1; color: light.ink }
                MouseArea {
                    id: stop
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    onClicked: Cast.stopAll()
                }
                HoverTip { target: stop; hovered: stop.containsMouse; text: qsTr("Stop casting") }
            }
        }
    }
}
