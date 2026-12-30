import QtQuick
import Zirah.Ui
import Zirah.Audio
import "AudioIcons.js" as Icons

// The playing bar, dark glass floating over the panel (as Zirah Video's
// control bar): the song with its cover, the transport and the seek bar, and
// the buttons for the words, the queue, the sound, the output and the mini
// player. On the Now playing stage the seek bar runs along its top.
Rectangle {
    id: bar
    property bool stage: false
    property string pane: ""
    property bool lyricsOn: false
    signal paneClicked(string name)
    signal lyricsClicked()
    signal outputClicked(Item from)
    signal miniClicked()
    signal moreClicked(Item from)
    signal songClicked()

    readonly property var player: AudioApp.player
    readonly property var queue: AudioApp.queue
    readonly property var now: AudioApp.nowPlaying
    readonly property bool narrow: width < 700
    readonly property bool tight: width < 600
    implicitHeight: stage ? 84 : 72
    radius: Tokens.barRadius
    color: Tokens.barBg
    border.width: 1
    border.color: Tokens.barBorder
    // Clicks on the bar stay on it
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }

    component Transport: Row {
        property bool upright: true      // (a player runs left to right in every language)
        spacing: 6
        IconButton {
            visible: !bar.tight || bar.stage
            anchors.verticalCenter: parent.verticalCenter
            icon: Icons.shuffle; tip: qsTr("Shuffle"); command: "shuffleQueue"; on: bar.queue.shuffle
            size: 32; iconSize: 17
            onClicked: bar.queue.shuffle = !bar.queue.shuffle
        }
        IconButton {
            anchors.verticalCenter: parent.verticalCenter
            icon: Icons.prev; tip: qsTr("Previous"); command: "previousTrack"; size: 32; iconSize: 17
            enabled: bar.queue.count > 0
            onClicked: AudioApp.previous()
        }
        Rectangle {
            id: playButton
            readonly property string command: "playPause"
            anchors.verticalCenter: parent.verticalCenter
            width: 38; height: 38; radius: Tokens.square ? 0 : 19
            color: Tokens.playBg
            border.width: Tokens.mono ? 2 : 0; border.color: "#000000"
            Accessible.role: Accessible.Button
            Accessible.name: AudioApp.playing ? qsTr("Pause") : qsTr("Play")
            PathIcon {
                anchors.centerIn: parent
                anchors.horizontalCenterOffset: AudioApp.playing ? 0 : 1
                size: 18; lineWidth: AudioApp.playing ? 2.6 : 2.2
                path: AudioApp.playing ? Icons.pause : Icons.play
                color: Tokens.playInk
            }
            MouseArea { id: playMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: AudioApp.togglePause() }
            HoverTip { target: playButton; hovered: playMouse.containsMouse; command: playButton.command; text: playButton.Accessible.name }
        }
        IconButton {
            anchors.verticalCenter: parent.verticalCenter
            icon: Icons.next; tip: qsTr("Next"); command: "nextTrack"; size: 32; iconSize: 17
            enabled: bar.queue.canGoNext
            onClicked: AudioApp.next()
        }
        IconButton {
            visible: !bar.tight || bar.stage
            anchors.verticalCenter: parent.verticalCenter
            icon: bar.queue.repeat === "one" ? Icons.repeatOne : Icons.repeat
            tip: bar.queue.repeat === "off" ? qsTr("Repeat all") : bar.queue.repeat === "all" ? qsTr("Repeat this song") : qsTr("Repeat off")
            on: bar.queue.repeat !== "off"
            size: 32; iconSize: 17
            onClicked: bar.queue.repeat = bar.queue.repeat === "off" ? "all" : bar.queue.repeat === "all" ? "one" : "off"
        }
    }

    component Tools: Row {
        spacing: 2
        IconButton { visible: !bar.tight || bar.stage; anchors.verticalCenter: parent.verticalCenter; icon: Icons.lyrics; tip: qsTr("Words", "song"); command: "nowPlaying"; on: bar.lyricsOn; size: 30; iconSize: 17; onClicked: bar.lyricsClicked() }
        IconButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.queue; tip: qsTr("Up next"); command: "queuePane"; on: bar.pane === "queue"; size: 30; iconSize: 17; onClicked: bar.paneClicked("queue") }
        IconButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.eq; tip: qsTr("Sound"); command: "soundPane"; on: bar.pane === "sound"; size: 30; iconSize: 17; onClicked: bar.paneClicked("sound") }
        IconButton {
            id: outputButton
            anchors.verticalCenter: parent.verticalCenter
            icon: AudioApp.casting ? Icons.cast : Icons.headphones
            on: AudioApp.casting
            tip: qsTr("Plays on", "over the speakers and headphones the sound can come out of")
            command: "output"
            size: 30; iconSize: 17
            onClicked: bar.outputClicked(outputButton)
        }
        IconButton { visible: !bar.tight || bar.stage; anchors.verticalCenter: parent.verticalCenter; icon: Icons.mini; tip: qsTr("Mini player"); command: "mini"; size: 30; iconSize: 17; onClicked: bar.miniClicked() }
    }

    // ---- in the library: the song on the left, the transport in the middle ----
    Item {
        visible: !bar.stage
        anchors.fill: parent
        anchors.leftMargin: 12; anchors.rightMargin: 12
        Row {
            id: song
            anchors.verticalCenter: parent.verticalCenter
            spacing: 12
            width: bar.tight ? 120 : bar.narrow ? 150 : 200
            Cover {
                id: songCover
                anchors.verticalCenter: parent.verticalCenter
                width: 46; height: 46
                radius: Tokens.square ? 0 : 4
                source: bar.now.artUrl || ""
                Accessible.role: Accessible.Button; Accessible.name: qsTr("Show what’s playing")
                MouseArea { id: coverMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: bar.songClicked() }
                HoverTip { target: songCover; hovered: coverMouse.containsMouse; text: qsTr("Show what’s playing") + " (L)" }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: song.width - 58
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: bar.now.title || qsTr("Nothing playing")
                    color: Tokens.barInk
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: AudioApp.casting ? qsTr("On %1").arg(AudioApp.cast.deviceName) : (bar.now.artist || "")
                    color: Tokens.barMuted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
        Column {
            id: middle
            anchors.verticalCenter: parent.verticalCenter
            x: song.width + 12
            width: tools.x - x - 12
            spacing: 2
            Transport { anchors.horizontalCenter: parent.horizontalCenter }
            Row {
                property bool upright: true      // (a player runs left to right in every language)
                // The times beside the seek bar while there's room for both; the bar alone when not
                readonly property bool times: middle.width >= 180
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 10
                Text {
                    visible: parent.times
                    anchors.verticalCenter: parent.verticalCenter
                    width: 34; horizontalAlignment: Text.AlignRight
                    text: AudioApp.clock(AudioApp.position)
                    color: Tokens.barMuted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.features: { "tnum": 1 }
                }
                SeekBar {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.times ? Math.max(80, Math.min(270, middle.width - 100)) : Math.max(24, middle.width - 8)
                    duration: AudioApp.duration
                    position: AudioApp.position
                    onSeek: (s) => AudioApp.seekTo(s)
                }
                Text {
                    visible: parent.times
                    anchors.verticalCenter: parent.verticalCenter
                    width: 34
                    text: AudioApp.clock(AudioApp.duration)
                    color: Tokens.barMuted
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.features: { "tnum": 1 }
                }
            }
        }
        Row {
            id: tools
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            Tools { anchors.verticalCenter: parent.verticalCenter }
            VolumeSlider { visible: !bar.narrow; anchors.verticalCenter: parent.verticalCenter; player: bar.player }
        }
    }

    // ---- on the stage: the seek bar along the top, the time on the left ----
    Item {
        visible: bar.stage
        anchors.fill: parent
        anchors.leftMargin: 14; anchors.rightMargin: 14
        SeekBar {
            property bool upright: true
            y: 10
            width: parent.width - 4; x: 2
            duration: AudioApp.duration
            position: AudioApp.position
            onSeek: (s) => AudioApp.seekTo(s)
        }
        Text {
            anchors.left: parent.left
            y: 44
            text: AudioApp.clock(AudioApp.position) + " / " + AudioApp.clock(AudioApp.duration)
            color: Tokens.barInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.features: { "tnum": 1 }
        }
        Transport { anchors.horizontalCenter: parent.horizontalCenter; y: 34 }
        Row {
            anchors.right: parent.right
            y: 38
            spacing: 2
            Tools {}
            IconButton {
                id: moreButton
                icon: Icons.more; tip: qsTr("More"); size: 30; iconSize: 17
                onClicked: bar.moreClicked(moreButton)
            }
        }
    }
}
