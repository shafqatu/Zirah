import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App

// Zirah's problem reports: one window (the boards ReportProblem and
// ReportsAround). A crash's report to read before it goes, a problem in your
// own words, what came of sending, what waits, a report kept here, what is
// kept and why, and how a report travels.
Window {
    id: win
    readonly property string page: Problems.page
    readonly property bool small: ["sent", "waiting", "gone", "off", "loading"].indexOf(page) >= 0
    readonly property int roomW: Math.max(720, Screen.width - 40)
    readonly property int roomH: Math.max(480, Screen.height - 110)
    readonly property int wantW: Math.min(roomW, small ? Math.round(860 + (Theme.textScale - 1) * 260) : 1068)
    readonly property int wantH: Math.min(roomH, small ? Math.round(580 + (Theme.textScale - 1) * 160) : 752)
    function fit() { if (win.visibility !== Window.Maximized && win.visibility !== Window.FullScreen) { win.width = wantW; win.height = wantH } }
    width: 1068; height: 752
    minimumWidth: Math.min(760, roomW); minimumHeight: Math.min(480, roomH)
    visible: false
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: page === "privacy" ? qsTr("Privacy: problem reports")
         : page === "how" ? qsTr("How a report travels")
         : page === "see" ? qsTr("Report %1").arg(Problems.seen.number || "")
         : Problems.app.name ? qsTr("Report a problem — %1", "a window's title: what it does, and the app it's about").arg(Problems.app.name)
         : qsTr("Report a problem")
    onWantWChanged: fit()
    onWantHChanged: fit()
    Component.onCompleted: { fit(); visible = true }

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
    readonly property alias menu: menu
    readonly property bool full: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: full ? 0 : t.appRadius

    Connections {
        target: Problems
        function onRaise() { win.show(); win.raise(); win.requestActivate() }
    }

    Item {
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: Problems.back()
        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            radius: win.radius
            active: win.active
            maximized: win.full
            onCloseClicked: Problems.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }
        Panel {
            x: win.t.panelGap; y: titleBar.height + (win.t.titleClear ? 0 : win.t.panelGap)
            width: parent.width - 2 * win.t.panelGap
            height: parent.height - y - win.t.panelGap
            Loader {
                anchors.fill: parent
                focus: true
                source: ({ crash: "ReportPage.qml", look: "ReportPage.qml", problem: "ProblemPage.qml", sent: "SentPage.qml", waiting: "WaitPage.qml",
                           see: "SeePage.qml", privacy: "PrivacyPage.qml", how: "HowPage.qml", gone: "QuietPage.qml", off: "QuietPage.qml",
                           loading: "QuietPage.qml" })[win.page] || ""
                onLoaded: item.focus = true
            }
        }
        ContextMenu { id: menu; anchors.fill: parent; z: 120 }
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
