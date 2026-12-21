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
    minimumWidth: 1000; minimumHeight: 640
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
            if (kind === "install") win.toast(qsTr("%1 is installed, for everyone on this computer.").arg(name), id)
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
        if (app.risky) { risky.show(app); return }
        Store.install(app.id)
    }
    function askRemove(app) {
        confirm.ask(qsTr("Remove %1 for everyone?").arg(app.name),
                    qsTr("It goes for every account on this computer, which is why the administrator’s password is needed. Each person’s own data for it stays in their home folder (.var/app)."),
                    qsTr("Remove"), () => Store.remove(app.id))
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequences: ["F5", "Ctrl+R"]; onActivated: Store.refresh() }
    Shortcut { sequence: "Ctrl+F"; onActivated: sidebar.focusSearch() }
    Shortcut { sequences: ["Alt+Left", "Backspace"]; enabled: win.page === "app"; onActivated: win.back() }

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
        }

        Panel {
            id: sidePanel
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 236
            height: frame.height - y - frame.gap
            Sidebar {
                id: sidebar
                anchors.fill: parent
                current: win.sideCurrent
                onPicked: (p) => {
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

        Panel {
            id: contentPanel
            anchors.left: sidePanel.right; anchors.leftMargin: frame.gap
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
