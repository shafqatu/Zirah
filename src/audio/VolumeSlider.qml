import QtQuick
import Zirah.Ui
import Zirah.Audio
import "AudioIcons.js" as Icons

// The speaker (mute) and a short slider for the volume, 0–100.
Row {
    id: v
    property var player
    property color ink: Tokens.barInk
    spacing: 4
    IconButton {
        anchors.verticalCenter: parent.verticalCenter
        size: 30; iconSize: 17
        ink: v.ink
        icon: v.player.muted || v.player.volume <= 0 ? Icons.muted : v.player.volume < 50 ? Icons.volumeLow : Icons.volume
        tip: v.player.muted ? qsTr("Unmute") : qsTr("Mute")
        command: "mute"
        tipCommand: ""
        tipKey: "M"
        onClicked: v.player.toggleMute()
    }
    Item {
        id: slider
        anchors.verticalCenter: parent.verticalCenter
        width: 64; height: 16
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width; height: 4
            radius: Tokens.square ? 0 : 2
            color: Tokens.track
            Rectangle { width: parent.width * (v.player.muted ? 0 : v.player.volume / 100); height: parent.height; radius: parent.radius; color: Tokens.mono ? "#000000" : v.ink }
        }
        Accessible.role: Accessible.Slider
        Accessible.name: qsTr("Volume")
        Accessible.description: v.player.muted ? qsTr("Muted") : qsTr("%1 percent").arg(Math.round(v.player.volume))
        MouseArea {
            id: volumeMouse
            anchors.fill: parent
            anchors.topMargin: -6; anchors.bottomMargin: -6
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            function set(x) { v.player.setVolume(Math.round(Math.max(0, Math.min(1, x / width)) * 100)) }
            onPressed: (e) => set(e.x)
            onPositionChanged: (e) => { if (pressed) set(e.x) }
            onWheel: (w) => v.player.setVolume(v.player.volume + (w.angleDelta.y > 0 ? 5 : -5))
        }
        // (its keys: Volume Up and Volume Down)
        HoverTip { target: slider; hovered: volumeMouse.containsMouse; text: qsTr("Volume") + " (Up, Down)" }
    }
}
