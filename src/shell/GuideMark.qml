import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// The professor's ring around one of the shell's own things: a button in the
// top bar, a tile in the dock, a row in the launcher, a window's title (guide.h;
// apps draw their own). A window only as big as the mark, above everything,
// that takes no clicks. It's put up anew for each mark: a shown surface is
// never resized (Popup.qml), and the newest lies on top.
Window {
    id: win
    // In the screen's coordinates; nothing while its width is 0
    property rect target: Qt.rect(0, 0, 0, 0)
    property string kind: "ring"
    // (its side is where it is on the screen: Layer doesn't swap it in a language read from the right)
    property bool keepSides: true
    // (drawn where things are on the screen: never turned round)
    property bool upright: true
    color: "transparent"
    flags: Qt.FramelessWindowHint
    width: 8; height: 8
    visible: false
    property bool ready: false
    property rect shownFor: Qt.rect(0, 0, 0, 0)
    property string shownKind: ""

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorLeft, -1, Layer.KeyboardNone, "zirah-mark")
        Layer.setInputRect(win, -8, -8, 1, 1)   // (an empty region would mean all of it)
        ready = true
        place()
    }
    onTargetChanged: place()
    onKindChanged: place()
    function place() {
        if (!ready) return
        if (target.width <= 0) { visible = false; shownFor = target; return }
        if (visible && shownFor === target && shownKind === kind) return
        visible = false
        shownFor = target
        shownKind = kind
        width = ink.room.w
        height = ink.room.h
        Layer.setMargins(win, ink.room.y, 0, 0, ink.room.x)
        up.restart()
    }
    // (a surface taken down and put up in one go keeps its old size)
    Timer { id: up; interval: 30; onTriggered: if (win.target.width > 0) { win.visible = true; ink.draw() } }

    Item {
        // The whole screen, seen through the window's hole
        x: -ink.room.x; y: -ink.room.y
        width: Screen.width; height: Screen.height
        InkMark { id: ink; target: win.shownFor; kind: win.shownKind === "" ? "ring" : win.shownKind }
    }
}
