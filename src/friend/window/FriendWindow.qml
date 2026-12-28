import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App

// The frame both windows of this program have: the desktop's look, the title
// bar, the panel with the page on it, and a line that tells something.
Window {
    id: win
    property string page: ""
    property string source: ""
    property bool large: false              // 1068 × 752 as drawn, or 964 × 700
    property bool shown: true
    property bool escapes: true             // Esc is ours (not on the friend's screen)
    property string name: ""                // the title; `title` is made of it
    property CommandList commands: null     // each of the two windows has its own (AskedMain, GiveMain)
    readonly property Item pageItem: pages.item
    signal closeWanted()
    signal escaped()
    function say(words) { toast.say(words) }
    function showWords() { wordsSheet.open() }      // "Who's responsible"

    // As drawn, or what the screen has
    readonly property int roomW: Math.max(720, Screen.width - 40)
    readonly property int roomH: Math.max(480, Screen.height - 110)
    readonly property int wantW: Math.min(roomW, large ? 1068 : 964)
    readonly property int wantH: Math.min(roomH, (large ? 752 : 700) + Math.round((Theme.textScale - 1) * 160))
    readonly property bool full: visibility === Window.Maximized || visibility === Window.FullScreen
    function fit() { if (!win.full) { win.width = wantW; win.height = wantH } }
    /** Back to the size of its page, also from the whole screen. */
    function small() { if (win.full) win.showNormal(); Qt.callLater(win.fit) }
    width: 964; height: 700
    minimumWidth: Math.min(760, roomW); minimumHeight: Math.min(460, roomH)
    visible: false
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: name
    onWantWChanged: fit()
    onWantHChanged: fit()
    Component.onCompleted: { fit(); visible = Qt.binding(() => win.shown) }
    onClosing: (e) => { e.accepted = false; win.closeWanted() }

    // The desktop's look, live
    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property real radius: full ? 0 : t.appRadius

    Item {
        anchors.fill: parent
        Keys.onEscapePressed: (e) => { if (win.escapes) win.escaped(); else e.accepted = false }
        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: FriendLook.plain(win.name)
            clear: true
            radius: win.radius
            active: win.active
            maximized: win.full
            onCloseClicked: win.closeWanted()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
            commands: win.commands
        }
        Panel {
            id: panel
            x: win.t.panelGap; y: titleBar.height + (win.t.titleClear ? 0 : win.t.panelGap)
            width: parent.width - 2 * win.t.panelGap
            height: parent.height - y - win.t.panelGap
            Loader {
                id: pages
                anchors.fill: parent
                focus: true
                source: win.source
                onLoaded: item.focus = true
            }
            Toast { id: toast; z: 60; anchors.bottom: parent.bottom; anchors.bottomMargin: 78 }
            WordsSheet { id: wordsSheet; anchors.fill: parent; onClosed: pages.forceActiveFocus() }
        }
        // Outline for the rounded themes (the compositor draws the classic ones)
        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }
    }
}
