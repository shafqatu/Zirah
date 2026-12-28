import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// One screen's desktop: its wallpaper, on the background layer. The main
// screen's also has the desktop's icons and carries the top bar, the dock,
// the launcher, the panels and the dialogs (MainParts.qml). A layer-shell
// window can't move to another screen, so when the main screen changes
// those are made again on the new one.
Window {
    id: root
    required property var target          // the QScreen this desktop is on
    readonly property bool main: target !== null && target.name === Shell.mainScreen
    screen: target
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint
    // At the screen's own place: Qt moves a window to whichever screen its
    // position is on whenever its size is set, and 0,0 is the first screen
    x: target ? target.virtualX : 0
    y: target ? target.virtualY : 0
    width: target ? target.width : 1
    height: target ? target.height : 1
    Component.onCompleted: {
        Shell.prepareDesktopWindow(root)
        Layer.setup(root, Layer.Background, Layer.AnchorTop | Layer.AnchorBottom | Layer.AnchorLeft | Layer.AnchorRight,
                    -1, Layer.KeyboardOnDemand, "zirah-background")
        visible = true
    }

    Wallpaper { anchors.fill: parent; keepOnce: true; opacity: root.width > 1 && root.height > 1 ? 1 : 0 }   // see Popup.qml
    // A lent desktop (lendshell.h): the brass wash over the wallpaper, under the Lent tag
    Loader { anchors.fill: parent; active: Lend.borrower; sourceComponent: LentWash {} }
    // Wayfire 0.9 shows a new lock screen only where something on the output
    // changes next, so the lock command asks for one full repaint once the
    // lock is in place ("zirah-shell --repaint"; see /etc/xdg/swayidle/config).
    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }
    // A click on the desktop closes any open panel and the emoji picker,
    // clipboard history and Look up card (shell.h, closeCards), and clears the
    // icons' selection; a right click opens the desktop menu.
    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.LeftButton | Qt.RightButton | Qt.MiddleButton
        onPressed: (e) => {
            Shell.closePanels()
            Shell.closeCards()
            const desk = icons.item
            if (!desk) return
            desk.clear()
            desk.forceActiveFocus()
            if (e.button === Qt.RightButton) desk.desktopMenu(e.x, e.y)
        }
    }
    Loader {
        id: icons
        anchors.fill: parent
        active: root.main
        sourceComponent: DesktopIcons { opacity: root.width > 1 && root.height > 1 ? 1 : 0 }
    }

    Instantiator {
        active: root.main
        delegate: MainParts { host: root }
    }
}
