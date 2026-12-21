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
    // "Allow as it is…": asks first (the button says "Yes, allow it as it is"), then allows
    function allowAll() {
        if (!confirmAll) { confirmAll = true; return }
        const p = editor.allow()
        confirmAll = false
        app.under = "runs"
        app.toast(p !== "" ? p : qsTr("Allowed. It can run now."))
    }
    function allowIt() {
        const p = editor.hasCommands ? editor.removeCommandsAndAllow() : editor.allow()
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
                        PathIcon { path: ({ reads: Icons.file, writes: Icons.folder, changes: Icons.folder, sends: Icons.globe, runs: Icons.terminal })[modelData.kind] || Icons.file; size: 15; color: Tokens.toneInk(modelData.tone) }
                        Text { text: ({ reads: qsTr("READS"), writes: qsTr("WRITES"), changes: qsTr("CHANGES YOUR FILES"), sends: qsTr("SENDS OUT"), runs: qsTr("RUNS A COMMAND") })[modelData.kind] || ""; color: Tokens.toneInk(modelData.tone); font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.3; font.family: reach.t.font }
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: modelData.text; color: reach.c.text; font.pixelSize: Theme.fs(12.5); font.family: reach.t.font }
                }
            }
        }
    }
    Rectangle {
        id: note
        x: 16; y: tiles.y + tiles.height + 12
        width: parent.width - 32; height: noteText.implicitHeight + 22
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
