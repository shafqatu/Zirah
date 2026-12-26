import QtQuick
import QtMultimedia
import Zirah.Ui

// Quick Look's player for a video or a piece of music: the picture (or a
// big note for music), play and pause, and how far it's got (click to jump).
// Loaded on its own, so Quick Look still works where Qt Multimedia isn't.
Item {
    id: media
    property string source: ""
    property bool video: true
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    function stop() { player.stop() }
    function toggle() { player.playbackState === MediaPlayer.PlayingState ? player.pause() : player.play() }

    MediaPlayer {
        id: player
        videoOutput: output
        audioOutput: AudioOutput {}
    }
    // Plays as soon as it's given something to play (a new one replaces the
    // last): the player gets it here, then starts, in that order
    onSourceChanged: {
        player.stop()
        player.source = source
        if (source !== "") player.play()
    }
    VideoOutput {
        id: output
        visible: media.video
        anchors.fill: parent; anchors.bottomMargin: controls.height + 10
        fillMode: VideoOutput.PreserveAspectFit
    }
    PathIcon {
        visible: !media.video
        anchors.centerIn: parent; anchors.verticalCenterOffset: -controls.height / 2
        size: 120; lineWidth: 1.4
        path: "M9 18V5l12-2v13 M9 18a3 3 0 1 1-6 0a3 3 0 0 1 6 0z M21 16a3 3 0 1 1-6 0a3 3 0 0 1 6 0z"
        color: media.mono ? media.t.text : media.t.accent
    }
    MouseArea { anchors.fill: output; enabled: media.video; onClicked: media.toggle() }

    Row {
        id: controls
        anchors.bottom: parent.bottom
        width: parent.width; height: 34
        spacing: 12
        Rectangle {
            id: playButton
            width: 34; height: 34; radius: Theme.t.appRadius === 0 ? 0 : 17
            color: media.mono ? "transparent" : media.t.accent
            border.width: media.mono ? 1 : 0; border.color: media.t.text
            PathIcon {
                anchors.centerIn: parent
                size: 15; lineWidth: 2.2
                path: player.playbackState === MediaPlayer.PlayingState ? "M8.5 5.5v13 M15.5 5.5v13" : "M8 5.5v13l10-6.5z"
                color: media.mono ? media.t.text : media.t.onAccent
            }
            MouseArea { id: playMouse; anchors.fill: parent; hoverEnabled: true; onClicked: media.toggle() }
            HoverTip { target: playButton; hovered: playMouse.containsMouse; text: playButton.Accessible.name }
            Accessible.role: Accessible.Button
            Accessible.name: player.playbackState === MediaPlayer.PlayingState ? qsTr("Pause") : qsTr("Play")
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            function clock(ms) { const s = Math.floor(ms / 1000); return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0") }
            text: clock(player.position) + " / " + clock(player.duration)
            color: media.t.muted
            font.family: media.t.font; font.pixelSize: Theme.fs(12); font.features: { "tnum": 1 }
        }
        Rectangle {
            id: bar
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 34 - 12 - 90 - 12; height: 6
            radius: Theme.t.appRadius === 0 ? 0 : 3
            color: media.mono ? "transparent" : (media.t.dark ? Qt.rgba(1, 1, 1, 0.14) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1))
            border.width: media.mono ? 1 : 0; border.color: media.t.text
            Rectangle {
                width: player.duration > 0 ? parent.width * player.position / player.duration : 0; height: parent.height
                radius: parent.radius
                color: media.mono ? media.t.text : media.t.accent
            }
            MouseArea {
                id: seekMouse
                anchors.fill: parent; anchors.margins: -8
                hoverEnabled: true
                onClicked: (e) => { if (player.seekable && player.duration > 0) player.position = player.duration * Math.max(0, Math.min(1, (e.x - 8) / bar.width)) }
            }
            HoverTip { target: bar; hovered: seekMouse.containsMouse; text: qsTr("Position") }
            Accessible.role: Accessible.Slider
            Accessible.name: qsTr("Position")
        }
    }
}
