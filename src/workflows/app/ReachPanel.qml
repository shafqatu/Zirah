import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// A workflow from someone else (canvas step "From someone else"): what it
// can reach, worked out from its boxes, and the ways to allow it (or not).
Item {
    id: reach
    required property var app
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var editor: Workflows.editor
    property bool confirmAll: false
    // Its questions (0.9.7): your own folder, box or network in place of the sender's
    property var answers: ({})
    Connections { target: reach.editor; function onChanged() { reach.answers = ({}) } }
    function answerOf(q) { return answers[q.index] !== undefined ? answers[q.index] : q.answer }
    function allAnswers() { const a = {}; for (const q of editor.questions) a[q.index] = answerOf(q); return a }
    // "Allow as it is…": asks first (the button says "Yes, allow it as it is"), then allows
    function allowAll() {
        if (!confirmAll) { confirmAll = true; return }
        const p = editor.allowWith(allAnswers(), false)
        confirmAll = false
        app.under = "runs"
        app.toast(p !== "" ? p : qsTr("Allowed. It can run now."))
    }
    function allowIt() {
        const p = editor.allowWith(allAnswers(), editor.hasCommands)
        app.under = "runs"
        app.toast(p !== "" ? p : qsTr("Allowed. It can run now."))
    }

    Row {
        id: head
        x: 16; y: 14
        spacing: 8
        Text { text: qsTr("What “%1” can reach").arg(reach.editor.name); color: reach.c.text; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; font.family: reach.t.font }
        Text { anchors.baseline: parent.children[0].baseline; text: qsTr("Worked out from its boxes"); color: reach.c.muted; font.pixelSize: Theme.fs(12); font.family: reach.t.font }
    }
    Grid {
        id: tiles
        x: 16; y: head.y + head.height + 12
        width: parent.width - 32
        columns: Math.max(1, Math.min(4, reach.editor.reach.length))
        spacing: 10
        Repeater {
            model: reach.editor.reach
            delegate: Rectangle {
                required property var modelData
                width: (tiles.width - (tiles.columns - 1) * tiles.spacing) / tiles.columns
                height: 74
                radius: Tokens.square ? 0 : 10
                color: Tokens.soft(modelData.tone)
                border.width: Tokens.mono ? (modelData.tone === "ok" ? 1 : 2) : 1
                border.color: Tokens.mono ? Tokens.ink : Tokens.toneInk(modelData.tone)
                Column {
                    x: 12; y: 10; width: parent.width - 24
                    spacing: 5
                    Row {
                        spacing: 6
                        PathIcon { path: ({ reads: Icons.file, writes: Icons.folder, changes: Icons.folder, sends: Icons.globe, runs: Icons.terminal, box: Icons.box, hook: Icons.hook, ai: Icons.shield, opens: Icons.chevron })[modelData.kind] || Icons.file; size: 15; color: Tokens.toneInk(modelData.tone) }
                        Text { text: ({ reads: qsTr("READS"), writes: qsTr("WRITES"), changes: qsTr("CHANGES"), sends: qsTr("SENDS OUT"), runs: qsTr("RUNS A COMMAND"), box: qsTr("IN A BOX"), hook: qsTr("A WEB HOOK"), ai: qsTr("BUILT-IN AI"), opens: qsTr("OPENS") })[modelData.kind] || ""; color: Tokens.toneInk(modelData.tone); font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.3; font.family: reach.t.font }
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: modelData.text; color: reach.c.text; font.pixelSize: Theme.fs(12.5); font.family: reach.t.font }
                }
            }
        }
    }
    // It asks you: the sender's folders, boxes and network become yours
    Rectangle {
        id: asks
        visible: reach.editor.viewOnly && reach.editor.questions.length > 0
        x: 16; y: tiles.y + tiles.height + 12
        width: visible ? Math.min(360, (parent.width - 32) * 0.46) : 0
        height: Math.min(parent.height - y - 54, askCol.height + 22)
        radius: Tokens.square ? 0 : 10
        color: reach.c.card
        border.width: 1; border.color: reach.c.cardBorder
        clip: true
        Flickable {
            anchors.fill: parent; anchors.margins: 11
            contentHeight: askCol.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: askCol
                width: parent.width
                spacing: 8
                Text { text: qsTr("IT ASKS YOU"); color: reach.c.muted; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6; font.family: reach.t.font }
                Repeater {
                    model: reach.editor.questions
                    delegate: Column {
                        required property var modelData
                        width: askCol.width
                        spacing: 4
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.text; color: reach.c.text; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.family: reach.t.font }
                        QuestionField {
                            width: parent.width
                            type: modelData.type
                            value: reach.answerOf(modelData)
                            was: modelData.type === "network" ? "" : String(modelData.was || "")
                            chooseKey: "reach." + modelData.index
                            onAnswered: (v) => { const a = Object.assign({}, reach.answers); a[modelData.index] = v; reach.answers = a }
                        }
                    }
                }
            }
        }
    }
    Rectangle {
        id: note
        x: asks.visible ? asks.x + asks.width + 10 : 16; y: tiles.y + tiles.height + 12
        width: parent.width - x - 16; height: noteText.implicitHeight + 22
        radius: Tokens.square ? 0 : 10
        color: Tokens.mono ? Tokens.paper : Tokens.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.05)
        border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
        Row {
            x: 12; y: 11
            spacing: 10
            FxIcon { iconId: "security"; size: 28 }
            Text {
                id: noteText
                width: note.width - 62
                wrapMode: Text.Wrap; textFormat: Text.StyledText
                text: qsTr("<b>View only:</b> nothing in it runs until you allow it. A Run a command box can do anything you can, the network included, so read it before allowing it.")
                      + (reach.editor.questions.length ? "<br>" + qsTr("Your answers go in when you allow it; theirs are only shown.") : "")
                color: reach.c.text; font.pixelSize: Theme.fs(12); font.family: reach.t.font
            }
        }
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 16; anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        spacing: 8
        visible: reach.editor.viewOnly
        PushButton { text: qsTr("Delete it"); danger: true; property string command: "deleteIt"; onClicked: Workflows.remove(reach.editor.id) }
        PushButton {
            text: reach.confirmAll ? qsTr("Yes, allow it as it is") : qsTr("Allow as it is…")
            danger: reach.confirmAll
            property string command: "allowAsIs"
            onClicked: reach.allowAll()
        }
        PushButton {
            primary: true
            text: reach.editor.hasCommands ? qsTr("Take out the command, then allow") : qsTr("Allow it")
            property string command: "allow"
            onClicked: reach.allowIt()
        }
    }
    Text {
        visible: !reach.editor.viewOnly
        anchors.right: parent.right; anchors.rightMargin: 16; anchors.bottom: parent.bottom; anchors.bottomMargin: 18
        text: qsTr("Allowed: it can run.")
        color: Tokens.toneInk("ok"); font.pixelSize: Theme.fs(12); font.family: reach.t.font
    }
}
