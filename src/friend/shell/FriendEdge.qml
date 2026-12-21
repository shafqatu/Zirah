import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// One side of the frame round the screen while a friend can see it: a window
// of its own, so that nothing large lies over the desktop.
Window {
    id: win
    property int side: 0                 // 0 top, 1 right, 2 bottom, 3 left
    property bool keepSides: true
    property bool upright: true
    readonly property int thick: 5
    readonly property bool flat: side % 2 === 0
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: flat ? Screen.width : thick
    height: flat ? thick : Screen.height
    Component.onCompleted: {
        const a = [Layer.AnchorTop | Layer.AnchorLeft | Layer.AnchorRight, Layer.AnchorRight | Layer.AnchorTop | Layer.AnchorBottom,
                   Layer.AnchorBottom | Layer.AnchorLeft | Layer.AnchorRight, Layer.AnchorLeft | Layer.AnchorTop | Layer.AnchorBottom][side]
        Layer.setup(win, Layer.Overlay, a, -1, Layer.KeyboardNone, "zirah-capture-hidden-friend-edge")
        Layer.setInputRect(win, -8, -8, 1, 1)   // (an empty region would mean all of it)
        presence.ready = true
    }
    Rectangle { anchors.fill: parent; color: FriendLook.samFill }
    Presence { id: presence; window: win; linger: 0; shown: FriendHelp.live && !FriendHelp.paused && !FriendHelp.gone }
}
