import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Video
import "VideoIcons.js" as Icons

// Picture-in-picture: the video in a small window that stays above every
// other window, on every desktop (a top-layer surface, as Screenshot's pins
// are). Hover it for the controls; drag it anywhere; the corner resizes it.
Window {
    id: pip
    objectName: "pip"
    required property var player
    property var commands: null        // the main window's list: the buttons' tips name their commands
    function tipOf(id) { return commands ? commands.tipOf(id) : "" }
    property bool demoMode: false
    readonly property int pad: 18
    property real videoW: demoMode ? 520 : 420
    readonly property real videoH: Math.round(videoW * 9 / 16)
    property int marginRight: 24
    property int marginBottom: 96
    width: videoW + 2 * pad
    height: videoH + 2 * pad
    color: "transparent"
    flags: demoMode ? (Qt.Window | Qt.FramelessWindowHint) : Qt.FramelessWindowHint
    title: qsTr("Zirah Video, picture in picture")
    // (a player runs left to right in every language, as the window's own controls do;
    // and its drag and its corner go where the pointer goes: never turned round for
    // Urdu, Pashto or Arabic, src/language)
    property bool upright: true
    visible: false
    readonly property var t: Theme.t

    Component.onCompleted: {
        if (!demoMode) Layer.setup(pip, Layer.Top, Layer.AnchorBottom | Layer.AnchorRight, -1, Layer.KeyboardOnDemand, "zirah-video-pip", 0, marginRight, marginBottom, 0)
    }
    function moveBy(dx, dy) {
        marginRight = Math.max(0, marginRight - dx)
        marginBottom = Math.max(0, marginBottom - dy)
        if (!demoMode) Layer.setMargins(pip, 0, marginRight, marginBottom, 0)
    }

    // A soft shadow (the compositor draws none for layer surfaces); the classic themes' hard one
    Repeater {
        model: pip.t.hardShadow ? 0 : 4
        delegate: Rectangle {
            required property int index
            x: pip.pad - 6 + index * 1.5; y: pip.pad - 2 + index * 2
            width: pip.videoW + 12 - index * 3; height: pip.videoH + 10 - index * 2
            radius: Tokens.stageRadius + 6
            color: Qt.rgba(0, 0, 0, 0.07)
        }
    }
    Rectangle {
        visible: pip.t.hardShadow === true
        x: pip.pad + 3; y: pip.pad + 3; width: pip.videoW; height: pip.videoH
        color: "#000000"
    }
    Rectangle {
        id: frame
        x: pip.pad; y: pip.pad; width: pip.videoW; height: pip.videoH
        radius: Tokens.stageRadius
        color: "#000000"
        border.width: 1; border.color: Tokens.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.22)
        Loader {
            anchors.fill: parent
            anchors.margins: Tokens.square ? 1 : 4
            sourceComponent: VideoApp.softwareRender ? swView : glView
        }
        Component { id: swView; VideoViewSW { player: pip.player; active: VideoApp.pip } }
        Component { id: glView; VideoViewGL { player: pip.player; active: VideoApp.pip } }

        MouseArea {
            id: hover
            anchors.fill: parent
            hoverEnabled: true
            property point pressAt
            onPressed: (e) => pressAt = Qt.point(e.x, e.y)
            onPositionChanged: (e) => { if (pressed) pip.moveBy(e.x - pressAt.x, e.y - pressAt.y) }
            onDoubleClicked: VideoApp.setPip(false)
        }
        // The controls, while the pointer is over it
        Item {
            anchors.fill: parent
            visible: hover.containsMouse || pip.demoMode || pip.player.paused
            Rectangle {
                anchors.fill: parent
                radius: frame.radius
                gradient: Gradient {
                    GradientStop { position: 0; color: Qt.rgba(0, 0, 0, 0.45) }
                    GradientStop { position: 0.35; color: Qt.rgba(0, 0, 0, 0.05) }
                    GradientStop { position: 0.7; color: Qt.rgba(0, 0, 0, 0.05) }
                    GradientStop { position: 1; color: Qt.rgba(0, 0, 0, 0.55) }
                }
            }
            IconButton { x: 8; y: 8; size: 28; iconSize: 15; icon: Icons.full; tip: qsTr("Back to the window"); command: "pip"; ink: "#FFFFFF"; hoverBg: Qt.rgba(1, 1, 1, 0.18); onClicked: VideoApp.setPip(false) }
            IconButton { anchors.right: parent.right; anchors.rightMargin: 8; y: 8; size: 28; iconSize: 15; icon: Icons.close; tip: qsTr("Stop and close"); command: "stopPip"; ink: "#FFFFFF"; hoverBg: Qt.rgba(1, 1, 1, 0.18); onClicked: { pip.player.setPaused(true); VideoApp.setPip(false) } }
            Row {
                anchors.centerIn: parent
                spacing: 18
                IconButton { anchors.verticalCenter: parent.verticalCenter; size: 34; icon: Icons.back10; tip: qsTr("Back 10 seconds"); command: "back10"; ink: "#FFFFFF"; hoverBg: Qt.rgba(1, 1, 1, 0.18); onClicked: pip.player.seekBy(-10) }
                Rectangle {
                    id: pipPlay
                    readonly property string command: "playPause"
                    width: 46; height: 46; radius: 23
                    color: Qt.rgba(1, 1, 1, 0.22)
                    border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.35)
                    PathIcon { anchors.centerIn: parent; anchors.horizontalCenterOffset: pip.player.paused ? 2 : 0; size: 20; lineWidth: 2.6; path: pip.player.paused ? Icons.play : Icons.pause; color: "#FFFFFF" }
                    Accessible.role: Accessible.Button; Accessible.name: pip.player.paused ? qsTr("Play") : qsTr("Pause")
                    MouseArea { id: pipPlayMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pip.player.togglePause() }
                    HoverTip { target: pipPlay; hovered: pipPlayMouse.containsMouse; command: pipPlay.command; text: pipPlay.Accessible.name }
                }
                IconButton { anchors.verticalCenter: parent.verticalCenter; size: 34; icon: Icons.fwd10; tip: qsTr("On 10 seconds"); command: "forward10"; ink: "#FFFFFF"; hoverBg: Qt.rgba(1, 1, 1, 0.18); onClicked: pip.player.seekBy(10) }
            }
            Text {
                x: 12; anchors.bottom: parent.bottom; anchors.bottomMargin: 10
                text: VideoApp.clock(pip.player.position) + " / " + VideoApp.clock(pip.player.duration)
                color: "#FFFFFF"
                font.family: pip.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
            }
            // Resize from the corner
            Item {
                id: grip
                anchors.right: parent.right; anchors.bottom: parent.bottom
                width: 22; height: 22
                Accessible.role: Accessible.Grip
                Accessible.name: qsTr("Resize")
                // (a passive hover: the window's own keeps the controls shown)
                HoverHandler { id: gripHover }
                HoverTip { target: grip; hovered: gripHover.hovered && !gripMouse.pressed; text: qsTr("Resize") }
                PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2; path: "M20 10L10 20 M20 16l-4 4"; color: Qt.rgba(1, 1, 1, 0.8) }
                MouseArea {
                    id: gripMouse
                    anchors.fill: parent
                    cursorShape: Qt.SizeFDiagCursor
                    property real startX
                    property real startW
                    onPressed: (e) => { startX = mapToItem(null, e.x, e.y).x; startW = pip.videoW }
                    onPositionChanged: (e) => { if (pressed) pip.videoW = Math.max(260, Math.min(960, startW + mapToItem(null, e.x, e.y).x - startX)) }
                }
            }
        }
        // How far it's got, along the bottom edge
        Rectangle {
            anchors.bottom: parent.bottom; anchors.bottomMargin: 1
            x: 1; height: 3
            width: (parent.width - 2) * (pip.player.duration > 0 ? pip.player.position / pip.player.duration : 0)
            color: Tokens.accent
        }
    }
}
