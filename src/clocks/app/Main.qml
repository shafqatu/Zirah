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
    // (a small screen at 150 %, 1440 × 900: 960 × 566 between the top bar and
    // the bottom; under 1000 the sidebar floats over the page)
    minimumWidth: 760; minimumHeight: 540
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
    // Under 1000 wide the sidebar isn't beside the page: the Sidebar button in the
    // window's row floats it over the page (Control Panel's way); a pick, Esc or
    // a click outside puts it away
    readonly property bool narrow: width < 1000
    property bool sideOpen: false
    onNarrowChanged: sideOpen = false
    onPageChanged: sideOpen = false

    function showPage(p) {
        if (!p) return
        if (sheetOpen && p.startsWith("new-")) return      // (the top bar's New Alarm: not a second sheet on the first)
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

    // ---- commands: one list (CommandList.qml) for the menu button, F10, the top bar and the check ----
    // Ctrl+N makes what the page shows: a timer, a city, else an alarm
    readonly property string newKind: page === "timers" ? "newTimer" : page === "world" ? "addCity" : "newAlarm"
    readonly property bool sheetOpen: alarmSheet.visible || timerSheet.visible || citySheet.visible
    // The timer the big ring shows (as TimersPage.qml picks it): ringing first, then the one that ends first
    function leadTimer() {
        const left = (x) => x.state === "running" ? Math.max(0, x.endsAt - Date.now()) : x.state === "paused" ? x.left : 0
        const active = (st.timers || []).filter(x => x.state !== "idle" && x.state !== "done")
        active.sort((a, b) => (a.state === "ringing" ? -1 : 0) - (b.state === "ringing" ? -1 : 0) || left(a) - left(b))
        return active.length ? active[0] : null
    }
    CommandList {
        id: commands
        window: win
        appName: qsTr("Clocks")
        helpAbout: "app:org.zirah.Clocks"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("go"),
                { id: "alarm", title: qsTr("Alarm"), icon: Look.icons.alarm },
                { id: "timer", title: qsTr("Timer"), icon: Look.icons.timer },
                { id: "stopwatch", title: qsTr("Stopwatch"), icon: Look.icons.stopwatch },
                { id: "world", title: qsTr("World"), icon: Look.icons.world }]
        entries: () => {
            const ready = Clocks.connected && win.st.alarms !== undefined
            const waiting = qsTr("Waiting for the alarm keeper")
            const alarms = win.st.alarms || []
            const timers = win.st.timers || []
            const world = win.st.world || []
            const lead = win.leadTimer()
            const sw = win.st.stopwatch || { state: "idle", laps: [] }
            const running = sw.state === "running"
            const inPanel = world.filter(p => p.panel !== false).length
            const alarmName = (a) => Look.hmOf(a.hour, a.minute) + (a.name ? "  " + a.name : "")
            const timerName = (x) => x.name + "  " + Look.clockOf(x.seconds)
            const page = (id, label, key, words) => ({ id: id, menu: "go", label: label, shortcut: key, checked: win.page === id, words: words })
            const noAlarms = ready ? qsTr("No alarms yet") : waiting
            const noTimers = ready ? qsTr("No timers yet") : waiting
            const noCities = ready ? qsTr("Add a city first") : waiting
            const list = [
                // (the alarm keeper keeps them: nothing to save them to without it)
                { id: "newAlarm", menu: "file", label: qsTr("New Alarm…"), shortcut: win.newKind === "newAlarm" ? "Ctrl+N" : "", enabled: ready, reason: waiting,
                  words: qsTr("add wake up") },
                { id: "newTimer", menu: "file", label: qsTr("New Timer…"), shortcut: win.newKind === "newTimer" ? "Ctrl+N" : "", enabled: ready, reason: waiting,
                  words: qsTr("add countdown") },
                { id: "addCity", menu: "file", label: qsTr("Add a City…"), shortcut: win.newKind === "addCity" ? "Ctrl+N" : "", enabled: ready, reason: waiting,
                  words: qsTr("new place time zone world clock") },
                page("alarms", qsTr("Alarms"), "Ctrl+1", qsTr("wake")),
                page("timers", qsTr("Timers"), "Ctrl+2", qsTr("countdown")),
                page("stopwatch", qsTr("Stopwatch"), "Ctrl+3", qsTr("laps")),
                page("world", qsTr("World Clocks"), "Ctrl+4", qsTr("time zones cities")),
                { separator: true, menu: "go" },
                page("wake", qsTr("This Computer and Alarms"), "Ctrl+5", qsTr("sleep wake lid shut down")),
                { separator: true, menu: "go" },
                { id: "sidebar", menu: "go", label: qsTr("Sidebar"), checked: !win.narrow || win.sideOpen, enabled: win.narrow,
                  reason: qsTr("Shown beside the page") },

                { id: "editAlarm", menu: "alarm", label: qsTr("Change Alarm"), enabled: alarms.length > 0, reason: noAlarms, words: qsTr("edit"),
                  submenu: alarms.map((a, i) => ({ id: "editAlarm:" + i, label: alarmName(a) })) },
                { id: "alarmOn", menu: "alarm", label: qsTr("Alarms On"), enabled: alarms.length > 0, reason: noAlarms, words: qsTr("off switch"),
                  submenu: alarms.map((a, i) => ({ id: "alarmOn:" + i, label: alarmName(a), checked: !!a.on })) },
                { id: "deleteAlarm", menu: "alarm", label: qsTr("Delete Alarm"), enabled: alarmSheet.visible && !!alarmSheet.editing,
                  reason: qsTr("Open an alarm first: Alarm › Change Alarm"), words: qsTr("remove") },
                { separator: true, menu: "alarm" },
                { id: "testWaking", menu: "alarm", label: qsTr("Test Waking…"), enabled: !ClocksApp.testing, reason: qsTr("Testing now"),
                  words: qsTr("sleep wake computer") },

                { id: "timerGo", menu: "timer",
                  label: !lead ? qsTr("Pause Timer") : lead.state === "running" ? qsTr("Pause “%1”").arg(lead.name)
                         : lead.state === "ringing" ? qsTr("Start “%1” Again").arg(lead.name) : qsTr("Go On with “%1”").arg(lead.name),
                  enabled: !!lead, reason: qsTr("Nothing running"), words: qsTr("pause resume continue") },
                { id: "addMinute", menu: "timer", label: qsTr("Add 1 Minute"), enabled: !!lead, reason: qsTr("Nothing running"), words: qsTr("more longer +1 min") },
                { id: "stopTimer", menu: "timer", label: lead ? qsTr("Stop “%1”").arg(lead.name) : qsTr("Stop Timer"), enabled: !!lead,
                  reason: qsTr("Nothing running"), words: qsTr("end silence") },
                { separator: true, menu: "timer" },
                { id: "startTimer", menu: "timer", label: qsTr("Start a Timer"), enabled: timers.length > 0, reason: noTimers,
                  submenu: timers.map((x, i) => ({ id: "startTimer:" + i, label: timerName(x), enabled: x.state === "idle" || x.state === "paused",
                                                   reason: x.state === "running" ? qsTr("Running") : qsTr("Stop it first") })) },
                { id: "changeTimer", menu: "timer", label: qsTr("Change Timer"), enabled: timers.length > 0, reason: noTimers, words: qsTr("edit"),
                  submenu: timers.map((x, i) => ({ id: "changeTimer:" + i, label: timerName(x), enabled: x.state === "idle",
                                                   reason: qsTr("Stop it first") })) },
                { id: "deleteTimer", menu: "timer", label: qsTr("Delete Timer"), enabled: timerSheet.visible && !!timerSheet.editing,
                  reason: qsTr("Open a timer first: Timer › Change Timer"), words: qsTr("remove") },

                { id: "startStopwatch", menu: "stopwatch", label: running ? qsTr("Stop") : sw.state === "paused" ? qsTr("Go On") : qsTr("Start"),
                  enabled: ready, reason: waiting, words: qsTr("stopwatch start stop pause resume") },
                { id: "lap", menu: "stopwatch", label: qsTr("Lap"), enabled: running, reason: qsTr("Start the stopwatch first"), words: qsTr("split") },
                { id: "resetStopwatch", menu: "stopwatch", label: qsTr("Reset"), enabled: sw.state !== "idle", reason: qsTr("Nothing to reset"),
                  words: qsTr("stopwatch clear zero") },
                { separator: true, menu: "stopwatch" },
                { id: "copyLaps", menu: "stopwatch", label: qsTr("Copy the Laps as Text"), enabled: (sw.laps || []).length > 0, reason: qsTr("No laps yet"),
                  words: qsTr("clipboard") },

                { id: "showInPanel", menu: "world", label: qsTr("In the Clock Panel"), enabled: world.length > 0, reason: noCities,
                  words: qsTr("top bar show pin"),
                  submenu: world.map((p, i) => ({ id: "showInPanel:" + i, label: p.name, checked: p.panel !== false,
                                                  enabled: p.panel !== false || inPanel < 3, reason: qsTr("Three cities show already") })) },
                { id: "removeCity", menu: "world", label: qsTr("Remove City"), enabled: world.length > 0, reason: noCities, words: qsTr("delete"),
                  submenu: world.map((p, i) => ({ id: "removeCity:" + i, label: p.name })) },
                { separator: true, menu: "world" },
                { id: "makeEvent", menu: "world", label: qsTr("Make an Event in Calendar"), enabled: world.length > 0, reason: noCities,
                  words: qsTr("meeting find a time") }]
            // Under a sheet only its own Delete: Ctrl+N put a second sheet on the first
            const own = ["deleteAlarm", "deleteTimer"]
            return win.sheetOpen ? list.map(e => e.separator || own.indexOf(e.id) >= 0 ? e
                                            : Object.assign({}, e, { enabled: false, reason: qsTr("Close the open sheet first") })) : list
        }
        onTriggered: (id) => win.run(id)
    }
    function tipOf(id) { return commands.tipOf(id) }        // the buttons' tips (HoverTip): a command's name and key
    function run(id) {
        const [what, n] = id.split(":")
        const i = Number(n)
        const timers = st.timers || []
        const lead = leadTimer()
        switch (what) {
        case "newAlarm": alarmSheet.open(null); break
        case "newTimer": timerSheet.open(null); break
        case "addCity": citySheet.open(); break
        case "alarms": case "timers": case "stopwatch": case "world": case "wake": page = what; break
        case "sidebar": sideOpen = narrow && !sideOpen; break
        case "editAlarm": if ((st.alarms || [])[i]) alarmSheet.open(st.alarms[i]); break
        case "alarmOn": {
            const a = (st.alarms || [])[i]
            if (a) Clocks.send("setAlarmOn", { alarmId: a.id, on: !a.on })
            break
        }
        case "deleteAlarm": alarmSheet.remove(); break
        case "testWaking":
            page = "wake"
            if (pageLoader.item) pageLoader.item.asking = true
            break
        case "timerGo": if (lead) Clocks.send("timer", { timerId: lead.id, action: lead.state === "running" ? "pause" : "start" }); break
        case "addMinute": if (lead) Clocks.send("timer", { timerId: lead.id, action: "add", seconds: 60 }); break
        case "stopTimer": if (lead) Clocks.send("timer", { timerId: lead.id, action: "stop" }); break
        case "startTimer": if (timers[i]) Clocks.send("timer", { timerId: timers[i].id, action: "start" }); break
        case "changeTimer": if (timers[i]) timerSheet.open(timers[i]); break
        case "deleteTimer": timerSheet.remove(); break
        case "startStopwatch": Clocks.send("stopwatch", { action: (st.stopwatch || {}).state === "running" ? "pause" : "start" }); break
        case "lap": Clocks.send("stopwatch", { action: "lap" }); break
        case "resetStopwatch": Clocks.send("stopwatch", { action: "reset" }); break
        case "copyLaps": ClocksApp.copy(Look.lapsText(st.stopwatch)); toast(qsTr("The laps are on the clipboard.")); break
        // The city's commands on World clocks, where they show
        case "showInPanel": page = "world"; if (pageLoader.item) pageLoader.item.togglePanel(i); break
        case "removeCity": page = "world"; if (pageLoader.item) pageLoader.item.remove(i); break
        case "makeEvent": page = "world"; if (pageLoader.item) pageLoader.item.makeEvent(); break
        }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+N"; onActivated: commands.run(win.newKind) }
    Shortcut { sequence: "Ctrl+1"; onActivated: commands.run("alarms") }
    Shortcut { sequence: "Ctrl+2"; onActivated: commands.run("timers") }
    Shortcut { sequence: "Ctrl+3"; onActivated: commands.run("stopwatch") }
    Shortcut { sequence: "Ctrl+4"; onActivated: commands.run("world") }
    Shortcut { sequence: "Ctrl+5"; onActivated: commands.run("wake") }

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
            commands: commands
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
            leading: [
                SideButton {
                    visible: win.narrow
                    ink: titleBar.ink
                    checked: win.sideOpen
                    commands: commands
                    onClicked: win.run("sidebar")
                }
            ]
        }

        Panel {
            id: sidePanel
            kind: "side"
            visible: !win.narrow || win.sideOpen
            z: win.narrow ? 61 : 0
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 236
            height: frame.height - y - frame.gap
            Sidebar {
                anchors.fill: parent
                current: win.page
                onPicked: (p) => { win.sideOpen = false; win.page = p }
            }
        }

        SideShade { panel: sidePanel; shown: win.narrow && win.sideOpen; onDismissed: win.sideOpen = false }

        Panel {
            id: contentPanel
            anchors.left: win.narrow ? parent.left : sidePanel.right; anchors.leftMargin: frame.gap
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
                id: pageLoader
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
