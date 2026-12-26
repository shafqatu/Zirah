import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Audio
import "AudioIcons.js" as Icons

// The mini player: the song, previous, play and next, in a small window that
// stays above the others (a top-layer surface, as Zirah Video's picture in
// picture). Drag it anywhere; the square button brings the big window back.
Window {
    id: mini
    objectName: "mini"
    property bool demoMode: false
    property var commands: null        // the main window's list: the buttons' tips name their commands
    function tipOf(id) { return commands ? commands.tipOf(id) : "" }
    readonly property int pad: 14
    readonly property real cardW: 300
    readonly property real cardH: 84
    property int marginLeft: 24
    property int marginBottom: 110
    signal expandClicked()
    width: cardW + 2 * pad
    height: cardH + 2 * pad
    color: "transparent"
    flags: demoMode ? (Qt.Window | Qt.FramelessWindowHint) : Qt.FramelessWindowHint
    title: qsTr("Zirah Audio, mini player")
    visible: false
    readonly property var t: Theme.t
    readonly property var now: AudioApp.nowPlaying

    Component.onCompleted: {
        if (!demoMode) Layer.setup(mini, Layer.Top, Layer.AnchorBottom | Layer.AnchorLeft, -1, Layer.KeyboardOnDemand, "zirah-audio-mini", 0, 0, marginBottom, marginLeft)
    }
    function moveBy(dx, dy) {
        marginLeft = Math.max(0, marginLeft + dx)
        marginBottom = Math.max(0, marginBottom - dy)
        if (!demoMode) Layer.setMargins(mini, 0, 0, marginBottom, marginLeft)
    }

    // A soft shadow (the compositor draws none for layer surfaces); the classic themes' hard one
    Repeater {
        model: mini.t.hardShadow ? 0 : 4
        delegate: Rectangle {
            required property int index
            x: mini.pad - 5 + index * 1.5; y: mini.pad - 1 + index * 2
            width: mini.cardW + 10 - index * 3; height: mini.cardH + 8 - index * 2
            radius: Tokens.barRadius + 5
            color: Qt.rgba(0, 0, 0, 0.07)
        }
    }
    Rectangle {
        visible: mini.t.hardShadow === true
        x: mini.pad + 3; y: mini.pad + 3; width: mini.cardW; height: mini.cardH
        color: "#000000"
    }
    Rectangle {
        id: card
        x: mini.pad; y: mini.pad; width: mini.cardW; height: mini.cardH
        radius: Tokens.barRadius
        color: Tokens.mono ? "#FFFFFF" : Tokens.classic ? Tokens.barBg : Qt.rgba(0.11, 0.12, 0.15, 0.94)
        border.width: 1; border.color: Tokens.barBorder
        // Dragging it about
        MouseArea {
            anchors.fill: parent
            property point at
            onPressed: (e) => at = Qt.point(e.x, e.y)
            onPositionChanged: (e) => { if (pressed) mini.moveBy(e.x - at.x, e.y - at.y) }
            onDoubleClicked: mini.expandClicked()
        }
        Cover {
            x: 10; y: 10
            width: 54; height: 54
            radius: Tokens.square ? 0 : 5
            source: mini.now.artUrl || ""
        }
        Column {
            x: 74; y: 18
            width: card.width - 74 - controls.width - 10
            Text { width: parent.width; elide: Text.ElideRight; text: mini.now.title || qsTr("Nothing playing"); color: Tokens.barInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold }
            Text { width: parent.width; elide: Text.ElideRight; text: mini.now.artist || ""; color: Tokens.barMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
        }
        Row {
            id: controls
            property bool upright: true      // (a player runs left to right in every language)
            anchors.right: parent.right; anchors.rightMargin: 8
            y: 22
            spacing: 2
            IconButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.prev; tip: qsTr("Previous"); command: "previousTrack"; size: 28; iconSize: 15; onClicked: AudioApp.previous() }
            Rectangle {
                id: miniPlay
                readonly property string command: "playPause"
                anchors.verticalCenter: parent.verticalCenter
                width: 32; height: 32; radius: Tokens.square ? 0 : 16
                color: Tokens.playBg
                border.width: Tokens.mono ? 2 : 0; border.color: "#000000"
                PathIcon { anchors.centerIn: parent; size: 15; lineWidth: AudioApp.playing ? 2.6 : 2.2; path: AudioApp.playing ? Icons.pause : Icons.play; color: Tokens.playInk }
                Accessible.role: Accessible.Button; Accessible.name: AudioApp.playing ? qsTr("Pause") : qsTr("Play")
                MouseArea { id: miniPlayMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: AudioApp.togglePause() }
                HoverTip { target: miniPlay; hovered: miniPlayMouse.containsMouse; command: miniPlay.command; text: miniPlay.Accessible.name }
            }
            IconButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.next; tip: qsTr("Next"); command: "nextTrack"; size: 28; iconSize: 15; onClicked: AudioApp.next() }
            IconButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.expand; size: 28; iconSize: 14; tip: qsTr("Back to the window"); onClicked: mini.expandClicked() }
        }
        Rectangle {
            property bool upright: true
            x: 10; y: card.height - 10
            width: card.width - 20; height: 3
            radius: Tokens.square ? 0 : 1.5
            color: Tokens.track
            Rectangle {
                width: parent.width * (AudioApp.duration > 0 ? Math.min(1, AudioApp.position / AudioApp.duration) : 0)
                height: parent.height; radius: parent.radius
                color: Tokens.accent
            }
        }
    }
}
