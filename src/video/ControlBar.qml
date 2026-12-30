import QtQuick
import Zirah.Ui
import Zirah.Video
import "VideoIcons.js" as Icons

// The control bar floating over the bottom of the video: the seek bar, then
// play, ten seconds back and on (the arrow keys seek five), the time and the chapter, the volume, and
// the buttons that open the side panels, picture-in-picture, full screen and ⋯.
Rectangle {
    id: cb
    required property var player
    property string pane: ""
    property bool fullScreen: false
    property real demoHover: -1
    signal paneClicked(string name)
    signal fullClicked()
    signal pipClicked()
    signal moreClicked(Item from)
    signal speedClicked(Item from)
    readonly property bool narrow: width < 860
    readonly property bool tight: width < 700
    // Narrower still: loops, the picture and picture-in-picture go into ⋯ (Main.qml's openMore)
    readonly property bool cramped: width < 620
    height: 86
    radius: Tokens.barRadius
    color: Tokens.barBg
    border.width: 1; border.color: Tokens.barBorder
    // The classic themes' bevel
    Rectangle {
        visible: Tokens.classic
        anchors.fill: parent; anchors.margins: 1
        color: "transparent"
        border.width: 1; border.color: Theme.t.bevelLight
    }
    // Mono's hard shadow
    Rectangle {
        visible: Tokens.mono
        z: -1
        x: 3; y: 3; width: parent.width; height: parent.height
        color: "#000000"
    }

    SeekBar {
        id: seek
        property bool upright: true      // (a player runs left to right in every language)
        x: 18; y: 14; width: parent.width - 36
        duration: cb.player.duration
        position: cb.player.position
        chapters: cb.player.chapters
        loopA: cb.player.loopA
        loopB: cb.player.loopB
        path: cb.player.isWeb ? "" : cb.player.path
        demoHover: cb.demoHover
        onSeek: (t, exact) => cb.player.seekTo(t, exact)
    }

    Row {
        id: left
        property bool upright: true      // (a player runs left to right in every language)
        x: 12; y: 44
        height: 36
        spacing: 4
        Rectangle {
            id: playButton
            readonly property string command: "playPause"
            width: 36; height: 36
            radius: Tokens.square ? 0 : 18
            color: Tokens.playBg
            border.width: Tokens.mono ? 1 : 0; border.color: "#000000"
            PathIcon {
                anchors.centerIn: parent
                anchors.horizontalCenterOffset: cb.player.paused || cb.player.ended ? 1.5 : 0
                size: 17; lineWidth: 2.6
                path: cb.player.paused || cb.player.ended ? Icons.play : Icons.pause
                color: Tokens.playInk
            }
            MouseArea { id: playMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: cb.player.togglePause() }
            Accessible.role: Accessible.Button
            Accessible.name: cb.player.paused ? qsTr("Play") : qsTr("Pause")
            HoverTip { target: playButton; hovered: playMouse.containsMouse; command: playButton.command; text: playButton.Accessible.name }
        }
        Item { width: 2; height: 1 }
        IconButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.back10; tip: qsTr("Back 10 seconds"); command: "back10"; onClicked: cb.player.seekBy(-10) }
        IconButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.fwd10; tip: qsTr("On 10 seconds"); command: "forward10"; onClicked: cb.player.seekBy(10) }
        Item { width: 6; height: 1 }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: VideoApp.clock(cb.player.position) + "  /  " + VideoApp.clock(cb.player.duration)
            color: Tokens.barInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            font.features: { "tnum": 1 }
        }
        Text {
            visible: !cb.narrow && cb.player.chapter >= 0 && cb.player.chapter < cb.player.chapters.length
            anchors.verticalCenter: parent.verticalCenter
            leftPadding: 8
            width: Math.min(implicitWidth, cb.width - left.x - right.width - 330)
            elide: Text.ElideRight
            text: visible ? cb.player.chapters[cb.player.chapter].title : ""
            color: Tokens.barMuted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        }
    }

    Row {
        id: right
        anchors.right: parent.right; anchors.rightMargin: 10
        y: 46
        height: 32
        spacing: 2
        IconButton {
            icon: cb.player.muted || cb.player.volume === 0 ? Icons.muted : cb.player.volume < 50 ? Icons.volumeLow : Icons.volume
            tip: cb.player.muted ? qsTr("Unmute") : qsTr("Mute")
            command: "mute"
            tipCommand: ""
            tipKey: "M"
            onClicked: cb.player.toggleMute()
        }
        // The volume, up to 150%
        Item {
            id: volume
            visible: !cb.narrow
            width: 92; height: 32
            Rectangle {
                id: vtrack
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width; height: 4
                radius: Tokens.square ? 0 : 2
                color: Tokens.track
                border.width: Tokens.mono ? 1 : 0; border.color: Tokens.trackBorder
                Rectangle {
                    width: parent.width * (cb.player.muted ? 0 : cb.player.volume / 150); height: parent.height
                    radius: parent.radius
                    color: cb.player.volume > 100 ? Tokens.loop : Tokens.barInk
                }
                // 100%
                Rectangle { x: parent.width * 100 / 150; y: -3; width: 1; height: 10; color: Tokens.barMuted }
            }
            MouseArea {
                id: volumeMouse
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                function set(x) { cb.player.setVolume(Math.round(Math.max(0, Math.min(1, x / width)) * 150 / 5) * 5) }
                onPressed: (e) => set(e.x)
                onPositionChanged: (e) => { if (pressed) set(e.x) }
                onWheel: (w) => cb.player.setVolume(cb.player.volume + (w.angleDelta.y > 0 ? 5 : -5))
            }
            Accessible.role: Accessible.Slider
            Accessible.name: qsTr("Volume %1%").arg(Math.round(cb.player.volume))
            // (its keys: Volume Up and Volume Down)
            HoverTip { target: volume; hovered: volumeMouse.containsMouse; text: qsTr("Volume") + " (Up, Down)" }
        }
        Item { width: 4; height: 1; visible: !cb.narrow }
        IconButton { icon: Icons.cc; tip: qsTr("Subtitles"); command: "subtitlesPane"; on: cb.pane === "subtitles"; onClicked: cb.paneClicked("subtitles") }
        IconButton { icon: Icons.audio; tip: qsTr("Sound and speed"); command: "soundPane"; on: cb.pane === "sound"; onClicked: cb.paneClicked("sound") }
        IconButton {
            visible: !cb.tight
            text: (Math.round(cb.player.speed * 100) / 100) + "×"
            tip: qsTr("Speed")
            command: "speed"
            on: cb.player.speed !== 1
            onClicked: cb.speedClicked(this)
        }
        IconButton { visible: !cb.cramped; icon: Icons.loop; tip: qsTr("Loops and frames (L marks A, then B)"); command: "loopPane"; on: cb.pane === "loop" || cb.player.loopA >= 0; onClicked: cb.paneClicked("loop") }
        IconButton { icon: Icons.list; tip: qsTr("Up next and chapters"); command: "nextPane"; on: cb.pane === "next"; onClicked: cb.paneClicked("next") }
        IconButton { visible: !cb.cramped; icon: Icons.sliders; tip: qsTr("The picture"); command: "picturePane"; on: cb.pane === "picture"; onClicked: cb.paneClicked("picture") }
        IconButton { visible: !cb.cramped; icon: Icons.pip; tip: qsTr("Picture in picture (P)"); command: "pip"; on: VideoApp.pip; onClicked: cb.pipClicked() }
        IconButton { icon: cb.fullScreen ? Icons.unfull : Icons.full; tip: cb.fullScreen ? qsTr("Leave full screen (Esc)") : qsTr("Full screen (F)"); command: "fullScreen"; onClicked: cb.fullClicked() }
        IconButton { icon: Icons.more; tip: qsTr("More"); onClicked: cb.moreClicked(this) }
    }
}
