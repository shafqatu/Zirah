import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.TaskManager
import "Tm.js" as Tm

// Task Manager: what runs now, in one list (apps, the background, Zirah's
// services) with five live cards above it and a side panel saying what the
// picked one is and why it may be busy; Services; Since start-up (and While
// on battery); Performance. The window as USB Maker draws it: the theme's
// backdrop with a narrow rail and the views floating on it as panels.
// Wayfire adds the theme's outline, shadow and resize margin around it.
Window {
    id: win
    width: 1180; height: 760
    minimumWidth: 820; minimumHeight: 540
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Task Manager")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    // The wallpaper: on the Basic level the window's backdrop shows a softened copy (WindowBackdrop)
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v         // the theme's own drawing: no picture
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }
    // No need to measure while nobody looks. Only a hidden window can be
    // told: on Wayland Qt never reports Window.Minimized (xdg-shell has no
    // such state), so a minimised window goes on measuring
    Binding { target: Monitor; property: "paused"; value: !win.visible }

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var tok: Tm.x(t, c)
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property string view: Monitor.view
    Component.onCompleted: {
        const a = Qt.application.arguments
        if (a.indexOf("--performance") > 0) Monitor.view = "performance"
        else if (a.indexOf("--services") > 0) Monitor.view = "services"
        else if (a.indexOf("--since") > 0) Monitor.view = "since"
        if (Monitor.view === "services") Monitor.refreshServices()
        // --find WORDS: start searching (for the start menu's "find in Task Manager", and the pictures)
        const f = a.indexOf("--find")
        if (f > 0 && f + 1 < a.length) {
            if (Monitor.view === "services") { servicesView.search.text = a[f + 1]; Monitor.serviceFilter = a[f + 1] }
            else { runningView.search.text = a[f + 1]; Monitor.filter = a[f + 1] }
        }
    }
    function openView(v) {
        Monitor.view = v
        if (v === "services") Monitor.refreshServices()
    }

    // ---- the side panel's row: the picked one, read again with each reading ----
    readonly property string pickedKey: view === "services" ? servicesView.pick : view === "running" ? Monitor.selected : ""
    property var d: ({})
    function readDetails() { d = pickedKey !== "" ? Monitor.details(pickedKey) : ({}) }
    onPickedKeyChanged: { readDetails(); if (pickedKey !== "") drawerOpen = true }
    Connections {
        target: Monitor
        function onUpdated() {
            win.readDetails()
            // the busiest one, picked when nothing is (the side panel has something to say)
            if (Monitor.selected === "" && !win.narrow && !win.autoPicked) {
                for (let i = 0; i < Monitor.processes.count; ++i) {
                    const r = Monitor.processes.get(i)
                    if (r.kind === "row") { win.autoPicked = true; Monitor.selected = r.key; break }
                }
            }
        }
        function onServicesChanged() {
            win.readDetails()
            win.pickFirstService()
        }
        function onActionDone(message, ok) { if (message !== "") win.toast(message) }
    }
    property bool autoPicked: false
    // Services' first row, picked when the person first looks there (not when the list is first
    // read at start: what needed a look then, a start-up check still running, has long gone)
    function pickFirstService() {
        if (servicesView.pick !== "" || win.narrow || win.view !== "services") return
        for (let i = 0; i < Monitor.services.count; ++i) {
            const r = Monitor.services.get(i)
            if (r.kind === "row") { servicesView.pick = r.key; break }
        }
    }
    onViewChanged: pickFirstService()
    // Narrow: the side panel comes over the list as a drawer, when a row is picked
    readonly property bool narrow: frame.width - rail.width - frame.gap * 3 < 980
    property bool drawerOpen: false
    readonly property bool sideShown: (view === "running" || view === "services") && (!narrow || (drawerOpen && pickedKey !== ""))

    property string message: ""
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }

    // ---- what the side panel's buttons do: each asks first ----
    property string ending: ""
    function act(id) {
        const r = d
        if (!r.key) return
        const key = r.serviceKey || r.key
        const pw = qsTr("It asks for an administrator’s password.")
        switch (id) {
        case "end":
            confirmDialog.ask(qsTr("End %1?").arg(r.name), qsTr("It closes now. Anything unsaved in it is lost."), qsTr("End", "end an app"), () => {
                const why = Monitor.endTask(r.key, false)
                if (why) { toast(why); return }
                ending = r.key
                endCheck.restart()
            })
            break
        case "restart":
            confirmDialog.ask(qsTr("Restart %1?").arg(r.name),
                              qsTr("It stops and starts again; what it was doing starts over.") + (findLock(id) ? " " + pw : ""),
                              qsTr("Restart"), () => Monitor.serviceAction(key, "restart"), { danger: false })
            break
        case "stop":
            confirmDialog.ask(qsTr("Stop %1?").arg(r.name),
                              qsTr("It stays stopped until something needs it or the computer starts again.") + (findLock(id) ? " " + pw : ""),
                              qsTr("Stop"), () => Monitor.serviceAction(key, "stop"))
            break
        case "try":
            confirmDialog.ask(qsTr("Try %1 again?").arg(r.name),
                              qsTr("It starts once more. If it fails again, Show its messages says why.") + (findLock(id) ? " " + pw : ""),
                              qsTr("Try Again"), () => Monitor.serviceAction(key, "try"), { danger: false })
            break
        case "off":
            confirmDialog.ask(qsTr("Turn off %1?").arg(r.name),
                              qsTr("It won’t start with the computer any more, until it’s turned on here again.") + (findLock(id) ? " " + pw : ""),
                              qsTr("Turn Off"), () => Monitor.serviceAction(key, "off"))
            break
        case "on": case "start":
            Monitor.serviceAction(key, id)
            break
        case "messages": case "lockers":
            Monitor.serviceAction(key, id)
            break
        }
    }
    function findLock(id) { for (const b of (d.buttons || [])) if (b.id === id) return b.lock === true; return false }
    function canDo(id) { for (const b of (d.buttons || [])) if (b.id === id) return true; return false }
    Timer {
        id: endCheck
        interval: 4000
        onTriggered: {
            const r = Monitor.row(win.ending)
            if (!r.key) return
            confirmDialog.ask(qsTr("%1 isn’t closing").arg(r.name),
                              qsTr("End it now? Anything unsaved in it is lost."), qsTr("End Now"),
                              () => { const why = Monitor.endTask(r.key, true); if (why) win.toast(why) })
        }
    }

    // ---- sorting, from the cards, the menu and View › Sort by ----
    readonly property var sorts: view === "services" ? servicesView.sorts : view === "since" ? sinceView.sorts : runningView.sorts
    readonly property string sortKey: view === "services" ? Monitor.serviceSort : view === "since" ? Monitor.sinceSort : Monitor.sortBy
    readonly property bool sortUp: view === "services" ? Monitor.serviceSortUp : view === "since" ? Monitor.sinceSortUp : Monitor.sortUp
    readonly property bool grouped: view === "services" ? Monitor.serviceGrouped : view === "since" ? Monitor.sinceGrouped : Monitor.grouped
    function sortBy(k) {
        if (view === "services") Monitor.serviceSort = k
        else if (view === "since") Monitor.sinceSort = k
        else Monitor.sortBy = k
    }
    function setUp(up) {
        if (view === "services") Monitor.serviceSortUp = up
        else if (view === "since") Monitor.sinceSortUp = up
        else Monitor.sortUp = up
    }
    function toggleGroup() {
        if (view === "services") Monitor.serviceGrouped = !Monitor.serviceGrouped
        else if (view === "since") Monitor.sinceGrouped = !Monitor.sinceGrouped
        else Monitor.grouped = !Monitor.grouped
    }
    // A card: sorts this view's list by it, when the view has that column, else Running now's
    function cardPicked(id) {
        if (view === "services" && (id === "cpu" || id === "mem")) { Monitor.sortColumn("services", id); return }
        if (view === "since") {
            const k = id === "cpu" ? "cputime" : id === "power" ? "share" : id === "net" && Monitor.sinceMode === "start" ? "net" : ""
            if (k !== "") { Monitor.sortColumn("since", k); return }
        }
        if (view !== "running") openView("running")
        Monitor.sortColumn("running", id)
    }
    readonly property var cardSorting: view === "services"
        ? ({ cpu: Monitor.serviceSort === "cpu", mem: Monitor.serviceSort === "mem" || Monitor.serviceSort === "swap" })
        : view === "since"
          ? ({ cpu: Monitor.sinceSort === "cputime", net: Monitor.sinceSort === "net", power: Monitor.sinceSort === "share" })
          : ({ cpu: Monitor.sortBy === "cpu", mem: Monitor.sortBy === "mem" || Monitor.sortBy === "swap", net: Monitor.sortBy === "net",
               gpu: Monitor.sortBy === "gpu", power: Monitor.sortBy === "power" })

    Shortcut { sequence: "Ctrl+F"; onActivated: win.run("find") }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+1"; onActivated: win.run("running") }
    Shortcut { sequence: "Ctrl+2"; onActivated: win.run("services") }
    Shortcut { sequence: "Ctrl+3"; onActivated: win.run("since") }
    Shortcut { sequence: "Ctrl+4"; onActivated: win.run("performance") }
    Shortcut { sequence: "F5"; enabled: win.view === "services"; onActivated: win.run("refresh") }

    // ---- commands: one list (src/ui/CommandList.qml) for the menus, F10,
    // the top bar's card and the check ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Task Manager")
        helpAbout: "app:org.zirah.TaskManager"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go"),
                { id: "process", title: qsTr("Process"), icon: "M4 5h16v14H4z M4 9h16 M9 13l2 2-2 2 M13 17h3" }]
        entries: () => {
            const lists = win.view !== "performance"
            const picked = win.d && win.d.key
            const noPick = win.view === "running" || win.view === "services" ? qsTr("Pick one in the list first") : qsTr("Open Running now or Services first")
            const list = [
                commands.std("find", { enabled: win.view !== "performance", reason: qsTr("Performance has no list") }),
                { id: "running", menu: "go", label: qsTr("Running Now"), shortcut: "Ctrl+1", checked: win.view === "running", words: qsTr("apps tasks programs processes") },
                { id: "services", menu: "go", label: qsTr("Services"), shortcut: "Ctrl+2", checked: win.view === "services", words: qsTr("daemons systemd units") },
                { id: "since", menu: "go", label: qsTr("Since Start-up"), shortcut: "Ctrl+3", checked: win.view === "since", words: qsTr("battery drain history totals") },
                { id: "performance", menu: "go", label: qsTr("Performance"), shortcut: "Ctrl+4", checked: win.view === "performance", words: qsTr("graphs usage swap") },
                { id: "sortBy", menu: "view", label: qsTr("Sort By"), enabled: lists, reason: qsTr("Performance has no list"), words: qsTr("order column"),
                  submenu: win.sorts.map((s) => ({ id: "sort:" + s.key, label: s.label, checked: win.sortKey === s.key })) },
                { id: "reverse", menu: "view", label: qsTr("Reverse the Order"), enabled: lists, reason: qsTr("Performance has no list"),
                  checked: lists && win.sortUp, words: qsTr("ascending descending direction") },
                { id: "group", menu: "view", label: win.view === "services" ? qsTr("Group Services") : qsTr("Group by Kind"), enabled: lists,
                  reason: qsTr("Performance has no list"), checked: lists && win.grouped, words: qsTr("apps background services") },
                { separator: true, menu: "view" },
                { id: "pause", menu: "view", label: Monitor.held ? qsTr("Resume Readings") : qsTr("Pause Readings"), words: qsTr("freeze hold stop updating") },
                { id: "refresh", menu: "view", label: qsTr("Refresh Services"), shortcut: "F5", enabled: win.view === "services",
                  reason: qsTr("The other views update by themselves"), words: qsTr("reload") },
                { id: "end", menu: "process", label: qsTr("End…"), shortcut: "Del", enabled: picked && win.canDo("end"),
                  reason: !picked ? noPick : qsTr("Only your own apps can be ended here"), words: qsTr("kill quit close process task") },
                { id: "restart", menu: "process", label: qsTr("Restart…"), enabled: picked && win.canDo("restart"),
                  reason: !picked ? noPick : qsTr("Only services restart"), words: qsTr("service reload") },
                { id: "stop", menu: "process", label: qsTr("Stop…"), enabled: picked && win.canDo("stop"),
                  reason: !picked ? noPick : qsTr("This one can’t be stopped from here"), words: qsTr("service halt") },
                { id: "messages", menu: "process", label: qsTr("Show Its Messages"), enabled: picked && win.canDo("messages"),
                  reason: !picked ? noPick : qsTr("It writes no messages of its own"), words: qsTr("log journal console") }
            ]
            return list
        }
        onTriggered: (id) => win.run(id)
    }
    // A button's tip: its command's name and keys (HoverTip asks the window)
    function tipOf(id) { return commands.tipOf(id) }
    // Every command, from the menus, the buttons, the rail and the keys
    function run(id) {
        if (id.startsWith("sort:")) { sortBy(id.slice(5)); return }
        switch (id) {
        case "find":
            if (view === "services") servicesView.search.input.forceActiveFocus()
            else { if (view !== "running") openView("running"); runningView.search.input.forceActiveFocus() }
            break
        case "running": case "services": case "since": case "performance": openView(id); break
        case "reverse": setUp(!sortUp); break
        case "group": toggleGroup(); break
        case "pause": Monitor.held = !Monitor.held; break
        case "refresh": Monitor.refreshServices(); break
        case "end": case "restart": case "stop": case "messages": act(id); break
        }
    }

    // A place in the rail: its picture over its name, with a count when one needs a look
    component RailItem: Rectangle {
        id: item
        property bool on: false
        property string label: ""
        property string icon: ""
        property int badge: 0
        property string command: ""
        signal activated()
        readonly property var t: Theme.t
        readonly property var c: Theme.c
        width: parent ? parent.width : 0
        height: words.implicitHeight + 34
        radius: c.square ? 0 : Math.min(10, t.appRadius)
        readonly property color flat: on ? t.selBg : (mouse.containsMouse || activeFocus ? t.sideHover : "transparent")
        gradient: Gradient {
            GradientStop { position: 0; color: item.on && item.t.selGrad.length === 2 ? item.t.selGrad[0] : item.flat }
            GradientStop { position: 1; color: item.on && item.t.selGrad.length === 2 ? item.t.selGrad[1] : item.flat }
        }
        activeFocusOnTab: true
        Accessible.role: Accessible.PageTab
        Accessible.name: label + (badge > 0 ? ", " + (badge === 1 ? qsTr("1 needs a look") : qsTr("%n need a look", "", badge)) : "")
        Accessible.selected: on
        Keys.onReturnPressed: activated()
        Keys.onSpacePressed: activated()
        PathIcon {
            id: pic
            anchors.horizontalCenter: parent.horizontalCenter
            y: 9
            size: 18; lineWidth: 1.8
            path: item.icon
            color: item.on ? item.t.selIcon : item.t.sideText
        }
        Rectangle {
            visible: item.badge > 0
            x: pic.x + pic.width - 4; y: 3
            width: Math.max(16, badgeText.implicitWidth + 8); height: 16
            radius: item.c.square ? 0 : 8
            color: item.c.mono ? item.c.text : item.c.bad
            border.width: item.c.mono ? 0 : 1.5
            border.color: item.t.sideGrad && item.t.sideGrad.length === 2 ? item.t.sideGrad[0] : item.t.sideTint
            Text {
                id: badgeText
                anchors.centerIn: parent
                text: item.badge
                color: item.c.mono ? item.c.bg : "#FFFFFF"
                font.family: item.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold
            }
        }
        // A word longer than the rail ("Käynnistyksestä", "Szolgáltatások") makes the
        // words a little smaller rather than run past the rail's edge
        FontMetrics { id: railMetrics; font.family: item.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
        readonly property real longestWord: Math.max(1, ...item.label.split(/\s+/).map(w => railMetrics.advanceWidth(w)))
        Text {
            id: words
            anchors.horizontalCenter: parent.horizontalCenter
            y: pic.y + pic.height + 4
            width: parent.width - 2
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            text: item.label
            color: item.on ? item.t.selText : item.t.sideText
            font.family: item.t.font; font.weight: item.on ? Font.Bold : Font.DemiBold
            font.pixelSize: Math.max(Theme.fs(8.5), Math.min(Theme.fs(11), Math.floor(Theme.fs(11) * (width - 1) / item.longestWord)))
            lineHeight: 0.95
        }
        MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: item.activated() }
        HoverTip { target: item; hovered: mouse.containsMouse && item.command !== ""; command: item.command }
    }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        // The window as USB Maker draws it: the theme's backdrop with the
        // rail and the views floating on it as panels
        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            commands: commands
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }

        // ---- the rail: the app, its four views, and the battery ----
        Panel {
            id: rail
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            // (a little wider in a language whose longest word wouldn't fit even in the
            // rail's smallest letters, Finnish's "Käynnistyksestä": never broken in two)
            FontMetrics { id: railFit; font.family: win.t.font; font.pixelSize: Theme.fs(8.5); font.weight: Font.Bold }
            readonly property real longestWord: Math.max(...[qsTr("Running now"), qsTr("Services"), qsTr("Since start-up"), qsTr("Performance")]
                                                         .map(l => Math.max(...l.split(/\s+/).map(w => railFit.advanceWidth(w)))))
            width: Math.max(84, Math.ceil(longestWord) + 20)
            height: frame.height - y - frame.gap
            Column {
                x: 6; y: 12
                width: parent.width - 12
                spacing: 4
                Item {
                    width: parent.width; height: 50
                    AppIcon { anchors.centerIn: parent; appId: "org.zirah.TaskManager"; size: 38 }
                    Accessible.role: Accessible.Heading
                    Accessible.name: qsTr("Task Manager")
                }
                RailItem {
                    label: qsTr("Running now")
                    icon: "M8 6h12 M8 12h12 M8 18h12 M4 6h.01 M4 12h.01 M4 18h.01"
                    on: win.view === "running"
                    command: "running"
                    onActivated: win.run("running")
                }
                RailItem {
                    label: qsTr("Services")
                    icon: Tm.glyphs.services
                    badge: Monitor.failedCount
                    on: win.view === "services"
                    command: "services"
                    onActivated: win.run("services")
                }
                RailItem {
                    label: qsTr("Since start-up")
                    icon: Tm.glyphs.since
                    on: win.view === "since"
                    command: "since"
                    onActivated: win.run("since")
                }
                RailItem {
                    label: qsTr("Performance")
                    icon: Tm.glyphs.graph
                    on: win.view === "performance"
                    command: "performance"
                    onActivated: win.run("performance")
                }
            }
            // The battery, on laptops: how full, and how long it lasts at this rate
            Rectangle {
                id: battTile
                visible: Monitor.battery.present === true && rail.height > 420
                x: 6; width: parent.width - 12
                anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                height: battCol.implicitHeight + 16
                radius: win.c.square ? 0 : Math.min(10, win.t.appRadius)
                color: win.tok.sideCard
                border.width: 1; border.color: win.c.mono ? win.c.text : win.c.cardBorder
                Accessible.role: Accessible.StaticText
                Accessible.name: qsTr("Battery %1%").arg(Monitor.battery.percent) + (Monitor.battery.left ? ", " + Monitor.battery.left : "")
                Column {
                    id: battCol
                    anchors.centerIn: parent
                    width: parent.width - 8
                    spacing: 2
                    Item {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 34; height: 18
                        Rectangle {
                            width: 30; height: 18
                            radius: win.c.square ? 0 : 4
                            color: "transparent"
                            border.width: 2; border.color: win.t.sideText
                            Rectangle {
                                x: 3; y: 3
                                width: Math.max(2, (parent.width - 6) * Math.max(0, Math.min(100, Monitor.battery.percent || 0)) / 100)
                                height: parent.height - 6
                                radius: win.c.square ? 0 : 1.5
                                color: Monitor.battery.low ? win.tok.battLow : win.tok.battFill
                            }
                        }
                        Rectangle { x: 31; y: 6; width: 3; height: 6; radius: 1; color: win.t.sideText }
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: (Monitor.battery.percent ?? 0) + "%"
                        color: win.t.sideText
                        font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.WordWrap
                        visible: text !== ""
                        text: Monitor.battery.left || ""
                        color: win.t.sideMuted
                        font.family: win.t.font; font.pixelSize: Theme.fs(10.5)
                    }
                }
                HoverHandler { id: battHover }
                HoverTip {
                    target: battTile; hovered: battHover.hovered
                    text: Monitor.battery.onBattery ? qsTr("While on battery shows what used it since the cable came out") : qsTr("On the charger")
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: { Monitor.sinceMode = "battery"; win.openView("since") }
                }
            }
        }

        // ---- the right: the five cards, the view, and the side panel ----
        Item {
            id: right
            anchors.left: rail.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: rail.y; height: rail.height

            LiveCards {
                id: cards
                visible: win.view !== "performance"
                width: parent.width
                sorting: win.cardSorting
                up: win.sortUp
                onPicked: (id) => win.cardPicked(id)
            }

            Panel {
                id: content
                anchors.top: cards.visible ? cards.bottom : parent.top
                anchors.topMargin: cards.visible ? frame.gap : 0
                anchors.bottom: parent.bottom
                width: win.sideShown && !win.narrow ? parent.width - side.width - frame.gap : parent.width

                RunningView {
                    id: runningView
                    visible: win.view === "running"
                    anchors.fill: parent
                    onSortMenuAsked: (anchor) => sortMenu.open(anchor)
                    onOpenService: (key) => { win.openView("services"); Monitor.serviceFilter = ""; servicesView.search.text = ""; servicesView.show(key) }
                    onEndAsked: (key) => { if (win.canDo("end")) win.act("end") }
                }
                ServicesView {
                    id: servicesView
                    visible: win.view === "services"
                    anchors.fill: parent
                    onSortMenuAsked: (anchor) => sortMenu.open(anchor)
                }
                SinceView {
                    id: sinceView
                    visible: win.view === "since"
                    anchors.fill: parent
                    onSortMenuAsked: (anchor) => sortMenu.open(anchor)
                }
                PerformanceView {
                    visible: win.view === "performance"
                    anchors.fill: parent
                }
            }

            // The side panel: beside the list, or over it as a drawer in a narrow window
            Panel {
                id: side
                visible: win.sideShown
                anchors.top: content.top
                anchors.bottom: parent.bottom
                anchors.right: parent.right
                width: 286
                z: 5
                // As a drawer over the list: its own solid face, and the pointer stays
                // on it (no tips, clicks or scrolling of the rows underneath)
                Rectangle {
                    visible: win.narrow
                    anchors.fill: parent
                    radius: Math.max(0, side.radius - 1)
                    color: win.t.cSolid
                }
                MouseArea {
                    visible: win.narrow
                    anchors.fill: parent
                    hoverEnabled: true
                    acceptedButtons: Qt.AllButtons
                    onWheel: (wheel) => wheel.accepted = true
                }
                DetailsPanel {
                    anchors.fill: parent
                    d: win.d
                    onAction: (id) => win.act(id)
                }
                Rectangle {
                    visible: win.narrow
                    anchors.right: parent.right; anchors.rightMargin: 8
                    y: 8; width: 24; height: 24
                    radius: win.c.square ? 0 : 12
                    color: closeMouse.containsMouse ? win.c.hover : "transparent"
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Close the side panel")
                    PathIcon { anchors.centerIn: parent; size: 12; lineWidth: 2.6; path: Tm.glyphs.x; color: win.c.text }
                    MouseArea { id: closeMouse; anchors.fill: parent; hoverEnabled: true; onClicked: win.drawerOpen = false }
                }
            }
        }

        SortMenu {
            id: sortMenu
            items: win.sorts
            current: win.sortKey
            up: win.sortUp
            grouped: win.grouped
            groupLabel: win.view === "services" ? qsTr("Group services") : qsTr("Group by kind")
            dirWords: (k, up) => Monitor.directionWords(k, up)
            onPicked: (k) => win.sortBy(k)
            onPickedUp: (up) => win.setUp(up)
            onGroupToggled: win.toggleGroup()
        }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 50
            anchors.horizontalCenter: right.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 48
            width: Math.min(messageText.implicitWidth + 32, right.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, right.width - 72)
                wrapMode: Text.Wrap
                text: win.message
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: win.message
        }

        // Outline for the rounded themes (the compositor draws the classic ones)
        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }

        ConfirmDialog { id: confirmDialog }
    }
}
