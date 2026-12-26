import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.TaskManager

// Task Manager: Processes (apps, background tasks, Zirah itself),
// Performance (with the memory monitor) and Services. The window as USB
// Maker draws it: the theme's backdrop with a sidebar (the app, its three
// views and each resource's last half minute) and the chosen view floating
// on it as panels. Wayfire adds the theme's outline, shadow and resize
// margin around the window.
Window {
    id: win
    width: 1060; height: 700
    minimumWidth: 720; minimumHeight: 440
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
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    property string tab: Qt.application.arguments.indexOf("--performance") > 0 ? "performance"
                         : (Qt.application.arguments.indexOf("--services") > 0 ? "services" : "processes")
    property string resource: "memory"           // the resource Performance shows
    function showTab(v) { tab = v; if (v === "services") Monitor.refreshServices() }
    // (read again after each refresh: the list's length is read, so it's a dependency)
    readonly property var selectedRow: processes.selected && Monitor.groups.length >= 0 ? Monitor.row(processes.selected) : ({})
    readonly property int failedServices: Monitor.services.filter(s => s.kind === "bad").length

    property string message: ""
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }

    // Ending a task: ask nicely, then offer to force it if it doesn't go
    property string ending: ""
    function endSelected() {
        const r = selectedRow
        if (!r.key) return
        const why = Monitor.endTask(r.key, false)
        if (why) { toast(why); return }
        toast(qsTr("Asked %1 to close.").arg(r.name))
        ending = r.key
        endCheck.restart()
    }
    Timer {
        id: endCheck
        interval: 4000
        onTriggered: {
            const r = Monitor.row(win.ending)
            if (!r.key) return
            confirmDialog.ask(qsTr("%1 isn't closing").arg(r.name),
                              qsTr("End it now? Anything unsaved in it is lost."), qsTr("End Now"),
                              () => { const why = Monitor.endTask(r.key, true); if (why) win.toast(why) })
        }
    }

    Shortcut { sequence: "Ctrl+F"; onActivated: win.run("find") }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+1"; onActivated: win.run("processes") }
    Shortcut { sequence: "Ctrl+2"; onActivated: win.run("performance") }
    Shortcut { sequence: "Ctrl+3"; onActivated: win.run("services") }

    // ---- commands: one list (src/ui/CommandList.qml) for the menu button, F10,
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
            const r = win.selectedRow
            const onList = win.tab === "processes"
            const list = [
                commands.std("find"),
                // The sidebar's order, each with its own key (Ctrl+2 is Performance)
                { id: "processes", menu: "go", label: qsTr("Processes"), shortcut: "Ctrl+1", checked: win.tab === "processes", words: qsTr("apps tasks programs running") },
                { id: "services", menu: "go", label: qsTr("Services"), shortcut: "Ctrl+3", checked: win.tab === "services", words: qsTr("daemons systemd units") },
                { id: "performance", menu: "go", label: qsTr("Performance"), shortcut: "Ctrl+2", checked: win.tab === "performance", words: qsTr("graphs usage") },
                { separator: true, menu: "go" } ]
            for (const res of Monitor.resources)
                list.push({ id: "resource:" + res.id, menu: "go", label: res.label, checked: win.tab === "performance" && win.resource === res.id,
                            words: qsTr("performance graph usage") })
            // Sorting, as the column headers do (the largest first; Energy doesn't sort)
            const sorts = [["name", qsTr("Sort by Name")], ["cpu", qsTr("Sort by CPU")], ["mem", qsTr("Sort by Memory")], ["disk", qsTr("Sort by Disk")]]
            for (const x of sorts)
                list.push({ id: "sort:" + x[0], menu: "view", label: x[1], checked: Monitor.sortBy === x[0], words: qsTr("order column") })
            list.push({ separator: true, menu: "view" },
                      { id: "refresh", menu: "view", label: qsTr("Refresh"), enabled: win.tab === "services",
                        reason: qsTr("Processes and Performance update by themselves"), words: qsTr("reload services") },
                      { id: "endTask", menu: "process", label: qsTr("End Task"), shortcut: "Del", enabled: onList && !!r.canEnd,
                        reason: !onList || !r.key ? qsTr("Select a process in Processes first") : qsTr("Part of Zirah or the system"),
                        words: qsTr("kill quit stop close process") })
            return list
        }
        onTriggered: (id) => win.run(id)
    }
    // A button's tip: its command's name and keys (HoverTip asks the window)
    function tipOf(id) { return commands.tipOf(id) }
    // Every command, from the menus, the buttons, the sidebar and the keys
    function run(id) {
        if (id.startsWith("resource:")) { resource = id.slice(9); tab = "performance"; return }
        if (id.startsWith("sort:")) { Monitor.sortBy = id.slice(5); return }
        switch (id) {
        case "find": tab = "processes"; search.input.forceActiveFocus(); break
        case "processes": case "services": case "performance": showTab(id); break
        case "refresh": Monitor.refreshServices(); break
        case "endTask": endSelected(); break
        }
    }

    // A row in the sidebar: a view (Processes, Services) with its count
    component NavRow: Rectangle {
        id: navRow
        property bool on: false
        property string label: ""
        property string icon: ""
        property string count: ""
        property bool alert: false
        property string command: ""      // its command: the tip names its key
        signal activated()
        readonly property var t: Theme.t
        readonly property var c: Theme.c
        width: parent ? parent.width : 0
        height: 34
        radius: t.appRadius > 0 ? 7 : 0
        readonly property color flat: on ? t.selBg : (navMouse.containsMouse || activeFocus ? t.sideHover : "transparent")
        gradient: Gradient {
            GradientStop { position: 0; color: navRow.on && navRow.t.selGrad.length === 2 ? navRow.t.selGrad[0] : navRow.flat }
            GradientStop { position: 1; color: navRow.on && navRow.t.selGrad.length === 2 ? navRow.t.selGrad[1] : navRow.flat }
        }
        activeFocusOnTab: true
        Accessible.role: Accessible.PageTab
        Accessible.name: label + (count !== "" ? ", " + count : "")
        Accessible.selected: on
        Keys.onReturnPressed: activated()
        Keys.onSpacePressed: activated()
        PathIcon {
            x: 11; anchors.verticalCenter: parent.verticalCenter
            size: 16
            path: navRow.icon
            color: navRow.on ? navRow.t.selIcon : navRow.t.sideText
        }
        Text {
            x: 39; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - badge.width - 14
            elide: Text.ElideRight
            text: navRow.label
            color: navRow.on ? navRow.t.selText : navRow.t.sideText
            font.family: navRow.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
        }
        Rectangle {
            id: badge
            visible: navRow.count !== ""
            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
            width: visible ? Math.max(20, badgeText.implicitWidth + 12) : 0; height: 18
            radius: navRow.c.square ? 0 : 9
            readonly property color ink: navRow.on ? navRow.t.selText : navRow.t.sideText
            color: navRow.alert ? (navRow.c.mono ? navRow.c.text : navRow.t.danger)
                                : Qt.rgba(Qt.color(ink).r, Qt.color(ink).g, Qt.color(ink).b, navRow.c.mono ? 0 : 0.12)
            border.width: navRow.c.mono && !navRow.alert ? 1 : 0
            border.color: ink
            Text {
                id: badgeText
                anchors.centerIn: parent
                text: navRow.count
                color: navRow.alert ? (navRow.c.mono ? navRow.c.bg : "#FFFFFF") : badge.ink
                font.family: navRow.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
            }
        }
        MouseArea { id: navMouse; anchors.fill: parent; hoverEnabled: true; onClicked: navRow.activated() }
        HoverTip { target: navRow; hovered: navMouse.containsMouse && navRow.command !== ""; command: navRow.command }
    }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        // The window as USB Maker draws it: the theme's backdrop with the
        // sidebar and the view floating on it as panels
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

        // ---- sidebar: the app, its views, and each resource at a glance ----
        Panel {
            id: sidePanel
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 236
            height: frame.height - y - frame.gap

            Flickable {
                id: sideFlick
                anchors.fill: parent
                clip: true
                contentHeight: sideColumn.height + 20
                boundsBehavior: Flickable.StopAtBounds
                interactive: false
                WheelHandler {
                    // Qt on Wayland reports every wheel as a touchpad's
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    onWheel: (e) => {
                        const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                        sideFlick.contentY = Math.max(0, Math.min(sideFlick.contentHeight - sideFlick.height, sideFlick.contentY - dy))
                    }
                }
                Column {
                    id: sideColumn
                    x: 10; y: 14
                    width: sideFlick.width - 20
                    spacing: 2

                    // Who this is, as USB Maker's sidebar starts
                    Item {
                        width: parent.width; height: 58
                        AppIcon {
                            id: appMark
                            x: 4; anchors.verticalCenter: parent.verticalCenter
                            appId: "org.zirah.TaskManager"
                            size: 42
                        }
                        Column {
                            anchors.left: appMark.right; anchors.leftMargin: 12
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 1
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                text: qsTr("Task Manager")
                                color: win.t.sideText
                                font.family: win.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                                Accessible.role: Accessible.Heading
                            }
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                text: qsTr("What’s running now")
                                color: win.t.sideMuted
                                font.family: win.t.font; font.pixelSize: Theme.fs(12)
                            }
                        }
                    }
                    Item { width: 1; height: 8 }

                    NavRow {
                        label: qsTr("Processes")
                        icon: "M4 6h16 M4 12h16 M4 18h16 M8 4v4 M8 10v4 M8 16v4"
                        count: String(Monitor.processCount)
                        on: win.tab === "processes"
                        command: "processes"
                        onActivated: win.run("processes")
                    }
                    NavRow {
                        label: qsTr("Services")
                        icon: "M12 9a3 3 0 1 0 0 6a3 3 0 1 0 0-6z M12 2v3 M12 19v3 M4.9 4.9l2.1 2.1 M17 17l2.1 2.1 M2 12h3 M19 12h3 M4.9 19.1L7 17 M17 7l2.1-2.1"
                        count: win.failedServices > 0 ? String(win.failedServices) : ""
                        alert: win.failedServices > 0
                        on: win.tab === "services"
                        command: "services"
                        onActivated: win.run("services")
                    }

                    Text {
                        leftPadding: 8; topPadding: 16; bottomPadding: 6
                        text: qsTr("Performance")
                        color: win.t.sideMuted
                        font.family: win.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }
                    Repeater {
                        model: Monitor.resources
                        delegate: Rectangle {
                            id: entry
                            required property var modelData
                            readonly property bool on: win.tab === "performance" && modelData.id === win.resource
                            readonly property color flat: on ? win.t.selBg : (resMouse.containsMouse || activeFocus ? win.t.sideHover : "transparent")
                            width: sideColumn.width; height: Math.max(54, figures.height + 12)
                            radius: win.t.appRadius > 0 ? 8 : 0
                            gradient: Gradient {
                                GradientStop { position: 0; color: entry.on && win.t.selGrad.length === 2 ? win.t.selGrad[0] : entry.flat }
                                GradientStop { position: 1; color: entry.on && win.t.selGrad.length === 2 ? win.t.selGrad[1] : entry.flat }
                            }
                            activeFocusOnTab: true
                            Accessible.role: Accessible.PageTab
                            Accessible.name: modelData.label + ", " + modelData.short
                            Accessible.selected: on
                            function activate() { win.run("resource:" + modelData.id) }
                            Keys.onReturnPressed: activate()
                            Keys.onSpacePressed: activate()
                            Rectangle {
                                id: spark
                                x: 6; anchors.verticalCenter: parent.verticalCenter
                                width: 70; height: 38
                                radius: win.c.square ? 0 : 6
                                color: win.c.mono ? win.c.bg : win.c.card
                                border.width: 1; border.color: win.c.mono ? win.c.text : win.c.cardBorder
                                Graph {
                                    anchors.fill: parent; anchors.margins: 3
                                    grid: false; lineWidth: 1.5; capacity: 30
                                    values: entry.modelData.history.slice(-30)
                                    max: entry.modelData.max
                                    color: win.c.mono ? win.c.text : (win.t.dark ? Qt.lighter(entry.modelData.color, 1.5) : entry.modelData.color)
                                }
                            }
                            Column {
                                id: figures
                                anchors.left: spark.right; anchors.leftMargin: 10
                                anchors.right: parent.right; anchors.rightMargin: 6
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 1
                                Text { width: parent.width; elide: Text.ElideRight; text: entry.modelData.label; color: entry.on ? win.t.selText : win.t.sideText; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                // (on two lines when it must: at Larger text "4.2 GB of 8 G…"
                                // lost its number, 25 Dec 2026)
                                Text { width: parent.width; wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight; text: entry.modelData.short; color: entry.on ? win.t.selText : win.t.sideMuted; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
                            }
                            MouseArea { id: resMouse; anchors.fill: parent; hoverEnabled: true; onClicked: entry.activate() }
                        }
                    }
                }
            }
            ScrollBar { flickable: sideFlick; anchors.right: parent.right; anchors.rightMargin: 2; y: 2; height: parent.height - 4 }
        }

        // ---- the chosen view ----
        Panel {
            id: contentPanel
            anchors.left: sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height

            // The view's name, and on Processes: search and End task; on Services: Refresh
            Item {
                id: toolbar
                visible: win.tab !== "performance"
                width: parent.width; height: visible ? 56 : 0
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: win.c.divider }
                Column {
                    x: 20; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - x - toolRow.width - 36
                    spacing: 1
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: win.tab === "services" ? qsTr("Services") : qsTr("Processes")
                        color: win.c.text
                        font.family: win.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                        Accessible.role: Accessible.Heading
                    }
                    Text {
                        width: parent.width
                        elide: Text.ElideRight
                        text: win.tab === "services"
                              ? (win.failedServices > 0 ? qsTr("%1 failed").arg(win.failedServices) + " · " : "")
                                + (Monitor.services.length === 1 ? qsTr("1 service") : qsTr("%1 services").arg(Monitor.services.length))
                              : qsTr("Apps, background tasks and Zirah itself")
                        color: win.failedServices > 0 && win.tab === "services" ? win.c.bad : win.c.muted
                        font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Row {
                    id: toolRow
                    anchors.right: parent.right; anchors.rightMargin: 16
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    Field {
                        id: search
                        visible: win.tab === "processes"
                        // (narrower in a narrow window, so the view's name keeps 140
                        // points: it was "Pro…" at the narrowest, 25 Dec 2026)
                        width: Math.round(Math.max(110, Math.min(220, toolbar.width - 20 - 36 - 140 - endTask.width - toolRow.spacing)))
                        placeholder: qsTr("Search")
                        name: qsTr("Search processes")
                        input.leftPadding: 26
                        onEdited: Monitor.filter = text
                        PathIcon {
                            x: 10; anchors.verticalCenter: parent.verticalCenter
                            size: 14; lineWidth: 2
                            path: "M11 4a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M20 20l-4-4"
                            color: win.c.muted
                        }
                    }
                    PushButton {
                        id: endTask
                        property string command: "endTask"
                        visible: win.tab === "processes"
                        text: qsTr("End task")
                        danger: !!win.selectedRow.canEnd
                        enabled: !!win.selectedRow.canEnd
                        onClicked: win.run(command)
                        HoverHandler { id: endTaskHover }
                        HoverTip { target: endTask; hovered: endTaskHover.hovered; command: "endTask"; text: qsTr("End task") }
                    }
                    PushButton {
                        property string command: "refresh"
                        visible: win.tab === "services"
                        text: qsTr("Refresh")
                        onClicked: win.run(command)
                    }
                }
            }

            ProcessesView {
                id: processes
                visible: win.tab === "processes"
                anchors.top: toolbar.bottom; anchors.bottom: statusBar.top
                width: parent.width
                onEndRequested: win.run("endTask")
                onAsked: (id) => win.run(id)
            }
            PerformanceView {
                visible: win.tab === "performance"
                anchors.fill: parent
                current: win.resource
            }
            ServicesView {
                visible: win.tab === "services"
                anchors.top: toolbar.bottom; anchors.bottom: parent.bottom
                width: parent.width
            }

            // What's selected, or how many things run
            Item {
                id: statusBar
                visible: win.tab === "processes"
                anchors.bottom: parent.bottom
                width: parent.width; height: visible ? Theme.footerHeight : 0   // (every app's footer)
                Rectangle { width: parent.width; height: 1; color: win.c.divider }
                Text {
                    x: 20; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 40
                    elide: Text.ElideRight
                    text: win.selectedRow.key
                          ? [win.selectedRow.name, win.selectedRow.command,
                             win.selectedRow.count === 1 ? qsTr("1 process") : qsTr("%1 processes").arg(win.selectedRow.count),
                             win.selectedRow.canEnd ? "" : qsTr("part of Zirah or the system")].filter(x => x).join(" · ")
                          : qsTr("%1 processes running").arg(Monitor.processCount)
                    color: win.c.muted
                    font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 50
            anchors.horizontalCenter: contentPanel.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 48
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
