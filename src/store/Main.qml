import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Store

// Zirah Store, as on the design's board: the sidebar (Discover, the
// categories, what is on this computer, Settings and the card with where apps
// come from) and the page on the right, floating as panels on the theme's
// backdrop like USB Maker.
Window {
    id: win
    width: 1240; height: 800
    // (a small screen at 150 %, 1440 × 900: 960 × 566 between the top bar and
    // the bottom; under 1000 the sidebar floats over the page)
    minimumWidth: 760; minimumHeight: 540
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Zirah Store")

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

    // Where we are: discover, section (sectionKey), search, app (appId), installed, updates, settings
    property string page: "discover"
    property string sectionKey: ""
    property string appId: ""
    property string query: ""
    property var trail: []          // pages to go back to from an app's page
    // Under 1000 wide the sidebar isn't beside the page: the Sidebar button in the
    // window's row floats it over the page (Control Panel's way); a pick, Esc or
    // a click outside puts it away (the search in it keeps it while it's written in)
    readonly property bool narrow: width < 1000
    property bool sideOpen: false
    onNarrowChanged: sideOpen = false
    readonly property string sideCurrent: page === "section" ? sectionKey : (page === "app" ? (trail.length ? trail[trail.length - 1].side : "") : page)

    function go(p, key) {
        trail = []
        page = p
        if (p === "section") sectionKey = key || ""
    }
    function showPage(p) {
        if (!p) return
        const keys = Store.sections.map(s => s.key)
        if (keys.includes(p)) go("section", p)
        else if (["discover", "installed", "updates", "settings"].includes(p)) go(p)
    }
    function openApp(id) {
        if (!id) return
        const t = trail.slice()
        if (page !== "app") t.push({ page: page, side: sideCurrent, sectionKey: sectionKey, query: query })
        trail = t
        appId = id
        page = "app"
    }
    function back() {
        if (trail.length === 0) { go("discover"); return }
        const t = trail.slice()
        const last = t.pop()
        trail = t
        page = last.page; sectionKey = last.sectionKey; query = last.query
    }

    // Messages at the bottom
    property string message: ""
    property string messageApp: ""
    function toast(text, app) { if (!text) return; message = text; messageApp = app || ""; toastTimer.restart() }
    Timer { id: toastTimer; interval: 7000; onTriggered: { win.message = ""; win.messageApp = "" } }

    Connections {
        target: Store
        function onDone(id, kind, ok, text) {
            const name = (Store.app(id) || {}).name || ""
            if (!ok) { win.toast(text || qsTr("That didn’t work."), ""); return }
            // A borrower's (src/lend): in their own space
            if (kind === "install" && Store.lent) win.toast(qsTr("%1 is installed, in %2’s space only.").arg(name).arg(Lend.name), id)
            else if (kind === "remove" && Store.lent) win.toast(qsTr("%1 was removed.").arg(name), "")
            else if (kind === "install") win.toast(qsTr("%1 is installed, for everyone on this computer.").arg(name), id)
            else if (kind === "remove") win.toast(qsTr("%1 was removed for everyone. Each person’s own data for it stays in their home folder.").arg(name), "")
            else if (kind === "goback") win.toast(qsTr("%1 went back, and stays there until you let it update.").arg(name), "")
            else if (kind === "update" || kind === "release") win.toast(id.startsWith("*") ? qsTr("Apps are up to date.") : qsTr("%1 is up to date.").arg(name), "")
            else if (kind === "community") win.toast(Store.communityOn ? qsTr("Community apps are listed now, with a Community label.") : qsTr("Community apps are hidden. Ones already installed keep their updates."), "")
        }
        function onShowRequested(id) {
            if (!win.visible) win.visible = true
            if (win.visibility === Window.Minimized) win.showNormal()
            win.raise(); win.requestActivate()
            if (id !== "") win.openApp(id)
        }
    }

    // Installing: the risky warning first, then the helper
    function install(app) {
        if (!app || !app.id) return
        // Lent to a child, or without new apps (src/lend)
        if (Store.noInstalls) { toast(qsTr("Installing isn’t part of this lending"), ""); return }
        if (app.risky) { risky.show(app); return }
        Store.install(app.id)
    }
    function askRemove(app) {
        if (Store.lent) {
            confirm.ask(qsTr("Remove %1?").arg(app.name), qsTr("It goes from %1’s space. Nothing changes for anyone else here.").arg(Lend.name),
                        qsTr("Remove"), () => Store.remove(app.id))
            return
        }
        confirm.ask(qsTr("Remove %1 for everyone?").arg(app.name),
                    qsTr("It goes for every account on this computer, which is why the administrator’s password is needed. Each person’s own data for it stays in their home folder (.var/app)."),
                    qsTr("Remove"), () => Store.remove(app.id))
    }

    // Going back to an older version of an app, after a question
    function askGoBack(a) {
        ask(qsTr("Go back to %1 %2?").arg(a.name).arg(a.backVersion),
            qsTr("Zirah gets %1 again from Flathub and keeps %2 at it until you let it update. Its data stays where it is; if the newer version saved it in a new way, the older one may not open the newest.").arg(a.backVersion).arg(a.name),
            qsTr("Go back"), () => Store.goBack(a.id), { danger: false })
    }
    // Every update that waits; on a metered network after a question
    function updateAll() {
        const w = Store.updatesPage().waiting || {}
        if (w.metered) ask(qsTr("%1 is metered").arg(w.network || qsTr("This network")), qsTr("Download %1 of updates anyway?").arg(w.bytesText),
                           qsTr("Download"), () => Store.updateApps([]), { danger: false, cancel: qsTr("Not now") })
        else Store.updateApps([])
    }
    function explainWebsites() {
        ask(qsTr("Apps from websites"),
            qsTr("Open a .deb, .rpm or AppImage file and the Installer looks it up here first. If the store has the same app, it offers this walled copy. If not, the app goes into your Debian apps box (an .rpm into a Fedora box): a Linux box from Lockers that sees only your visible folders. Packages that need the system itself, such as drivers, are refused, with the other way."),
            qsTr("Got it"), () => {}, { danger: false, cancel: qsTr("Close") })
    }

    // ---- every command in one list (src/ui/CommandList.qml): the menu button and F10,
    // the top bar's menus, search and the check ----
    function run(id) {
        const a = page === "app" ? Store.app(appId) || ({}) : ({})
        if (id.startsWith("section.")) { go("section", id.slice(8)); return }
        switch (id) {
        case "sidebar": sideOpen = narrow && !sideOpen; break
        case "find": if (narrow) sideOpen = true; Qt.callLater(sidebar.focusSearch); break
        case "refresh": Store.refresh(); break
        case "back": back(); break
        case "discover": case "installed": case "updates": case "settings": go(id); break
        case "install": if (a.id) whenDownloading(a.name, a.size, () => win.install(a)); break
        case "open": if (a.id) Store.launch(a.id); break
        case "update": if (a.id) { if (a.held) Store.release(a.id); else Store.updateApps([a.id]) } break
        case "goBack": if (a.id) askGoBack(a); break
        case "remove": if (a.id) askRemove(a); break
        case "website": if (a.homepage) Qt.openUrlExternally(a.homepage); break
        case "updateAll": updateAll(); break
        case "openLockers": Store.startProgram("zirah-lockers"); break
        case "websiteApps": explainWebsites(); break
        case "openSoftware": Store.startProgram("zirah-control-panel", ["--page", "software"]); break
        case "openOffice": Store.startProgram("zirah-office"); break
        }
    }
    CommandList {
        id: commands
        window: win
        appName: qsTr("Zirah Store")
        helpAbout: "app:org.zirah.Store"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go"),
                { id: "app", title: qsTr("App"), icon: "M5 8h14l-1 12H6z M9 8V6a3 3 0 0 1 6 0v2" }, commands.stdMenu("tools")]
        entries: () => win.commandEntries()
        onTriggered: (id) => win.run(id)
    }
    function commandEntries() {
        const a = page === "app" && Store.revision >= 0 ? Store.app(appId) || ({}) : ({})
        const busy = !!Store.jobs[appId]
        // Why an app's command can't be used now: no app, a job, or `why`
        const reason = (why) => !a.id ? qsTr("Open an app first") : busy ? qsTr("Wait for it to finish") : why
        const back = a.backVersion || ""
        const updating = Store.jobs["*updates"] !== undefined
        return [
            commands.std("find", { label: qsTr("Search Apps") }),
            { id: "refresh", menu: "view", label: qsTr("Refresh"), shortcut: "F5", enabled: Store.jobs["*refresh"] === undefined,
              reason: qsTr("Refreshing now"), words: qsTr("reload list flathub") },
            { separator: true, menu: "view" },
            { id: "sidebar", menu: "view", label: qsTr("Sidebar"), checked: !win.narrow || win.sideOpen, enabled: win.narrow,
              reason: qsTr("Shown beside the page") },
            { id: "back", menu: "go", label: qsTr("Back"), shortcut: "Alt+Left", enabled: page === "app", reason: qsTr("Open an app first") },
            { separator: true, menu: "go" },
            { id: "discover", menu: "go", label: qsTr("Discover"), checked: sideCurrent === "discover", words: qsTr("home start") },
            { id: "sections", menu: "go", label: qsTr("Categories"),
              submenu: Store.sections.map(x => ({ id: "section." + x.key, label: x.label, checked: sideCurrent === x.key })) },
            { id: "installed", menu: "go", label: qsTr("Installed"), checked: sideCurrent === "installed", words: qsTr("my apps") },
            { id: "updates", menu: "go", label: qsTr("Updates"), checked: sideCurrent === "updates" },
            { id: "settings", menu: "go", label: qsTr("Settings"), checked: sideCurrent === "settings", words: qsTr("preferences options community") },
            { id: "install", menu: "app", label: qsTr("Install"), enabled: !!a.id && !a.installed && !busy && !Store.noInstalls && !(Store.lent && a.community),
              reason: Store.noInstalls ? qsTr("Installing isn’t part of this lending") : Store.lent && a.community ? qsTr("Only checked apps while this computer is lent")
                      : reason(qsTr("It’s installed already")), words: qsTr("get download add") },
            { id: "open", menu: "app", label: qsTr("Open"), enabled: !!a.installed, reason: reason(qsTr("Not installed")), words: qsTr("launch start run") },
            { id: "update", menu: "app", label: a.held ? qsTr("Update from %1").arg(a.heldVersion) : qsTr("Update"),
              enabled: !!a.installed && !!a.updateAvailable && !busy, reason: reason(qsTr("No update for this app")), words: qsTr("upgrade newer") },
            { id: "goBack", menu: "app", label: back !== "" ? qsTr("Go Back to %1…").arg(back) : qsTr("Go Back to the Version Before…"),
              enabled: !!a.installed && back !== "" && !busy, reason: reason(qsTr("No older version to go back to")), words: qsTr("older version undo downgrade") },
            { id: "remove", menu: "app", label: qsTr("Remove…"), enabled: !!a.installed && !busy && (!Store.lent || !!a.mine),
              reason: Store.lent && a.installed ? qsTr("Only %1 can remove it").arg(Lend.ownerFirst) : reason(qsTr("Not installed")),
              words: qsTr("uninstall delete everyone") },
            { separator: true, menu: "app" },
            { id: "website", menu: "app", label: qsTr("Open the Website"), enabled: (a.homepage || "") !== "",
              reason: !a.id ? qsTr("Open an app first") : qsTr("No website listed"), words: qsTr("homepage web") },
            { separator: true, menu: "app" },
            { id: "updateAll", menu: "app", label: qsTr("Update All Apps"), enabled: (Store.counts.updates || 0) > 0 && !updating,
              reason: updating ? qsTr("Updating now") : qsTr("No updates are waiting"), words: qsTr("upgrade everything") },
            { id: "openLockers", menu: "tools", label: qsTr("Open Lockers"), words: qsTr("compilers pip npm terminal tools box") },
            { id: "websiteApps", menu: "tools", label: qsTr("Apps from Websites…"), words: qsTr("deb rpm appimage how it works") },
            { id: "openSoftware", menu: "tools", label: qsTr("Open Software"), words: qsTr("control panel drivers installed") },
            { id: "openOffice", menu: "tools", label: qsTr("Open Zirah Office"), words: qsTr("word excel documents") }
        ]
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequences: ["F5", "Ctrl+R"]; onActivated: win.run("refresh") }
    Shortcut { sequence: "Ctrl+F"; onActivated: win.run("find") }
    Shortcut { sequences: ["Alt+Left", "Backspace"]; enabled: win.page === "app"; onActivated: win.run("back") }

    Item {
        id: frame
        anchors.fill: parent
        focus: true
        readonly property real gap: win.t.panelGap
        Keys.onEscapePressed: if (win.page === "app") win.back()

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
            commands: commands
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
                id: sidebar
                anchors.fill: parent
                current: win.sideCurrent
                onPicked: (p) => {
                    win.sideOpen = false
                    if (Store.sections.some(s => s.key === p)) win.go("section", p)
                    else win.go(p)
                }
                onSearched: (text) => {
                    win.query = text
                    if (text.trim() !== "") { if (win.page !== "search") { win.trail = []; win.page = "search" } }
                    else if (win.page === "search") win.go("discover")
                }
            }
        }

        SideShade { panel: sidePanel; shown: win.narrow && win.sideOpen; onDismissed: win.sideOpen = false }

        Panel {
            id: contentPanel
            anchors.left: win.narrow ? parent.left : sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height

            // Before the list of apps is here (the first start), or when Flathub isn't set up
            Column {
                anchors.centerIn: parent
                width: Math.min(460, parent.width - 60)
                spacing: 12
                visible: Store.status !== "ok" && ["discover", "section", "search"].includes(win.page)
                FxIcon { anchors.horizontalCenter: parent.horizontalCenter; iconId: "store"; size: 64 }
                Text {
                    width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: Store.status === "loading" ? qsTr("Reading the list of apps…") : Store.statusText
                    color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(14)
                }
                ProgressLine {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 240
                    visible: Store.jobs["*refresh"] !== undefined
                    value: (Store.jobs["*refresh"] || {}).progress || 0
                }
            }

            Loader {
                id: pageLoader
                anchors.fill: parent
                readonly property bool needsList: ["discover", "section", "search"].includes(win.page)
                active: !needsList || Store.status === "ok"
                visible: active
                sourceComponent: ({
                    discover: homePage, section: listPage, search: listPage, app: appPage,
                    installed: installedPage, updates: updatesPage, settings: settingsPage
                })[win.page] || homePage
            }
            Component { id: homePage; HomePage {} }
            Component { id: listPage; ListPage { sectionKey: win.page === "section" ? win.sectionKey : ""; query: win.page === "search" ? win.query : "" } }
            Component { id: appPage; AppPage { appId: win.appId } }
            Component { id: installedPage; InstalledPage {} }
            Component { id: updatesPage; UpdatesPage {} }
            Component { id: settingsPage; SettingsPage {} }
        }

        // A message, with Open for a newly installed app
        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 60
            anchors.horizontalCenter: contentPanel.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 30
            width: Math.min(messageRow.implicitWidth + 32, contentPanel.width - 40)
            height: messageRow.implicitHeight + 18
            Row {
                id: messageRow
                anchors.centerIn: parent
                spacing: 14
                Text {
                    id: messageText
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, contentPanel.width - 160)
                    wrapMode: Text.Wrap
                    text: win.message
                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                }
                PushButton {
                    visible: win.messageApp !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Open")
                    onClicked: { Store.launch(win.messageApp); win.message = "" }
                }
            }
            MouseArea { anchors.fill: parent; z: -1; onClicked: win.message = "" }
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

        RiskyDialog { id: risky; anchors.fill: parent; z: 75 }
        ContextMenu { id: menu; z: 70 }
        ConfirmDialog { id: confirm; z: 80 }
    }

    // Pictures of the warnings (the sample only: zirah-store --demo risky:ID)
    function demo(what) {
        const [kind, id] = String(what).split(":")
        if (kind === "risky") { openApp(id); risky.show(Store.app(id)) }
        else if (kind === "remove") { openApp(id); askRemove(Store.app(id)) }
    }

    // For pages
    function ask(title, body, action, accept, options) { confirm.ask(title, body, action, accept, options) }
    function popMenu(item, entries, handler) {
        const p = item.mapToItem(frame, 0, item.height + 4)
        menuHandler = handler
        menu.openAt(Math.min(p.x, frame.width - menu.menuWidth - 10), p.y, entries)
    }
    property var menuHandler: null
    Connections { target: menu; function onChosen(id) { if (win.menuHandler) win.menuHandler(id) } }
    // On a metered network a download asks first
    function whenDownloading(what, size, go) {
        const m = Store.metered()
        if (!m.metered) { go(); return }
        ask(qsTr("%1 is metered").arg(m.name || qsTr("This network")),
            size !== "" ? qsTr("Download %1 (%2) anyway?").arg(what).arg(size) : qsTr("Download %1 anyway?").arg(what),
            qsTr("Download"), go, { danger: false, cancel: qsTr("Not now") })
    }
}
