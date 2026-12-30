import QtQuick
import Zirah.Ui

// One window's commands, in one list (docs: "every command findable in every
// app"). The same list is the window's menus in its slim row (TitleBar's
// `commands`: a word each, dropping its menu, or the menu button when they
// don't fit; F10 opens the whole card, with its search), the toolbar's More
// (OverflowRow.qml) and the check (make check-commands, through the app base:
// src/common/commandbridge.h). Declared once in an app window:
//
//   CommandList {
//       id: commands
//       window: root
//       appName: qsTr("Zirah Reader")
//       helpAbout: "app:org.zirah.Reader"      // what F1 and Help › open
//       menus: [ commands.stdMenu("file"), commands.stdMenu("edit"),
//                { id: "page", title: qsTr("Page"), icon: "M8 3h8l4 4v12H8z" } ]
//       entries: () => [ commands.std("open", { menu: "file" }),
//                        { id: "rotateLeft", menu: "page", label: qsTr("Rotate Page Left"),
//                          enabled: doc.open, reason: qsTr("Open a PDF first"), words: qsTr("turn") } ]
//       onTriggered: (id) => root.run(id)
//   }
//
// entries is a function: it's asked each time a card, a menu or the
// check wants the list, so enabled and checked are always as they are now.
// An entry: { id, menu, label, shortcut?, enabled?, reason?, checked?, icon?,
// words?, separator?, submenu? } (ContextMenu.qml shows the same entries):
//   menu       the menu's id it sits in (a separator too)
//   reason     under a greyed entry, and in search: why it can't be used now
//   words      more words search finds it by, translated ("rotate turn")
//   submenu    [entries] (one level)
// The Window and Help menus come from here: apps don't list them. An app with
// spell-checked fields (SpellCheck.qml) sets spelling: true, and Edit ends with
// spell check's commands for the field being written in.
Item {
    id: list
    visible: false
    width: 0; height: 0
    property var window: null              // the app window it belongs to
    property string appName: ""            // "Zirah Notes": Help › "Zirah Notes Help"
    property string helpAbout: ""          // "app:org.zirah.Notes": F1 and Help ›
    // The app's desktop id, for its icon on the menu button (from helpAbout when it's an app's)
    property string appId: helpAbout.startsWith("app:") ? helpAbout.slice(4) : ""
    property var menus: []                 // [{ id, title, icon? }] in order; std ids get their title and icon
    property var entries: () => []
    // F10 opens the card. Terminal leaves F10 (and F1, Alt+letters) to the program in it
    property bool menuKey: true
    // Window › New Window (id "newWindow"), when the app's own menus don't have one
    property bool canNewWindow: false
    // Window › Close Window shows the app's own key for closing the whole window (Ctrl+W), else Super+Q
    property string closeKey: ""
    // Window › Enter Full Screen and the title bar's key for it: F11, or the app's own
    // key where it keeps a key table (Terminal's Settings › Keys); "" leaves it with no key
    property string fullKey: "F11"
    // Edit ends with Next Misspelt Word (F7), Check Spelling Here and Spelling Settings…
    property bool spelling: false
    signal triggered(string id)
    // Left or Right in a menu dropped from its word: the row opens the one beside it
    signal sidewaysAsked(int step)
    // Window › Arrange…: the Arrange card under the window's maximize button (TitleBar.qml)
    signal arrangeAsked()
    readonly property bool zirahCommands: true   // what the app base and the check look for

    Component.onCompleted: CommandHub.add(list)
    Component.onDestruction: CommandHub.remove(list)

    // ---- the standard commands: the same words, keys and search words in every app ----
    readonly property var stdIcons: ({
        file: "M14 3H7a2 2 0 0 0-2 2v14a2 2 0 0 0 2 2h10a2 2 0 0 0 2-2V8z M14 3v5h5",
        edit: "M4 20h4L19 9l-4-4L4 16z M14 6l4 4",
        view: "M2 12s3.5-7 10-7 10 7 10 7-3.5 7-10 7S2 12 2 12z M12 9a3 3 0 1 0 0 6 3 3 0 0 0 0-6z",
        go: "M5 12h14 M13 6l6 6-6 6",
        insert: "M12 5v14 M5 12h14",
        format: "M7 4h7a4 4 0 0 1 0 8H7z M7 12h8a4 4 0 0 1 0 8H7z",
        tools: "M14.7 6.3a4 4 0 0 0-5.4 5.4L3 18l3 3 6.3-6.3a4 4 0 0 0 5.4-5.4l-2.6 2.6-2.4-.6-.6-2.4z",
        window: "M3 5h18v14H3z M3 9h18",
        help: "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18z M9.5 9.5a2.5 2.5 0 1 1 3.5 2.3c-.6.3-1 .9-1 1.6v.6 M12 17h.01",
        other: "M8 6h12 M8 12h12 M8 18h12 M4 6h.01 M4 12h.01 M4 18h.01"
    })
    function stdMenu(id) {
        const titles = { file: qsTr("File"), edit: qsTr("Edit"), view: qsTr("View"), go: qsTr("Go"), insert: qsTr("Insert"),
                         format: qsTr("Format"), tools: qsTr("Tools"), window: qsTr("Window"), help: qsTr("Help") }
        return { id: id, title: titles[id] || id, icon: stdIcons[id] || stdIcons.other }
    }
    // commands.std("undo", { enabled: editor.canUndo }): the entry, with what's given laid over it
    function std(id, over) {
        const e = Object.assign({ id: id }, stdTable[id] || { label: id })
        return over ? Object.assign(e, over) : e
    }
    readonly property var stdTable: ({
        newWindow: { menu: "file", label: qsTr("New Window"), shortcut: "Ctrl+Shift+N", words: qsTr("another") },
        open: { menu: "file", label: qsTr("Open…"), shortcut: "Ctrl+O", words: qsTr("load file") },
        save: { menu: "file", label: qsTr("Save"), shortcut: "Ctrl+S", words: qsTr("keep store") },
        saveAs: { menu: "file", label: qsTr("Save As…"), shortcut: "Ctrl+Shift+S", words: qsTr("copy rename") },
        print: { menu: "file", label: qsTr("Print…"), shortcut: "Ctrl+P", words: qsTr("printer paper") },
        close: { menu: "file", label: qsTr("Close"), shortcut: "Ctrl+W", words: qsTr("quit") },
        undo: { menu: "edit", label: qsTr("Undo"), shortcut: "Ctrl+Z", words: qsTr("back revert") },
        redo: { menu: "edit", label: qsTr("Redo"), shortcut: "Ctrl+Shift+Z", words: qsTr("again") },
        cut: { menu: "edit", label: qsTr("Cut"), shortcut: "Ctrl+X", words: qsTr("clipboard") },
        copy: { menu: "edit", label: qsTr("Copy"), shortcut: "Ctrl+C", words: qsTr("clipboard") },
        paste: { menu: "edit", label: qsTr("Paste"), shortcut: "Ctrl+V", words: qsTr("clipboard") },
        delete: { menu: "edit", label: qsTr("Delete"), shortcut: "Del", words: qsTr("remove erase") },
        selectAll: { menu: "edit", label: qsTr("Select All"), shortcut: "Ctrl+A", words: qsTr("everything") },
        find: { menu: "edit", label: qsTr("Find…"), shortcut: "Ctrl+F", words: qsTr("search look for") },
        findNext: { menu: "edit", label: qsTr("Find Next"), shortcut: "F3", words: qsTr("search") },
        findPrevious: { menu: "edit", label: qsTr("Find Previous"), shortcut: "Shift+F3", words: qsTr("search") },
        replace: { menu: "edit", label: qsTr("Replace…"), shortcut: "Ctrl+H", words: qsTr("search change") },
        zoomIn: { menu: "view", label: qsTr("Zoom In"), shortcut: "Ctrl++", words: qsTr("bigger larger magnify") },
        zoomOut: { menu: "view", label: qsTr("Zoom Out"), shortcut: "Ctrl+−", words: qsTr("smaller") },
        actualSize: { menu: "view", label: qsTr("Actual Size"), shortcut: "Ctrl+0", words: qsTr("zoom reset 100%") },
        fullScreen: { menu: "view", label: qsTr("Full Screen"), shortcut: "F11", words: qsTr("whole screen") },
        preferences: { menu: "edit", label: qsTr("Settings…"), shortcut: "Ctrl+,", words: qsTr("preferences options") }
    })

    // ---- the whole list, Window and Help included ----
    // (F1 isn't Help where it belongs to the window's content, nor in the apps that start before a desktop: helpmark.h)
    readonly property bool helpKey: !(window && window.helpOff === true)
                                    && !["org.zirah.Terminal", "org.zirah.Welcome", "org.zirah.InstallZirah"].includes(appId)
    function windowEntries(given) {
        const out = []
        if (canNewWindow && !given.some(e => e && e.id === "newWindow"))
            out.push({ id: "newWindow", menu: "window", label: qsTr("New Window"), shortcut: "Ctrl+Shift+N" }, { separator: true, menu: "window" })
        const maximized = !!window && window.visibility === Window.Maximized
        out.push({ id: "window.minimize", menu: "window", label: qsTr("Minimize"), shortcut: "Super+H" },
                 { id: "window.maximize", menu: "window", label: maximized ? qsTr("Restore") : qsTr("Maximize"), shortcut: "Super+M",
                   enabled: !oneSize, reason: qsTr("This window has one size") })
        // The little screens of the desktop's Arrange card: halves, thirds, quarters…
        // (Zirah's desktop's: not on the Mac)
        if (WindowArrange.available)
            out.push({ id: "window.arrange", menu: "window", label: qsTr("Arrange…"), shortcut: "Super+Shift+M",
                       words: qsTr("snap layout side by side half third quarter"),
                       enabled: !oneSize, reason: qsTr("This window has one size") })
        // Full screen in every app (0.9.7): the standard command (F11, its words),
        // here where the app's own menus have none (Pictures and Video keep theirs)
        if (!given.some(e => e && e.id === "fullScreen")) {
            const full = !!window && window.visibility === Window.FullScreen
            out.push(Object.assign({}, stdTable.fullScreen, { id: "window.fullScreen", menu: "window", shortcut: fullKey,
                                   label: full ? qsTr("Exit Full Screen") : qsTr("Enter Full Screen") }))
        }
        out.push({ separator: true, menu: "window" },
                 { id: "window.close", menu: "window", label: qsTr("Close Window"), shortcut: closeKey !== "" ? closeKey : "Super+Q" })
        return out
    }
    // (a window that can't change size: Maximize does nothing there)
    readonly property bool oneSize: !!window && window.minimumWidth > 0 && window.minimumWidth === window.maximumWidth
                                    && window.minimumHeight === window.maximumHeight
    function helpEntries(given) {
        // (Zirah Help itself has no "Zirah Help Help" and no "Search Help…": both would only open it again)
        const out = helpAbout === "app:org.zirah.Help" ? []
                  : [{ id: "help.app", menu: "help", label: appName !== "" ? qsTr("%1 Help").arg(appName) : qsTr("Help"),
                       shortcut: helpKey ? "F1" : "", words: qsTr("manual how to") },
                     { id: "help.find", menu: "help", label: qsTr("Search Help…"), words: qsTr("manual how to") }]
        const own = given.filter(e => e && e.menu === "help")
        if (own.length > 0) out.push({ separator: true, menu: "help" }, ...own)
        if (CommandHub.canReport && helpAbout !== "app:org.zirah.Problems") out.push({ separator: true, menu: "help" },
                                           { id: "help.report", menu: "help", label: qsTr("Report a Problem…"), words: qsTr("bug crash fault") })
        while (out.length > 0 && out[0].separator) out.shift()
        return out
    }
    // { app, menus, entries }: everything, as it is now. withWindow false: the
    // top bar's (it draws its own Window menu)
    function given() {
        let all = []
        try { all = (typeof entries === "function" ? entries() : entries) || [] } catch (err) { console.warn("CommandList:", err) }
        all = all.filter(e => !!e && e.menu !== "window")
        if (!spelling) return all
        // (after the app's own Edit entries, with a line between)
        const spell = spellEntries()
        return all.concat(all.some(e => e.menu === "edit" && !e.separator) ? spell : spell.slice(1))
    }

    // ---- spell check's commands (SpellCheck.qml) ----
    // The field the keyboard is in, or the last one written in while it's still shown
    // (the top bar's card takes the keyboard from the window)
    property Item spellField: null
    Connections {
        target: list.spelling ? list.window : null
        function onActiveFocusItemChanged() {
            const s = list.spellOf(list.window.activeFocusItem)
            if (s) list.spellField = s
        }
    }
    function spellOf(item) {
        if (!item) return null
        for (const c of item.children)
            if (c && typeof c.choose === "function" && typeof c.checkedIn === "function") return c
        return null
    }
    function spellNow() {
        const s = window ? spellOf(window.activeFocusItem) : null
        if (s) return s
        return spellField && spellField.visible && spellField.edit && spellField.edit.visible ? spellField : null
    }
    function spellEntries() {
        const s = spellNow()
        const none = qsTr("Click in a text first")
        const off = qsTr("Spelling isn’t checked here")
        return [{ separator: true, menu: "edit" },
                { id: "spelling.next", menu: "edit", label: qsTr("Next Misspelt Word"), shortcut: "F7",
                  enabled: !!s && s.checking, reason: s ? off : none },
                { id: "spelling.toggle", menu: "edit", label: qsTr("Check Spelling Here"),
                  checked: !!s && s.on && s.active && !s.switchedOff, enabled: !!s && s.on && s.active, reason: s ? off : none },
                { id: "spelling.settings", menu: "edit", label: qsTr("Spelling Settings…"), enabled: !!s, reason: none }]
    }
    // Runs one of them (Notes' own menu bar calls this first); false for any other id
    function runSpelling(id) {
        if (!id.startsWith("spelling.")) return false
        const s = spellNow()
        if (!s) return true
        if (id === "spelling.next") s.choose("spell:next")
        else if (id === "spelling.toggle") { if (s.switchedOff) s.turnOn(); else s.turnOff() }
        else if (id === "spelling.settings") s.openSettings()
        return true
    }
    // One of the app's own menus, as it is now (for a classic menu bar in the window: Notes)
    function entriesOf(menuId) { return given().filter(e => e.menu === menuId) }
    function collect(withWindow) {
        const given = list.given()
        const shown = []
        for (const m of menus) {
            // (a menu with nothing in it now isn't shown: Notes' Format for a plain text)
            if (!m || m.id === "window" || m.id === "help" || !given.some(e => e.menu === m.id && !e.separator)) continue
            const s = stdMenu(m.id)
            shown.push({ id: m.id, title: m.title || s.title, icon: m.icon || s.icon })
        }
        // (a standard command without words of its own is found by the standard ones)
        const out = given.filter(e => e.menu !== "help")
                         .map(e => e.words || !e.id || !stdTable[e.id] ? e : Object.assign({}, e, { words: stdTable[e.id].words }))
        if (withWindow !== false) { shown.push(stdMenu("window")); out.push(...windowEntries(given)) }
        const help = helpEntries(given)
        if (help.length > 0) { shown.push(stdMenu("help")); out.push(...help) }
        return { app: appName, menus: shown, entries: out }
    }
    function find(all, id) {
        for (const e of all.entries) {
            if (e.id === id) return e
            for (const s of (e.submenu || [])) if (s && s.id === id) return s
        }
        return null
    }

    // An icon button's tip: the command's name and its key ("Rotate Left (Ctrl+[)"); "" when it isn't in the list
    function tipOf(id) {
        const e = find(collect(true), id)
        if (!e || e.separator) return ""
        const name = String(e.label).replace(/…$/, "")       // (no "…" in a tip)
        return e.shortcut ? qsTr("%1 (%2)").arg(name).arg(e.shortcut) : name
    }

    // Runs a command of the list (a click, the top bar, the check): only one
    // that's there and can be used now
    function run(id) {
        const e = find(collect(true), id)
        if (!e || e.separator || e.enabled === false) return false
        switch (id) {
        case "window.minimize": if (window) window.showMinimized(); break
        case "window.maximize": if (window) { if (window.visibility === Window.Maximized) window.showNormal(); else window.showMaximized() } break
        case "window.fullScreen": FullScreen.toggle(window); break
        case "window.arrange": arrangeAsked(); break
        case "window.close": if (window) window.close(); break
        case "help.app": CommandHub.openHelp(helpAbout); break
        case "help.find": CommandHub.openHelp(""); break
        case "help.report": CommandHub.reportProblem(); break
        default: if (!runSpelling(id)) triggered(id)
        }
        return true
    }
    // "Search Zirah Help for …": Help looks the words up (only plain Latin words reach it, as F1's do)
    function searchHelp(text) {
        const words = String(text).toLowerCase().replace(/[^a-z0-9]+/g, "-").replace(/^-+|-+$/g, "").slice(0, 40)
        CommandHub.openHelp(words !== "" ? "find:" + words : "")
    }

    // ---- the card, inside the window (as ContextMenu is) ----
    readonly property bool shown: overlay !== null && overlay.visible
    property Item overlay: null
    // Opens the card under `under` (the menu button), or at the top of the window;
    // at a menu, or searching for words already
    function open(under, fromKeyboard, menuId, words) {
        if (!window || !window.contentItem) return
        if (!overlay) overlay = overlayComponent.createObject(window.contentItem)
        if (!overlay) return
        overlay.openUnder(under, fromKeyboard === true, menuId || "")
        if (words) overlay.search(words)
    }
    function close() { if (overlay) overlay.close() }
    function toggle(under, fromKeyboard) { if (shown) close(); else open(under, fromKeyboard) }
    // One menu dropped under its word in the window's row (TitleBar.qml), as a
    // classic menu bar's; "" while none is (the whole card, or nothing)
    readonly property string dropped: overlay ? overlay.dropped : ""
    function drop(under, menuId, fromKeyboard) {
        if (!window || !window.contentItem) return
        if (!overlay) overlay = overlayComponent.createObject(window.contentItem)
        if (!overlay) return
        overlay.dropUnder(under, menuId, fromKeyboard === true)
    }

    Component {
        id: overlayComponent
        Item {
            id: host
            anchors.fill: parent
            visible: false
            z: 100
            readonly property bool helpFirst: true    // open, it comes first when Help looks for its words (helpmark.h)
            property Item before: null              // where the keyboard was, for when it closes
            property real spotX: 8                  // where the card wants to be: under the button
            property real spotY: 48
            property string dropped: ""             // the one menu shown, under its word
            function openUnder(item, fromKeyboard, menuId) {
                if (!visible) before = list.window ? list.window.activeFocusItem : null
                const all = list.collect(true)
                dropped = ""
                card.single = false
                card.load(all.menus, all.entries, menuId)
                // Under the button (kept inside the window, by frame's x and y); at the top without one
                if (item) {
                    const p = item.mapToItem(host, 0, item.height + 4)
                    spotX = p.x; spotY = p.y
                } else {
                    spotX = 8; spotY = 48
                }
                visible = true
                card.begin(fromKeyboard)
            }
            function dropUnder(item, menuId, fromKeyboard) {
                if (!visible) before = list.window ? list.window.activeFocusItem : null
                const all = list.collect(true)
                dropped = menuId
                card.single = true
                card.load([], all.entries.filter(e => !!e && e.menu === menuId), "")
                const p = item ? item.mapToItem(host, 0, item.height + 2) : Qt.point(8, 48)
                spotX = p.x; spotY = p.y
                visible = true
                card.begin(fromKeyboard)
            }
            function search(words) { card.search(words) }
            function close() {
                if (!visible) return
                visible = false
                dropped = ""
                card.reset()
                // The keyboard goes back where it was
                if (before && before.visible) before.forceActiveFocus()
                else if (list.window && list.window.contentItem) list.window.contentItem.forceActiveFocus()
                before = null
            }
            // A press outside the card closes it (on the menu button too, which then doesn't open it again)
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.AllButtons
                onPressed: host.close()
            }
            Glass {
                id: frame
                kind: "menu"
                x: Math.max(6, Math.min(host.spotX, host.width - width - 6))
                y: Math.max(6, Math.min(host.spotY, host.height - height - 6))
                width: card.width; height: card.height
                MenuCard {
                    id: card
                    maxHeight: Math.max(160, host.height - host.spotY - 12)
                    maxWidth: host.width - 12
                    keyHint: list.menuKey ? "F10" : ""
                    onChosen: (id) => { host.close(); list.run(id) }
                    onSearchHelp: (text) => { host.close(); list.searchHelp(text) }
                    onCloseAsked: host.close()
                    onSideways: (step) => list.sidewaysAsked(step)
                }
            }
        }
    }
}
