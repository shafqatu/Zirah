import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Once

// The window of "Open it just this once": the question, "Opening…", or what
// went when it closed. Framed as the Installer's: the look's backdrop with
// the step on it as a panel, as tall as it needs to be.
Window {
    id: win
    readonly property string mode: Once.mode
    readonly property real stepHeight: mode === "ask" ? askView.implicitHeight : mode === "gone" ? goneView.implicitHeight : openingView.implicitHeight
    readonly property int contentWidth: mode === "gone" ? 600 : mode === "ask" ? 560 : 460
    readonly property int contentHeight: Math.ceil(stepPanel.y + stepHeight + t.panelGap)
    width: contentWidth
    height: contentHeight
    minimumWidth: contentWidth; maximumWidth: contentWidth
    minimumHeight: contentHeight; maximumHeight: contentHeight
    visible: Once.shown
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Just this once")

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
    readonly property var c: Theme.c
    readonly property real radius: t.appRadius

    function leave() {
        if (mode === "gone") Once.done()
        else if (mode === "opening") Once.stop()
        else Qt.quit()
    }
    onClosing: win.leave()

    Item {
        anchors.fill: parent
        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            radius: win.radius
            active: win.active
            onCloseClicked: win.leave()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: {}
            onDragStarted: WindowControl.startMove(win)
        }
        Panel {
            id: stepPanel
            x: win.t.panelGap; y: titleBar.height + (win.t.titleClear ? 0 : win.t.panelGap)
            width: parent.width - 2 * win.t.panelGap
            height: win.stepHeight
            AskView { id: askView; visible: win.mode === "ask"; focus: visible; width: parent.width; onCloseRequested: Qt.quit() }
            OpeningView { id: openingView; visible: win.mode === "opening"; focus: visible; width: parent.width; onCloseRequested: Once.stop() }
            GoneView { id: goneView; visible: win.mode === "gone"; focus: visible; width: parent.width; onCloseRequested: Once.done() }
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
