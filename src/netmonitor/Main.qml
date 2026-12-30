import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.NetworkMonitor

// Network Monitor, as on the design's board: the apps using the network on
// the left; a map of where they went; below it the blocklists and where the
// countries come from, or the chosen app's sites, or (in Quiet mode) what
// waits in Decide later. The window as USB Maker draws it: the theme's
// backdrop with the sidebar and the map floating on it as panels. Wayfire
// adds the theme's outline, shadow and resize margin around the window.
Window {
    id: win
    width: 1260; height: 720
    minimumWidth: 900; minimumHeight: 560
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Network Monitor")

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
    // Asked every 2 seconds while the window is shown. Only a hidden window
    // can be told: on Wayland Qt never reports Window.Minimized (xdg-shell
    // has no such state), so a minimised window goes on asking
    Binding { target: Network; property: "watching"; value: win.visible }

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property bool ready: Network.status === "ok"
    // What shows below the map
    readonly property string below: Network.selected !== "" ? "sites"
                                  : (Network.quiet || Network.laterCount > 0 ? "later" : "overview")

    property var openSite: null        // the site whose "What is this?" is open
    property bool startSiteShown: false

    property string message: ""
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }

    function closeSite() {
        if (!openSite) return
        openSite = null
        if (sites.visible) sites.list.forceActiveFocus()
    }
    function back() {
        if (openSite) closeSite()
        else if (Network.selected !== "") Network.selected = ""
    }

    Connections {
        target: Network
        function onNotice(text) { win.toast(text) }
        function onSelectedChanged() { win.openSite = null }
        function onShowRequested() {
            if (win.visibility === Window.Minimized) win.showNormal()
            win.raise()
            win.requestActivate()
        }
        function onUpdated() {
            // --site: open "What is this?" once the app's sites are in
            if (win.startSiteShown || Network.startSite === "" || Network.sites.count === 0) return
            win.startSiteShown = true
            for (let i = 0; i < Network.sites.count; ++i) {
                const s = Network.sites.get(i)
                if (s.host === Network.startSite || s.label === Network.startSite) { win.openSite = s; break }
            }
        }
    }

    // ---- commands: one list (CommandList.qml) for the menu button, F10, the top bar and the check ----
    // The site the Site menu works on: the one open in "What is this?", else the
    // one chosen in the list (the first when none is)
    function siteTarget() {
        if (openSite) return openSite
        if (below !== "sites" || Network.sites.count === 0) return null
        const i = sites.list.currentIndex
        return Network.sites.get(i >= 0 && i < Network.sites.count ? i : 0)
    }
    // A button's tip: its command's name and keys (HoverTip asks the window)
    function tipOf(id) { return commands.tipOf(id) }
    // The row of Decide later the Site menu answers: the first one waiting
    function laterTarget() { return below === "later" && Network.later.count > 0 ? Network.later.get(0) : null }
    CommandList {
        id: commands
        window: win
        appName: qsTr("Network Monitor")
        helpAbout: "app:org.zirah.NetworkMonitor"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("view"), commands.stdMenu("go"),
                { id: "site", title: qsTr("Site"), icon: "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18z M3 12h18 M12 3c2.5 2.6 3.8 5.6 3.8 9s-1.3 6.4-3.8 9 M12 3c-2.5 2.6-3.8 5.6-3.8 9s1.3 6.4 3.8 9" },
                commands.stdMenu("tools")]
        entries: () => {
            const off = qsTr("The network service isn’t answering")
            const app = Network.selectedApp.name || ""
            const s = win.siteTarget()
            const pickSite = Network.selected === "" ? qsTr("Choose an app first, then one of its sites")
                                                     : qsTr("%1 didn’t talk to any site in this time").arg(app)
            const later = win.laterTarget()
            const list = [
                { id: "rangeNow", menu: "view", label: qsTr("Now"), shortcut: "Ctrl+1", checked: Network.range === "now",
                  enabled: win.ready, reason: off, words: qsTr("time live") },
                { id: "rangeToday", menu: "view", label: qsTr("Today"), shortcut: "Ctrl+2", checked: Network.range === "today",
                  enabled: win.ready, reason: off, words: qsTr("time day") },
                { id: "rangeMonth", menu: "view", label: qsTr("This Month"), shortcut: "Ctrl+3", checked: Network.range === "month",
                  enabled: win.ready, reason: off, words: qsTr("time month") },
                { separator: true, menu: "view" },
                { id: "refresh", menu: "view", label: qsTr("Refresh"), shortcut: "F5", words: qsTr("reload update again") },
                { separator: true, menu: "view" },
                { id: "quiet", menu: "view", label: qsTr("Quiet Mode"), checked: Network.quiet, enabled: win.ready, reason: off,
                  words: qsTr("silent questions ask block later"),
                  submenu: [{ id: "quiet:30", label: qsTr("For 30 Minutes") },
                            { id: "quiet:60", label: qsTr("For 1 Hour") },
                            { id: "quiet:on", label: qsTr("Until I Turn It Off") },
                            { separator: true },
                            { id: "quiet:off", label: qsTr("Turn Off"), enabled: Network.quiet, reason: qsTr("Quiet mode is off") }] },
                { id: "back", menu: "go", label: qsTr("Back"), shortcut: "Esc", enabled: !!win.openSite || Network.selected !== "",
                  reason: qsTr("Nothing to go back from"), words: qsTr("close overview") },
                { id: "whatIsThis", menu: "site", label: s ? qsTr("What Is %1?").arg(s.label) : qsTr("What Is This Site?"),
                  shortcut: "Return", enabled: !!s, reason: pickSite, words: qsTr("service company explain") },
                { separator: true, menu: "site" },
                { id: "blockForApp", menu: "site", label: app !== "" ? qsTr("Block for %1").arg(app) : qsTr("Block for This App"),
                  enabled: !!s && whatIsThis.canBlockSite(s), reason: s ? qsTr("Already blocked") : pickSite, words: qsTr("deny stop") },
                { id: "blockEveryApp", menu: "site", label: qsTr("Block for Every App"),
                  enabled: !!s && whatIsThis.canBlockSite(s), reason: s ? qsTr("Already blocked") : pickSite, words: qsTr("deny stop all") },
                { id: "allowSite", menu: "site",
                  label: s && s.everyApp ? qsTr("Allow Again for Every App") : (app !== "" ? qsTr("Allow for %1").arg(app) : qsTr("Allow for This App")),
                  enabled: !!s && whatIsThis.canAllowSite(s),
                  reason: s ? (s.action === "deny" ? qsTr("A blocklist blocks it") : qsTr("Already allowed")) : pickSite, words: qsTr("permit unblock") },
                { separator: true, menu: "site" },
                { id: "laterBlock", menu: "site", label: later ? qsTr("Block %2 for %1").arg(later.name).arg(later.label) : qsTr("Block What Waits"),
                  enabled: !!later, reason: qsTr("Nothing waits in Decide later"), words: qsTr("decide later quiet deny") },
                { id: "laterAllow", menu: "site", label: later ? qsTr("Allow %2 for %1").arg(later.name).arg(later.label) : qsTr("Allow What Waits"),
                  enabled: !!later, reason: qsTr("Nothing waits in Decide later"), words: qsTr("decide later quiet permit") },
                { id: "blocklists", menu: "tools", label: qsTr("Blocklists"), enabled: Network.blocklists.length > 0,
                  reason: qsTr("The security service didn’t say which blocklists it has"), words: qsTr("ads trackers malware"),
                  submenu: Network.blocklists.map((b, i) => ({ id: "blocklist:" + i, label: b.name, checked: b.on && b.installed,
                                                               enabled: b.installed, reason: qsTr("Not installed yet") })) },
                { separator: true, menu: "tools" },
                { id: "clearHistory", menu: "tools", label: qsTr("Clear History…"), enabled: win.ready, reason: off,
                  words: qsTr("forget delete erase") }]
            return list
        }
        onTriggered: (id) => win.run(id)
    }
    function run(id) {
        if (id.startsWith("quiet:")) {
            const v = id.slice(6)
            Network.setQuiet(v === "off" ? 0 : v === "on" ? 4294967295 : Number(v))
            return
        }
        if (id.startsWith("blocklist:")) {
            const b = Network.blocklists[Number(id.slice(10))]
            if (b) Network.setBlocklist(b.id, !(b.on && b.installed))
            return
        }
        const s = siteTarget()
        const later = laterTarget()
        switch (id) {
        case "rangeNow": Network.range = "now"; break
        case "rangeToday": Network.range = "today"; break
        case "rangeMonth": Network.range = "month"; break
        case "refresh": Network.refresh(); break
        case "back": back(); break
        case "whatIsThis":
            if (s) { openSite = s; Qt.callLater(whatIsThis.focusFirst) }
            break
        case "blockForApp": if (s) { whatIsThis.ruleFor(s, Network.selectedApp.key, Network.selectedApp.name || "", "deny"); closeSite() } break
        case "blockEveryApp": if (s) { whatIsThis.ruleFor(s, "*", "", "deny"); closeSite() } break
        case "allowSite":
            if (s) { whatIsThis.ruleFor(s, s.everyApp ? "*" : Network.selectedApp.key, Network.selectedApp.name || "", "allow"); closeSite() }
            break
        case "laterBlock": if (later) Network.decideLater(later.id, "deny"); break
        case "laterAllow": if (later) Network.decideLater(later.id, "allow"); break
        case "clearHistory": askClear(); break
        }
    }
    function askClear() {
        confirmDialog.ask(qsTr("Clear the history?"),
                          qsTr("Network Monitor forgets which apps went where and how much they used. Your answers and the blocklists stay."),
                          qsTr("Clear"), () => Network.clearHistory())
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+1"; onActivated: win.run("rangeNow") }
    Shortcut { sequence: "Ctrl+2"; onActivated: win.run("rangeToday") }
    Shortcut { sequence: "Ctrl+3"; onActivated: win.run("rangeMonth") }
    Shortcut { sequences: ["F5", "Ctrl+R"]; onActivated: win.run("refresh") }

    Item {
        id: frame
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: win.back()
        readonly property real gap: win.t.panelGap

        // The window as USB Maker draws it: the theme's backdrop with the
        // sidebar and the map floating on it as panels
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
        }

        // ---- sidebar: the app, and the apps using the network ----
        Panel {
            id: sidePanel
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 290
            height: frame.height - y - frame.gap
            AppList {
                id: sidebar
                anchors.fill: parent
            }
        }

        Panel {
            id: contentPanel
            anchors.left: sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height

        // Now / Today / This month, the totals, and Quiet mode
        Item {
            id: toolbar
            width: parent.width; height: 52
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
            RangePicker {
                id: rangePicker
                x: 16; anchors.verticalCenter: parent.verticalCenter
                current: Network.range
                enabled: win.ready
                onPicked: (v) => Network.range = v
            }
            Text {
                anchors.left: rangePicker.right; anchors.leftMargin: 14
                anchors.right: quietRow.left; anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                elide: Text.ElideRight
                visible: win.ready
                text: Network.totalsLine
                color: win.c.muted
                font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Row {
                id: quietRow
                anchors.right: parent.right; anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 14
                Text {
                    visible: Network.quiet && win.ready
                    anchors.verticalCenter: parent.verticalCenter
                    // (cut short before the range picker at the left)
                    width: Math.max(0, Math.min(implicitWidth, toolbar.width - rangePicker.width - 16 - 14 - 140 - 16 - 14))
                    elide: Text.ElideRight
                    text: Network.quietLine
                    color: Look.warn
                    font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                }
                Row {
                    spacing: 8
                    anchors.verticalCenter: parent.verticalCenter
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Quiet mode")
                        color: win.c.text
                        opacity: win.ready ? 1 : 0.45
                        font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
                        MouseArea { anchors.fill: parent; enabled: win.ready; onClicked: quietSwitch.toggled(!quietSwitch.checked) }
                    }
                    NetSwitch {
                        id: quietSwitch
                        anchors.verticalCenter: parent.verticalCenter
                        name: qsTr("Quiet mode")
                        checked: Network.quiet
                        enabled: win.ready
                        Accessible.description: qsTr("No questions for a while: new connections are blocked without asking and wait in Decide later.")
                        onToggled: (on) => {
                            if (!on) { Network.setQuiet(0); return }
                            const p = quietSwitch.mapToItem(frame, quietSwitch.width, quietSwitch.height + 6)
                            quietMenu.openAt(p.x - quietMenu.menuWidth, p.y, [
                                { id: "30", label: qsTr("For 30 minutes") },
                                { id: "60", label: qsTr("For 1 hour") },
                                { id: "on", label: qsTr("Until I turn it off") }], quietSwitch.activeFocus)
                        }
                    }
                }
            }
        }

        Item {
            id: content
            anchors.top: toolbar.bottom; anchors.bottom: parent.bottom
            width: parent.width

            Item {
                id: main
                visible: win.ready
                width: parent.width; height: parent.height
                readonly property real inner: width - 36
                readonly property real room: height - 28 - 12
                readonly property real belowNeeds: win.below === "overview" ? overview.implicitHeight : 150
                readonly property real mapHeight: Math.round(Math.max(180, Math.min(room * 0.63, inner * 372 / 760, room - belowNeeds)))

                MapPanel {
                    id: mapPanel
                    x: 18; y: 14
                    width: main.inner; height: main.mapHeight
                }

                Item {
                    id: belowArea
                    x: 18
                    y: mapPanel.y + mapPanel.height + 12
                    width: main.inner
                    height: main.height - y - 14

                    OverviewCards {
                        id: overview
                        visible: win.below === "overview"
                        width: parent.width
                        height: Math.min(implicitHeight, parent.height)
                        onClearAsked: win.askClear()
                    }
                    SitesCard {
                        id: sites
                        visible: win.below === "sites"
                        width: parent.width
                        height: Math.min(wanted, parent.height)
                        openKey: win.openSite ? win.openSite.key : ""
                        onSiteChosen: (site, fromKeyboard) => {
                            win.openSite = site
                            if (fromKeyboard) Qt.callLater(whatIsThis.focusFirst)
                        }
                        onCloseAsked: win.closeSite()
                    }
                    LaterCard {
                        visible: win.below === "later"
                        width: parent.width
                        height: Math.min(wanted, parent.height)
                    }
                }

                // A press anywhere else closes "What is this?" (and still does what it does)
                MouseArea {
                    anchors.fill: parent
                    visible: win.openSite !== null
                    z: 40
                    onPressed: (m) => {
                        const p = mapToItem(whatIsThis, m.x, m.y)
                        if (!whatIsThis.contains(p)) win.openSite = null
                        m.accepted = false
                    }
                }
                WhatIsThis {
                    id: whatIsThis
                    visible: win.openSite !== null && win.below === "sites"
                    z: 50
                    site: win.openSite || ({})
                    app: Network.selectedApp
                    x: belowArea.x + sites.width - 18 - width
                    y: Math.max(8, belowArea.y + 10 - height)
                    onCloseAsked: win.closeSite()
                }
            }

            // No service, or it can't be read: say so plainly
            Column {
                visible: Network.status === "missing" || Network.status === "error"
                anchors.centerIn: parent
                width: Math.min(460, parent.width - 80)
                spacing: 14
                PathIcon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 40; lineWidth: 1.6
                    path: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M9 9l6 6 M15 9l-6 6"
                    color: win.c.muted
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: Network.problem
                    color: win.c.text
                    font.family: win.t.font; font.pixelSize: Theme.fs(14)
                    Accessible.role: Accessible.StaticText
                    Accessible.name: text
                }
            }
        }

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

        ContextMenu {
            id: quietMenu
            menuWidth: 200
            onChosen: (id) => Network.setQuiet(id === "on" ? 4294967295 : Number(id))
            onClosed: quietSwitch.forceActiveFocus()
        }
        ConfirmDialog { id: confirmDialog }
    }
}
