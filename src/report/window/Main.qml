import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App

// The professor's weekly report: the report, one thing worth a look, a quiet
// week, the earlier ones, and how he counts. One window.
Window {
    id: win
    readonly property string page: Report.page
    readonly property bool small: page === "quiet"
    // As drawn, or what the screen has
    readonly property int roomW: Math.max(720, Screen.width - 40)
    readonly property int roomH: Math.max(480, Screen.height - 110)
    readonly property int wantW: Math.min(roomW, small ? Math.round(800 + (Theme.textScale - 1) * 260) : 1068)
    readonly property int wantH: Math.min(roomH, small ? Math.round(560 + (Theme.textScale - 1) * 160) : 752)
    function fit() { if (win.visibility !== Window.Maximized && win.visibility !== Window.FullScreen) { win.width = wantW; win.height = wantH } }
    width: 1068; height: 752
    minimumWidth: Math.min(760, roomW); minimumHeight: Math.min(480, roomH)
    visible: false
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("%1 — Ask Professor", "a window's title: what it shows, and the app").arg(
        page === "weeks" ? qsTr("Earlier weeks") : page === "how" ? qsTr("How the report is made") : Report.report.title || qsTr("Weekly report"))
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
    readonly property bool full: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: full ? 0 : t.appRadius

    Connections {
        target: Report
        function onAskedDelete(key, title) {
            confirm.ask(qsTr("Delete %1?", "Week 47").arg(title), qsTr("Its counts go for good. The other weeks stay, and so does what Zirah itself keeps: the firewall’s log and your backups."), qsTr("Delete"), () => Weekly.remove(key))
        }
        function onShow() { win.show(); win.raise(); win.requestActivate() }
    }

    Item {
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: Report.back()
        Keys.onPressed: (e) => { if (e.key === Qt.Key_Back || (e.key === Qt.Key_Left && e.modifiers & Qt.AltModifier)) { Report.back(); e.accepted = true } }
        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            radius: win.radius
            active: win.active
            maximized: win.full
            onCloseClicked: Report.close()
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
                source: ({ report: "ReportPage.qml", look: "LookPage.qml", quiet: "QuietPage.qml", weeks: "WeeksPage.qml", how: "HowPage.qml" })[win.page] || ""
                onLoaded: item.focus = true
            }
        }
        // What was just done, with the way back
        Glass {
            kind: "menu"
            visible: Report.toast !== ""
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 64 }
            width: Math.min(toastRow.implicitWidth + 32, parent.width - 60); height: toastRow.implicitHeight + 20
            Row {
                id: toastRow
                anchors.centerIn: parent
                spacing: 16
                Text { width: Math.min(implicitWidth, win.width - 220); wrapMode: Text.Wrap; text: Report.toast; textFormat: Text.PlainText; color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13) }
                LinkText { visible: Report.canUndo; text: qsTr("Undo"); onClicked: Report.undo() }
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
        ConfirmDialog { id: confirm }
    }
}
