import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Console

// Console: crash reports, problems, everything, and logs by topic. Reports
// and logs stay on this computer. The window as USB Maker draws it: the
// theme's backdrop with the sidebar and the log floating on it as panels.
Window {
    id: win
    width: 1100; height: 720
    minimumWidth: 760; minimumHeight: 460
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Console")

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

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    property string view: Crashes.list.length > 0 || Qt.application.arguments.indexOf("--crashes") > 0 ? "crashes" : "problems"

    property string message: ""
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }

    function show(v) {
        view = v
        if (v !== "crashes") Logs.topic = v
    }
    Component.onCompleted: if (view !== "crashes") Logs.topic = view

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+F"; onActivated: win.run("find") }

    // ---- commands: one list (src/ui/CommandList.qml) for the menu button, F10,
    // the top bar's card, the log toolbar's More and the check ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Console")
        helpAbout: "app:org.zirah.Console"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go")]
        entries: () => {
            const log = win.view !== "crashes"
            const noLog = qsTr("Choose a log first")
            const report = !log && crashes.ready
            const noReport = qsTr("Choose a crash report first")
            const row = crashes.row
            const list = [
                { id: "export", menu: "file", label: qsTr("Export to Documents"), enabled: log, reason: noLog, words: qsTr("save text file") },
                { separator: true, menu: "file" },
                { id: "reopen", menu: "file", label: report && row.appId ? qsTr("Reopen %1").arg(row.app || "") : qsTr("Reopen the App"),
                  enabled: report && !!row.appId, reason: report ? qsTr("Choose a crash report of an app") : noReport, words: qsTr("start again open") },
                { id: "sendReport", menu: "file", label: qsTr("Send a Report…"), enabled: Crashes.reports && report && (row.kind === "crash" || row.kind === "oom"),
                  reason: !Crashes.reports ? qsTr("Problem reports are off on this computer.") : noReport },
                // An error or a warning in the log, with the same program's lines around it (the report window first)
                { id: "reportLine", menu: "file", label: qsTr("Report This Line…"), enabled: Crashes.reports && log && logs.openPriority >= 0 && logs.openPriority <= 4,
                  reason: !Crashes.reports ? qsTr("Problem reports are off on this computer.") : !log ? noLog : qsTr("Click an error or a warning first"),
                  words: qsTr("problem report error warning send") },
                { id: "copyReport", menu: "edit", label: qsTr("Copy Report"), enabled: report, reason: noReport, words: qsTr("clipboard bug developer") },
                { id: "removeReport", menu: "edit", label: qsTr("Remove from List"), enabled: report, reason: noReport, words: qsTr("delete dismiss forget") },
                { separator: true, menu: "edit" },
                commands.std("find", { enabled: log, reason: qsTr("Crash reports can’t be searched") }),
                { id: "live", menu: "view", label: qsTr("Live"), checked: Logs.live, enabled: log, reason: noLog, words: qsTr("pause follow new messages") },
                { separator: true, menu: "view" },
                { id: "level", menu: "view", label: qsTr("Messages"), enabled: log, reason: noLog, words: qsTr("level errors warnings"),
                  submenu: [
                    { id: "level:errors", label: qsTr("Errors Only"), checked: Logs.level === "errors", enabled: log, words: qsTr("level") },
                    { id: "level:warnings", label: qsTr("Errors and Warnings"), checked: Logs.level === "warnings", enabled: log, words: qsTr("level") },
                    { id: "level:all", label: qsTr("All Messages"), checked: Logs.level === "all", enabled: log && Logs.topic !== "problems",
                      reason: log ? qsTr("Problems shows errors and warnings only") : noLog, words: qsTr("level everything") } ] } ]
            // The sidebar's lists
            const titles = { crashes: qsTr("Crash Reports"), problems: qsTr("Problems"), everything: qsTr("Everything"), security: qsTr("Security"),
                             login: qsTr("Login and Power"), hardware: qsTr("Hardware and Drivers"), updates: qsTr("Updates") }
            for (const n of win.navItems) {
                if (n.heading) { list.push({ separator: true, menu: "go" }); continue }
                list.push({ id: "go:" + n.id, menu: "go", label: titles[n.id] || n.label, icon: n.d, checked: win.view === n.id })
            }
            return list
        }
        onTriggered: (id) => win.run(id)
    }
    // Every command, from the menus, the buttons and the keys
    function run(id) {
        if (id.startsWith("go:")) { show(id.slice(3)); return }
        if (id.startsWith("level:")) { Logs.level = id.slice(6); return }
        switch (id) {
        case "export": {
            const where = Logs.exportShown()
            toast(where ? qsTr("Saved to %1.").arg(where.replace(/^\/home\/[^/]+/, "~")) : qsTr("Couldn't save the log."))
            break
        }
        case "find": if (view !== "crashes") logs.focusSearch(); break
        case "live": Logs.live = !Logs.live; break
        case "reopen": { const why = Crashes.reopen(crashes.selected); if (why) toast(why); break }
        case "copyReport":
            Clipboard.copy(Crashes.reportText())
            toast(qsTr("Copied. Paste it into a bug report for the app's developers."))
            break
        case "sendReport": if (Crashes.reports && (crashes.row.kind === "crash" || crashes.row.kind === "oom")) Crashes.sendReport(crashes.selected); break
        case "reportLine": if (Crashes.reports && logs.openPriority >= 0 && logs.openPriority <= 4) Logs.report(logs.openKey); break
        case "removeReport": Crashes.dismiss(crashes.selected); break
        }
    }

    readonly property var navItems: [
        { id: "crashes", label: qsTr("Crash reports"), d: "M12 3l9 16H3z M12 10v4 M12 17h.01", count: Crashes.list.length, alert: true },
        { id: "problems", label: qsTr("Problems"), d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 8v5 M12 16h.01", count: Logs.problemCount, alert: false },
        { id: "everything", label: qsTr("Everything"), d: "M4 6h16 M4 12h16 M4 18h10", count: 0 },
        { heading: qsTr("By topic") },
        { id: "security", label: qsTr("Security"), d: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z", count: 0 },
        { id: "login", label: qsTr("Login and power"), d: "M12 3v9 M6.3 7.3a8 8 0 1 0 11.4 0", count: 0 },
        { id: "hardware", label: qsTr("Hardware and drivers"), d: "M8 8h8v8H8z M5 5h14v14H5z", count: 0 },
        { id: "updates", label: qsTr("Updates"), d: "M20 12a8 8 0 1 1-2.3-5.6 M20 4v4h-4", count: 0 }
    ]

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        // The window as USB Maker draws it: the theme's backdrop with the
        // sidebar and the log floating on it as panels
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

        // ---- sidebar ---------------------------------------------------------------
        Panel {
            id: side
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 236
            height: frame.height - y - frame.gap
            Column {
                id: sideColumn
                x: 10; y: 14
                width: parent.width - 20
                spacing: 1

                // Who this is, as USB Maker's sidebar starts
                Item {
                    width: parent.width; height: 58
                    AppIcon {
                        id: appMark
                        x: 4; anchors.verticalCenter: parent.verticalCenter
                        appId: "org.zirah.Console"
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
                            text: qsTr("Console")
                            color: win.t.sideText
                            font.family: win.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: qsTr("Logs and crash reports")
                            color: win.t.sideMuted
                            font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                Item { width: 1; height: 8 }

                Repeater {
                    model: win.navItems
                    delegate: Item {
                        id: navItem
                        required property var modelData
                        readonly property bool on: modelData.id === win.view
                        width: parent.width
                        height: 34
                        Text {
                            visible: !!navItem.modelData.heading
                            x: 8; anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                            text: navItem.modelData.heading || ""
                            color: win.t.sideMuted
                            font.family: win.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                        }
                        Rectangle {
                            id: navFace
                            visible: !navItem.modelData.heading
                            anchors.fill: parent
                            radius: win.t.appRadius > 0 ? 7 : 0
                            readonly property color flat: navItem.on ? win.t.selBg : (navMouse.containsMouse ? win.t.sideHover : "transparent")
                            gradient: Gradient {
                                GradientStop { position: 0; color: navItem.on && win.t.selGrad.length === 2 ? win.t.selGrad[0] : navFace.flat }
                                GradientStop { position: 1; color: navItem.on && win.t.selGrad.length === 2 ? win.t.selGrad[1] : navFace.flat }
                            }
                            Accessible.role: Accessible.Button
                            Accessible.name: (navItem.modelData.label || "") + (navItem.modelData.count ? ", " + navItem.modelData.count : "")
                            PathIcon {
                                x: 11; anchors.verticalCenter: parent.verticalCenter
                                size: 16
                                path: navItem.modelData.d || ""
                                color: navItem.on ? win.t.selIcon : win.t.sideText
                            }
                            Text {
                                x: 39; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - x - ((navItem.modelData.count || 0) > 0 ? 44 : 8)
                                elide: Text.ElideRight
                                text: navItem.modelData.label || ""
                                color: navItem.on ? win.t.selText : win.t.sideText
                                font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                            }
                            // How many: red for crashes, the accent for problems
                            Rectangle {
                                visible: (navItem.modelData.count || 0) > 0
                                anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                                width: Math.max(20, countText.implicitWidth + 12); height: 18
                                radius: win.c.square ? 0 : 9
                                readonly property color fill: navItem.modelData.alert ? win.t.danger : win.c.accent
                                color: win.c.mono ? win.c.text : fill
                                border.width: win.c.mono && navItem.on ? 1 : 0
                                border.color: win.t.selText
                                Text { id: countText; anchors.centerIn: parent; text: String(navItem.modelData.count > 999 ? "999+" : navItem.modelData.count); color: win.c.mono ? win.c.bg : (navItem.modelData.alert ? "#FFFFFF" : (win.t.onAccent || "#FFFFFF")); font.family: win.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                            }
                            MouseArea { id: navMouse; anchors.fill: parent; hoverEnabled: true; onClicked: win.run("go:" + navItem.modelData.id) }
                        }
                    }
                }
            }
            // A promise, at the foot of the sidebar (when there's room under the
            // list: at Larger text in the smallest window it lay over Updates,
            // 25 Dec 2026)
            Row {
                x: 18; width: parent.width - 36
                visible: sideColumn.y + sideColumn.height + 12 <= y
                anchors.bottom: parent.bottom; anchors.bottomMargin: 16
                spacing: 8
                PathIcon {
                    id: lock
                    y: 1
                    size: 14; lineWidth: 2
                    path: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3"
                    color: win.t.sideMuted
                }
                Text {
                    width: parent.width - lock.width - 8
                    wrapMode: Text.Wrap
                    // With problem reports on (a receiver in this Zirah), "nothing is sent" would no longer be true
                    text: Crashes.reports ? qsTr("Logs stay on this computer. A problem report goes only the way you chose in Control Panel › Privacy.")
                                          : qsTr("Reports and logs stay on this computer. Nothing is sent anywhere.")
                    color: win.t.sideMuted
                    font.family: win.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }

        // ---- the chosen list -----------------------------------------------------------
        Panel {
            id: contentPanel
            anchors.left: side.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: side.y; height: side.height

            CrashesView {
                id: crashes
                visible: win.view === "crashes"
                anchors.fill: parent
                host: win
            }
            LogsView {
                id: logs
                visible: win.view !== "crashes"
                anchors.fill: parent
                title: {
                    for (const n of win.navItems) if (n.id === win.view) return n.label
                    return ""
                }
                host: win
                commandList: commands
                menu: lineMenu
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

        // A log line's right click
        ContextMenu { id: lineMenu; onChosen: (id) => win.run(id) }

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
    property alias confirm: confirmDialog
}
