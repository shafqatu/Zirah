import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App

// Check for viruses: the first time, checking, nothing known, a known virus,
// and how it works. One window; the check goes on without it.
Window {
    id: win
    readonly property string page: Check.page
    readonly property bool small: page === "first" || page === "pick" || page === "trouble"
    // As drawn, or what the screen has
    readonly property int roomW: Math.max(720, Screen.width - 40)
    readonly property int roomH: Math.max(480, Screen.height - 110)
    readonly property int wantW: Math.min(roomW, small ? 964 : 1068)
    readonly property int wantH: Math.min(roomH, page === "trouble" ? 360 : small ? Math.round(616 + (Theme.textScale - 1) * 160) : page === "how" ? 712 : 752)
    function fit() { if (win.visibility !== Window.Maximized && win.visibility !== Window.FullScreen) { win.width = wantW; win.height = wantH } }
    width: 964; height: 616
    minimumWidth: Math.min(720, roomW); minimumHeight: Math.min(page === "trouble" ? 320 : 460, roomH)
    visible: false
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: page === "how" ? qsTr("How the virus check works") : qsTr("Check for viruses")
    onWantWChanged: fit()
    onWantHChanged: fit()
    Component.onCompleted: { fit(); visible = Qt.binding(() => Check.shown) }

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
    readonly property bool full: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: full ? 0 : t.appRadius
    onClosing: (e) => { e.accepted = false; Check.close() }

    Item {
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: Check.close()
        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            radius: win.radius
            active: win.active
            maximized: win.full
            onCloseClicked: Check.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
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
                source: ({ pick: "PickPage.qml", first: "FirstPage.qml", checking: "CheckingPage.qml", none: "NonePage.qml", found: "FoundPage.qml", trouble: "TroublePage.qml", how: "HowPage.qml" })[win.page] || ""
                onLoaded: item.focus = true
            }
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
