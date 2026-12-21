import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// One run, box by box (canvas step "Didn’t finish"): how many files went
// through each box and how long it took; where it stopped, in plain words;
// and Run again from that box, with the files done so far kept.
Item {
    id: rep
    required property var app
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var editor: Workflows.editor
    readonly property var run: app.shownRun || ({})
    readonly property var rows: {
        const out = []
        const rn = run.nodes || {}
        for (const n of editor.nodes) if (rn[n.id] && (rn[n.id].in > 0 || n.isStart || rn[n.id].error)) out.push({ n: n, r: rn[n.id] })
        out.sort((a, b) => a.n.x - b.n.x)
        return out
    }
    readonly property bool unplugged: rows.some((x) => x.r.code === "unplugged")
    readonly property int runIndex: editor.runs.findIndex((r) => r.run === run.run)

    Item {
        id: left
        x: 12; y: 12
        width: parent.width - right.width - 36; height: parent.height - 24
        Row {
            id: head
            width: parent.width
            spacing: 8
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("This run, box by box"); color: rep.c.text; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; font.family: rep.t.font }
        }
        Row {
            anchors.right: parent.right; anchors.verticalCenter: head.verticalCenter
            spacing: 4
            PushButton { fontSize: 12; text: "‹"; enabled: rep.runIndex >= 0 && rep.runIndex < rep.editor.runs.length - 1; property string command: "olderRun"; onClicked: rep.app.showRun(rep.editor.runs[rep.runIndex + 1]) }
            Text { anchors.verticalCenter: parent.verticalCenter; text: rep.run.when || ""; color: rep.c.text; font.pixelSize: Theme.fs(12); font.family: rep.t.font }
            PushButton { fontSize: 12; text: "›"; enabled: rep.runIndex > 0; property string command: "newerRun"; onClicked: rep.app.showRun(rep.editor.runs[rep.runIndex - 1]) }
            PushButton { fontSize: 12; text: qsTr("All runs"); property string command: "allRuns"; onClicked: rep.app.showRun(null) }
        }
        ListView {
            y: head.height + 12
            width: parent.width; height: parent.height - y
            clip: true
            model: rep.rows
            delegate: Item {
                required property var modelData
                required property int index
                width: ListView.view.width; height: Math.max(38, why.implicitHeight + 16)
                Rectangle { visible: parent.index > 0; width: parent.width; height: 1; color: Theme.c.divider }
                Rectangle {
                    x: 0; anchors.verticalCenter: parent.verticalCenter
                    width: 24; height: 24; radius: Tokens.square ? 0 : 12
                    color: Tokens.soft(modelData.r.error ? "bad" : "ok")
                    border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
                    PathIcon { anchors.centerIn: parent; path: modelData.r.error ? Icons.warn : Icons.check; size: 13; lineWidth: 2.6; color: Tokens.toneInk(modelData.r.error ? "bad" : "ok") }
                }
                Text { x: 34; anchors.verticalCenter: parent.verticalCenter; width: 150; elide: Text.ElideRight; text: modelData.n.title; color: rep.c.text; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.family: rep.t.font }
                Text {
                    id: why
                    x: 194; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 194 - 60
                    wrapMode: Text.Wrap
                    text: modelData.r.error ? qsTr("Stopped: %1").arg(modelData.r.error)
                        : modelData.n.isStart ? Workflows.kindWords(modelData.n.kindOut, modelData.r.in)
                        : modelData.n.isIf ? qsTr("%1 yes, %2 no").arg(modelData.r.out).arg(modelData.r.no)
                        : qsTr("All %1 done").arg(modelData.r.out)
                    color: modelData.r.error ? Tokens.toneInk("bad") : Tokens.toneInk("ok")
                    font.pixelSize: Theme.fs(12); font.weight: modelData.r.error ? Font.DemiBold : Font.Normal; font.family: rep.t.font
                }
                Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: modelData.r.error || modelData.n.isStart ? "" : (modelData.r.ms < 1000 ? qsTr("<1 s") : Math.round(modelData.r.ms / 1000) + " s"); color: rep.c.muted; font.pixelSize: Theme.fs(11.5); font.family: rep.t.font }
            }
        }
    }

    // What now: a deep card in the workflow's colour
    Rectangle {
        id: right
        anchors.right: parent.right; anchors.rightMargin: 12; y: 12
        width: 250; height: parent.height - 24
        radius: Tokens.square ? 0 : 10
        color: rep.run.ok ? Tokens.soft("ok") : Tokens.deep(rep.editor.hue)
        border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
        readonly property color ink: rep.run.ok ? rep.c.text : Tokens.deepInk
        Column {
            x: 15; y: 14; width: parent.width - 30
            spacing: 9
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: rep.run.ok ? qsTr("It went through") : rep.unplugged ? qsTr("Plug the drive in") : qsTr("It stopped at %1").arg(rep.run.stoppedTitle || "")
                color: right.ink; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold; font.family: rep.t.font
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: rep.run.ok ? qsTr("%1 in %2.").arg(rep.run.filesText).arg(rep.run.took)
                    : rep.run.kept ? qsTr("The files done so far are kept for 7 days, so nothing has to be done twice.") : qsTr("Its files aren’t kept any more: run it from the start.")
                color: right.ink; opacity: 0.85; font.pixelSize: Theme.fs(12); font.family: rep.t.font
            }
            PushButton {
                visible: rep.run.ok === false && rep.run.kept === true
                text: qsTr("Run again from here")
                property string command: "runAgain"
                primary: true
                enabled: !rep.editor.running
                onClicked: rep.editor.runAgain(rep.run.run)
            }
            PushButton {
                visible: rep.run.ok === false && rep.run.stoppedAt !== undefined
                text: qsTr("Change that box")
                property string command: "changeBox"
                onClicked: { rep.editor.selected = rep.run.stoppedAt; rep.app.sideTab = "box" }
            }
            PushButton {
                visible: rep.run.ok === true && (rep.run.outputs || []).length > 0
                text: qsTr("Show in Files")
                property string command: "showInFiles"
                onClicked: Workflows.openFolderOf(rep.run.outputs[0])
            }
        }
        Column {
            x: 15; anchors.bottom: parent.bottom; anchors.bottomMargin: 14
            width: parent.width - 30
            spacing: 6
            Text { text: qsTr("Last runs"); color: right.ink; opacity: 0.85; font.pixelSize: Theme.fs(11); font.family: rep.t.font }
            Row {
                spacing: 4
                height: 30
                Repeater {
                    model: rep.editor.runs.slice(0, 14).reverse()
                    delegate: Rectangle {
                        required property var modelData
                        anchors.bottom: parent.bottom
                        width: 11; height: modelData.ok ? 10 + Math.min(20, modelData.files) : 30
                        radius: Tokens.square ? 0 : 2
                        color: modelData.ok ? Qt.rgba(1, 1, 1, rep.run.ok ? 0 : 0.5) : (Tokens.mono ? Tokens.paper : "#FDE68A")
                        border.width: rep.run.ok || Tokens.mono ? 1 : 0; border.color: rep.run.ok ? Tokens.ok : Tokens.paper
                        opacity: modelData.run === rep.run.run ? 1 : 0.8
                    }
                }
            }
        }
    }
}
