import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// Logging out (22 Dec 2026, the user: "O1 · Lit steel", branding first; in
// Night steel since 29 Dec 2026, mid steel grey, white words): once
// every app has closed, the whole screen shows what shutting down and
// restarting show (the start-up theme, zirah.script): the lit steel, the
// crest with its name, its field shining, and "Logging out…" where "Shutting down…" stands,
// until the session ends and the sign-in screen comes. Its pictures are the
// start-up screen's own; the words are drawn here, so they're in the person's
// language. It isn't themed: it's Zirah's, like the start-up screen.
// It's made only while logging out (MainParts.qml), above everything, and
// takes every click and key, so nothing starts in a desktop that's going.
Window {
    id: win
    color: "#717883"
    flags: Qt.FramelessWindowHint
    visible: false
    width: Screen.width; height: Screen.height
    // Wayfire 0.9 maps a layer surface through a 0×0 configure (Popup.qml):
    // nothing of it is on the screen until the window has its size
    readonly property bool sized: width > 1 && height > 1
    // The session ends a while after this is whole on the screen
    // (ShellController::goodbyeShown): a frame at its size with everything
    // faded in, then the frame after it, which Qt draws only once the
    // compositor has shown that one. It used to say so at its first frame,
    // often before anything of it was on the screen: on a fast computer
    // "Logging out…" showed for under 0.4 s, or not at all (0.9.8).
    property bool shown: false
    property int wholeFrames: 0
    onFrameSwapped: {
        if (shown) return
        // (getting there: a slow computer is given its time, frame by frame)
        Shell.goodbyeFrame()
        if (!sized || all.opacity < 0.999) { wholeFrames = 0; return }
        if (++wholeFrames < 2) { win.update(); return }
        shown = true
        Shell.goodbyeShown()
    }
    // Kept once made (Lazy): if the session is still there a while later (logind said no)
    // the desktop is back, and a second Log Out shows this again
    Connections {
        target: Shell
        function onLeavingChanged() {
            if (Shell.leaving) win.visible = true
            else { win.visible = false; win.shown = false; win.wholeFrames = 0 }
        }
    }

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorBottom | Layer.AnchorLeft | Layer.AnchorRight,
                    -1, Layer.KeyboardExclusive, "zirah-goodbye")
        Layer.setInputRect(win, 0, 0, width, height)
        visible = true
    }

    readonly property string theme: "file:///usr/share/plymouth/themes/zirah/"
    // Laid out as zirah.script lays out the start-up screen: one centred column
    // of the 356 px mark (300 x 300 until 0.9.8), 40 px, then the line (120 px
    // for the status area)
    readonly property real top: Math.round(height / 2 - (356 + 40 + 120) / 2)

    Item {
        id: all
        anchors.fill: parent
        // Faded in once it's on the screen at its size, not while it's still on its way
        opacity: win.sized && win.visible ? 1 : 0
        Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

        Image {
            anchors.fill: parent
            source: win.theme + "background.png"
            fillMode: Image.Stretch
            smooth: true
            asynchronous: false
        }
        // The crest's soft shadow (crest-shadow.png, 298 px, as zirah.script
        // puts it: its middle 6 px under the crest's, at 128 in splash.png)
        Image {
            x: splash.x + 150 - 149; y: splash.y + 128 + 6 - 149
            width: 298; height: 298
            source: win.theme + "crest-shadow.png"
            smooth: true
            asynchronous: false
        }
        // The crest, ZIRAH and the thin line under it
        Image {
            id: splash
            x: Math.round((win.width - 300) / 2); y: win.top
            width: 300; height: 356
            source: win.theme + "splash.png"
            smooth: true
            asynchronous: false
        }
        // and over splash.png's crest (branding/splash.svg puts it at 30, 8,
        // 240 px), the same crest with its field shining, as at start-up
        CrestMark { x: splash.x + 30; y: splash.y + 8; size: 240 }
        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            y: win.top + 356 + 40
            text: qsTr("Logging out…")
            color: "#FFFFFF"; style: Text.Raised; styleColor: Qt.rgba(11 / 255, 15 / 255, 22 / 255, 0.45)
            font.family: "Sora"; font.weight: Font.DemiBold; font.pixelSize: 22
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
    }
    // Every click and key lands here and does nothing
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: (wheel) => wheel.accepted = true }
    Item { focus: true; Keys.onPressed: (event) => event.accepted = true }
}
