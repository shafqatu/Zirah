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
    // Its corner, above the dock; a drag or the corner's resize moves it from there
    readonly property int homeRight: 24
    readonly property int homeBottom: 96
    property int marginRight: homeRight
    property int marginBottom: homeBottom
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
    function place(right, bottom) {
        marginRight = Math.max(0, Math.round(right))
        marginBottom = Math.max(0, Math.round(bottom))
        if (demoMode) return
        Layer.setMargins(pip, 0, marginRight, marginBottom, 0)
        // (what's asked applies with the next frame, which a paused or still video
        // never draws: one now; update(), as requestUpdate() alone sends no new frame)
        pip.update()
    }
    // A new picture in picture starts in its corner, and the place a drag gives it
    // lasts while it's open: brought back where it was last dragged, it could
    // cover the main window's "Bring it back here" (27 Dec 2026). It keeps clear
    // of where that button is (Main.qml backHereOnScreen: {areas, top} in this
    // screen's points, the whole note first, then the button alone; top: the top
    // bar's edge), beside, above or below it, in that order, or stays in its
    // corner when none of those has room even for the button.
    readonly property string screenName: Screen.name
    function comeHome(avoid) {
        const sw = Screen.width, sh = Screen.height, gap = 12
        // the video's own frame, inside the shadow's pad, for these margins
        const frameAt = (mr, mb) => Qt.rect(sw - mr - width + pad, sh - mb - height + pad, videoW, videoH)
        const clearOf = (a, f) => f.x >= a.x + a.width + gap || f.x + f.width + gap <= a.x
                                  || f.y >= a.y + a.height + gap || f.y + f.height + gap <= a.y
        // margins that keep it clear of a, as near its corner as can be, or null
        const spotFor = (a) => {
            const r = homeRight, b = homeBottom
            if (clearOf(a, frameAt(r, b))) return [r, b]
            const right = sw - width + pad - (a.x + a.width + gap)    // its left edge past a's right
            const above = sh - pad - (a.y - gap)                       // its bottom edge over a's top
            const below = sh - height + pad - (a.y + a.height + gap)   // its top edge under a's bottom
            const left = sw - pad - (a.x - gap)                        // its right edge before a's left
            if (right >= 0) return [Math.min(r, right), b]
            if (sh - above - height + pad >= avoid.top + 6) return [r, above]      // (under the top bar)
            if (below >= 0) return [r, Math.min(b, below)]
            if (sw - left - width + pad >= 0) return [left, b]
            return null
        }
        for (const a of (avoid ? avoid.areas : [])) {
            const spot = a && a.width > 0 ? spotFor(a) : null
            if (spot) { place(spot[0], spot[1]); return }
        }
        place(homeRight, homeBottom)
    }
    // A drag moves or resizes it where the button is let go. Wayfire lets go of a press
    // when a layer surface it holds moves or changes size (the app is told the button
    // is up, after the first step), so the surface stays put until then, and every
    // pointer position is measured on it in the same place. (Moved along the way, a drag
    // stopped after the first step; adding up steps measured on a surface that had not
    // moved yet overshot, and a resize fed on itself.)
    property real resizeTo: 0          // the size a resize will give it, while one is dragged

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
            property point grab
            onPressed: (e) => grab = Qt.point(e.x, e.y)
            onReleased: (e) => {
                // (a click isn't a move: moved, it would lose a double click's second press)
                if (Math.abs(e.x - grab.x) + Math.abs(e.y - grab.y) > 2)
                    pip.place(pip.marginRight - (e.x - grab.x), pip.marginBottom - (e.y - grab.y))
            }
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
                    property point from
                    // The corner goes where it is let go and the top-left corner stays:
                    // the window grows into its margins, and the other way where those run
                    // out (at the screen's edge). It follows the way the pointer went further.
                    function sizeAt(e) {
                        const p = mapToItem(null, e.x, e.y)
                        const across = p.x - from.x, down = (p.y - from.y) * 16 / 9
                        return Math.round(Math.max(260, Math.min(960, pip.videoW + (Math.abs(across) >= Math.abs(down) ? across : down))))
                    }
                    onPressed: (e) => { from = mapToItem(null, e.x, e.y); pip.resizeTo = pip.videoW }
                    onPositionChanged: (e) => { if (pressed) pip.resizeTo = sizeAt(e) }
                    onReleased: (e) => {
                        const w = sizeAt(e)
                        const grown = Qt.point(w - pip.videoW, Math.round(w * 9 / 16) - pip.videoH)
                        pip.resizeTo = 0
                        if (w === pip.videoW) return
                        pip.videoW = w
                        pip.place(pip.marginRight - grown.x, pip.marginBottom - grown.y)
                    }
                    onCanceled: pip.resizeTo = 0
                }
            }
        }
        // The size a resize will give it, while the corner is dragged
        Rectangle {
            anchors.centerIn: parent
            anchors.verticalCenterOffset: -40
            visible: pip.resizeTo > 0
            width: sizeText.implicitWidth + 20; height: sizeText.implicitHeight + 8
            radius: height / 2
            color: Qt.rgba(0, 0, 0, 0.6)
            Text {
                id: sizeText
                anchors.centerIn: parent
                text: pip.resizeTo + " × " + Math.round(pip.resizeTo * 9 / 16)
                color: "#FFFFFF"
                font.family: pip.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.features: { "tnum": 1 }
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
