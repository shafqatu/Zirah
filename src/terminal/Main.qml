import QtQuick
import QtQuick.Window
import QtQuick.Effects
import QtQml
import Zirah.Ui
import Zirah.App
import Zirah.Terminal
import "Looks.js" as Looks
import "Actions.js" as Actions
import "Paste.js" as Paste

// Zirah Terminal: the Zirah title bar (Find, Split, Commands, Open in Files,
// Looks, Settings and a new tab), and the terminal page in the terminal's own
// colours and type, floating on the theme's backdrop as a panel (as USB Maker
// draws its window), with tabs at its top once there is more than one. A tab
// holds one side, or several split right and down (F3); a side can move to a
// tab of its own. Wayfire adds the theme's outline, shadow and resize margin.
//
// Every action and its keys are in Actions.js (Settings › Keys changes them).
Window {
    id: win
    property string startDirectory: ""
    property var startCommand: []
    // A window from last time ({tabs: [{dir, profile, layout}], current}): its tabs come back
    property var restore: null
    readonly property string windowKey: "w" + Date.now().toString(36) + Math.floor(Math.random() * 1e6).toString(36)
    width: 860; height: 540
    minimumWidth: 360; minimumHeight: 220
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    // A repair shop's Terminal (Lend it safely) is the shop's box, whatever runs in it
    title: TerminalApp.shopBox ? qsTr("Terminal · the shop’s box") : (current && current.title) ? current.title : qsTr("Terminal")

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
    readonly property var actions: Actions.list()
    readonly property var keyOverrides: TerminalApp.keyOverrides
    readonly property var windowKeys: Actions.windowKeys(actions, keyOverrides)
    function keysOf(id) { return Actions.keyText(id, actions, keyOverrides) }

    // ---- looks -------------------------------------------------------------------
    // The desktop's look, with a scheme over it: the window's, a tab's own
    // (a profile), or the one being tried in Looks (the pointer on a card, or the editor)
    readonly property var baseLook: Looks.look(Theme.name, Theme.level, Qt.lighter(t.accent, 1.45).toString(), Theme.night)
    readonly property string savedScheme: TerminalApp.pairOn ? (Theme.night ? TerminalApp.nightScheme : TerminalApp.dayScheme) : TerminalApp.scheme
    readonly property var ownSchemes: TerminalApp.ownSchemes
    property var triedScheme: undefined
    function lookOf(tab) {
        if (triedScheme !== undefined && tab === currentPage) return Looks.withScheme(baseLook, triedScheme, ownSchemes)
        const own = tab && tab.profile && tab.profile.scheme ? tab.profile.scheme : savedScheme
        return Looks.withScheme(baseLook, own, ownSchemes)
    }
    readonly property var look: currentPage ? currentPage.look : Looks.withScheme(baseLook, savedScheme, ownSchemes)
    // Plain, see-through (the default where the desktop draws see-through
    // windows), the wallpaper, a picture, or a gradient
    function backgroundOf(tab) {
        const own = tab && tab.profile ? tab.profile.background || "" : ""
        const mode = own || TerminalApp.background || (Theme.level === "Basic" ? "plain" : "see-through")
        return mode === "see-through" && Theme.level === "Basic" ? "plain" : mode
    }
    readonly property string background: currentPage ? currentPage.background : backgroundOf(null)
    readonly property string wallpaperPath: Theme.wallpaper === "" ? "" : Theme.wallpaper.startsWith("/") ? Theme.wallpaper
                                                                     : "/usr/share/zirah/wallpapers/" + Theme.wallpaper + ".webp"
    // A picture: the tab's profile's, the person's, or Terminal's own hills, by the page's colours
    readonly property string picturePath: background === "wallpaper" ? wallpaperPath
                                         : background === "picture" ? ((currentPage && currentPage.profile.picture) || TerminalApp.picture
                                                                       || Looks.hills(look.bg, Theme.name === "Mono" && !look.scheme)) : ""
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property real pageAlpha: background === "see-through" ? look.alpha : 1
    readonly property color pageColor: Qt.rgba(Qt.color(look.bg).r, Qt.color(look.bg).g, Qt.color(look.bg).b, pageAlpha)
    property var readability: null       // the picture behind the text: {minContrast, before, curve}
    property bool closing: false

    // ---- tabs ------------------------------------------------------------------
    // Each tab is a page of sides (TerminalViews in panes); current is the side last typed in
    ListModel { id: tabs }
    property int currentIndex: 0
    property int nextId: 1
    property var adoptions: ({})          // a side moving to a new tab: uid → its pane
    readonly property var currentPage: views.count > 0 ? views.itemAt(currentIndex) : null
    readonly property var currentPane: currentPage ? currentPage.focused : null
    readonly property var current: currentPane ? currentPane.view : null

    // profile: {name, scheme, background, picture}; extra: {adopt (a pane), layout (from last time)}
    function newTab(directory, command, profile, extra) {
        const uid = nextId++
        if (extra && extra.adopt) adoptions[uid] = extra.adopt
        // (the command, profile and layout as JSON: a ListModel can't hold lists or objects)
        tabs.append({ uid: uid, dir: directory || "", cmd: JSON.stringify(command || []),
                      prof: JSON.stringify(profile || {}), lay: extra && extra.layout ? JSON.stringify(extra.layout) : "" })
        currentIndex = tabs.count - 1
        Qt.callLater(focusCurrent)
        saveSoon()
    }
    function newTabHere() { newTab(current ? current.workingDirectory : "") }
    function indexOfUid(uid) {
        for (let i = 0; i < tabs.count; ++i) if (tabs.get(i).uid === uid) return i
        return -1
    }
    function removeTab(i) {
        if (i < 0 || i >= tabs.count) return
        const wasCurrent = i === currentIndex
        const page = views.itemAt(i)
        if (page) page.destroyPanes()
        tabs.remove(i)
        updateProgress()
        if (tabs.count === 0) {
            TerminalApp.saveSession(windowKey, { tabs: [] })    // nothing to open next time
            closing = true
            win.close()
            return
        }
        if (i < currentIndex || currentIndex >= tabs.count) currentIndex = Math.max(0, currentIndex - 1)
        if (wasCurrent) Qt.callLater(focusCurrent)
        saveSoon()
    }
    // Ask first when a program (not just the shell) would be stopped
    function closeTab(i) {
        const p = views.itemAt(i)
        if (p && p.busy()) {
            confirm.ask(qsTr("Close this tab?"),
                        qsTr("“%1” is still running in it and will be stopped.").arg(p.foregroundName()),
                        qsTr("Close Tab"), () => removeTab(i))
            return
        }
        removeTab(i)
    }
    // Close the side being typed in, or the tab when it has one side
    function closeSide() {
        const p = currentPage, pane = currentPane
        if (!p || !pane) return
        if (!p.split) { closeTab(currentIndex); return }
        if (pane.view.busy()) {
            confirm.ask(qsTr("Close this side?"),
                        qsTr("“%1” is still running in it and will be stopped.").arg(pane.view.foregroundName()),
                        qsTr("Close"), () => p.removePane(pane, true))
            return
        }
        p.removePane(pane, true)
    }
    function focusCurrent() { if (current) current.forceActiveFocus() }
    function switchTab(step) {
        if (tabs.count < 2) return
        currentIndex = (currentIndex + step + tabs.count) % tabs.count
        focusCurrent()
    }
    function moveTab(step) {
        const to = currentIndex + step
        if (to < 0 || to >= tabs.count) return
        tabs.move(currentIndex, to, 1)
        currentIndex = to
        saveSoon()
    }
    function busyNames() {
        const names = []
        for (let i = 0; i < views.count; ++i) {
            const p = views.itemAt(i)
            if (p) names.push(...p.busyNames())
        }
        return names
    }
    onClosing: (close) => {
        if (closing) { saveNow(); TerminalApp.forgetSession(windowKey); TerminalApp.setProgress(windowKey, -1); return }
        const names = busyNames()
        if (names.length) {
            close.accepted = false
            confirm.ask(qsTr("Close this window?"),
                        names.length === 1 ? qsTr("“%1” is still running and will be stopped.").arg(names[0])
                                           : qsTr("%1 programs are still running and will be stopped.").arg(names.length),
                        qsTr("Close Window"), () => { closing = true; win.close() })
            return
        }
        saveNow()
        TerminalApp.forgetSession(windowKey)
        TerminalApp.setProgress(windowKey, -1)
    }
    Component.onCompleted: {
        const r = restore
        if (r && r.tabs && r.tabs.length) {
            r.tabs.forEach(tab => newTab(tab.dir || "", [], tab.profile || {}, { layout: tab.layout }))
            currentIndex = Math.max(0, Math.min(tabs.count - 1, r.current || 0))
        } else {
            newTab(startDirectory, startCommand)
        }
    }

    function zoomBy(step) { TerminalApp.zoom = Math.max(50, Math.min(300, TerminalApp.zoom + step)) }

    // ---- the tabs from last time (Settings › Behaviour) ------------------------------------
    // Each tab's sides and their folders; programs don't start again by themselves,
    // and tabs that ran a command of their own (a box, a server) aren't kept
    Timer { id: saveTimer; interval: 1500; onTriggered: win.saveNow() }
    function saveSoon() { if (TerminalApp.restoreTabs && !closing) saveTimer.restart() }
    function saveNow() {
        if (!TerminalApp.restoreTabs) return
        const out = []
        let cur = 0
        for (let i = 0; i < views.count; ++i) {
            const p = views.itemAt(i)
            const layout = p ? p.layoutState() : null
            if (!layout) continue
            if (i === currentIndex) cur = out.length
            out.push({ dir: p.workingDirectory, profile: p.profile.command ? {} : p.profile, layout: layout })
        }
        TerminalApp.saveSession(windowKey, { tabs: out, current: cur })
    }
    onCurrentIndexChanged: saveSoon()

    // ---- what happens in the tabs: a long command ending, the bell, progress ---------------------
    function commandEnded(pane, index, code, ms) {
        const tab = pane.tab
        if (!tab) return
        tab.lastExit = code
        // A long command that ends while you're elsewhere sends a note
        const away = !win.active || tab !== currentPage || pane.dimmed
        if (ms < 30000 || !TerminalApp.notifyLong || !away) return
        const info = pane.view.blockInfo(index)
        const command = String(info.command || "").split("\n")[0].slice(0, 80)
        const name = tab.label
        const time = timeText(ms)
        TerminalApp.notify(windowKey + ":" + tab.uid,
                           code === 0 ? qsTr("“%1” finished").arg(name) : qsTr("“%1” failed").arg(name),
                           code === 0 ? qsTr("“%1” worked, after %2, in the tab “%3”.").arg(command).arg(time).arg(name)
                                      : qsTr("“%1” failed (exit %2), after %3, in the tab “%4”.").arg(command).arg(code).arg(time).arg(name),
                           qsTr("Show the tab"))
    }
    function timeText(ms) {
        const s = Math.round(ms / 1000)
        if (s < 60) return qsTr("%1 s").arg(s)
        if (s < 3600) return qsTr("%1 min %2 s").arg(Math.floor(s / 60)).arg(s % 60)
        return qsTr("%1 h %2 min").arg(Math.floor(s / 3600)).arg(Math.floor(s / 60) % 60)
    }
    Connections {
        target: TerminalApp
        function onNotificationClicked(tag) {
            if (!tag.startsWith(win.windowKey + ":")) return
            const i = win.indexOfUid(parseInt(tag.slice(win.windowKey.length + 1)))
            if (i < 0) return
            win.currentIndex = i
            win.raise()
            win.requestActivate()
            win.focusCurrent()
        }
        function onFileChosen(purpose, path) {
            if (purpose === "picture") { TerminalApp.picture = path; TerminalApp.background = "picture" }
        }
    }
    // The Dock shows one bar for the app: each window says how far its slowest tab is
    function updateProgress() {
        let least = -1
        for (let i = 0; i < views.count; ++i) {
            const p = views.itemAt(i)
            if (p && p.progress >= 0) least = least < 0 ? p.progress : Math.min(least, p.progress)
        }
        TerminalApp.setProgress(windowKey, least < 0 ? -1 : least / 100)
    }

    // ---- the title bar's cards (Looks, Settings, Commands, the box) ------------------------
    property string openTool: ""
    property string lastClosedTool: ""
    property double lastClosedAt: 0
    function closeTool(refocus) {
        if (openTool === "") return
        lastClosedTool = openTool
        lastClosedAt = Date.now()
        openTool = ""
        triedScheme = undefined
        if (refocus !== false) Qt.callLater(focusCurrent)
    }
    function toggleTool(name) {
        if (openTool === name) { closeTool(); return }
        // The press that closed it (outside the card) was on its own button
        if (lastClosedTool === name && Date.now() - lastClosedAt < 400) return
        openTool = name
        Qt.callLater(() => {
            const card = name === "looks" ? looksSheet : name === "settings" ? settingsLoader.item : name === "palette" ? paletteLoader.item
                       : name === "box" ? boxLoader.item : null
            if (card) card.forceActiveFocus()
        })
    }
    function showToast(text) { toast.text = text; toastTimer.restart() }

    // ---- find ------------------------------------------------------------------------
    property bool findOpen: false
    property bool findCase: false
    property bool findRegex: false
    property bool findWord: false
    property int findBlock: -1           // Find in it: one command's output (-1: everywhere)
    property string findBlockName: ""
    property Item findView: null
    function openFind(block) {
        findOpen = true
        const v = current
        findBlock = block !== undefined ? block : -1
        findBlockName = findBlock >= 0 && v ? String(v.blockInfo(findBlock).command || "").split("\n")[0] : ""
        if (v && v.hasSelection) {
            const s = v.selectedText()
            if (s.indexOf("\n") < 0 && s.length <= 200) findInput.text = s
        }
        findInput.forceActiveFocus()
        findInput.selectAll()
        if (findInput.text !== "") runFind(true)
    }
    function closeFind() {
        findOpen = false
        findBlock = -1
        if (findView) findView.clearFind()
        findView = null
        focusCurrent()
    }
    // backward: up, to the older output; a new or changed text starts at the newest match
    function runFind(backward) {
        const v = current
        if (findView && findView !== v) findView.clearFind()
        findView = v
        if (v) v.findIn(findInput.text, backward, findCase, findRegex, findWord, findBlock)
    }
    function refind() { if (findView) findView.clearFind(); runFind(true) }
    onCurrentChanged: if (findOpen && findView !== current) { findBlock = -1; runFind(true) }

    // ---- sides (split) ---------------------------------------------------------------------
    function split(vertical) {
        const p = currentPage
        if (p) p.splitFocused(vertical, current ? current.workingDirectory : "")
    }
    function openSplitMenu() {
        const p = currentPage
        const at = splitButton.mapToItem(frame, splitButton.width, splitButton.height + 4)
        const many = !!p && p.split
        menu.menuWidth = 300
        menu.openAt(Math.max(8, at.x - 300), at.y, [
            { id: "splitRight", label: qsTr("Split Right"), shortcut: keysOf("splitRight"), icon: "M5.5 4.5h13a2 2 0 0 1 2 2v11a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2v-11a2 2 0 0 1 2-2z M12 4.5v15" },
            { id: "splitDown", label: qsTr("Split Down"), shortcut: keysOf("splitDown"), icon: "M5.5 4.5h13a2 2 0 0 1 2 2v11a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2v-11a2 2 0 0 1 2-2z M3.5 12h17" },
            { separator: true },
            { id: "zoomSide", label: qsTr("Zoom This Side"), shortcut: keysOf("zoomSide"), enabled: many, checked: many && !!p.zoomed, icon: "M4 9V4h5 M20 9V4h-5 M4 15v5h5 M20 15v5h-5" },
            { id: "evenSides", label: qsTr("Even Out the Sides"), enabled: many, icon: "M4 6h16 M4 12h16 M4 18h16" },
            { id: "swapSide", label: qsTr("Swap with the Next Side"), enabled: many, icon: "M7 7h12l-3-3 M17 17H5l3 3" },
            { id: "sideToTab", label: qsTr("Move to a New Tab"), enabled: many, icon: "M4 8h7l2-3h7v14H4z M12 13h5 M15 10.5l2.5 2.5-2.5 2.5" },
            { separator: true },
            { id: "typeAll", label: qsTr("Type in All Sides"), enabled: many, checked: many && p.typeAll,
              detail: many ? qsTr("What you type goes to all %1").arg(p.sides) : qsTr("Once there are two sides or more"),
              icon: "M4 6h16 M4 12h16 M4 18h10 M18 16l2 2-2 2" },
            { separator: true },
            { id: "close", label: qsTr("Close This Side"), shortcut: keysOf("close"), enabled: many, icon: "M6 6L18 18 M18 6L6 18" } ])
    }

    // ---- new tabs: Zirah, a box, a server, your own profiles (F4) -------------------------------
    function openNewTabMenu() {
        const at = newTabButton.mapToItem(frame, newTabButton.width, newTabButton.height + 4)
        const list = [{ id: "tab:zirah", label: qsTr("Zirah"), detail: qsTr("zsh, in your home folder"), shortcut: keysOf("newTab"),
                        icon: "M5 7l4 4-4 4 M11 17h8" }]
        const boxes = BoxFolders.boxes || []
        if (boxes.length) list.push({ separator: true })
        boxes.slice(0, 8).forEach(b => list.push({ id: "box:" + b.name, label: b.name, detail: qsTr("Opens a tab inside this box, from Lockers"),
                                                   icon: "M12 3l8 4.2v9.6L12 21l-8-4.2V7.2z M4 7.2l8 4.3l8-4.3 M12 11.5V21" }))
        const hosts = TerminalApp.sshHosts()
        if (hosts.length) list.push({ separator: true })
        hosts.slice(0, 8).forEach(h => list.push({ id: "ssh:" + h.name, label: h.name, detail: h.detail ? "ssh " + h.detail : qsTr("A server, from ~/.ssh/config"),
                                                   icon: "M4 5h16v6H4z M4 13h16v6H4z M7.5 8h.01 M7.5 16h.01" }))
        const own = TerminalApp.profiles
        if (own.length) list.push({ separator: true })
        own.forEach((p, i) => list.push({ id: "profile:" + i, label: p.name, detail: p.command || qsTr("zsh"),
                                          icon: "M12 4l2.4 4.9 5.4.8-3.9 3.8.9 5.4L12 16.4l-4.8 2.5.9-5.4-3.9-3.8 5.4-.8z" }))
        list.push({ separator: true })
        list.push({ id: "editProfiles", label: qsTr("Edit Profiles…"), icon: "M4 20h4l10-10-4-4L4 16z M13.5 6.5l4 4" })
        menu.menuWidth = 320
        menu.openAt(Math.max(8, at.x - 320), at.y, list)
    }
    function openProfile(i) {
        const p = TerminalApp.profiles[i]
        if (!p) return
        const command = p.command ? ["sh", "-c", p.command] : []
        newTab(p.folder || (current ? current.workingDirectory : ""), command,
               { name: p.name, scheme: p.scheme || "", background: p.background || "", picture: p.picture || "", command: !!p.command })
    }

    // ---- commands --------------------------------------------------------------------
    function typeCommand(command) {
        closeTool(false)
        const v = current
        if (!v) return
        v.scrollToBottom()
        v.typeWithBlanks(command)    // no Enter: the person runs it; blanks wait for Tab
        v.forceActiveFocus()
    }
    function openSaveCommand() {
        closeTool(false)
        const v = current
        let text = v && v.hasSelection ? v.selectedText().split("\n")[0].trim() : ""
        if (text === "") text = TerminalApp.lastCommand()
        saveDialog.open(text)
    }
    function copyLastOutput() {
        const v = current
        const i = v ? v.lastFinishedBlock() : -1
        if (i < 0) { showToast(qsTr("No command has finished here yet")); return }
        TerminalApp.copyText(v.blockOutput(i, 20000))
        showToast(qsTr("Copied the output of “%1”").arg(String(v.blockInfo(i).command).split("\n")[0].slice(0, 60)))
    }
    function explain(view, index) {
        const info = view.blockInfo(index)
        explainCard.ask(String(info.command || ""), info.exit, view.blockOutput(index, 200))
    }

    // ---- links (F7, F8) ----------------------------------------------------------------------
    function openTarget(view, target, copy) {
        if (copy) {
            TerminalApp.copyText(target.kind === "file" ? target.uri : target.text)
            showToast(qsTr("Copied %1").arg(target.kind === "file" ? TerminalApp.displayPath(target.uri) : target.text))
            return
        }
        switch (target.kind) {
        case "url":
            // A program's own link (OSC 8) that doesn't say where it goes: where first
            if (target.text !== target.uri && target.text.indexOf(target.uri) < 0)
                confirm.ask(qsTr("Open this link?"), qsTr("It goes to %1").arg(target.uri), qsTr("Open"), () => TerminalApp.openLink(target.uri))
            else
                TerminalApp.openLink(target.uri)
            break
        case "address": TerminalApp.openLink(target.uri); break
        case "file":
            if (!TerminalApp.openFile(target.uri, target.at || 0)) showToast(qsTr("Couldn’t open %1").arg(TerminalApp.displayPath(target.uri)))
            break
        case "commit":
            if (view.atPrompt) { view.typeWithBlanks("git show " + target.uri); view.forceActiveFocus() }
            else { TerminalApp.copyText(target.uri); showToast(qsTr("Copied %1").arg(target.uri)) }
            break
        }
    }

    // ---- pasting with a look first (F10) --------------------------------------------------------
    property Item pasteView: null
    function askPaste(view, text) {
        const r = Paste.check(text, view.altScreen, (s) => qsTranslate("PasteCard", s))
        if (!r.ask) { view.pasteText(text); return }
        pasteView = view
        pasteCard.open(text, r)
    }

    // ---- menu --------------------------------------------------------------------
    function openMenu(x, y) {
        const v = current
        const many = !!currentPage && currentPage.split
        // A selected word: Zirah Dictionary's card
        const word = v && v.hasSelection ? TerminalApp.lookUpWord(v.selectedText()) : ""
        menu.menuWidth = 250
        menu.openAt(x, y, (word !== "" ? [{ id: "lookUp", label: qsTr("Look Up “%1”").arg(word) }, { separator: true }] : []).concat([
            { id: "copy", label: qsTr("Copy"), shortcut: keysOf("copy"), enabled: !!v && v.hasSelection },
            { id: "paste", label: qsTr("Paste"), shortcut: keysOf("paste") },
            { id: "selectAll", label: qsTr("Select All"), shortcut: keysOf("selectAll") },
            { id: "find", label: qsTr("Find…"), shortcut: keysOf("find") },
            { id: "copyLastOutput", label: qsTr("Copy the Last Output"), shortcut: keysOf("copyLastOutput"), enabled: !!v && v.blockCount > 0 },
            { separator: true },
            { id: "newTab", label: qsTr("New Tab"), shortcut: keysOf("newTab") },
            { id: "newWindow", label: qsTr("New Window"), shortcut: keysOf("newWindow") },
            { id: "splitRight", label: qsTr("Split Right"), shortcut: keysOf("splitRight") },
            { id: "splitDown", label: qsTr("Split Down"), shortcut: keysOf("splitDown") },
            many ? { id: "close", label: qsTr("Close This Side"), shortcut: keysOf("close") } : { separator: true, hidden: true },
            { id: "files", label: qsTr("Open in Files") },
            { separator: true },
            { id: "zoomIn", label: qsTr("Zoom In"), shortcut: keysOf("zoomIn") },
            { id: "zoomOut", label: qsTr("Zoom Out"), shortcut: keysOf("zoomOut") },
            { id: "zoomReset", label: qsTr("Actual Size"), shortcut: keysOf("zoomReset") },
            { separator: true },
            { id: "clear", label: qsTr("Clear Scrollback"), shortcut: keysOf("clear") },
            { id: "closeTab", label: qsTr("Close Tab") } ]).filter(e => !e.hidden))
    }
    // Every action (Actions.js), and the menus' own
    function run(id) {
        const v = current, p = currentPage
        if (id.startsWith("tab:") || id.startsWith("box:") || id.startsWith("ssh:") || id.startsWith("profile:")) {
            const dir = v ? v.workingDirectory : ""
            if (id === "tab:zirah") newTab("")
            else if (id.startsWith("box:")) newTab(dir, ["box", id.slice(4)])
            else if (id.startsWith("ssh:")) newTab("", ["ssh", id.slice(4)])
            else openProfile(parseInt(id.slice(8)))
            return
        }
        switch (id) {
        case "copy": if (v) v.copy(); break
        case "lookUp": if (v) TerminalApp.lookUp(v.selectedText()); break
        case "paste": if (v) v.paste(); break
        case "selectAll": if (v) v.selectAll(); break
        case "find": openFind(); break
        case "pickLink": if (currentPane && !currentPane.pickLink()) showToast(qsTr("No links, files or commits on the screen")); break
        case "copyLastOutput": copyLastOutput(); break
        case "clear": if (v) v.clearScrollback(); break
        case "newTab": newTabHere(); break
        case "newWindow": TerminalApp.newWindow(v ? v.workingDirectory : "", []); break
        case "close": closeSide(); break
        case "closeTab": closeTab(currentIndex); break
        case "closeWindow": win.close(); break
        case "nextTab": switchTab(1); break
        case "prevTab": switchTab(-1); break
        case "moveTabRight": moveTab(1); break
        case "moveTabLeft": moveTab(-1); break
        case "splitRight": split(false); break
        case "splitDown": split(true); break
        case "nextSide": if (p) p.focusStep(1); break
        case "prevSide": if (p) p.focusStep(-1); break
        case "zoomSide": if (p) p.toggleZoom(); break
        case "evenSides": if (p) p.evenOut(); break
        case "swapSide": if (p) p.swapNext(); break
        case "sideToTab": if (p) p.moveToNewTab(); break
        case "typeAll": if (p && p.split) { p.typeAll = !p.typeAll; showToast(p.typeAll ? qsTr("What you type goes to all %1 sides").arg(p.sides) : qsTr("Typing in one side again")) } break
        case "palette": toggleTool("palette"); break
        case "lastCommand": if (v) v.goToCommand(-1); break
        case "nextCommand": if (v) v.goToCommand(1); break
        case "saveCommand": openSaveCommand(); break
        case "files":
            if (v) {
                TerminalApp.openInFiles(v.workingDirectory)
                showToast(qsTr("Opened %1 in Files").arg(TerminalApp.displayPath(v.workingDirectory || TerminalApp.homePath())))
            }
            break
        case "zoomIn": zoomBy(10); break
        case "zoomOut": zoomBy(-10); break
        case "zoomReset": TerminalApp.zoom = 100; break
        case "looks": toggleTool("looks"); break
        case "settings": toggleTool("settings"); break
        case "editProfiles": settingsPage = "profiles"; toggleTool("settings"); break
        }
    }
    property string settingsPage: "looks"

    // ---- every command, for the menu button, the top bar and search (src/ui/CommandList.qml) ----
    // Built from the one table (Actions.js) with the person's own keys. F10, F1 and Alt+letters
    // stay with the program in the terminal: the card opens from its button and the top bar
    CommandList {
        id: commands
        window: win
        appName: qsTr("Terminal")
        helpAbout: "app:org.zirah.Terminal"
        menuKey: false
        closeKey: win.keysOf("closeWindow")
        fullKey: win.keysOf("fullScreen")     // the title bar's F11 and Window › Enter Full Screen
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"),
                { id: "tabs", title: qsTr("Tabs"), icon: "M3 6h7l2 3h9v10H3z" },
                { id: "sides", title: qsTr("Sides"), icon: "M4 5h16v14H4z M12 5v14" },
                { id: "commands", title: qsTr("Commands"), icon: "M5 7l4 4-4 4 M11 17h8" }]
        // Which menu each action of the table is in (closeWindow is Window › Close Window)
        readonly property var placeOf: ({
            newTab: "file", newWindow: "file", close: "file",
            nextTab: "tabs", prevTab: "tabs", moveTabRight: "tabs", moveTabLeft: "tabs",
            splitRight: "sides", splitDown: "sides", nextSide: "sides", prevSide: "sides", zoomSide: "sides",
            evenSides: "sides", swapSide: "sides", sideToTab: "sides", typeAll: "sides",
            copy: "edit", paste: "edit", selectAll: "edit", find: "edit", pickLink: "edit", copyLastOutput: "edit", clear: "edit",
            settings: "edit",
            palette: "commands", lastCommand: "commands", nextCommand: "commands", saveCommand: "commands", files: "commands",
            zoomIn: "view", zoomOut: "view", zoomReset: "view", looks: "view"
        })
        entries: () => {
            const v = win.current, p = win.currentPage
            const many = !!p && p.split
            const tabs = views.count
            const word = v && v.hasSelection ? TerminalApp.lookUpWord(v.selectedText()) : ""
            const rules = {
                copy: [!!v && v.hasSelection, qsTr("Select some text first")],
                copyLastOutput: [!!v && v.blockCount > 0, qsTr("No command has run here yet")],
                nextTab: [tabs > 1, qsTr("Only one tab is open")], prevTab: [tabs > 1, qsTr("Only one tab is open")],
                moveTabRight: [tabs > 1, qsTr("Only one tab is open")], moveTabLeft: [tabs > 1, qsTr("Only one tab is open")],
                nextSide: [many, qsTr("Split the tab first")], prevSide: [many, qsTr("Split the tab first")],
                zoomSide: [many, qsTr("Split the tab first")], evenSides: [many, qsTr("Split the tab first")],
                swapSide: [many, qsTr("Split the tab first")], sideToTab: [many, qsTr("Split the tab first")],
                typeAll: [many, qsTr("Split the tab first")],
                lastCommand: [!!v && v.blockCount > 0, qsTr("No command has run here yet")],
                nextCommand: [!!v && v.blockCount > 0, qsTr("No command has run here yet")]
            }
            const out = []
            for (const a of win.actions) {
                const menu = placeOf[a.id]
                if (!menu) continue
                const e = { id: a.id, menu: menu, label: a.name, shortcut: win.keysOf(a.id) }
                const r = rules[a.id]
                if (r) { e.enabled = r[0]; e.reason = r[1] }
                if (a.id === "typeAll") e.checked = many && p.typeAll === true
                out.push(e)
                // what isn't in the table, beside its own
                if (a.id === "newWindow") {
                    const kinds = [{ id: "tab:zirah", label: qsTr("Zirah") }]
                    for (const b of (BoxFolders.boxes || []).slice(0, 8)) kinds.push({ id: "box:" + b.name, label: b.name })
                    for (const h of TerminalApp.sshHosts().slice(0, 8)) kinds.push({ id: "ssh:" + h.name, label: h.name })
                    TerminalApp.profiles.forEach((pr, i) => kinds.push({ id: "profile:" + i, label: pr.name }))
                    kinds.push({ separator: true }, { id: "editProfiles", label: qsTr("Edit Profiles…") })
                    out.push({ id: "newTabWith", menu: "file", label: qsTr("New Tab With"), submenu: kinds, words: qsTr("box server ssh profile") },
                             { separator: true, menu: "file" })
                }
                if (a.id === "close") out.push({ id: "closeTab", menu: "file", label: qsTr("Close Tab") })
                if (a.id === "copyLastOutput" && word !== "") out.push({ id: "lookUp", menu: "edit", label: qsTr("Look Up “%1”").arg(word) })
                if (a.id === "clear" || a.id === "selectAll") out.push({ separator: true, menu: "edit" })
                if (a.id === "zoomReset") out.push({ separator: true, menu: "view" })
                if (a.id === "zoomSide" || a.id === "nextCommand") out.push({ separator: true, menu: menu })
            }
            return out
        }
        onTriggered: (id) => win.run(id)
    }

    // The keys, from the one table (Settings › Keys can change them)
    Instantiator {
        model: win.actions
        delegate: Shortcut {
            required property var modelData
            // Full screen is the title bar's (its key is commands.fullKey): one Shortcut, not two that clash
            sequences: modelData.id === "fullScreen" ? [] : Actions.keysOf(modelData, win.keyOverrides)
            enabled: sequences.length > 0 && !confirm.visible && !saveDialog.visible && !pasteCard.visible && win.openTool !== "settings"
                     && (win.openTool !== "palette" || modelData.id === "palette")
            onActivated: win.run(modelData.id)
        }
    }

    // A title-bar button: a line icon, with its name (and keys) after a moment's pointing
    component ToolButton: Rectangle {
        id: tb
        property string path: ""
        property string tip: ""
        property string keys: ""
        property bool on: false
        signal clicked()
        readonly property color ink: titleBar.ink
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        // (as high as the slim row allows)
        width: 28; height: titleBar.controlHeight
        radius: win.t.appRadius > 0 ? 6 : 0
        color: on ? Qt.rgba(ink.r, ink.g, ink.b, 0.2) : tbMouse.containsMouse ? Qt.rgba(ink.r, ink.g, ink.b, 0.12) : "transparent"
        border.width: on && win.t.style === "mono" ? 1 : 0
        border.color: ink
        Accessible.role: Accessible.Button
        Accessible.name: tip
        Accessible.checked: on
        PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 1.9; path: tb.path; color: tb.ink }
        MouseArea { id: tbMouse; anchors.fill: parent; hoverEnabled: true; onClicked: tb.clicked() }
        HoverTip { target: tb; hovered: tbMouse.containsMouse && win.openTool === ""; text: tb.keys !== "" ? tb.tip + " (" + tb.keys + ")" : tb.tip }
    }

    // A button on the Find bar: a line icon, or a few letters without one
    component FindButton: Rectangle {
        id: fb
        property string path: ""
        property string letters: ""
        property string label: ""
        property string keys: ""             // while typing in Find
        property bool on: false
        signal clicked()
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        width: 28; height: 28
        radius: win.t.appRadius > 0 ? 6 : 0
        color: on ? win.t.cSelBg : fbMouse.containsMouse ? win.t.hover : "transparent"
        PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.2; path: fb.path; color: fb.on ? win.t.cSelText : win.t.text; visible: fb.path !== "" }
        Text {
            anchors.centerIn: parent; visible: fb.path === ""
            text: fb.letters; color: fb.on ? win.t.cSelText : win.t.text
            font.family: fb.letters === ".*" ? win.t.monoFont : win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
            font.underline: fb.letters === "ab"
        }
        MouseArea { id: fbMouse; anchors.fill: parent; hoverEnabled: true; onClicked: fb.clicked() }
        HoverTip { target: fb; hovered: fbMouse.containsMouse; text: fb.keys !== "" ? fb.label + " (" + fb.keys + ")" : fb.label }
        Accessible.role: Accessible.Button
        Accessible.name: label
        Accessible.checked: on
    }

    // Each side's panes have the window as owner, so a side can move to another tab
    Item { id: paneOwner; visible: false }

    // ---- a side: one terminal, with its header, marks, cards and overlays ---------------------
    Component {
        id: paneComponent
        Item {
            id: pane
            property Item tab: null
            property string startDir: ""
            property var startCmd: []
            // Started with a command of its own (a shell inside a box, a server, a profile's program)
            readonly property bool own: startCmd.length > 0
            readonly property alias view: term
            readonly property var look: tab ? tab.look : win.look
            readonly property bool focusedSide: !!tab && tab.focused === pane
            readonly property bool dimmed: !!tab && tab.split && !tab.zoomed && !focusedSide
            readonly property bool headed: !!tab && tab.split
            function pickLink() { return hints.start() }
            function begin() {
                if (!term.start(startDir, startCmd)) {
                    if (tab) tab.removePane(pane, true)
                    return
                }
                if (tab && tab.visible && tab.focused === pane) win.focusCurrent()
            }

            PaneHeader {
                id: header
                visible: pane.headed
                width: parent.width
                height: visible ? 24 : 0
                view: term
                look: pane.look
                focused: pane.focusedSide
                zoomed: !!pane.tab && pane.tab.zoomed === pane
                program: fgProgram.name
                closeKeys: win.keysOf("close")
                onClicked: term.forceActiveFocus()
                onCloseClicked: { term.forceActiveFocus(); win.closeSide() }
            }
            // What runs in it, for the header (looked at now and then while it's split)
            QtObject {
                id: fgProgram
                property string name: ""
            }
            Timer {
                interval: 1500; repeat: true; triggeredOnStart: true
                running: pane.headed && pane.visible
                onTriggered: fgProgram.name = term.busy() ? term.foregroundName() : ""
            }

            Item {
                id: body
                anchors.top: header.bottom
                anchors.bottom: parent.bottom
                width: parent.width
                clip: true

                TerminalView {
                    id: term
                    anchors.fill: parent
                    anchors.rightMargin: 10   // room for the scroll bar
                    fillBackground: false
                    monochrome: Theme.name === "Mono" && !pane.look.scheme
                    background: pane.look.bg
                    foreground: pane.look.fg
                    palette: pane.look.palette
                    cursorColor: TerminalApp.cursorColour !== "" ? TerminalApp.cursorColour : pane.look.cursor
                    cursorText: pane.look.cursorText
                    cursorShape: TerminalApp.cursorShape !== "" ? TerminalApp.cursorShape : pane.look.cursorShape
                    cursorBlink: TerminalApp.cursorBlink
                    scrollbackLimit: TerminalApp.scrollbackLines
                    selectionColor: pane.look.selection
                    selectionText: pane.look.selectionText !== "" ? pane.look.selectionText : "transparent"   // transparent: keep the text's colours
                    fontFamily: TerminalApp.fontFamily !== "" ? TerminalApp.fontFamily : win.t.monoFont
                    fontSize: TerminalApp.fontSize > 0 ? Math.round(TerminalApp.fontSize * TerminalApp.zoom / 100)
                                                       : Math.round(pane.look.size * TerminalApp.zoom / 100 * Theme.textScale)
                    fontWeight: TerminalApp.fontWeight
                    letterSpacing: TerminalApp.letterSpacing
                    ligatures: TerminalApp.ligatures
                    boldBright: TerminalApp.boldBright
                    lineHeight: TerminalApp.lineSpacing > 0 ? TerminalApp.lineSpacing : pane.look.lineHeight
                    padding: 12
                    windowKeys: win.windowKeys
                    broadcast: !!pane.tab && pane.tab.typeAll && pane.tab.split
                    clickMoves: TerminalApp.clickMoves
                    askPaste: TerminalApp.pasteAsk
                    copyOnSelect: TerminalApp.copyOnSelect
                    onActiveFocusChanged: if (activeFocus && pane.tab) pane.tab.focused = pane
                    // The shell starts once the side has its size (it learns its width from it)
                    Component.onCompleted: Qt.callLater(pane.begin)
                    onFinished: if (pane.tab) pane.tab.removePane(pane, true)
                    onBell: {
                        if (TerminalApp.bell === "flash") bellFlash.restart()
                        else if (TerminalApp.bell === "sound") TerminalApp.ringBell()
                        if (pane.tab && (pane.tab !== win.currentPage || !win.active)) pane.tab.rang = true
                    }
                    onWorkingDirectoryChanged: win.saveSoon()
                    onKeyTyped: (key, mods, text) => { if (pane.tab) pane.tab.typed(pane, key, mods, text) }
                    onPasteRequested: (text) => win.askPaste(term, text)
                    onLinkActivated: (text, kind, uri) => {
                        const line = kind === "file" ? /:(\d+)$/.exec(text) : null
                        win.openTarget(term, { text: text, kind: kind, uri: uri, at: line ? parseInt(line[1]) : 0 }, false)
                    }
                    onCommandFinished: (index, code, ms) => win.commandEnded(pane, index, code, ms)
                    onProgressChanged: { if (pane.tab) pane.tab.refreshState(); win.updateProgress() }
                }

                CursorGlide {
                    view: term
                    colour: term.cursorColor
                    on: TerminalApp.cursorGlide
                }

                // Command blocks: the command kept at the top, the buttons of the one under the pointer
                StickyHeader {
                    view: term
                    look: pane.look
                    width: parent.width - 10
                    z: 3
                }
                BlockBar {
                    view: term
                    z: 4
                    onCopyOutput: (i) => {
                        TerminalApp.copyText(term.blockOutput(i, 20000))
                        win.showToast(qsTr("Copied the output"))
                    }
                    onCopyCommand: (i) => {
                        TerminalApp.copyText(String(term.blockInfo(i).command || ""))
                        win.showToast(qsTr("Copied the command"))
                    }
                    onTypeAgain: (i) => {
                        if (!term.atPrompt) { win.showToast(qsTr("Wait for the prompt first")); return }
                        term.scrollToBottom()
                        term.typeWithBlanks(String(term.blockInfo(i).command || "").replace(/\n/g, " "))
                        term.forceActiveFocus()
                    }
                    onExplain: (i) => win.explain(term, i)
                    onFindIn: (i) => { term.forceActiveFocus(); win.openFind(i) }
                }

                // Links with letters (Ctrl+Shift+O)
                LinkHints {
                    id: hints
                    view: term
                    anchors.fill: term
                    z: 5
                    onPicked: (target, copy) => win.openTarget(term, target, copy)
                    onFinished: term.forceActiveFocus()
                }

                // Scroll position, when there is history to scroll, with Find's
                // matches and each command's mark beside it
                Item {
                    id: scrollTrack
                    readonly property int total: term.scrollback + term.rows
                    property var marks: []
                    property var blocks: []
                    function updateMarks() { marks = term.matchCount > 0 ? term.matchFractions() : [] }
                    function updateBlocks() { blocks = term.blockCount > 0 && term.scrollback > 0 ? term.blockFractions() : [] }
                    Connections {
                        target: term
                        function onMatchesChanged() { scrollTrack.updateMarks() }
                        function onScrollChanged() { if (term.matchCount > 0) scrollTrack.updateMarks(); scrollTrack.updateBlocks() }
                        function onBlocksChanged() { scrollTrack.updateBlocks() }
                    }
                    visible: term.scrollback > 0
                    anchors.right: parent.right; anchors.rightMargin: 2
                    anchors.top: parent.top; anchors.topMargin: 4
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                    width: 8
                    Rectangle {
                        readonly property real len: Math.max(24, scrollTrack.height * term.rows / Math.max(1, scrollTrack.total))
                        readonly property real travel: scrollTrack.height - len
                        width: parent.width
                        height: len
                        y: term.scrollback > 0 ? travel * (1 - term.scrollOffset / term.scrollback) : travel
                        radius: win.t.appRadius > 0 ? width / 2 : 0
                        color: pane.look.fg
                        opacity: dragArea.pressed || dragArea.containsMouse ? 0.55 : 0.25
                    }
                    Repeater {
                        model: scrollTrack.blocks
                        Rectangle {
                            required property var modelData
                            x: -4; width: 3; height: 3
                            y: Math.min(scrollTrack.height - height, modelData.at * scrollTrack.height)
                            radius: win.t.appRadius > 0 ? 1.5 : 0
                            color: win.t.style === "mono" ? pane.look.fg : modelData.kind === "bad" ? "#DC2626" : modelData.kind === "run" ? "#2563EB" : "#16A34A"
                        }
                    }
                    Repeater {
                        model: scrollTrack.marks
                        Rectangle {
                            required property var modelData
                            x: -1; width: scrollTrack.width + 2; height: modelData.current ? 4 : 3
                            y: Math.min(scrollTrack.height - height, modelData.at * scrollTrack.height)
                            radius: 1
                            color: modelData.current ? "#FF9E4F" : "#F5CE7A"
                        }
                    }
                    MouseArea {
                        id: dragArea
                        anchors.fill: parent
                        hoverEnabled: true
                        function scrollTo(y) {
                            const frac = Math.max(0, Math.min(1, y / height))
                            term.scrollOffset = Math.round((1 - frac) * term.scrollback)
                        }
                        onPressed: (e) => scrollTo(e.y)
                        onPositionChanged: (e) => { if (pressed) scrollTo(e.y) }
                    }
                }

                // The sides not being typed in, dimmed (Settings › Behaviour)
                Rectangle {
                    anchors.fill: parent
                    color: pane.look.bg
                    opacity: pane.dimmed && TerminalApp.dimSides && win.t.style !== "mono" ? 0.36 : 0
                    visible: opacity > 0
                    Behavior on opacity { NumberAnimation { duration: Theme.durFast } }
                }

                // Root (F5): a red edge and a badge, while the program in front runs as root
                readonly property bool asRoot: term.root !== "" && TerminalApp.rootTint
                Rectangle {
                    anchors.fill: parent
                    visible: body.asRoot
                    color: "transparent"
                    border.width: win.t.style === "mono" ? 3 : 2
                    border.color: win.t.style === "mono" ? pane.look.fg : Qt.rgba(0.86, 0.15, 0.15, 0.85)
                }
                Rectangle {
                    visible: body.asRoot
                    anchors.right: parent.right; anchors.rightMargin: 18
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 14
                    z: 6
                    width: rootRow.implicitWidth + 20; height: 28
                    radius: win.t.appRadius > 0 ? 14 : 0
                    color: win.t.style === "mono" ? pane.look.fg : "#DC2626"
                    border.width: win.t.style === "mono" ? 2 : 0
                    border.color: pane.look.bg
                    Row {
                        id: rootRow
                        anchors.centerIn: parent
                        spacing: 7
                        PathIcon {
                            anchors.verticalCenter: parent.verticalCenter
                            size: 15; lineWidth: 2.2
                            color: win.t.style === "mono" ? pane.look.bg : "white"
                            path: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M12 8v5 M12 16v0.1"
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: term.root === "here" ? qsTr("You are root") : qsTr("You are root on %1").arg(term.root)
                            color: win.t.style === "mono" ? pane.look.bg : "white"
                            font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        }
                    }
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: term.root === "here" ? qsTr("You are root") : qsTr("You are root on %1").arg(term.root)
                }

                // A soft flash for the bell
                Rectangle {
                    anchors.fill: parent
                    color: pane.look.fg
                    opacity: 0
                    SequentialAnimation on opacity {
                        id: bellFlash
                        running: false
                        NumberAnimation { to: 0.08; duration: 60 }
                        NumberAnimation { to: 0; duration: 160 }
                    }
                }
            }
        }
    }

    // ---- window --------------------------------------------------------------------
    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            commands: commands
            z: fullScreen ? 50 : 5    // its tooltips over the page
            width: parent.width
            title: win.title
            titleSlides: true
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)

            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                // Which Linux box answers in this folder (Lockers' boxes; not there without one)
                Rectangle {
                    id: boxButton
                    readonly property var here: BoxFolders.boxes ? BoxFolders.here(win.current ? win.current.workingDirectory : "") : ({})
                    readonly property string box: here.box || ""
                    readonly property bool on: win.openTool === "box"
                    readonly property color ink: titleBar.ink
                    // (a tab that is a shell inside a box, or another program, has no folder to choose for)
                    visible: BoxFolders.boxes.length > 0 && !(win.currentPane && win.currentPane.own)
                    anchors.verticalCenter: parent.verticalCenter
                    width: boxRow.implicitWidth + 16; height: titleBar.controlHeight
                    radius: win.t.appRadius > 0 ? 6 : 0
                    color: on ? Qt.rgba(ink.r, ink.g, ink.b, 0.2) : boxMouse.containsMouse ? Qt.rgba(ink.r, ink.g, ink.b, 0.12) : "transparent"
                    border.width: on && win.t.style === "mono" ? 1 : 0
                    border.color: ink
                    Accessible.role: Accessible.Button
                    Accessible.name: box ? qsTr("This folder uses %1").arg(box) : qsTr("Box for this folder: as usual")
                    Row {
                        id: boxRow
                        x: 8
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        PathIcon {
                            visible: boxButton.box === ""
                            anchors.verticalCenter: parent.verticalCenter
                            size: 17; lineWidth: 1.9; color: boxButton.ink
                            path: "M12 3l8 4.2v9.6L12 21l-8-4.2V7.2z M4 7.2l8 4.3l8-4.3 M12 11.5V21"
                        }
                        BoxTile {
                            visible: boxButton.box !== ""
                            anchors.verticalCenter: parent.verticalCenter
                            size: 18; letter: boxButton.here.letter || "?"; hue: boxButton.here.hue || "#475569"
                        }
                        Text {
                            visible: frame.width > 640
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, 150); elide: Text.ElideRight
                            text: boxButton.box || qsTr("As usual")
                            color: boxButton.ink
                            font.family: win.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        }
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.6; path: "M6 9.5l6 6l6-6"; color: boxButton.ink }
                    }
                    MouseArea { id: boxMouse; anchors.fill: parent; hoverEnabled: true; onClicked: win.toggleTool("box") }
                    HoverTip { target: boxButton; hovered: boxMouse.containsMouse && win.openTool === ""; text: qsTr("The Linux box this folder uses") }
                }
                ToolButton {
                    tip: qsTr("Find"); keys: win.keysOf("find"); on: win.findOpen
                    path: "M16.5 10.5a6 6 0 1 1-12 0a6 6 0 1 1 12 0 M15 15l5 5"
                    onClicked: win.findOpen ? win.closeFind() : win.openFind()
                }
                ToolButton {
                    id: splitButton
                    tip: qsTr("Split"); keys: win.keysOf("splitRight"); on: !!win.currentPage && win.currentPage.split
                    path: "M5.5 4.5h13a2 2 0 0 1 2 2v11a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2v-11a2 2 0 0 1 2-2z M12 4.5v15"
                    onClicked: win.openSplitMenu()
                }
                ToolButton {
                    id: commandsButton
                    tip: qsTr("Commands"); keys: win.keysOf("palette"); on: win.openTool === "palette"
                    path: "M5 7l4 4-4 4 M11 17h8 M14 7h5"
                    onClicked: win.toggleTool("palette")
                }
                // (in a narrow window Open in Files and Looks go; both are in the menus)
                ToolButton {
                    visible: frame.width >= 480
                    tip: qsTr("Open in Files")
                    path: "M3.5 7.5a2 2 0 0 1 2-2h4l2 2h7a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2z"
                    onClicked: win.run("files")
                }
                Rectangle {
                    visible: frame.width >= 480
                    anchors.verticalCenter: parent.verticalCenter
                    width: 9; height: 18; color: "transparent"
                    Rectangle {
                        anchors.centerIn: parent; width: 1; height: parent.height
                        color: titleBar.ink; opacity: 0.25
                    }
                }
                ToolButton {
                    visible: frame.width >= 480 || win.openTool === "looks"
                    tip: qsTr("Looks", "the terminal's colours, background and font"); on: win.openTool === "looks"
                    path: "M12 3.5a8.5 8.5 0 1 0 0 17c1.2 0 1.8-0.8 1.8-1.7c0-1.3-1-1.6-1-2.6c0-0.9 0.7-1.5 1.6-1.5H17a3.5 3.5 0 0 0 3.5-3.5c0-4.3-3.8-7.7-8.5-7.7z M8.8 11a1 1 0 1 1-2 0a1 1 0 1 1 2 0 M11.5 7.5a1 1 0 1 1-2 0a1 1 0 1 1 2 0 M16 7.8a1 1 0 1 1-2 0a1 1 0 1 1 2 0"
                    onClicked: win.toggleTool("looks")
                }
                ToolButton {
                    id: settingsButton
                    tip: qsTr("Settings"); keys: win.keysOf("settings"); on: win.openTool === "settings"
                    path: "M4 7h10 M18 7h2 M4 17h4 M12 17h8 M18 7a2 2 0 1 1-4 0a2 2 0 1 1 4 0 M12 17a2 2 0 1 1-4 0a2 2 0 1 1 4 0"
                    onClicked: { win.settingsPage = "looks"; win.toggleTool("settings") }
                }
                // New tab: the plus opens one; the arrow beside it, the profiles
                Rectangle {
                    id: newTabButton
                    readonly property color ink: titleBar.ink
                    anchors.verticalCenter: parent.verticalCenter
                    width: 44; height: titleBar.controlHeight
                    radius: win.t.appRadius > 0 ? 6 : 0
                    color: menu.visible && menu.menuWidth === 320 ? Qt.rgba(ink.r, ink.g, ink.b, 0.2)
                         : (plusMouse.containsMouse || caretMouse.containsMouse) ? Qt.rgba(ink.r, ink.g, ink.b, 0.12) : "transparent"
                    PathIcon { x: 5; anchors.verticalCenter: parent.verticalCenter; size: 17; lineWidth: 1.9; path: "M12 5v14 M5 12h14"; color: newTabButton.ink }
                    PathIcon { x: 28; anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.6; path: "M6 9.5l6 6l6-6"; color: newTabButton.ink }
                    MouseArea {
                        id: plusMouse
                        width: 27; height: parent.height
                        hoverEnabled: true
                        onClicked: win.run("newTab")
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("New Tab")
                    }
                    HoverTip { target: plusMouse; hovered: plusMouse.containsMouse && win.openTool === ""; commands: commands; command: "newTab"; text: qsTr("New Tab") }
                    MouseArea {
                        id: caretMouse
                        x: 27; width: parent.width - 27; height: parent.height
                        hoverEnabled: true
                        onClicked: win.openNewTabMenu()
                        Accessible.role: Accessible.ButtonMenu
                        Accessible.name: qsTr("New tab with a profile")
                    }
                    HoverTip { target: caretMouse; hovered: caretMouse.containsMouse && win.openTool === "" && !menu.visible; text: qsTr("New tab with a profile") }
                }
            }
        }

        // The terminal's panel: the page in its own colour, edge to edge
        Panel {
            id: sheet
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: parent.width - 2 * frame.gap; height: parent.height - y - frame.gap

            Rectangle {
                id: pageFill
                anchors.fill: parent
                radius: Math.max(0, win.t.panelRadius - 1)
                color: win.pageColor
                // Gradient: the page's colour, warming towards the bottom
                gradient: win.background === "gradient" ? pageGradient : null
                Gradient {
                    id: pageGradient
                    orientation: Gradient.Vertical
                    GradientStop { position: 0; color: win.look.bg }
                    // (as Looks › Background's Gradient tile draws it: the scheme's magenta, 35%)
                    GradientStop {
                        position: 1
                        color: {
                            const a = Qt.color(win.look.bg), b = Qt.color(win.look.palette ? win.look.palette[5] : Theme.c.accent)
                            return Qt.rgba(a.r + (b.r - a.r) * 0.35, a.g + (b.g - a.g) * 0.35, a.b + (b.b - a.b) * 0.35, 1)
                        }
                    }
                }
            }
            // The wallpaper or a picture, faded where it would make text hard to read (SchemeTools)
            Item {
                id: pictureLayer
                anchors.fill: parent
                visible: win.picturePath !== "" && pictureImage.status === Image.Ready
                layer.enabled: visible && pageFill.radius > 0
                layer.effect: MultiEffect {
                    maskEnabled: true
                    maskSource: pictureMask
                    maskThresholdMin: 0.5
                    maskSpreadAtMin: 1.0
                }
                Image {
                    id: pictureImage
                    anchors.fill: parent
                    fillMode: TerminalApp.pictureFit === "tile" ? Image.Tile : Image.Stretch
                    asynchronous: true
                    cache: false
                    smooth: true
                }
            }
            Rectangle {
                id: pictureMask
                anchors.fill: parent
                radius: pageFill.radius
                visible: false
                layer.enabled: true
            }
            Timer {
                id: prepareSoon
                interval: 220
                onTriggered: win.preparePicture()
            }
            TabStrip {
                id: strip
                width: parent.width
                visible: tabs.count > 1
                height: visible ? 36 : 0
                model: tabs
                views: views
                currentIndex: win.currentIndex
                pageColor: win.look.bg
                pageText: win.look.fg
                palette: win.look.palette
                onSelected: (i) => { win.currentIndex = i; win.focusCurrent() }
                onCloseRequested: (i) => win.closeTab(i)
            }

            // The tabs; only the current one shows
            Item {
                id: page
                anchors.top: strip.bottom
                anchors.bottom: parent.bottom
                width: parent.width

                // Right click (programs that use the mouse get it themselves)
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton
                    onPressed: (e) => {
                        win.focusCurrent()
                        const p = mapToItem(frame, e.x, e.y)
                        win.openMenu(p.x, p.y)
                    }
                }

                Repeater {
                    id: views
                    model: tabs
                    // A tab: its sides, laid out from a tree of splits ({pane} or
                    // {vertical, ratio, a, b}), with a line to drag between each two
                    delegate: Item {
                        id: tabPage
                        required property int index
                        required property int uid
                        required property string dir
                        required property string cmd
                        required property string prof
                        required property string lay
                        anchors.fill: parent
                        visible: index === win.currentIndex
                        readonly property var profile: JSON.parse(prof || "{}")
                        property var tree: null
                        property var paneList: []
                        property Item focused: null         // the side last typed in
                        property Item zoomed: null
                        property bool typeAll: false
                        property var dividers: []
                        property bool rang: false            // the bell, while you weren't looking
                        property int lastExit: -1
                        readonly property int sides: paneList.length
                        readonly property bool split: sides > 1
                        readonly property var look: win.lookOf(tabPage)
                        readonly property string background: win.backgroundOf(tabPage)
                        readonly property var view: focused ? focused.view : null
                        readonly property string title: view ? view.title : ""
                        readonly property string workingDirectory: view ? view.workingDirectory : ""
                        readonly property string label: {
                            const d = workingDirectory
                            if (profile.name) return profile.name
                            if (!d) return "~"
                            const shown = TerminalApp.displayPath(d)
                            return shown === "~" ? "~" : shown.split("/").filter(s => s !== "").pop() || "/"
                        }
                        // Any side as root; the furthest-behind progress
                        property string root: ""
                        property int progress: -1
                        property string progressState: ""
                        property bool running: false
                        function refreshState() {
                            let r = "", pr = -1, st = "", run = false
                            for (const p of paneList) {
                                if (!p) continue
                                if (p.view.root !== "" && r === "") r = p.view.root
                                if (p.view.progress >= 0 && (pr < 0 || p.view.progress < pr)) { pr = p.view.progress; st = p.view.progressState }
                                if (p.view.blockCount > 0 && !p.view.atPrompt && !p.view.altScreen) run = true
                            }
                            root = r; progress = pr; progressState = st; running = run
                        }
                        Timer { interval: 700; repeat: true; running: true; onTriggered: tabPage.refreshState() }
                        onVisibleChanged: if (visible) { rang = false; refreshState() }

                        function busy() { return busyNames().length > 0 }
                        function busyNames() {
                            const names = []
                            for (const p of paneList) if (p && p.view.busy()) names.push(p.view.foregroundName())
                            return names
                        }
                        function foregroundName() { const n = busyNames(); return n.length ? n[0] : "" }

                        // ---- the tree of sides
                        function makePane(directory, command) {
                            // (a repair shop's new side opens in the shop's box: TerminalApp.shopBox)
                            const cmd = command && command.length ? command : TerminalApp.shopBox ? TerminalApp.shopCommand : []
                            const p = paneComponent.createObject(paneOwner, { tab: tabPage, startDir: directory || "", startCmd: cmd })
                            p.parent = paneArea
                            return p
                        }
                        function leaves(node) { return !node ? [] : node.pane ? [node.pane] : leaves(node.a).concat(leaves(node.b)) }
                        function relist() {
                            paneList = leaves(tree)
                            if (zoomed && paneList.indexOf(zoomed) < 0) zoomed = null
                            if (!focused || paneList.indexOf(focused) < 0) focused = paneList.length ? paneList[0] : null
                            layout()
                            refreshState()
                            win.saveSoon()
                        }
                        function replaceLeaf(node, pane, make) {
                            if (!node) return node
                            if (node.pane) return node.pane === pane ? make(node) : node
                            return { vertical: node.vertical, ratio: node.ratio, a: replaceLeaf(node.a, pane, make), b: replaceLeaf(node.b, pane, make) }
                        }
                        function withoutLeaf(node, pane) {
                            if (!node || node.pane === pane) return null
                            if (node.pane) return node
                            const a = withoutLeaf(node.a, pane), b = withoutLeaf(node.b, pane)
                            if (!a) return b
                            if (!b) return a
                            return { vertical: node.vertical, ratio: node.ratio, a: a, b: b }
                        }
                        function splitFocused(vertical, directory) {
                            const at = focused
                            if (!at) return
                            if (sides >= 8) { win.showToast(qsTr("Eight sides are the most a tab can have")); return }
                            zoomed = null
                            const fresh = makePane(directory, [])
                            tree = replaceLeaf(tree, at, (leaf) => ({ vertical: vertical, ratio: 0.5, a: leaf, b: { pane: fresh } }))
                            relist()
                            focused = fresh            // its shell takes the keys once it starts
                        }
                        // A side gone (its shell ended, or closed): the side beside it takes its room
                        function removePane(p, destroyIt) {
                            if (paneList.indexOf(p) < 0) return
                            const i = paneList.indexOf(p)
                            tree = withoutLeaf(tree, p)
                            if (focused === p) focused = null
                            if (destroyIt) { p.view.terminate(); p.destroy() }
                            if (!tree) { paneList = []; win.removeTab(win.indexOfUid(uid)); return }
                            relist()
                            if (paneList.length) focused = paneList[Math.max(0, Math.min(i, paneList.length) - 1)]
                            if (visible) Qt.callLater(win.focusCurrent)
                        }
                        function destroyPanes() {
                            for (const p of paneList) if (p) { p.view.terminate(); p.destroy() }
                            paneList = []
                            tree = null
                        }
                        function focusStep(step) {
                            if (!split) return
                            const i = paneList.indexOf(focused)
                            const next = paneList[(i + step + paneList.length) % paneList.length]
                            if (zoomed) zoomed = next
                            next.view.forceActiveFocus()
                            layout()
                        }
                        function toggleZoom() { if (split) { zoomed = zoomed ? null : focused; layout() } }
                        function evenOut() {
                            const even = (node) => {
                                if (!node || node.pane) return node
                                const na = leaves(node.a).length, nb = leaves(node.b).length
                                return { vertical: node.vertical, ratio: na / (na + nb), a: even(node.a), b: even(node.b) }
                            }
                            tree = even(tree)
                            layout()
                        }
                        function swapNext() {
                            if (!split) return
                            const a = focused, b = paneList[(paneList.indexOf(a) + 1) % paneList.length]
                            const swap = (node) => !node ? node : node.pane ? { pane: node.pane === a ? b : node.pane === b ? a : node.pane }
                                                                : { vertical: node.vertical, ratio: node.ratio, a: swap(node.a), b: swap(node.b) }
                            tree = swap(tree)
                            relist()
                        }
                        function moveToNewTab() {
                            if (!split || !focused) return
                            const p = focused
                            tree = withoutLeaf(tree, p)
                            focused = null
                            relist()
                            win.newTab("", [], profile, { adopt: p })
                        }
                        function typed(from, key, mods, text) {
                            if (!typeAll || !split) return
                            for (const p of paneList) if (p !== from) p.view.typeKey(key, mods, text)
                        }
                        // The sides and their folders, for next time (null: nothing to keep)
                        function layoutState() {
                            const save = (node) => {
                                if (!node) return null
                                if (node.pane) return node.pane.own ? null : { dir: node.pane.view.workingDirectory }
                                const a = save(node.a), b = save(node.b)
                                if (!a) return b
                                if (!b) return a
                                return { v: node.vertical, r: node.ratio, a: a, b: b }
                            }
                            return save(tree)
                        }
                        function build(saved) {
                            if (!saved) return null
                            if (saved.dir !== undefined) return { pane: makePane(saved.dir, []) }
                            return { vertical: !!saved.v, ratio: Math.max(0.1, Math.min(0.9, saved.r || 0.5)), a: build(saved.a), b: build(saved.b) }
                        }

                        // Each side's place, and the lines between them
                        function layout() {
                            if (!tree) { dividers = []; return }
                            const lines = []
                            const place = (node, x, y, w, h) => {
                                if (node.pane) {
                                    const shown = !zoomed || zoomed === node.pane
                                    node.pane.visible = shown
                                    if (shown && !zoomed) { node.pane.x = x; node.pane.y = y; node.pane.width = w; node.pane.height = h }
                                    return
                                }
                                const whole = node.vertical ? h : w
                                const cut = Math.round(whole * node.ratio)
                                if (node.vertical) { place(node.a, x, y, w, cut); place(node.b, x, y + cut + 1, w, h - cut - 1) }
                                else { place(node.a, x, y, cut, h); place(node.b, x + cut + 1, y, w - cut - 1, h) }
                                lines.push({ node: node, x: node.vertical ? x : x + cut, y: node.vertical ? y + cut : y,
                                             w: node.vertical ? w : 1, h: node.vertical ? 1 : h, ox: x, oy: y, whole: whole })
                            }
                            place(tree, 0, 0, paneArea.width, paneArea.height)
                            if (zoomed) { zoomed.x = 0; zoomed.y = 0; zoomed.width = paneArea.width; zoomed.height = paneArea.height }
                            dividers = zoomed ? [] : lines
                        }

                        Item {
                            id: paneArea
                            anchors.fill: parent
                            onWidthChanged: tabPage.layout()
                            onHeightChanged: tabPage.layout()
                        }
                        Component.onCompleted: {
                            const adopt = win.adoptions[uid]
                            if (adopt) {
                                delete win.adoptions[uid]
                                adopt.tab = tabPage
                                adopt.parent = paneArea
                                adopt.visible = true
                                tree = { pane: adopt }
                            } else if (lay !== "") {
                                tree = build(JSON.parse(lay))
                            }
                            if (!tree) tree = { pane: makePane(dir, JSON.parse(cmd)) }
                            relist()
                            if (adopt) { focused = adopt; Qt.callLater(win.focusCurrent) }
                        }

                        // The lines between the sides, to drag
                        Repeater {
                            model: tabPage.dividers.length
                            Rectangle {
                                required property int index
                                readonly property var d: tabPage.dividers[index] || ({ x: 0, y: 0, w: 0, h: 0, node: {} })
                                x: d.x; y: d.y; width: d.w; height: d.h
                                z: 2
                                color: tabPage.look.fg
                                opacity: divider.pressed || divider.containsMouse ? 0.45 : 0.18
                                MouseArea {
                                    id: divider
                                    readonly property bool across: !!parent.d.node.vertical
                                    anchors.centerIn: parent
                                    width: across ? parent.width : 9
                                    height: across ? 9 : parent.height
                                    hoverEnabled: true
                                    cursorShape: across ? Qt.SplitVCursor : Qt.SplitHCursor
                                    onPositionChanged: (e) => {
                                        if (!pressed) return
                                        const d = parent.d
                                        const p = mapToItem(paneArea, e.x, e.y)
                                        const at = across ? p.y - d.oy : p.x - d.ox
                                        const least = Math.min(0.45, 90 / Math.max(1, d.whole))
                                        d.node.ratio = Math.max(least, Math.min(1 - least, at / Math.max(1, d.whole)))
                                        tabPage.layout()
                                    }
                                    onReleased: win.saveSoon()
                                    onDoubleClicked: { parent.d.node.ratio = 0.5; tabPage.layout() }
                                    Accessible.role: Accessible.Separator
                                    Accessible.name: qsTr("Drag to resize the sides")
                                }
                            }
                        }
                    }
                }

                // Find: over the page's top right corner
                Glass {
                    id: findBar
                    kind: "menu"
                    visible: win.findOpen
                    z: 20
                    anchors.right: parent.right; anchors.rightMargin: 18
                    y: 8
                    width: Math.min(500, page.width - 36)
                    height: win.findBlock >= 0 ? 66 : 38
                    readonly property var v: win.current
                    Accessible.role: Accessible.ToolBar
                    Accessible.name: qsTr("Find")

                    Row {
                        id: findRow
                        y: 5
                        x: 8
                        spacing: 4
                        Rectangle {
                            id: findField
                            anchors.verticalCenter: parent.verticalCenter
                            width: findBar.width - 8 - countText.width - 6 * 28 - 8 * 4
                            height: 28
                            radius: win.t.appRadius > 0 ? 6 : 0
                            color: Theme.c.fieldBg
                            border.width: 1
                            border.color: findBar.v && findBar.v.findError ? Theme.c.bad : findInput.activeFocus ? Theme.c.accent : Theme.c.fieldBorder
                            PathIcon {
                                x: 8; anchors.verticalCenter: parent.verticalCenter
                                size: 14; lineWidth: 2; color: Theme.c.muted
                                path: "M16.5 10.5a6 6 0 1 1-12 0a6 6 0 1 1 12 0 M15 15l5 5"
                            }
                            TextInput {
                                id: findInput
                                x: 28; width: parent.width - 34
                                anchors.verticalCenter: parent.verticalCenter
                                clip: true
                                color: Theme.c.fieldText
                                selectionColor: Theme.c.accent
                                selectedTextColor: "white"
                                font.family: win.findRegex ? win.t.monoFont : win.t.font; font.pixelSize: Theme.fs(13)
                                Accessible.role: Accessible.EditableText
                                Accessible.name: qsTr("Find")
                                onTextEdited: findTyping.restart()
                                Keys.onEscapePressed: win.closeFind()
                                Keys.onUpPressed: win.runFind(true)
                                Keys.onDownPressed: win.runFind(false)
                                Keys.onReturnPressed: (e) => win.runFind(!(e.modifiers & Qt.ShiftModifier))
                                Keys.onEnterPressed: (e) => win.runFind(!(e.modifiers & Qt.ShiftModifier))
                                Text {
                                    visible: findInput.text === ""
                                    width: parent.width; elide: Text.ElideRight   // (a hint that doesn't fit is cut short inside its box)
                                    text: win.findRegex ? qsTr("A pattern, like err(or)?") : qsTr("Find in the output")
                                    color: Theme.c.muted
                                    font: findInput.font
                                }
                            }
                            Timer { id: findTyping; interval: 140; onTriggered: win.runFind(true) }
                        }
                        Text {
                            id: countText
                            anchors.verticalCenter: parent.verticalCenter
                            width: 82
                            horizontalAlignment: Text.AlignHCenter
                            elide: Text.ElideRight
                            text: !findBar.v || findInput.text === "" ? ""
                                : findBar.v.findError ? qsTr("Not a pattern")
                                : findBar.v.matchCount === 0 ? qsTr("No matches")
                                : qsTr("%1 of %2").arg(findBar.v.matchIndex + 1).arg(findBar.v.matchCount >= 10000 ? "10000+" : findBar.v.matchCount)
                            color: findBar.v && findBar.v.findError ? Theme.c.bad : win.t.muted
                            font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                        FindButton { label: qsTr("Previous (older)"); keys: "Enter"; path: "M6 15l6-6l6 6"; onClicked: win.runFind(true) }
                        FindButton { label: qsTr("Next (newer)"); keys: "Shift+Enter"; path: "M6 9l6 6l6-6"; onClicked: win.runFind(false) }
                        FindButton { label: qsTr("Match case"); letters: "Aa"; on: win.findCase; onClicked: { win.findCase = !win.findCase; win.refind() } }
                        FindButton { label: qsTr("Whole words"); letters: "ab"; on: win.findWord; onClicked: { win.findWord = !win.findWord; win.refind() } }
                        FindButton { label: qsTr("A pattern (regular expression)"); letters: ".*"; on: win.findRegex; onClicked: { win.findRegex = !win.findRegex; win.refind() } }
                        FindButton { label: qsTr("Close Find"); keys: "Esc"; path: "M6 6L18 18 M18 6L6 18"; onClicked: win.closeFind() }
                    }
                    // Find in it: only in one command's output
                    Row {
                        visible: win.findBlock >= 0
                        x: 12
                        anchors.top: findRow.bottom; anchors.topMargin: 6
                        spacing: 6
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Only in the output of")
                            color: win.t.muted
                            font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, findBar.width - 250)
                            elide: Text.ElideRight
                            textFormat: Text.PlainText
                            text: win.findBlockName
                            color: win.t.text
                            font.family: win.t.monoFont; font.pixelSize: Theme.fs(12)
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Everywhere")
                            color: Theme.c.accent
                            font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                            font.underline: allMouse.containsMouse
                            MouseArea { id: allMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; onClicked: { win.findBlock = -1; win.refind() } }
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Find everywhere")
                        }
                    }
                }

                // Explain: what went wrong, from Zirah's own AI (F14)
                ExplainCard {
                    id: explainCard
                    z: 22
                    anchors.right: parent.right; anchors.rightMargin: 18
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 14
                    width: Math.min(460, page.width - 36)
                    onCloseRequested: win.focusCurrent()
                }
            }

            // Looks (colours, background, type), along the right of the page
            LooksSheet {
                id: looksSheet
                visible: win.openTool === "looks"
                z: 30
                anchors.right: parent.right; anchors.rightMargin: 8
                anchors.top: page.top; anchors.topMargin: 8
                height: Math.min(implicitHeight, parent.height - page.y - 16)
                width: Math.min(404, parent.width - 40)
                themeName: Theme.name + (Theme.night ? " " + qsTr("at night") : "")
                baseLook: win.baseLook
                look: win.look
                wallpaper: win.wallpaperPath
                readability: win.readability
                menu: menu
                onTried: (scheme) => win.triedScheme = scheme
                onCloseRequested: win.closeTool()
            }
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

        // A press outside the palette or the box's card closes it (and goes on to what's under it)
        MouseArea {
            anchors.fill: parent
            z: 40
            visible: win.openTool === "box"
            onPressed: (e) => { win.closeTool(); e.accepted = false }
        }
        // Commands: one place for everything (Ctrl+Shift+P)
        Loader {
            id: paletteLoader
            z: 41
            anchors.fill: parent
            active: win.openTool === "palette"
            sourceComponent: Palette {
                actions: win.actions
                look: win.look
                radius: win.radius
                onTypeCommand: (command) => win.typeCommand(command)
                onPressKeys: (key, modifiers, text) => {
                    win.closeTool(false)
                    const v = win.current
                    if (!v) return
                    v.scrollToBottom()
                    v.typeKey(key, modifiers, text)
                    v.forceActiveFocus()
                }
                onRunAction: (id) => { win.closeTool(false); win.run(id) }
                onOpenTab: (command) => { win.closeTool(false); win.newTab(win.current ? win.current.workingDirectory : "", command) }
                onSetSetting: (key, value) => {
                    win.closeTool()
                    if (key === "background") TerminalApp.background = value
                    else if (key === "picture-choose") TerminalApp.chooseFile("picture", qsTr("Choose a picture for the background"), false, "")
                    else if (key === "bell") TerminalApp.bell = value
                    else if (key === "scheme") TerminalApp.scheme = value
                }
                onSaveRequested: win.openSaveCommand()
                onCloseRequested: win.closeTool()
            }
        }
        // Settings, in one window of its own over the page
        Loader {
            id: settingsLoader
            z: 41
            anchors.fill: parent
            active: win.openTool === "settings"
            sourceComponent: SettingsDialog {
                page: win.settingsPage
                actions: win.actions
                look: win.look
                baseLook: win.baseLook
                themeFont: win.t.monoFont
                radius: win.radius
                themeName: Theme.name + (Theme.night ? " " + qsTr("at night") : "")
                themeSize: Math.round(win.baseLook.size * Theme.textScale)
                themeLineSpacing: win.baseLook.lineHeight
                themeCursor: win.baseLook.cursorShape
                wallpaper: win.wallpaperPath
                readability: win.readability
                onTried: (scheme) => win.triedScheme = scheme
                onEditSchemeRequested: (scheme) => {
                    win.closeTool(false)
                    win.openTool = "looks"
                    looksSheet.editScheme(scheme)
                }
                onCloseRequested: win.closeTool()
            }
        }

        Loader {
            id: boxLoader
            z: 41
            active: win.openTool === "box"
            x: under(frame.width, win.openTool)
            function under(width, tool) {       // (where the button is, each time it's opened)
                return Math.max(8, Math.min(boxButton.mapToItem(frame, 0, 0).x, width - Math.min(408, width - 16) - 12))
            }
            y: titleBar.height + 2
            sourceComponent: BoxCard {
                room: frame.width - 16
                directory: win.current ? win.current.workingDirectory : ""
                onOpenInside: (box) => {
                    const dir = directory
                    win.closeTool(false)
                    win.newTab(dir, ["box", box])
                }
                onCloseRequested: win.closeTool()
            }
        }

        // Paste with a look first
        PasteCard {
            id: pasteCard
            z: 80
            anchors.fill: parent
            look: win.look
            radius: win.radius
            onPaste: (text) => { if (win.pasteView) win.pasteView.pasteText(text); win.pasteView = null; win.focusCurrent() }
            onCancelled: { win.pasteView = null; win.focusCurrent() }
        }

        // What a button did, for a moment
        Glass {
            id: toastBox
            kind: "menu"
            z: 45
            visible: toastTimer.running
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 24
            width: Math.min(toast.implicitWidth + 32, frame.width - 40)
            height: toast.implicitHeight + 18
            Text {
                id: toast
                anchors.centerIn: parent
                width: Math.min(implicitWidth, frame.width - 72)
                elide: Text.ElideMiddle
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            Timer { id: toastTimer; interval: 2600 }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: toast.text
        }

        // Save a command (from Commands)
        Item {
            id: saveDialog
            anchors.fill: parent
            z: 90
            visible: false
            function open(command) {
                nameField.text = ""
                commandField.text = command
                visible = true
                Qt.callLater(() => (command !== "" ? nameField : commandField).input.forceActiveFocus())
            }
            function close() { visible = false; win.focusCurrent() }
            function save() {
                if (commandField.text.trim() === "") return
                TerminalApp.saveCommand(nameField.text, commandField.text)
                close()
                win.showToast(qsTr("Saved. It’s in Commands (%1).").arg(win.keysOf("palette")))
            }
            Keys.onEscapePressed: close()
            Rectangle { anchors.fill: parent; radius: win.radius; color: Qt.rgba(0, 0, 0, 0.3) }
            MouseArea { anchors.fill: parent; onPressed: saveDialog.close() }
            Glass {
                kind: "menu"
                anchors.centerIn: parent
                width: Math.min(440, frame.width - 40)
                height: saveCol.height + 36
                MouseArea { anchors.fill: parent }        // presses on the card stay on it
                Column {
                    id: saveCol
                    x: 20; y: 18
                    width: parent.width - 40
                    spacing: 10
                    Text {
                        text: qsTr("Save a command")
                        color: win.t.text
                        font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: qsTr("Commands types it at the prompt for you; it runs when you press Enter. Put ▢ where something changes each time: Tab goes from one to the next.")
                        color: win.t.muted
                        font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Field {
                        id: nameField
                        width: parent.width
                        name: qsTr("Name")
                        placeholder: qsTr("Name, like “Run the tests”")
                        onAccepted: saveDialog.save()
                    }
                    Field {
                        id: commandField
                        width: parent.width
                        mono: true
                        name: qsTr("Command")
                        placeholder: qsTr("The command")
                        onAccepted: saveDialog.save()
                    }
                    Row {
                        anchors.right: parent.right
                        spacing: 8
                        FButton { text: qsTr("Cancel"); onClicked: saveDialog.close() }
                        FButton { text: qsTr("Save"); primary: true; enabled: commandField.text.trim() !== ""; onClicked: saveDialog.save() }
                    }
                }
            }
        }

        ContextMenu {
            id: menu; menuWidth: 250
            onChosen: (id) => win.run(id)
            onClosed: win.focusCurrent()
        }
        ConfirmDialog { id: confirm; onClosed: win.focusCurrent() }
    }

    // ---- the picture behind the text --------------------------------------------------------------
    // Made by SchemeTools for the page's size and colours: faded, softened, and
    // faded more only where text over it would be hard to read
    property string prepareId: ""
    function preparePicture() {
        if (picturePath === "" || sheet.width < 10) { pictureImage.source = ""; readability = null; return }
        const dpr = Screen.devicePixelRatio || 1
        prepareId = SchemeTools.prepare({
            path: picturePath, key: windowKey, width: Math.round(sheet.width * dpr), height: Math.round(sheet.height * dpr),
            page: look.bg, text: look.fg, fade: TerminalApp.pictureFade / 100, soften: TerminalApp.pictureSoften * dpr,
            mono: Theme.name === "Mono" && !look.scheme, adaptive: true, fit: TerminalApp.pictureFit
        })
    }
    Connections {
        target: SchemeTools
        function onPrepared(id, result) {
            if (id !== win.prepareId) return
            pictureImage.source = result.file
            win.readability = { minContrast: result.minContrast, before: result.before, curve: result.curve }
        }
        function onFailed(id, why) {
            if (id !== win.prepareId) return
            pictureImage.source = ""
            win.readability = null
            win.showToast(why)
        }
    }
    onPicturePathChanged: prepareSoon.restart()
    onLookChanged: if (picturePath !== "") prepareSoon.restart()
    onWidthChanged: if (picturePath !== "") prepareSoon.restart()
    onHeightChanged: if (picturePath !== "") prepareSoon.restart()
    Connections {
        target: TerminalApp
        function onSettingsChanged() { if (win.picturePath !== "") prepareSoon.restart() }
    }
}
