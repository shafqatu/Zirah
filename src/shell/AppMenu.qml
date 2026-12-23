import QtQuick
import Zirah.Ui
import Zirah.Shell

// The card under the top bar's app name ("every command findable"): the
// shell's Window menu first, and the card opens on it (Pin on Top and the snap
// layouts, a click away as in 0.9.5), then the app's own menus as its window
// has them (MenuCard.qml: search, the menus down the side) and its Help. The list
// comes from the app (AppCommands, appcommands.h) and is shown as plain
// text; a command chosen goes back to the app, which runs it. A menu title
// of the top bar's row (AppMenuBar.qml) opens the same card as that menu's
// classic drop-down.
//
// An app without a list (a box app, a Windows program, Firefox, a Zirah app
// not converted yet) gets the Window part and a line saying its menus are in
// its window. A web app (org.zirah.Site.*) keeps its own: the browsers it can
// open in ("Open Teams in", Browsers: src/common/browserlist.h), ticked on the
// one it's in, Web app settings… and Quit; in Firefox also Back, Reload and
// Open in Firefox, since its window has no toolbar.
Item {
    id: menu
    readonly property var t: Theme.t
    readonly property var w: Shell.focused
    readonly property string app: w.app || ""
    readonly property bool site: app.startsWith("org.zirah.Site.")
    readonly property string siteId: site ? app.slice("org.zirah.Site.".length) : ""
    readonly property string appName: w.name || ""
    readonly property int viewId: w.id || 0
    readonly property bool shown: Shell.openPanel === "appmenu"

    // ---- the app's list: asked when it comes to the front (or its title changes),
    // so the card has its size before it opens, and again on opening ----
    readonly property string asked: (w.pid || 0) + "\n" + (w.appId || "") + "\n" + (w.title || "")
    onAskedChanged: ask()
    function ask() {
        if (!site && (w.pid || 0) > 1) AppCommands.load(w.pid, w.appId || "")
        else AppCommands.forget()
    }
    Component.onCompleted: ask()
    readonly property bool hasMenus: !site && (AppCommands.state === "ready" || AppCommands.state === "asking") && AppCommands.menus.length > 0
    readonly property bool drop: hasMenus && AppCommands.dropMenu !== "" && !AppCommands.dropWhole
    // Under a title of the bar's menus it places itself (place()); Popup.qml then leaves it there
    readonly property bool placesItself: drop || AppCommands.dropWhole

    // ---- a web app's browsers, read again each time it opens ----
    property var hosts: []
    property string current: ""
    function readHosts() {
        if (!site) { hosts = []; current = ""; return }
        Browsers.refresh()
        hosts = Browsers.hostsFor(siteId)
        current = Browsers.forSite(siteId)
    }
    onSiteIdChanged: if (shown) readHosts()
    readonly property bool inFirefox: current === "" || current === "firefox"

    readonly property var icons: ({
        check: "M5 12.5l4.5 4.5L19 7.5",
        grid: "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M13 13h7v7h-7z",
        x: "M6 6l12 12 M18 6L6 18",
        window: "M3 5h18v14H3z M3 9h18",
        help: "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18z M9.5 9.5a2.5 2.5 0 1 1 3.5 2.3c-.6.3-1 .9-1 1.6v.6 M12 17h.01"
    })

    // ---- the shell's own rows (own: an app's list can never say that) ----
    function windowPart(menuId) {
        const out = []
        if (!site) out.push({ own: true, id: "shell.newWindow", menu: menuId, label: qsTr("New Window"), words: qsTr("another open") },
                            { own: true, separator: true, menu: menuId })
        out.push({ own: true, id: "shell.minimize", menu: menuId, label: qsTr("Minimize"), shortcut: "Super+H", words: qsTr("hide") },
                 { own: true, id: "shell.maximize", menu: menuId, label: w.maximized ? qsTr("Restore") : qsTr("Maximize"), shortcut: "Super+M",
                   words: qsTr("bigger whole screen") },
                 { own: true, id: "shell.fullscreen", menu: menuId, label: w.fullscreen ? qsTr("Exit Full Screen") : qsTr("Enter Full Screen"),
                   shortcut: "F11", words: qsTr("whole screen") },
                 { own: true, id: "shell.pin", menu: menuId, label: w.above ? qsTr("Unpin from Top") : qsTr("Pin on Top"), shortcut: "Super+Ctrl+T",
                   words: qsTr("always on top above") },
                 { own: true, separator: true, menu: menuId },
                 { own: true, slot: "snap", height: 92, menu: menuId },
                 { own: true, separator: true, menu: menuId })
        if (!site) out.push({ own: true, id: "shell.close", menu: menuId, label: qsTr("Close Window"), shortcut: "Super+Q", words: qsTr("quit exit") })
        return out
    }
    function siteRows() {
        const out = [{ heading: qsTr("Open %1 in").arg(appName).toUpperCase() },
                     { slot: "browsers", height: Math.max(1, hosts.length) * 36 },
                     { note: qsTr("Each browser keeps its own sign-in, so you sign in once more after moving.") },
                     { separator: true }]
        if (inFirefox) out.push({ own: true, id: "site.back", label: qsTr("Back"), shortcut: "Alt+←" },
                                { own: true, id: "site.reload", label: qsTr("Reload"), shortcut: "Ctrl+R" },
                                { own: true, id: "site.open", label: qsTr("Open this page in Firefox") },
                                { separator: true })
        return out.concat(windowPart(""),
                          [{ own: true, id: "site.settings", icon: icons.grid, label: qsTr("Web app settings…") },
                           { own: true, id: "site.quit", icon: icons.x, label: qsTr("Quit %1").arg(appName),
                             shortcut: inFirefox ? "Ctrl+Q" : "Ctrl+Shift+Q" }])
    }

    // ---- what the card shows ----
    // The whole card: the shell's Window first (the card opens on it: MenuCard
    // opens the first menu that has entries), the app's menus, the app's Help
    readonly property var allMenus: {
        if (!hasMenus) return []
        const m = [{ id: "window", title: qsTr("Window"), icon: icons.window }]
            .concat(AppCommands.menus.filter(x => x.id !== "help"))
        const help = AppCommands.menus.find(x => x.id === "help")
        if (help) m.push({ id: "help", title: help.title, icon: help.icon || icons.help })
        return m
    }
    readonly property var allEntries: {
        if (!hasMenus) return []
        return windowPart("window").concat(AppCommands.entries.filter(x => x.menu !== "help"),
                                           AppCommands.entries.filter(x => x.menu === "help"))
    }
    function entriesOf(menuId) { return allEntries.filter(e => e.menu === menuId) }
    readonly property string mode: site ? "site" : drop ? "drop" : hasMenus ? "whole" : "plain"
    // Where the rest is (the heading names the app): a Zirah app that gave no list (none in
    // time, or not reachable: docs/design.md) has it under its Menus button; Welcome
    // and Install Zirah have no menus at all; anything else has menus of its own
    readonly property string plainNote: {
        const id = Shell.focused.app || ""
        if (id === "org.zirah.Welcome" || id === "org.zirah.InstallZirah") return ""
        return id.startsWith("org.zirah.") ? qsTr("Its commands are under the Menus button in its window.")
                                           : qsTr("Its own menus are in its window.")
    }
    readonly property var plainRows: appName === "" ? windowPart("")
        : [{ heading: appName }].concat(windowPart(""), plainNote === "" ? [] : [{ separator: true }, { note: plainNote }])

    function fill() {
        if (shape === "site") card.load([], siteRows(), "")
        else if (shape === "drop") card.load([], entriesOf(AppCommands.dropMenu), "")
        else if (shape === "whole") card.load(allMenus, allEntries, AppCommands.dropWhole ? AppCommands.dropMenu : "")
        else card.load([], plainRows, "")
    }
    // Filled again whenever the list or the window changes while it's closed (so its
    // size is right before it opens); shown, only when the app answers or a title of
    // the menu row is clicked, and not while someone is typing in it
    readonly property var changes: [mode, allEntries, plainRows, hosts, inFirefox]
    onChangesChanged: if (!shown) fill()
    // The way it opened: once on screen the panel can't grow (see its size below), so a
    // list that comes while it's open and needs the whole card waits for the next
    // opening; until then the card keeps the shape, the size and the rows it opened with
    property string openedAs: ""
    function fits() { return mode !== "whole" || openedAs === "whole" }
    readonly property string shape: shown && openedAs !== "" && !fits() ? openedAs : mode
    Connections {
        target: AppCommands
        function onChanged() { if (menu.shown && card.query === "" && menu.fits()) menu.fill() }
        function onDropChanged() { if (menu.shown) { menu.fill(); menu.place() } }
    }

    // ---- its size: steady while it's shown (the panel can't grow then) ----
    // While closed, as big as the largest way it can open, so the panel's surface
    // has room for a drop-down of any menu; shown, the card's own size.
    readonly property real wholeWidth: 560
    readonly property real dropWidth: 280
    readonly property real plainWidth: site ? 330 : 270
    readonly property real dropHeight: {
        let most = 0
        for (const m of allMenus) most = Math.max(most, card.listHeight(entriesOf(m.id)))
        return Math.min(520, most + 12)
    }
    readonly property real wholeHeight: Math.min(520, 48 + Math.max(allMenus.length * 32 + 8, dropHeight - 12, 160) + 8)
    width: shown ? card.width : (hasMenus ? wholeWidth : Math.max(plainWidth, card.width))
    height: shown ? card.height : (hasMenus ? Math.max(mode === "whole" ? card.height : wholeHeight, dropHeight) : card.height)

    // Under the app's name, or under the title clicked (src/shell/Popup.qml hangs it from the left)
    function place() {
        const win = Window.window
        if (!win) return
        const left = drop || AppCommands.dropWhole ? Math.max(4, Math.min(AppCommands.dropX, win.screen ? win.screen.width - card.width - 4 : AppCommands.dropX))
                                                   : (win.margin !== undefined ? win.margin : 72)
        Layer.setMargins(win, 4, 0, 0, Math.round(left))
    }
    onShownChanged: {
        if (shown) {
            readHosts()
            ask()
            openedAs = mode
            fill()
            place()
            card.begin(false)
        } else {
            const kept = openedAs !== mode
            openedAs = ""
            AppCommands.clearDrop()
            card.reset()
            if (kept) fill()   // (the list that came while it was open: sized for the next opening)
        }
    }

    MenuCard {
        id: card
        focus: true
        single: menu.shape !== "whole"
        singleWidth: menu.shape === "drop" ? menu.dropWidth : menu.plainWidth
        maxHeight: 520
        keyHint: ""
        slots: ({ snap: snapSlot, browsers: browsersSlot })
        onChosen: (id, entry) => menu.choose(id, entry)
        onSearchHelp: (text) => {
            const words = String(text).toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-+|-+$/g, "").slice(0, 40)
            Guide.openHelp(words !== "" ? "find:" + words : "")
            Shell.closePanels()
        }
        onCloseAsked: Shell.closePanels()
        onSideways: (step) => AppCommands.stepDrop(step)
    }

    function choose(id, entry) {
        if (entry && entry.own === true) {
            switch (id) {
            case "shell.newWindow": Shell.launch(app); break
            case "shell.minimize": Shell.minimizeWindow(viewId, true); break
            case "shell.maximize": Shell.toggleMaximize(viewId); break
            case "shell.fullscreen": Shell.toggleFullscreen(viewId); break
            case "shell.pin": Shell.toggleOnTop(viewId); break
            case "shell.close": Shell.closeWindow(viewId); break
            case "site.back": Shell.siteCommand(app, "back"); break
            case "site.reload": Shell.siteCommand(app, "reload"); break
            case "site.open": Shell.siteCommand(app, "open"); break
            case "site.settings": Shell.openSettingsPage("webapps"); break
            case "site.quit": Browsers.quitApp(siteId); break
            }
        } else {
            // The app's own: back to it, by its id (only one of the list it gave)
            AppCommands.run(id)
        }
        Shell.closePanels()
    }

    Component { id: snapSlot; SnapPicker { viewId: menu.viewId } }
    Component {
        id: browsersSlot
        Column {
            width: parent ? parent.width : 0
            spacing: 2
            Repeater { model: menu.site ? menu.hosts : []; delegate: BrowserItem {} }
        }
    }

    // A browser the web app can open in: its made-up letter tile (no logos), a
    // tick on the one it's in, "your browser" on the one links open in
    component BrowserItem: Rectangle {
        id: bi
        required property var modelData
        readonly property bool on: modelData.current === true
        width: parent ? parent.width : 0; height: 34
        radius: menu.t.popRadius > 0 ? 6 : 0
        color: on ? menu.t.selBg : bm.containsMouse ? menu.t.hover : "transparent"
        Accessible.role: Accessible.RadioButton
        Accessible.name: modelData.name
        Accessible.checked: on
        Rectangle {
            id: tile
            x: 12; anchors.verticalCenter: parent.verticalCenter
            width: 20; height: 20
            readonly property bool mono: menu.t.style === "mono"
            radius: menu.t.popRadius > 0 ? 5 : 0
            color: mono ? "#FFFFFF" : bi.modelData.color
            border.width: mono ? 1.5 : 0
            border.color: "#000000"
            gradient: mono ? null : grad
            Gradient {
                id: grad
                GradientStop { position: 0; color: Qt.lighter(bi.modelData.color, 1.18) }
                GradientStop { position: 1; color: Qt.darker(bi.modelData.color, 1.15) }
            }
            Text { anchors.centerIn: parent; text: bi.modelData.letter; textFormat: Text.PlainText; color: tile.mono ? "#000000" : "#FFFFFF"; font.family: menu.t.font; font.pixelSize: 10; font.weight: Font.Bold }
        }
        Text {
            x: 42; anchors.verticalCenter: parent.verticalCenter
            text: bi.modelData.name
            textFormat: Text.PlainText
            color: bi.on ? menu.t.selText : menu.t.text
            font.family: menu.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.Medium
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Text {
                visible: bi.modelData.yours === true
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("your browser")
                color: bi.on ? menu.t.selText : menu.t.muted
                font.family: menu.t.font; font.pixelSize: Theme.fs(12)
            }
            PathIcon { visible: bi.on; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.4; color: menu.t.selText; path: menu.icons.check }
        }
        MouseArea {
            id: bm
            anchors.fill: parent
            hoverEnabled: true
            onClicked: {
                if (!bi.on) Browsers.moveApp(menu.siteId, bi.modelData.id)
                Shell.closePanels()
            }
        }
    }
}
