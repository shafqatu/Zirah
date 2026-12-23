import QtQuick
import Zirah.Ui
import Zirah.Shell

// The panel under the top bar's workflow pill (WorkflowLight.qml,
// workflowbridge.h): each run with its colour, the box it's at and how far,
// Stop; one that didn't work says why, with See why; then the workflows you
// start yourself (a shortcut or Search), each with Run; and Open Zirah Workflows.
Item {
    id: panel
    readonly property var t: Theme.t
    readonly property bool shown: Shell.openPanel === "workflows"
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.style === "unix" || t.style === "gray"
    width: 320
    height: col.implicitHeight + 28
    readonly property bool dark: t.dark === true
    // Workflow colours are picked on light paper: dark looks lift them toward
    // white, or the dots and bars vanish on the panel
    function lift(c) { return dark ? Qt.tint(c, "#73FFFFFF") : c }
    function safeHue(h) { return mono ? t.text : lift(/^#[0-9A-Fa-f]{6}$/.test(h || "") ? h : "#0F766E") }
    component SmallBtn: Rectangle {
        id: b
        property string text: ""
        property bool primary: false
        signal clicked()
        width: bt.implicitWidth + 20; height: 26
        radius: panel.t.popRadius > 0 ? 7 : 0
        color: primary ? panel.t.accent : (bm.containsMouse ? panel.t.hover : "transparent")
        border.width: primary ? 0 : 1; border.color: panel.t.divider
        Text { id: bt; anchors.centerIn: parent; text: b.text; color: b.primary ? panel.t.onAccent : panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        MouseArea { id: bm; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: b.clicked() }
        Accessible.role: Accessible.Button
        Accessible.name: b.text
    }

    Column {
        id: col
        x: 14; y: 14
        width: parent.width - 28
        spacing: 10

        Text {
            text: WorkflowRuns.running > 0 ? qsTr("Running now") : qsTr("Workflows")
            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
        }
        Text {
            visible: WorkflowRuns.runs.length === 0
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("Nothing is running.")
            color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5)
        }
        // Each run
        Repeater {
            model: WorkflowRuns.runs
            delegate: Item {
                id: run
                required property var modelData
                readonly property bool going: modelData.state === "running"
                readonly property bool bad: modelData.state === "failed"
                readonly property color hue: run.bad ? "#D97706" : panel.safeHue(modelData.hue)
                readonly property real frac: (modelData.items || 0) > 1 ? (modelData.item || 0) / modelData.items
                                           : (modelData.steps || 0) > 0 ? Math.min(1, ((modelData.step || 0) + (run.going ? 0.5 : 1)) / modelData.steps) : 0
                width: col.width
                height: Math.max(44, words.implicitHeight + 12)
                Rectangle { width: 4; height: parent.height; radius: panel.square ? 0 : 2; color: run.hue }
                Column {
                    id: words
                    x: 14
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 14 - action.width - 10
                    spacing: 3
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: run.modelData.name || qsTr("A workflow")
                        color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
                        textFormat: Text.PlainText
                        text: run.bad ? (run.modelData.why || qsTr("It didn’t work"))
                            : !run.going ? qsTr("Done")
                            : (run.modelData.items || 0) > 1 ? qsTr("%1 · %2 of %3").arg(run.modelData.box || "").arg(run.modelData.item || 0).arg(run.modelData.items)
                            : (run.modelData.steps || 0) > 1 ? qsTr("%1 · step %2 of %3").arg(run.modelData.box || "").arg(Math.min((run.modelData.step || 0) + 1, run.modelData.steps)).arg(run.modelData.steps)
                            : (run.modelData.box || qsTr("Starting…"))
                        color: run.bad ? (panel.mono ? panel.t.text : panel.t.dark ? "#FBBF24" : Qt.darker("#D97706", 1.25)) : panel.t.muted
                        font.family: panel.t.font; font.pixelSize: Theme.fs(11)
                    }
                    // How far it is
                    Rectangle {
                        visible: run.going
                        width: parent.width; height: 4
                        radius: panel.square ? 0 : 2
                        color: Qt.alpha(panel.t.text, 0.10)
                        Rectangle {
                            width: Math.max(4, parent.width * run.frac); height: parent.height
                            radius: parent.radius
                            color: run.hue
                            Behavior on width { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.durFast } }
                        }
                    }
                }
                SmallBtn {
                    id: action
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    visible: run.going || run.bad
                    text: run.going ? qsTr("Stop") : qsTr("See why")
                    onClicked: {
                        if (run.going) WorkflowRuns.stop(run.modelData.flow)
                        else { Shell.closePanels(); WorkflowRuns.openApp(run.modelData.flow) }
                    }
                }
            }
        }
        // The ones you start yourself
        Rectangle { visible: WorkflowRuns.startable.length > 0; width: parent.width; height: 1; color: panel.t.divider }
        Text {
            visible: WorkflowRuns.startable.length > 0
            text: qsTr("Start one")
            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
        }
        Repeater {
            model: WorkflowRuns.startable.slice(0, 6)
            delegate: Item {
                id: one
                required property var modelData
                width: col.width; height: 30
                Rectangle {
                    width: 10; height: 10
                    radius: panel.square ? 0 : 5
                    anchors.verticalCenter: parent.verticalCenter
                    color: panel.safeHue(one.modelData.hue)
                }
                Text {
                    x: 18
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 18 - keys.width - runBtn.width - 16
                    elide: Text.ElideRight
                    textFormat: Text.PlainText
                    text: one.modelData.name || ""
                    color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Text {
                    id: keys
                    anchors.right: runBtn.left; anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.PlainText
                    text: one.modelData.keys || ""
                    color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(10.5)
                }
                SmallBtn {
                    id: runBtn
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Run")
                    onClicked: WorkflowRuns.start(one.modelData.id, "bar")
                }
            }
        }
        Text {
            visible: WorkflowRuns.problem !== ""
            width: parent.width; wrapMode: Text.Wrap
            textFormat: Text.PlainText
            text: WorkflowRuns.problem
            color: panel.mono ? panel.t.text : panel.t.dark ? "#FBBF24" : Qt.darker("#D97706", 1.25); font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Text {
            text: qsTr("Open Zirah Workflows")
            color: panel.mono ? panel.t.text : panel.lift(panel.t.accent); font.family: panel.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: { Shell.closePanels(); WorkflowRuns.openApp("") } }
            Accessible.role: Accessible.Link
            Accessible.name: text
        }
    }
}
