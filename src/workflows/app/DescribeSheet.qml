import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// Describe it (canvas step "Describe it"): a sentence, and the built-in AI
// draws the boxes. What to check comes from Zirah's own reading of those
// boxes, not from the AI. Nothing is saved or run until you open it.
Rectangle {
    id: sheet
    required property var app
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var d: Workflows.described
    width: 700; height: col.height + 40
    radius: Tokens.sheetRadius
    color: Tokens.sheet
    border.width: Tokens.mono ? 2 : 1; border.color: Tokens.mono ? Tokens.ink : Theme.t.popBorder
    MouseArea { anchors.fill: parent }

    Column {
        id: col
        x: 22; y: 20; width: parent.width - 44
        spacing: 13
        Row {
            spacing: 12
            FxIcon { iconId: "ai"; size: 40 }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                Text { text: qsTr("Describe it"); color: sheet.c.text; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold; font.family: sheet.t.font }
                Text { text: qsTr("The built-in AI draws the boxes. It runs on this computer; nothing is sent anywhere."); color: sheet.c.muted; font.pixelSize: Theme.fs(12); font.family: sheet.t.font }
            }
        }
        Text { visible: !Workflows.aiReady && !Workflows.demo.step; width: parent.width; wrapMode: Text.Wrap; text: Workflows.aiWhy; color: Tokens.toneInk("warn"); font.pixelSize: Theme.fs(12.5); font.family: sheet.t.font }
        Text { text: qsTr("What should it do?"); color: sheet.c.text; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: sheet.t.font }
        Rectangle {
            width: parent.width; height: Math.max(58, ask.contentHeight + 20)
            radius: Tokens.square ? 0 : 6
            color: sheet.c.fieldBg
            border.width: ask.activeFocus ? 2 : 1; border.color: ask.activeFocus ? (Tokens.mono ? Tokens.ink : sheet.t.accent) : sheet.c.fieldBorder
            TextEdit {
                id: ask
                x: 11; y: 9; width: parent.width - 22
                wrapMode: TextEdit.Wrap
                text: sheet.d.asked || (Workflows.demo.step === "Describe it" ? qsTr("When a PDF lands in Downloads, move it to Documents › Receipts and tell me.") : "")
                color: sheet.c.fieldText; font.pixelSize: Theme.fs(13.5); font.family: sheet.t.font
                selectByMouse: true
                Text { visible: parent.text === ""; text: qsTr("When a PDF lands in Downloads, move it to Documents › Receipts."); color: sheet.c.muted; font: parent.font }
            }
        }
        Row {
            spacing: 8
            PushButton { primary: !sheet.d.ok; text: Workflows.describing ? qsTr("Drawing…") : qsTr("Draw it"); enabled: Workflows.aiReady && !Workflows.describing && ask.text.trim() !== ""; onClicked: Workflows.describe(ask.text) }
            PushButton { visible: Workflows.describing; text: qsTr("Stop"); onClicked: Workflows.stopDescribing() }
            Text { visible: sheet.d.ok === false; anchors.verticalCenter: parent.verticalCenter; text: sheet.d.why || ""; color: Tokens.toneInk("bad"); font.pixelSize: Theme.fs(12); font.family: sheet.t.font }
        }

        // What it drew
        Rectangle {
            visible: sheet.d.ok === true
            width: parent.width; height: 96
            radius: Tokens.square ? 0 : 10
            color: Tokens.board
            border.width: 1; border.color: Tokens.mono ? Tokens.ink : Tokens.mix("#9333EA", "#FFFFFF", 0.6)
            Text { x: 14; y: 10; text: qsTr("What it drew"); color: sheet.c.text; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.family: sheet.t.font }
            Row {
                x: 14; y: 36
                width: parent.width - 28
                Repeater {
                    model: sheet.d.nodes || []
                    delegate: Row {
                        required property var modelData
                        required property int index
                        readonly property real boxW: ((sheet.width - 72) - ((sheet.d.nodes || []).length - 1) * 26) / Math.max(1, (sheet.d.nodes || []).length)
                        Rectangle { visible: parent.index > 0; anchors.verticalCenter: parent.verticalCenter; width: 26; height: 3; color: Tokens.kind("files") }
                        Rectangle {
                            width: parent.boxW; height: 48
                            radius: Tokens.square ? 0 : 8
                            color: modelData.isStart ? Tokens.deep(Tokens.workflowHue) : Tokens.node
                            border.width: modelData.isStart ? 0 : 1; border.color: Tokens.nodeEdge
                            Row {
                                x: 9; anchors.verticalCenter: parent.verticalCenter
                                spacing: 7
                                FxIcon { visible: !modelData.isStart && modelData.fx !== ""; anchors.verticalCenter: parent.verticalCenter; iconId: modelData.fx; size: 20 }
                                PathIcon { visible: modelData.isStart || modelData.fx === ""; anchors.verticalCenter: parent.verticalCenter; path: modelData.isStart ? Icons.folder : Icons.diamond; size: 16; color: modelData.isStart ? Tokens.deepInk : sheet.c.text }
                                Column {
                                    width: parent.parent.width - 46
                                    Text { width: parent.width; elide: Text.ElideRight; text: modelData.title; color: modelData.isStart ? Tokens.deepInk : sheet.c.text; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.family: sheet.t.font }
                                    Text { width: parent.width; elide: Text.ElideRight; text: modelData.sub; color: modelData.isStart ? Tokens.deepInk : sheet.c.muted; opacity: 0.85; font.pixelSize: Theme.fs(10.5); font.family: sheet.t.font }
                                }
                            }
                        }
                    }
                }
            }
        }
        Column {
            visible: sheet.d.ok === true
            width: parent.width
            spacing: 6
            Text { text: qsTr("Check before you save"); color: sheet.c.text; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.family: sheet.t.font }
            Repeater {
                model: sheet.d.checks || []
                delegate: Row {
                    required property var modelData
                    spacing: 8
                    PathIcon { path: modelData.tone === "ok" ? Icons.check : Icons.warn; size: 15; lineWidth: 2.4; color: Tokens.toneInk(modelData.tone) }
                    Text { text: modelData.text; color: sheet.c.text; font.pixelSize: Theme.fs(12.5); font.family: sheet.t.font }
                }
            }
        }
        Item { width: 1; height: 30 }
    }
    Row {
        anchors.left: parent.left; anchors.leftMargin: 22; anchors.bottom: parent.bottom; anchors.bottomMargin: 24
        Text { text: qsTr("Nothing is saved or run until you open it, look it over and save."); color: sheet.c.muted; font.pixelSize: Theme.fs(11.5); font.family: sheet.t.font }
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 22; anchors.bottom: parent.bottom; anchors.bottomMargin: 18
        spacing: 8
        PushButton { text: qsTr("Cancel"); onClicked: { Workflows.stopDescribing(); sheet.app.sheet = "" } }
        PushButton { visible: sheet.d.ok === true; primary: true; text: qsTr("Open it to check"); onClicked: { sheet.app.sheet = ""; Workflows.useDescribed() } }
    }
}
