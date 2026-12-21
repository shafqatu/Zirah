import QtQuick
import Zirah.Ui
import Zirah.Workflows
import "Icons.js" as Icons

// Under the board, by default: its runs, newest first; Show opens one box by box
Item {
    id: list
    required property var app
    signal tryClicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var runs: Workflows.editor.runs

    Text { x: 16; y: 14; text: qsTr("Runs"); color: list.c.text; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold; font.family: list.t.font }
    Column {
        visible: list.runs.length === 0
        anchors.centerIn: parent
        spacing: 10
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("No runs yet."); color: list.c.text; font.pixelSize: Theme.fs(13); font.family: list.t.font }
        Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Try it with a file first: you see what each box would do, and nothing changes."); color: list.c.muted; font.pixelSize: Theme.fs(12); font.family: list.t.font }
        PushButton { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Try with a file"); property string command: "tryFile"; onClicked: list.tryClicked() }
    }
    ListView {
        id: view
        x: 12; y: 40
        width: parent.width - 24; height: parent.height - y - 8
        clip: true
        model: list.runs
        boundsBehavior: Flickable.StopAtBounds
        delegate: Rectangle {
            required property var modelData
            required property int index
            width: view.width; height: 40
            color: hover.containsMouse ? Theme.c.hover : "transparent"
            radius: Tokens.square ? 0 : 6
            Rectangle { visible: parent.index > 0; width: parent.width; height: 1; color: Theme.c.divider }
            Row {
                x: 6; anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 24; height: 24; radius: Tokens.square ? 0 : 12
                    color: Tokens.soft(modelData.ok ? "ok" : "bad")
                    border.width: Tokens.mono ? 1 : 0; border.color: Tokens.ink
                    PathIcon { anchors.centerIn: parent; path: modelData.ok ? Icons.check : Icons.warn; size: 13; lineWidth: 2.6; color: Tokens.toneInk(modelData.ok ? "ok" : "bad") }
                }
                Text { anchors.verticalCenter: parent.verticalCenter; width: 120; text: modelData.when; color: list.c.text; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.family: list.t.font }
                Text { anchors.verticalCenter: parent.verticalCenter; width: 220; elide: Text.ElideRight; text: modelData.filesText + " · " + modelData.byText; color: list.c.muted; font.pixelSize: Theme.fs(12); font.family: list.t.font }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: view.width - 120 - 220 - 24 - 120
                    elide: Text.ElideRight
                    text: modelData.ok ? modelData.took : qsTr("%1: %2").arg(modelData.stoppedTitle).arg(modelData.why)
                    color: modelData.ok ? list.c.muted : Tokens.toneInk("bad"); font.pixelSize: Theme.fs(12); font.family: list.t.font
                }
            }
            PushButton { anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter; fontSize: 12; text: qsTr("Show"); onClicked: list.app.showRun(parent.modelData) }
            MouseArea { id: hover; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.NoButton }
        }
    }
}
