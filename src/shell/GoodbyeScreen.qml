import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// Logging out (22 Dec 2026, the user: "O1 · Lit steel", branding first): once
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
    color: "#E8EDF3"
    flags: Qt.FramelessWindowHint
    visible: false
    width: Screen.width; height: Screen.height
    // The session ends a moment after this is first on the screen (ShellController::logOut)
    property bool shown: false
    onFrameSwapped: if (!shown) { shown = true; Shell.goodbyeShown() }
    // Kept once made (Lazy): if the session is still there a while later (logind said no)
    // the desktop is back, and a second Log Out shows this again
    Connections {
        target: Shell
        function onLeavingChanged() {
            if (Shell.leaving) win.visible = true
            else { win.visible = false; win.shown = false }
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
        opacity: 0
        Component.onCompleted: opacity = 1
        Behavior on opacity { enabled: !Theme.reduceMotion; NumberAnimation { duration: 220; easing.type: Easing.OutCubic } }

        Image {
            anchors.fill: parent
            source: win.theme + "background.png"
            fillMode: Image.Stretch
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
            color: "#1B2633"
            font.family: "Sora"; font.weight: Font.DemiBold; font.pixelSize: 22
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
    }
    // Every click and key lands here and does nothing
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; hoverEnabled: true; onWheel: (wheel) => wheel.accepted = true }
    Item { focus: true; Keys.onPressed: (event) => event.accepted = true }
}
