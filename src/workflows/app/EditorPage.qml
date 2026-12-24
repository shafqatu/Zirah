import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// One workflow (canvas steps "The diagram" to "From someone else"): its
// header, the board, and under it the runs, a try with a file, one run box
// by box, or what a workflow from someone else can reach.
Item {
    id: page
    required property var app
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var editor: Workflows.editor
    property alias board: board
    property alias reach: reachPanel
    property alias report: runReport

    // Files to try it with, or to run it on: Zirah's own picker
    readonly property QtObject tryDialog: QtObject {
        function open() { Workflows.choose("try", qsTr("Try it with a file"), false, false, "") }
    }
    readonly property QtObject runDialog: QtObject {
        function open() { Workflows.choose("run", qsTr("Run it on files"), false, true, "") }
    }
    Connections {
        target: Workflows
        function onChosen(purpose, paths) {
            if (purpose === "try") page.editor.tryWith(paths[0])
            else if (purpose === "run") page.editor.runNow(paths)
        }
    }
    function runClicked() {
        if (editor.needsFilesToRun()) runDialog.open()
        else editor.runNow([])
    }

    // ---- the header
    Item {
        id: header
        width: parent.width; height: 62
        Rectangle {
            id: square
            x: 16; anchors.verticalCenter: parent.verticalCenter
            width: 36; height: 36; radius: Tokens.square ? 0 : 8
            color: Tokens.squareBg(page.editor.hue)
            border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
            PathIcon { anchors.centerIn: parent; path: Icons.flow; size: 20; color: Tokens.squareInk(page.editor.hue); lineWidth: 2 }
        }
        Column {
            x: square.x + square.width + 11; anchors.verticalCenter: parent.verticalCenter
            width: buttons.x - x - 12
            spacing: 1
            Row {
                spacing: 8
                Text {
                    id: title
                    text: page.editor.name
                    color: page.c.text; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold; font.family: page.t.font
                    elide: Text.ElideRight; width: Math.min(implicitWidth, parent.parent.width - 140)
                    MouseArea { anchors.fill: parent; enabled: !page.editor.viewOnly; cursorShape: Qt.IBeamCursor; onClicked: { page.editor.selected = ""; page.app.sideTab = "box" } }
                }
                Pill {
                    anchors.verticalCenter: title.verticalCenter
                    visible: page.editor.viewOnly || page.app.under === "try" || (page.app.under === "run" && page.app.shownRun && !page.app.shownRun.ok)
                    tone: page.editor.viewOnly ? "warn" : page.app.under === "try" ? "ok" : "bad"
                    icon: page.editor.viewOnly ? Icons.eye : page.app.under === "try" ? Icons.eye : Icons.warn
                    text: page.editor.viewOnly ? qsTr("View only") : page.app.under === "try" ? qsTr("Trying it with %1").arg(page.editor.tryResult.file || "") : qsTr("Didn’t finish")
                }
            }
            Text {
                width: parent.width; elide: Text.ElideRight
                text: page.editor.viewOnly ? (page.editor.origin.text || qsTr("From someone else"))
                    : page.app.under === "run" && page.app.shownRun ? qsTr("Run of %1 · %2").arg(page.app.shownRun.when).arg(page.app.shownRun.filesText + ", " + page.app.shownRun.byText)
                    : page.editor.startLine
                color: page.c.muted; font.pixelSize: Theme.fs(12); font.family: page.t.font
            }
        }
        Row {
            id: buttons
            anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            visible: !page.editor.viewOnly
            PushButton { text: qsTr("Share…"); icon: Icons.share; property string command: "share"; onClicked: page.app.sheet = "share" }
            PushButton { text: page.editor.trying ? qsTr("Trying…") : qsTr("Try with a file"); enabled: !page.editor.trying; property string command: "tryFile"; onClicked: tryDialog.open() }
            PushButton { primary: true; text: page.editor.running ? qsTr("Running…") : qsTr("Run"); enabled: !page.editor.running; property string command: "run"; onClicked: page.runClicked() }
        }
    }

    // ---- the board
    Board {
        id: board
        x: 12; y: header.height
        width: parent.width - 24
        height: Math.max(260, parent.height - y - under.height - 22)
        app: page.app
    }

    // ---- under the board
    Rectangle {
        id: under
        x: 12; y: board.y + board.height + 10
        width: parent.width - 24
        height: Math.min(330, Math.max(250, page.height * 0.42))
        radius: Tokens.square ? 0 : 10
        color: page.c.card
        border.width: 1; border.color: page.c.cardBorder
        clip: true
        RunsList { anchors.fill: parent; visible: page.app.under === "runs"; app: page.app; onTryClicked: tryDialog.open() }
        TryStrip { anchors.fill: parent; visible: page.app.under === "try"; app: page.app; board: board; onAnother: tryDialog.open() }
        RunReport { id: runReport; anchors.fill: parent; visible: page.app.under === "run"; app: page.app }
        ReachPanel { id: reachPanel; anchors.fill: parent; visible: page.app.under === "reach"; app: page.app }
    }
}
