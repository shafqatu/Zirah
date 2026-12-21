import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Clocks

// Zirah Clocks, as on the design's boards: the sidebar (alarms, timers, the
// stopwatch, world clocks; "Will this computer wake for an alarm?" at the
// bottom) and the page on the right, floating as panels on the theme's
// backdrop like USB Maker. The agent keeps and rings everything; this window
// only shows and changes it.
Window {
    id: win
    width: 1240; height: 800
    minimumWidth: 1000; minimumHeight: 660
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Zirah Clocks")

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
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius

    // alarms | timers | stopwatch | world | wake
    property string page: "alarms"
    readonly property var st: Clocks.state

    function showPage(p) {
        if (!p) return
        if (p === "new-alarm") { page = "alarms"; alarmSheet.open(null) }
        else if (p === "new-timer") { page = "timers"; timerSheet.open(null) }
        else if (["alarms", "timers", "stopwatch", "world", "wake"].includes(p)) page = p
    }
    function bringForward() {
        if (!visible) visible = true
        if (visibility === Window.Minimized) showNormal()
        raise(); requestActivate()
    }

    property string message: ""
    function toast(text) { if (!text) return; message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 5000; onTriggered: win.message = "" }
    Connections { target: Clocks; function onProblem(words) { win.toast(words) } }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+N"; onActivated: win.page === "timers" ? timerSheet.open(null) : win.page === "world" ? citySheet.open() : alarmSheet.open(null) }
    Shortcut { sequence: "Ctrl+1"; onActivated: win.page = "alarms" }
    Shortcut { sequence: "Ctrl+2"; onActivated: win.page = "timers" }
    Shortcut { sequence: "Ctrl+3"; onActivated: win.page = "stopwatch" }
    Shortcut { sequence: "Ctrl+4"; onActivated: win.page = "world" }

    Item {
        id: frame
        anchors.fill: parent
        focus: true
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }

        Panel {
            id: sidePanel
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 236
            height: frame.height - y - frame.gap
            Sidebar {
                anchors.fill: parent
                current: win.page
                onPicked: (p) => win.page = p
            }
        }

        Panel {
            id: contentPanel
            anchors.left: sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height

            Text {
                anchors.centerIn: parent
                visible: !Clocks.connected
                width: parent.width - 80
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Waiting for the alarm keeper (zirah-clocks-agent)…")
                color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(14)
            }
            Loader {
                anchors.fill: parent
                active: Clocks.connected && win.st.alarms !== undefined
                sourceComponent: ({ alarms: alarmsPage, timers: timersPage, stopwatch: watchPage, world: worldPage, wake: wakePage })[win.page] || alarmsPage
            }
            Component { id: alarmsPage; AlarmsPage { onEdit: (a) => alarmSheet.open(a); onNewAlarm: alarmSheet.open(null) } }
            Component { id: timersPage; TimersPage { onNewTimer: timerSheet.open(null); onEditTimer: (t) => timerSheet.open(t) } }
            Component { id: watchPage; StopwatchPage { onCopied: win.toast(qsTr("The laps are on the clipboard.")) } }
            Component { id: worldPage; WorldPage { onAddCity: citySheet.open() } }
            Component { id: wakePage; WakePage {} }
        }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 60
            anchors.horizontalCenter: contentPanel.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 30
            width: Math.min(messageText.implicitWidth + 32, contentPanel.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, contentPanel.width - 72)
                wrapMode: Text.Wrap
                text: win.message
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            MouseArea { anchors.fill: parent; onClicked: win.message = "" }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: win.message
        }

        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }

        AlarmSheet { id: alarmSheet; anchors.fill: parent; z: 75; onSaved: (words) => win.toast(words) }
        TimerSheet { id: timerSheet; anchors.fill: parent; z: 75 }
        CitySheet { id: citySheet; anchors.fill: parent; z: 75 }
        ConfirmDialog { id: confirm; z: 80 }
    }

    // Pictures of each state, with the sample (zirah-clocks --demo WHAT)
    function demo(what) {
        const [kind, a] = String(what).split(":")
        if (kind === "page") showPage(a)
        else if (kind === "new-alarm") {
            page = "alarms"
            alarmSheet.open(null)
            alarmSheet.fill({ hour: 6, minute: 45, days: [1, 2, 3, 4, 5], name: qsTr("Early shift"), sound: "harbour-bell", snoozeMin: 9 })
        } else if (kind === "edit-alarm") {
            page = "alarms"
            const list = st.alarms || []
            for (let i = 0; i < list.length; i++) if (list[i].id === a) alarmSheet.open(list[i])
        } else if (kind === "new-timer") { page = "timers"; timerSheet.open(null) }
        else if (kind === "city") { page = "world"; citySheet.open(); citySheet.query = a || "Mad" }
    }
}
