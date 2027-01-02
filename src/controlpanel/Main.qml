import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel
import "Items.js" as Items

// Control Panel: a home grid of everything, grouped and searchable; a page
// opens with the groups in a sidebar. The title bar has Back on a page, and
// a switch between the grid and the list (the sidebar), which is remembered
// for next time. In a window under 1100 wide the sidebar isn't beside the
// page: the Sidebar button by the menus floats it over the page, and a pick,
// Esc or a click outside puts it away. Task Manager, Console and Disk Usage
// open in their own windows. Wayfire adds the theme's outline, shadow and
// resize margin around the window.
Window {
    id: win
    width: 1100; height: 740
    // (the pages' cards, pictures and rows were drawn for 674 wide: what a page
    // gets beside the sidebar at 1100, and alone, without it, at 760)
    minimumWidth: 760; minimumHeight: 480
    // (asked only for "Connect AirPods": that window alone)
    visible: ControlPanel.startPage !== "bluetooth/connect"
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: current ? qsTr("Control Panel › %1").arg(current.label) : qsTr("Control Panel")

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

    // ---- where we are ----------------------------------------------------------
    property string page: ""                     // "" is the home grid
    // What F1 is about here (src/common/helpmark.h)
    readonly property string helpFor: page !== "" ? "page:" + page : "app:org.zirah.ControlPanel"
    property string query: ""
    readonly property var current: page ? Items.byId(page) : null
    // Under 1100 wide: no sidebar beside the page; it floats over it while navOpen
    readonly property bool narrow: width < 1100
    property bool navOpen: false
    onNarrowChanged: navOpen = false
    onPageChanged: if (page === "") navOpen = false
    function showNav() {
        if (!narrow || page === "") return
        navOpen = true
        Qt.callLater(nav.focusCurrent)      // (the arrows go through it from there)
    }
    // keys: it was put away from the keyboard, which goes back to the button
    function hideNav(keys) {
        if (!navOpen) return
        navOpen = false
        if (keys) navButton.forceActiveFocus(Qt.TabFocusReason)
    }

    property string subPage: ""                  // a tab inside the page ("env/path")
    // Where we are as open() takes it: "" (the grid), "fonts", "env/path"
    readonly property string place: page === "" ? "" : subPage !== "" ? page + "/" + subPage : page
    // The places before this one, newest last, for Back (Alt+Left, the
    // mouse's back button, Esc). Back from the first page goes to the grid.
    property var trail: []
    // Scroll the page so a part of it (a card) is at the top, for links like "appearance/topbar"
    function scrollToItem(item) {
        const p = item.mapToItem(pageColumn, 0, 0)
        scroller.contentY = Math.max(0, Math.min(scroller.contentHeight - scroller.height, pageColumn.y + p.y - 12))
    }
    // Go to an item ("fonts", "env/path"), or the grid (""). Tools with their
    // own window (Task Manager…) just open. goingBack: don't add this place
    // to the trail.
    function open(id, goingBack, sure) {
        id = Items.current(id)                  // (an old name: "sharing" is Remote access now)
        let sub = ""
        const slash = id.indexOf("/")
        if (slash > 0) { sub = id.slice(slash + 1); id = id.slice(0, slash) }
        if (id === "path") { id = "env"; sub = "path" }
        if (id === "bluetooth" && sub === "connect") { connectEarbuds(); return }
        const it = id ? Items.byId(id) : null
        if (it && it.app) {
            const why = ControlPanel.openApp(it.app)
            if (why) toast(why)
            return
        }
        const there = !it ? "" : sub !== "" ? id + "/" + sub : id
        if (there === place) return
        if (!sure && askLeave(there, () => open(there, goingBack, true))) return
        if (!goingBack) trail = trail.slice(-49).concat([place])
        subPage = it ? sub : ""
        page = it ? id : ""
        if (page !== "") ControlPanel.lastPage = place
    }
    function goHome() { open("") }
    function back() {
        const to = trail.length === 0 ? "" : trail[trail.length - 1]
        const go = () => { if (trail.length > 0) trail = trail.slice(0, -1); open(to, true, true) }
        if (!askLeave(to, go)) go()
    }
    // A page with changes not saved yet (Environment & Aliases: its `unsaved`) asks before
    // it's left for another page or the grid; `then` goes on. False: nothing to ask.
    function askLeave(to, then) {
        const it = pageLoader.item
        if (page === "" || !it || !it.unsaved) return false
        const next = to.split("/")[0]
        if ((next === "path" ? "env" : next) === page) return false
        confirm.ask(qsTr("Leave without saving?"), qsTr("Your changes to “%1” are lost.").arg(current ? current.label : ""),
                    qsTr("Leave"), then, { danger: true, cancel: qsTr("Cancel") })
        return true
    }
    // The two views: the grid of everything, or a page beside a list of
    // everything. The one picked is where the Control Panel opens next time.
    function showGrid() { ControlPanel.view = "grid"; open("") }
    function showList() {
        ControlPanel.view = "list"
        if (page !== "") return
        const last = Items.byId(ControlPanel.lastPage.split("/")[0])
        open(last && !last.app ? ControlPanel.lastPage : Items.items.find(it => !it.app).id)
    }

    // Bluetooth › Connect AirPods (Galaxy Buds, others): a window of its own (BudsConnect.qml)
    function connectEarbuds(kind) {
        connectLoader.active = true
        connectLoader.item.show(kind || "")
    }
    // (it belongs to this window only while this one shows: Qt holds back a window whose owner is hidden)
    Loader { id: connectLoader; active: false; sourceComponent: BudsConnect { transientParent: win.visible ? win : null; keepLooking: win.visible && win.page === "bluetooth" && win.subPage === ""
                                                                             onPaired: (address) => { if (win.visible) win.open("bluetooth/" + address) } } }

    Connections {
        target: ControlPanel
        function onPageRequested(p) {
            if (p === "bluetooth/connect") { win.connectEarbuds(); return }
            win.visible = true
            if (p) win.open(p)
            win.raise()
            win.requestActivate()
        }
    }
    // While this computer is lent, its borrower's search and Go menu leave out the owner's pages (src/lend)
    readonly property bool lentHere: Lend.borrower
    onLentHereChanged: Items.setBorrower(lentHere)
    Component.onCompleted: {
        Items.setBorrower(Lend.borrower)
        if (ControlPanel.startPage) open(ControlPanel.startPage)
        else if (ControlPanel.view === "list") showList()
        trail = []
    }

    property string message: ""
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }

    // ---- every command in one list (src/ui/CommandList.qml): the menu button and F10,
    // the top bar's menus, search and the check. Pages keep their own buttons for now.
    function run(id) {
        // (an id has no "/": "go.security:viruses" is Security Center › Viruses)
        if (id.startsWith("go.")) { open(id.slice(3).replace(":", "/")); return }
        switch (id) {
        case "find": { const go = () => { open("", false, true); home.focusSearch() }; if (!askLeave("", go)) go(); break }
        case "showGrid": showGrid(); break
        case "showList": showList(); break
        case "sidebar": if (navOpen) hideNav(true); else showNav(); break
        case "back": back(); break
        case "home": goHome(); break
        }
    }
    CommandList {
        id: commands
        window: win
        appName: qsTr("Control Panel")
        appId: "org.zirah.ControlPanel"
        helpAbout: win.helpFor              // as F1: the page's own help on a page
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go"), commands.stdMenu("tools")]
        entries: () => win.commandEntries()
        onTriggered: (id) => win.run(id)
    }
    function commandEntries() {
        const list = [
            commands.std("find", { label: qsTr("Search the Control Panel"), words: qsTr("find look for settings") }),
            { id: "showGrid", menu: "view", label: qsTr("Grid"), checked: page === "", words: qsTr("tiles everything") },
            { id: "showList", menu: "view", label: qsTr("List"), checked: page !== "", words: qsTr("sidebar") },
            { id: "sidebar", menu: "view", label: qsTr("Sidebar"), checked: page !== "" && (!narrow || navOpen), enabled: page !== "" && narrow,
              reason: page === "" ? qsTr("All settings are showing") : qsTr("Shown beside the page") },
            { id: "back", menu: "go", label: qsTr("Back"), shortcut: "Alt+Left", enabled: page !== "" || trail.length > 0, reason: qsTr("Nothing to go back to") },
            { id: "home", menu: "go", label: qsTr("All Settings"), shortcut: "Alt+Home", enabled: page !== "", reason: qsTr("All settings are showing"), words: qsTr("home grid everything") },
            { separator: true, menu: "go" }
        ]
        // Go: every page, in its group, and the pages inside them after a line;
        // the tools with a window of their own are in Tools
        const entry = (it) => ({ id: "go." + it.id.replace("/", ":"), label: it.label, checked: it.id.indexOf("/") > 0 ? place === it.id : page === it.id,
                                 words: Items.keywords[it.id] || it.words || "" })
        Items.groups.forEach((g, n) => {
            const sub = Items.items.filter(it => it.group === g && !it.app).map(entry)
            const parts = Items.parts.filter(it => it.group === g && !(Lend.borrower && it.owner)).map(entry)
            if (parts.length) sub.push({ separator: true }, ...parts)
            list.push({ id: "group" + n, menu: "go", label: Items.groupName(g), submenu: sub })
        })
        for (const it of Items.items) if (it.app) list.push(Object.assign(entry(it), { menu: "tools", checked: undefined }))
        return list
    }

    Shortcut { sequence: "Ctrl+F"; onActivated: win.run("find") }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Alt+Home"; onActivated: win.run("home") }
    Shortcut { sequences: ["Alt+Left", "Back"]; enabled: win.page !== "" || win.trail.length > 0; onActivated: win.run("back") }
    // A sheet over the page (NetSheet, FirmwareSheet, DiskDialog…) is closed by Esc,
    // unless it's in the middle of something (its close() knows); without one, back
    function topSheet() {
        let top = null
        for (const s of frame.children) if (s.visible && s.z === 80 && typeof s.close === "function") top = s
        return top
    }
    Shortcut { sequence: "Esc"; enabled: win.page !== "" && !menuPopup.visible && !confirmDialog.visible && !pickerPopup.visible
               onActivated: { if (win.navOpen) { win.hideNav(true); return } const s = win.topSheet(); if (s) s.close(); else win.back() } }

    // ---- window ----------------------------------------------------------------
    Item {
        id: frame
        anchors.fill: parent

        // The window as USB Maker draws it: the theme's backdrop (frosted or
        // charcoal glass the compositor blurs, Gel's gradient, the classic
        // patterns), with the sidebar and the page floating on it as panels
        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        readonly property real gap: win.t.panelGap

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
            commands: commands
            // On a page: the floating sidebar's button in a narrow window, and Back
            leading: [
                TitlePill {
                    visible: win.narrow && win.page !== ""
                    ink: titleBar.ink
                    TitleTool {
                        id: navButton
                        ink: titleBar.ink
                        icon: "M4 5h16v14H4z M9 5v14"; lineWidth: 2
                        label: qsTr("Sidebar")
                        command: "sidebar"; commands: commands
                        checked: win.navOpen
                        onClicked: win.run("sidebar")
                    }
                },
                TitlePill {
                    visible: win.page !== ""
                    ink: titleBar.ink
                    TitleTool {
                        ink: titleBar.ink
                        icon: "M15 6l-6 6l6 6"; lineWidth: 2.2
                        label: qsTr("Back")      // the tip: the command's words and keys, "Back (Alt+Left)"
                        command: "back"; commands: commands
                        onClicked: win.run("back")
                    }
                }
            ]
            // The grid or the list, at the right
            TitlePill {
                ink: titleBar.ink
                Accessible.role: Accessible.PageTabList
                Accessible.name: qsTr("View")
                TitleTool {
                    ink: titleBar.ink
                    icon: "M4.5 4.5h6v6h-6z M13.5 4.5h6v6h-6z M4.5 13.5h6v6h-6z M13.5 13.5h6v6h-6z"
                    lineWidth: 1.9
                    label: qsTr("Grid")
                    command: "showGrid"; commands: commands
                    checkable: true; checked: win.page === ""
                    onClicked: win.run("showGrid")
                }
                TitleTool {
                    ink: titleBar.ink
                    icon: "M9 6h11 M9 12h11 M9 18h11 M4.5 6h.01 M4.5 12h.01 M4.5 18h.01"
                    lineWidth: 2.1
                    label: qsTr("List")
                    command: "showList"; commands: commands
                    checkable: true; checked: win.page !== ""
                    onClicked: win.run("showList")
                }
            }
        }
        // The mouse's back button, anywhere in the window
        TapHandler {
            acceptedButtons: Qt.BackButton
            onTapped: win.run("back")
        }

        Panel {
            id: homePanel
            visible: win.page === ""
            x: frame.gap; y: titleBar.height
            width: parent.width - 2 * frame.gap; height: parent.height - titleBar.height - frame.gap
        Home {
            id: home
            anchors.fill: parent
            query: win.query
            onQueryEdited: (q) => win.query = q
            onOpened: (id) => win.open(id)
        }
        }

        Item {
            id: pageArea
            visible: win.page !== ""
            x: frame.gap; y: titleBar.height
            width: parent.width - 2 * frame.gap; height: parent.height - titleBar.height - frame.gap

            // Floating over the page (a narrow window): a click anywhere else puts
            // the sidebar away and does nothing more, the title bar's buttons too
            MouseArea {
                visible: win.narrow && win.navOpen
                z: 69
                x: -pageArea.x; y: -pageArea.y
                width: frame.width; height: frame.height
                acceptedButtons: Qt.AllButtons
                onPressed: win.hideNav(false)
            }
            // and under it the sidebar's own solid colour, with a menu's soft shadow
            Item {
                visible: win.narrow && win.navOpen
                z: 70
                width: navPanel.width; height: navPanel.height
                Repeater {
                    model: win.t.hardShadow ? 0 : 3
                    delegate: Rectangle {
                        required property int index
                        x: -index; y: 2 + index * 2
                        width: parent.width + 2 * index; height: parent.height + index
                        radius: win.t.panelRadius + index
                        color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.10 - index * 0.03)
                    }
                }
                Rectangle { anchors.fill: parent; radius: win.t.panelRadius; color: win.t.sideSolid }
            }

            Panel {
                id: navPanel
                readonly property bool helpLast: true      // (a page's own words first: src/common/helpmark.h)
                kind: "side"
                visible: !win.narrow || win.navOpen
                z: win.narrow ? 71 : 0
                width: 236; height: parent.height
                Nav {
                    id: nav
                    floating: true
                    anchors.fill: parent
                    current: win.page
                    onOpened: (id) => {
                        const keys = nav.byKeys
                        win.open(id)
                        win.hideNav(keys)
                    }
                }
            }

            Panel {
                id: pagePanel
                x: win.narrow ? 0 : navPanel.width + frame.gap
                width: parent.width - x
                height: parent.height
            Flickable {
                id: scroller
                anchors.fill: parent
                clip: true
                contentWidth: width
                contentHeight: pageColumn.height + 52
                boundsBehavior: Flickable.StopAtBounds
                interactive: false
                WheelHandler {
                    // Qt on Wayland reports every wheel as a touchpad's
                    acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                    onWheel: (e) => {
                        const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 60
                        scroller.contentY = Math.max(0, Math.min(scroller.contentHeight - scroller.height, scroller.contentY - dy))
                    }
                }

                Column {
                    id: pageColumn
                    x: 30; y: 22
                    width: scroller.width - 60
                    spacing: 16

                    PageHeader { width: parent.width; item: pageLoader.item && pageLoader.item.headerItem ? pageLoader.item.headerItem : win.current; tools: pageLoader.item && pageLoader.item.headerTools ? pageLoader.item.headerTools : null }

                    Loader {
                        id: pageLoader
                        width: parent.width
                        active: win.page !== ""
                        source: {
                            if (!win.current) return ""
                            const files = { appearance: "AppearancePage.qml", fonts: "FontsPage.qml", env: "EnvPage.qml",
                                            hardware: "HardwarePage.qml", drivers: "DriversPage.qml", security: "SecurityPage.qml",
                                            software: "SoftwarePage.qml", displays: "DisplaysPage.qml", about: "AboutPage.qml",
                                            wallpaper: "WallpaperPage.qml", certificates: "CertificatesPage.qml", remote: "RemotePage.qml", casting: "CastingPage.qml",
                                            network: "NetworkPage.qml", bluetooth: "BluetoothPage.qml", sound: "SoundPage.qml",
                                            users: "UsersPage.qml", power: "PowerPage.qml", input: "KeyboardPage.qml",
                                            screenshot: "ScreenshotPage.qml",
                                            desktop: "DesktopPage.qml", notifications: "NotificationsPage.qml", language: "LanguagePage.qml",
                                            voice: "VoicePage.qml",
                                            accessibility: "AccessibilityPage.qml", updates: "UpdatesPage.qml", privacy: "PrivacyPage.qml",
                                            printers: "PrintersPage.qml", backup: "BackupPage.qml",
                                            webapps: "WebAppsPage.qml", browser: "BrowserPage.qml", ai: "AiPage.qml", accounts: "AccountsPage.qml",
                                            search: "SearchPage.qml", phones: "PhonesPage.qml", travel: "TravelPage.qml",
                                            widgets: "WidgetsPage.qml", games: "GamesPage.qml" }
                            // Keyboard & Mouse › Typing: clipboard history and emoji (KeyTypingPage.qml)
                            if (win.page === "input" && win.subPage === "typing") return "KeyTypingPage.qml"
                            // Bluetooth › your earbuds, by their address (BudsPage.qml)
                            if (win.page === "bluetooth" && win.subPage !== "") return "BudsPage.qml"
                            // Notifications › The professor's weekly report (src/report/panel)
                            if (win.page === "notifications" && win.subPage === "weekly") return "WeeklyPage.qml"
                            if (files[win.page]) return files[win.page]
                            return "PlannedPage.qml"
                        }
                        onLoaded: { item.host = win; scroller.contentY = 0 }
                    }
                }
            }
            ScrollBar {
                flickable: scroller
                anchors.right: parent.right; anchors.rightMargin: 2
                y: 2; height: parent.height - 4
            }
            }
        }

        // Messages: what happened, or why not
        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 50
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 18
            width: Math.min(messageText.implicitWidth + 32, frame.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, frame.width - 72)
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

        PickerPopup { id: pickerPopup }
        ContextMenu { id: menuPopup }
        ConfirmDialog { id: confirmDialog }
    }

    // For the pages
    property alias menu: menuPopup
    property alias confirm: confirmDialog
    property alias picker: pickerPopup
}
