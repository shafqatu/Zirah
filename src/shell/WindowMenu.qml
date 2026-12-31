import QtQuick
import Zirah.Ui
import Zirah.Shell
import "Arrange.js" as Arrange

// The window's menu, the shell's Window card, for any window: Pin on Top and
// Arrange's little screens (the same as the card under the maximize button,
// smaller: ArrangeScreen.qml), Minimize, Maximize, Full Screen and Close, and a note that
// its own menus are in its window (0.9.7: menus moved from the top bar into
// each window's slim row). It opens where it was asked for (Shell.windowMenu):
// under the Window word of a frame Zirah draws, at a right click on a window's
// row, or for Alt+Space at the window's corner.
//
// A web app (org.zirah.Site.*) keeps its own: the browsers it can open in
// ("Open Teams in", Browsers: src/common/browserlist.h), ticked on the one it's
// in, Web app settings… and Quit; in Firefox also Back, Reload and Open in
// Firefox, since its window has no toolbar.
Item {
    id: menu
    readonly property var t: Theme.t
    // The window it's for: the one asked for, else the one in front
    readonly property var w: {
        const id = Shell.windowMenu.id || 0
        for (const x of Shell.windows) if (x.id === id) return x
        return Shell.focused
    }
    readonly property string app: w.app || ""
    readonly property bool site: app.startsWith("org.zirah.Site.")
    readonly property string siteId: site ? app.slice("org.zirah.Site.".length) : ""
    readonly property string appName: w.name || ""
    readonly property int viewId: w.id || 0
    readonly property bool shown: Shell.openPanel === "windowmenu"
    // It places itself (place()); Popup.qml then leaves it there
    readonly property bool placesItself: true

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
                 { own: true, slot: "snap", height: arrangeHeight, menu: menuId },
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

    // ---- Arrange's little screens: the layouts of the window's screen (Arrange.js) ----
    readonly property var arrangeArea: {
        const name = w.output || Shell.mainScreen
        for (const s of Shell.screensHere) if (s.name === name && s.area) return s.area
        for (const sc of Qt.application.screens)
            if (sc.name === name) return { x: 0, y: Shell.barHeight, width: sc.width, height: sc.height - Shell.barHeight }
        return { x: 0, y: Shell.barHeight, width: 1280, height: 768 }
    }
    readonly property var arrangeSet: Arrange.setFor(arrangeArea.width, arrangeArea.height)
    readonly property bool arrangeTall: arrangeArea.height > arrangeArea.width
    readonly property var arrangeHere: (w.tiled || 0) !== 0
        ? Arrange.partOf({ x: w.x, y: w.y, width: w.width, height: w.height }, arrangeArea, arrangeSet) : null
    // (about: the row's own height is its item's, MenuCard.qml)
    readonly property int arrangeHeight: {
        const rows = Math.ceil(arrangeSet.length / 3)
        return 4 + 17 + 6 + rows * (arrangeTall ? 59 : 45) + (rows - 1) * 6 + 6 + 30 + 6
    }
    // A part picked: the window goes there, and Fill the rest asks for the rest of
    // the screen when there are other windows on this desktop (ArrangeScreen.qml)
    function arrangePick(tile, part) {
        const layout = arrangeSet[tile]
        if (!layout || !viewId) return
        // (Fill the screen is grid's, maximized; any other part beside the windows there: the desktop
        // makes room for one that can't be as small as its part, src/desktop-plugin/sizes.hpp)
        const slot = Arrange.slotOf(layout, part)
        if (slot === "c") Shell.snapWindow(viewId, slot)
        else { const p = Arrange.part(layout, part); Shell.placeWindow(viewId, p[0], p[1], p[2], p[3], slot) }
        const others = Shell.windowsHere(w.output || "").filter(x => x.id !== viewId && !x.fullscreen)
        if (Arrange.partCount(layout) > 1 && others.length > 0) Shell.arrangeRest(viewId, layout, part)
        else Shell.closePanels()
    }

    // ---- what the card shows ----
    // Where the rest is (the heading names the app): Welcome and Install Zirah
    // have no menus at all; any other window has its own in it
    readonly property string plainNote: {
        const id = menu.app
        if (id === "org.zirah.Welcome" || id === "org.zirah.InstallZirah") return ""
        return qsTr("Its own menus are in its window.")
    }
    readonly property var plainRows: appName === "" ? windowPart("")
        : [{ heading: appName }].concat(windowPart(""), plainNote === "" ? [] : [{ separator: true }, { note: plainNote }])

    function fill() { card.load([], site ? siteRows() : plainRows, "") }
    readonly property var changes: [plainRows, hosts, inFirefox, site]
    onChangesChanged: if (!shown) fill()

    // ---- its size: the card's own ----
    readonly property real plainWidth: site ? 330 : 270
    width: Math.max(plainWidth, card.width)
    height: card.height

    // Where it was asked for, on the main screen under the bar (src/shell/Popup.qml
    // hangs it from the left); kept on the screen. On a desktop read from the
    // right it opens to the left of that spot, and for Alt+Space at the window's
    // right corner, where its buttons are. Layer.setMargins turns the card round
    // with the bar there, so its start is then measured from the right edge.
    function place() {
        const win = Window.window
        if (!win) return
        const sw = win.screen ? win.screen.width : 1280
        const at = Shell.windowMenu
        const rtl = Say.desktopRightToLeft
        const x = (at.x || 0) + (at.corner && rtl ? (at.width || 0) : 0)
        const left = Math.max(4, Math.min(sw - card.width - 4, rtl ? sw - x : x))
        Layer.setMargins(win, Math.max(4, at.y || 0), 0, 0, Math.round(left))
    }
    Connections {
        target: Shell
        function onWindowMenuChanged() { if (menu.shown) { menu.readHosts(); menu.fill(); menu.place() } }
    }
    onShownChanged: {
        if (shown) {
            readHosts()
            fill()
            place()
            card.begin(false)
        } else {
            card.reset()
        }
    }

    MenuCard {
        id: card
        focus: true
        single: true
        singleWidth: menu.plainWidth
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
        }
        Shell.closePanels()
    }

    Component {
        id: snapSlot
        Column {
            id: arrangeRow
            width: parent ? parent.width : 0
            topPadding: 4; bottomPadding: 6; leftPadding: 10; rightPadding: 10
            spacing: 6
            property var hot: null
            Text { text: qsTr("Arrange"); color: menu.t.muted; font.family: menu.t.font; font.pixelSize: Theme.fs(12.5) }
            ArrangeTiles {
                labels: false
                tips: true
                tileW: 72; tileH: 45; pad: 3; gap: 2.5
                layoutIds: menu.arrangeSet
                tall: menu.arrangeTall
                here: menu.arrangeHere
                hot: arrangeRow.hot
                onEntered: (tile, part) => arrangeRow.hot = { tile: tile, part: part }
                onExited: (tile, part) => { if (arrangeRow.hot && arrangeRow.hot.tile === tile && arrangeRow.hot.part === part) arrangeRow.hot = null }
                onPicked: (tile, part) => menu.arrangePick(tile, part)
            }
            Text {
                width: parent.width - 20
                wrapMode: Text.Wrap
                text: qsTr("Or rest the pointer on the maximize button")
                color: menu.t.muted; font.family: menu.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }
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
