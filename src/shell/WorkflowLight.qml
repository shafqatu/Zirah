import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// Zirah Workflows in the top bar (0.9.7, workflowbridge.h): a pill while a
// workflow runs, in the workflow's own colour, with its name and how far it
// is ("Tidy downloads 2/4", "Resize photos 120/400"); with several, how many.
// When one ends, a tick (or a cross, amber) for a few seconds. A click opens
// the panel under it (WorkflowsPanel.qml). Drawn like TimerLight.qml's capsule.
Row {
    id: light
    property var sz: ({ cap: 26, font: 13 })
    signal act(string action)
    spacing: 5
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray"
    readonly property bool night: t.night === true
    readonly property var runs: WorkflowRuns.runs
    readonly property int running: WorkflowRuns.running
    readonly property var lead: runs.length > 0 ? runs[0] : null
    readonly property bool failed: !!lead && running === 0 && runs.some(r => r.state === "failed")
    readonly property bool done: !!lead && running === 0 && !failed
    function safeHue(h) { return /^#[0-9A-Fa-f]{6}$/.test(h || "") ? h : "#0F766E" }
    readonly property color hue: failed ? "#D97706" : running > 1 || !lead ? "#0F766E" : safeHue(lead.hue)
    readonly property string words: {
        if (!lead) return ""
        if (running > 1) return qsTr("%1 workflows").arg(running)
        return lead.name || qsTr("A workflow")
    }
    readonly property string far: {
        if (!lead || running !== 1 || lead.state !== "running") return ""
        if ((lead.items || 0) > 1) return (lead.item || 0) + "/" + lead.items
        if ((lead.steps || 0) > 1) return Math.min((lead.step || 0) + 1, lead.steps) + "/" + lead.steps
        return ""
    }
    readonly property color fill: mono ? (night ? "#FFFFFF" : "#000000")
                                : t.style === "unix" ? Qt.darker(hue, 1.3) : t.style === "gray" ? Qt.darker(hue, 1.15)
                                : Qt.rgba(hue.r, hue.g, hue.b, failed ? 0.85 : (night || t.style === "glass" ? 0.42 : 0.16))
    readonly property color ink: mono ? (night ? "#000000" : "#FFFFFF") : square || failed ? "#FFFFFF"
                               : (night || t.style === "glass" ? "#FFFFFF" : Qt.darker(hue, 1.5))

    Item {
        id: cap
        visible: light.lead !== null
        width: visible ? inner.implicitWidth + 16 : 0
        height: light.sz.cap
        Accessible.role: Accessible.Button
        Accessible.name: light.failed ? qsTr("%1 didn’t work").arg(light.words) : light.done ? qsTr("%1 is done").arg(light.words)
                                      : qsTr("%1 running").arg(light.words) + (light.far !== "" ? ", " + light.far : "")

        Rectangle {
            anchors.fill: parent
            radius: light.square ? 0 : light.mono ? 3 : height / 2
            color: light.fill
            border.width: 1
            border.color: light.mono ? (light.night ? "#FFFFFF" : "#000000") : light.square ? "#5E6373" : Qt.rgba(light.hue.r, light.hue.g, light.hue.b, 0.45)
            Rectangle {
                visible: area.containsMouse
                anchors.fill: parent; radius: parent.radius
                color: Qt.alpha(light.ink, 0.12)
            }
        }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: light.act("workflows") }
        HoverTip { target: area; hovered: area.containsMouse; text: cap.Accessible.name }
        Row {
            id: inner
            x: 8
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            // Two boxes wired into a third (the app's mark); the wire's dot
            // moves along while it runs. Done: a tick; didn't work: a cross.
            Item {
                width: 14; height: 14
                anchors.verticalCenter: parent.verticalCenter
                Shape {
                    anchors.fill: parent
                    visible: !light.done && !light.failed
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: light.ink; strokeWidth: 1.6; fillColor: "transparent"
                        joinStyle: light.square ? ShapePath.MiterJoin : ShapePath.RoundJoin
                        PathSvg { path: "M1.5 2h4v3.5h-4z M1.5 8.5h4V12h-4z M8.5 5.25h4v3.5h-4z M5.5 3.75h1.5v3.25h1.5 M5.5 10.25h1.5V7" }
                    }
                }
                Rectangle {
                    id: spark
                    visible: !light.done && !light.failed
                    width: 3; height: 3; radius: light.square ? 0 : 1.5
                    color: light.ink
                    y: 5.5
                    SequentialAnimation on x {
                        running: cap.visible && light.running > 0 && !Theme.reduceMotion
                        loops: Animation.Infinite
                        NumberAnimation { from: 4.5; to: 8.5; duration: 700; easing.type: Easing.InOutSine }
                        PauseAnimation { duration: 250 }
                    }
                    x: 7
                }
                PathIcon {
                    anchors.centerIn: parent
                    visible: light.done || light.failed
                    size: 13; lineWidth: 2.2
                    color: light.ink
                    path: light.failed ? "M6 6l12 12 M18 6L6 18" : "M5 12.5l4.5 4.5L19 7.5"
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, 130)
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: light.words
                color: light.ink
                font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 1); font.weight: Font.DemiBold
            }
            Text {
                visible: light.far !== ""
                anchors.verticalCenter: parent.verticalCenter
                text: light.far
                color: light.ink
                opacity: 0.85
                font.family: light.t.font; font.pixelSize: Theme.fs(light.sz.font - 1); font.weight: Font.DemiBold
                font.features: { "tnum": 1 }
            }
        }
    }
}
