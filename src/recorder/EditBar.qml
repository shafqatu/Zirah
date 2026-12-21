import QtQuick
import Zirah.Ui
import Zirah.Recorder
import "RecorderIcons.js" as Icons

// The bar under a recording: 15 seconds back, play, 15 seconds on, where the
// playhead is, then the edits: Trim to selection, Cut out, Split here,
// Reduce noise and Undo. Narrow windows drop the tools' words.
Rectangle {
    id: bar
    required property var editor
    property bool noiseOn: false
    signal noiseClicked()
    readonly property bool hasSel: editor.selectionFrom >= 0 && editor.selectionTo > editor.selectionFrom
    // Narrower than all the words need: the tools keep their icons only
    TextMetrics { id: words; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold; text: qsTr("Trim to selection") + qsTr("Cut out") + qsTr("Split here") + qsTr("Reduce noise") + qsTr("Undo") }
    TextMetrics { id: clockWords; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold; text: "00:00.0 / 00:00" }
    readonly property bool tight: words.advanceWidth + clockWords.advanceWidth + 5 * 35 + 26 + 34 + 26 + 10 + 9 * 2 + 28 > width
    height: 70
    radius: Tokens.barRadius
    color: Tokens.barBg
    border.width: 1; border.color: Tokens.barBorder
    Rectangle { visible: Tokens.classic; anchors.fill: parent; anchors.margins: 1; color: "transparent"; border.width: 1; border.color: Theme.t.bevelLight }
    Rectangle { visible: Tokens.mono; z: -1; x: 3; y: 3; width: parent.width; height: parent.height; color: Tokens.monoInk }

    Row {
        id: row
        property bool upright: true      // (a player runs left to right in every language)
        anchors.centerIn: parent
        spacing: 2
        IconButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.rew; tip: qsTr("Back 15 seconds"); command: "back15"; size: 26; iconSize: 15; onClicked: Player.skip(-15) }
        // Play: a white disc in the glassy themes
        Item {
            id: playButton
            readonly property string command: "playPause"
            anchors.verticalCenter: parent.verticalCenter
            width: 34; height: 34
            Rectangle {
                anchors.fill: parent
                radius: Tokens.square ? 0 : 17
                color: Tokens.playBg
                border.width: Tokens.classic ? 1 : 0; border.color: "#000000"
            }
            PathIcon {
                anchors.centerIn: parent; anchors.horizontalCenterOffset: Player.playing ? 0 : 1
                size: 16; lineWidth: 2.4
                path: Player.playing ? Icons.pause : Icons.play
                color: Tokens.playInk
            }
            MouseArea {
                id: playMouse
                anchors.fill: parent; cursorShape: Qt.PointingHandCursor
                hoverEnabled: true
                onClicked: {
                    if (Player.path !== bar.editor.path) Player.open(bar.editor.path, true)
                    else Player.togglePlay()
                }
            }
            HoverTip { target: playButton; hovered: playMouse.containsMouse; command: playButton.command; text: playButton.Accessible.name }
            Accessible.role: Accessible.Button
            Accessible.name: Player.playing ? qsTr("Pause (Space)") : qsTr("Play (Space)")
        }
        IconButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.ffw; tip: qsTr("On 15 seconds"); command: "forward15"; size: 26; iconSize: 15; onClicked: Player.skip(15) }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: 6; rightPadding: 4
            text: Player.path === bar.editor.path ? Player.positionText : "0:00.0 / " + RecorderApp.minutes(bar.editor.duration)
            color: Tokens.barInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
            font.features: { "tnum": 1 }
        }
        BarButton {
            anchors.verticalCenter: parent.verticalCenter
            outlined: false; on: bar.hasSel && !bar.noiseOn
            icon: Icons.scissors; text: bar.tight ? "" : qsTr("Trim to selection"); tip: qsTr("Keep only the selection"); command: "trim"
            enabled: bar.hasSel && !bar.editor.busy
            onClicked: bar.editor.trimToSelection()
        }
        BarButton {
            anchors.verticalCenter: parent.verticalCenter
            outlined: false
            icon: Icons.scissors; text: bar.tight ? "" : qsTr("Cut out"); tip: qsTr("Cut the selection out"); command: "cutOut"
            enabled: bar.hasSel && !bar.editor.busy
            onClicked: bar.editor.cutSelection()
        }
        BarButton {
            anchors.verticalCenter: parent.verticalCenter
            outlined: false
            icon: Icons.split; text: bar.tight ? "" : qsTr("Split here"); tip: qsTr("Split into two at the playhead"); command: "split"
            enabled: !bar.editor.busy && Player.path === bar.editor.path && Player.position > 0.1 && Player.position < bar.editor.duration - 0.1
            onClicked: bar.editor.splitAt(Player.position)
        }
        BarButton {
            anchors.verticalCenter: parent.verticalCenter
            outlined: false; on: bar.noiseOn
            icon: Icons.sparkle; text: bar.tight ? "" : qsTr("Reduce noise"); tip: qsTr("Reduce hiss and hum"); command: "reduceNoise"
            enabled: !bar.editor.busy
            onClicked: bar.noiseClicked()
        }
        BarButton {
            anchors.verticalCenter: parent.verticalCenter
            outlined: false
            icon: Icons.undo; text: bar.tight ? "" : qsTr("Undo"); command: "undo"; tip: bar.editor.undoText !== "" ? bar.editor.undoText : qsTr("Undo")
            enabled: bar.editor.canUndo && !bar.editor.busy
            onClicked: bar.editor.undo()
        }
    }
}
