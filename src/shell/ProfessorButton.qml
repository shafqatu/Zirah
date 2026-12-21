import QtQuick
import QtQuick.Window
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// The helper's face: his card (ProfessorPanel.qml). He sits still up
// here, so he costs nothing (Control Panel › Notifications hides him)
BarButton {
    id: professor
    property int barH: Shell.barHeight
    property bool arrange: false
    signal act(string action)
    readonly property bool shown: Shell.prefs["professor.show"] !== false
    visible: shown
    width: shown ? 34 : 0
    height: Math.min(31, barH - 2)
    active: Shell.openPanel === "professor"
    tip: professor.working ? qsTr("Professor: thinking") : professor.aiState === "paused" ? qsTr("Professor: the AI is paused")
         : Weekly.waiting !== "" ? qsTr("Professor: last week’s report is ready") : qsTr("Professor: ask, or tell him what to do")
    Accessible.role: Accessible.Button
    Accessible.name: tip
    // (the tour ends with a click on him)
    onClicked: if (arrange) return; else if (Guide.wantsFace) Guide.faceClicked(); else professor.act("professor")
    readonly property string aiState: Ai.present && Ai.on ? (Ai.status.state || "") : ""
    readonly property bool working: aiState === "working" || aiState === "starting"
    // (one item: the button lays its children out in a row)
    Item {
        width: face.box; height: face.box
        Image {
            id: face
            readonly property int box: Math.min(29, professor.barH - 3)
            anchors.fill: parent
            source: professor.shown ? "file:///usr/share/zirah/professor/face-" + (professor.t.style === "mono" ? "pen" : "ink") + ".webp" : ""
            sourceSize: Qt.size(box * Screen.devicePixelRatio, box * Screen.devicePixelRatio)
            smooth: true; mipmap: true
        }
        // The one door to the professor and the AI (16 Dec 2026): a ring
        // turns while he works, a thin one shows the AI is awake, a small
        // mark that it's paused; nothing while it's asleep or off. Only a
        // turning ring costs repaints.
        Shape {
            id: ring
            visible: professor.working || professor.aiState === "ready"
            anchors.centerIn: face
            width: face.box + 4; height: width
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: professor.t.style === "mono" ? professor.t.barText : Theme.c.accent
                strokeWidth: professor.working ? 2.2 : 1.2
                fillColor: "transparent"
                capStyle: ShapePath.RoundCap
                PathAngleArc {
                    centerX: ring.width / 2; centerY: ring.height / 2
                    radiusX: ring.width / 2 - 1.2; radiusY: radiusX
                    startAngle: -90
                    sweepAngle: professor.working ? 250 : 360
                }
            }
            RotationAnimator on rotation {
                running: professor.working && ring.visible && !Theme.reduceMotion
                from: 0; to: 360; duration: Theme.durBreath
                loops: Animation.Infinite
            }
            opacity: professor.working ? 1 : 0.55
        }
        Rectangle {
            visible: professor.aiState === "paused" || professor.aiState === "broken"
            anchors { right: face.right; bottom: face.bottom; rightMargin: -2; bottomMargin: -1 }
            width: 10; height: 10; radius: professor.t.style === "mono" || professor.t.style === "unix" || professor.t.style === "gray" ? 2 : 5
            color: professor.aiState === "broken" ? "#D97706" : (professor.t.style === "mono" ? professor.t.barText : "#64748B")
            border.width: 1; border.color: professor.t.style === "mono" ? "#FFFFFF" : professor.t.barSolid
            Row {
                visible: professor.aiState === "paused"
                anchors.centerIn: parent; spacing: 1.5
                Rectangle { width: 1.5; height: 5; color: "#FFFFFF" }
                Rectangle { width: 1.5; height: 5; color: "#FFFFFF" }
            }
        }
        // His weekly report waits to be read (src/report)
        Rectangle {
            visible: Weekly.waiting !== ""
            anchors { right: face.right; top: face.top; rightMargin: -3; topMargin: -1 }
            width: 10; height: 10; radius: professor.t.style === "mono" || professor.t.style === "unix" || professor.t.style === "gray" ? 2 : 5
            color: professor.t.style === "mono" ? "#000000" : "#F59E0B"
            border.width: 1; border.color: professor.t.style === "mono" ? "#FFFFFF" : professor.t.barSolid
        }
    }
}
