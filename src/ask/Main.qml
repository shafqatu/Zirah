import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Ask
import Zirah.Print

// Ask Professor, the chat window (0.9.6, boards AIWindow and AIWindowMore,
// "Build it as drawn", 21 Dec 2026): floating panels on the theme's backdrop
// like USB Maker. On the left the sidebar (New chat, search, Projects,
// Starred, the chats by day, the model); on the right one chat, every chat,
// or the projects; beside a chat the side sheet with the professor's long
// writing. Over them: the model and style menus, Settings, Add a model, Save,
// Print.
Window {
    id: win
    width: 1120; height: 780
    minimumWidth: 720; minimumHeight: 520
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: page === "chats" ? qsTr("Ask Professor · Chats") : page === "projects" ? qsTr("Ask Professor · Projects") : qsTr("Ask Professor")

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

    // chat | chats | projects
    property string page: "chat"
    property string chatsFilter: "all"
    property bool sidebarOpen: width >= 860
    property bool sheetOpen: false
    property bool settingsOpen: false
    onSettingsOpenChanged: if (settingsOpen) settings.open()
    property alias confirm: confirmDialog
    property alias chat: chat

    // ---- a short message at the bottom (with an action, sometimes) ----
    property string message: ""
    property string messageAction: ""
    property var messageDo: null
    function toast(text) { if (!text) return; message = text; messageAction = ""; messageDo = null; toastTimer.restart() }
    function toastWith(text, action, fn) { message = text; messageAction = action; messageDo = fn; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }

    // ---- moving about ----
    function newChat(projectId) { page = "chat"; sheetOpen = false; chat.newChat(projectId || ""); projects.openId = "" }
    function openChat(id) { page = "chat"; sheetOpen = false; chat.openChat(id) }
    function showChats(filter) { chatsFilter = filter || "all"; chatsPage.filter = chatsFilter; page = "chats" }
    function showProjects() { projects.openId = ""; page = "projects" }
    function openProject(id) { projects.openId = id; page = "projects" }
    function focusChat() { if (page === "chat") chat.focusInput() }
    function searchChats() { sidebarOpen = true; Qt.callLater(sidebar.focusSearch) }

    // ---- the side sheet: one of an answer's long writings, or the one being written ----
    property var sheetFrom: null             // {live: bool, turn, doc}
    readonly property var sheetDoc: {
        const f = sheetFrom
        if (!f) return null
        if (f.live) return chat.liveSplit.docs[f.doc] || null
        if (f.answer) return f.answer
        const t = chat.turns[f.turn]
        return t && t.docs ? (t.docs[f.doc] || null) : null
    }
    function openDoc(turnIndex, d) { sheetFrom = { live: false, turn: turnIndex, doc: d }; sheetOpen = true }
    function followDoc(d) { sheetFrom = { live: true, doc: d }; sheetOpen = true }
    // The answer is done: the writing it followed is now the last answer's
    function liveDone() { if (sheetFrom && sheetFrom.live) sheetFrom = { live: false, turn: chat.turns.length - 1, doc: sheetFrom.doc } }
    function toggleSheet() {
        if (sheetOpen) { sheetOpen = false; return }
        // The newest writing, else the newest long answer
        for (let i = chat.turns.length - 1; i >= 0; --i) {
            const t = chat.turns[i]
            if ((t.docs || []).length) { openDoc(i, t.docs.length - 1); return }
            if ((t.answer || "").length > 600) { sheetFrom = { answer: { title: chat.title || qsTr("Professor’s answer"), text: t.answer, done: true } }; sheetOpen = true; return }
        }
        sheetFrom = null
        sheetOpen = true
    }

    // ---- files ----
    property var pickedTo: null
    function pickFiles(callback) {
        pickedTo = typeof callback === "function" ? callback : null
        picker.open("")
    }
    function pickModelFile(callback) { pickedTo = callback; picker.open("model") }

    // ---- keeping and sharing writing ----
    function saveText(title, text) { saveSheet.open(title, text, "md") }
    function toNotes(title, text) {
        const path = Ask.openInNotes(title, text)
        if (path === "") toast(qsTr("Notes didn’t open."))
        else toast(qsTr("In Notes, kept in Documents › Professor."))
    }
    property string printWords: ""
    property string printTitle: ""
    function printText(title, text) {
        printTitle = title
        printWords = text
        printer.open({ title: Ask.fileName(title) + ".pdf", remakes: true })
    }
    // A whole chat as Markdown: questions, the answers shown and their writing
    function chatText(id) {
        const c = id === chat.chatId || id === "" ? chat.stored() : AiHistory.openChat(id)
        if (!c || !c.turns) return { title: "", text: "" }
        let s = "# " + (c.title || qsTr("Chat")) + "\n\n"
        for (const t of c.turns) {
            const v = (t.versions || [])[t.shown || 0] || {}
            s += "**" + qsTr("You") + ":** " + t.q + "\n\n"
            if ((t.files || []).length) s += "_" + qsTr("Files: %1").arg(t.files.map(f => f.name).join(", ")) + "_\n\n"
            s += "**" + qsTr("The professor") + ":** " + (v.answer || "") + "\n\n"
            for (const d of (v.docs || [])) s += "## " + d.title + "\n\n" + d.text + "\n\n"
        }
        return { title: c.title || qsTr("Chat"), text: s.trim() + "\n" }
    }
    function chatsText(ids) {
        if (ids.length === 1) return chatText(ids[0])
        return { title: ids.length === 1 ? qsTr("1 chat") : qsTr("%n chats", "", ids.length), text: ids.map(id => chatText(id).text).join("\n---\n\n") }
    }
    function exportChats(ids, how) {
        const c = chatsText(ids)
        if (c.text === "") return
        if (how === "md" || how === "txt") saveSheet.open(c.title, c.text, how)
        else if (how === "pdf") printText(c.title, c.text)
        else if (how === "notes") toNotes(c.title, c.text)
        else if (how === "copy") { Clipboard.copy(c.text); toast(qsTr("Copied to the clipboard.")) }
    }
    function deleteChats(ids) {
        if (!ids.length) return
        confirm.ask(ids.length === 1 ? qsTr("Delete this chat?") : qsTr("Delete %1 chats?").arg(ids.length),
                    ids.length === 1 ? qsTr("It’s deleted from this computer, with its answers. This can’t be undone.")
                                    : qsTr("They’re deleted from this computer, with their answers. This can’t be undone."),
                    qsTr("Delete"), () => {
                        AiHistory.removeChats(ids)
                        chatsPage.chosen = []
                        if (ids.indexOf(chat.chatId) >= 0) chat.newChat("")
                    })
    }
    function moveChats(ids, projectId) {
        for (const id of ids) {
            if (id === chat.chatId) chat.setProject(projectId)
            else AiHistory.setChat(id, "project", projectId)
        }
        const p = AiHistory.projects.find(x => x.id === projectId)
        toast(projectId === "" ? qsTr("Taken out of its project.") : qsTr("Moved to %1.").arg(p ? p.name : ""))
    }

    // ---- menus ----
    property var menuFor: ({})               // what the open menu acts on: {kind, ids, project}
    function projectEntries(prefix, current) {
        const list = AiHistory.projects.map(p => ({ id: prefix + p.id, label: p.name, checked: p.id === current }))
        if (current) list.push({ separator: true }, { id: prefix, label: qsTr("No project") })
        if (!list.length) list.push({ id: "newProject", label: qsTr("New project…") })
        return list
    }
    function exportEntries() {
        return [{ id: "export:md", label: qsTr("Markdown file (.md)") }, { id: "export:pdf", label: qsTr("PDF") }, { id: "export:txt", label: qsTr("Plain text (.txt)") },
                { separator: true }, { id: "export:notes", label: qsTr("Open in Notes"), icon: Look.icons.notes }, { id: "export:copy", label: qsTr("Copy all"), icon: Look.icons.copy }]
    }
    // The menus below are given points of the window's (mapToItem(null, ...)): made the
    // menu's own here (they differ in a window turned round for Urdu, Pashto or Arabic)
    function menuAt(x, y, list) { const p = menu.mapFromItem(null, x, y); menu.openAt(p.x, p.y, list) }
    // A chat's own menu: the header's name and ⋯, a row's ⋯ or right click
    function rowMenu(id, x, y) {
        const c = id === chat.chatId ? { starred: chat.starred, project: chat.project } : (AiHistory.chats.find(r => r.id === id) || {})
        menuFor = { kind: "chat", ids: [id] }
        menuAt(x, y, [
            { id: "rename", label: qsTr("Rename…"), icon: Look.icons.edit },
            { id: "star", label: c.starred ? qsTr("Unstar") : qsTr("Star"), icon: Look.icons.star },
            { id: "move", label: qsTr("Move to project"), icon: Look.icons.folder, submenu: projectEntries("move:", c.project || "") },
            { id: "export", label: qsTr("Export"), icon: Look.icons.export, submenu: exportEntries() },
            { separator: true },
            { id: "delete", label: qsTr("Delete…"), danger: true }
        ])
    }
    function chatMenu(x, y) {
        menuFor = { kind: "current", ids: chat.chatId !== "" ? [chat.chatId] : [] }
        const kept = chat.chatId !== ""
        menuAt(x, y, [
            { id: "rename", label: qsTr("Rename…"), icon: Look.icons.edit, enabled: chat.turns.length > 0 && !chat.privateChat },
            { id: "star", label: chat.starred ? qsTr("Unstar") : qsTr("Star"), icon: Look.icons.star, enabled: chat.turns.length > 0 && !chat.privateChat },
            { id: "move", label: qsTr("Move to project"), icon: Look.icons.folder, enabled: !chat.privateChat, submenu: projectEntries("move:", chat.project) },
            { id: "export", label: qsTr("Export"), icon: Look.icons.export, enabled: chat.turns.length > 0, submenu: exportEntries() },
            { id: "private", label: qsTr("Private chat"), icon: Look.icons.lock, checked: chat.privateChat },
            { separator: true },
            { id: "delete", label: qsTr("Delete…"), danger: true, enabled: kept }
        ])
    }
    function moveMenu(ids, x, y) { menuFor = { kind: "chat", ids: ids }; menuAt(x, y, projectEntries("move:", "").concat(AiHistory.projects.length ? [{ separator: true }, { id: "move:", label: qsTr("No project") }] : [])) }
    function exportMenu(ids, x, y) { menuFor = { kind: "chat", ids: ids }; menuAt(x, y, exportEntries()) }
    function projectMenu(id, x, y) {
        menuFor = { kind: "project", project: id }
        menuAt(x, y, [
            { id: "renameProject", label: qsTr("Rename…"), icon: Look.icons.edit },
            { id: "hue", swatches: Look.hues.map(h => ({ key: h, color: h, label: Look.hueName(h), on: (AiHistory.project(id).hue || "") === h })) },
            { separator: true },
            { id: "deleteProject", label: qsTr("Delete project…"), danger: true }
        ])
    }
    function plusMenu(x, y) {
        menuFor = { kind: "plus" }
        menuAt(x, y - 8 - 4 * 34, [
            { id: "files", label: qsTr("Hand it files…"), shortcut: "Ctrl+O", icon: Look.icons.file, enabled: chat.canAsk },
            { id: "project", label: qsTr("Start in a project"), icon: Look.icons.folder, enabled: chat.fresh, submenu: projectEntries("inProject:", chat.project) },
            { id: "private", label: qsTr("Private chat"), icon: Look.icons.lock, checked: chat.privateChat }
        ])
    }
    function chose(id) {
        const f = menuFor
        const ids = f.ids || []
        if (id === "rename") ask.ask(qsTr("Rename the chat"), f.kind === "current" ? chat.title : ((AiHistory.chats.find(c => c.id === ids[0]) || {}).title || ""), qsTr("Rename"),
                                     (name) => { if (ids[0] === chat.chatId || f.kind === "current") chat.rename(name); else AiHistory.setChat(ids[0], "title", name) })
        else if (id === "star") {
            if (f.kind === "current" || ids[0] === chat.chatId) chat.setStar(!chat.starred)
            else { const c = AiHistory.chats.find(r => r.id === ids[0]); AiHistory.setChat(ids[0], "starred", !(c && c.starred)) }
        }
        else if (id.startsWith("move:")) {
            if (f.kind === "current") chat.setProject(id.slice(5))
            else moveChats(ids, id.slice(5))
        }
        else if (id === "newProject") showProjects()
        else if (id.startsWith("export:")) exportChats(f.kind === "current" ? [chat.chatId] : ids, id.slice(7))
        else if (id === "delete") deleteChats(ids)
        else if (id === "private") chat.setPrivate(!chat.privateChat)
        else if (id === "files") pickFiles()
        else if (id.startsWith("inProject:")) { chat.project = id.slice(10); chat.focusInput() }
        else if (id === "renameProject") {
            const p = AiHistory.project(f.project)
            ask.ask(qsTr("Rename the project"), p.name || "", qsTr("Rename"), (name) => AiHistory.saveProject(Object.assign({}, p, { name: name, files: (p.files || []).map(x => ({ name: x.name, kind: x.kind, kindWord: x.kindWord, bytes: x.bytes, pages: x.pages, partWord: x.partWord })) })))
        }
        else if (id.startsWith("hue:")) {
            const p = AiHistory.project(f.project)
            AiHistory.saveProject(Object.assign({}, p, { hue: id.slice(4), files: (p.files || []).map(x => ({ name: x.name, kind: x.kind, kindWord: x.kindWord, bytes: x.bytes, pages: x.pages, partWord: x.partWord })) }))
        }
        else if (id === "deleteProject") {
            const p = AiHistory.project(f.project)
            confirm.ask(qsTr("Delete %1?").arg(p.name || ""), qsTr("Its instructions and files go. Its chats stay, out of any project."), qsTr("Delete project"),
                        () => { AiHistory.removeProject(f.project); projects.openId = ""; if (chat.project === f.project) chat.project = "" })
        }
    }

    // The searched words, marked in a line (the sidebar's and the Chats page's results)
    function marked(line, words) { return sidebar.marked(line, words) }
    function when(t) {
        const d = new Date(t * 1000), now = new Date()
        if (d.toDateString() === now.toDateString()) return qsTr("Today")
        if (d.getFullYear() === now.getFullYear()) return d.toLocaleDateString(Qt.locale(), "d MMM")
        return d.toLocaleDateString(Qt.locale(), Locale.ShortFormat)
    }

    // ---- what a start asks for (main.cpp, or a later start) ----
    property bool wantSelection: false
    property string pendingQuestion: ""
    function askWhenReady(question) {
        if (question === "") return
        if (!Ai.checked) { pendingQuestion = question; return }
        pendingQuestion = ""
        if (chat.canAsk && !chat.answering) chat.send(question)
        else chat.setQuestion(question)
    }
    // The selected text can be read once this window has the keyboard
    // (Wayland gives the selection to the window in front only)
    function takeSelection() {
        if (!wantSelection) return
        wantSelection = false
        selFallback.stop()
        chat.handSelection()
        const q = pendingQuestion
        pendingQuestion = ""
        askWhenReady(q)
    }
    Timer { id: selTimer; interval: 150; onTriggered: win.takeSelection() }
    Timer { id: selFallback; interval: 2500; onTriggered: win.takeSelection() }
    onActiveChanged: if (active && wantSelection) selTimer.restart()
    Connections {
        target: Ask
        function onRequest(what) {
            if (what.stop) { chat.stop(); return }
            if (what.history) { win.showChats("all"); return }
            if (what.addModel) { addModel.open(); return }
            win.page = "chat"
            // His card's "Open in a window": the same conversation, carried on here
            if (what.carryOn) { chat.carryOn(); chat.focusInput(); return }
            if (what.selection) {
                if (chat.turns.length) win.newChat("")
                win.wantSelection = true
                win.pendingQuestion = what.question || ""
                if (win.active) selTimer.restart()
                selFallback.restart()
                return
            }
            win.askWhenReady(what.question || "")
            chat.focusInput()
        }
    }
    Connections {
        target: Ai
        function onChanged() { if (Ai.checked && win.pendingQuestion !== "" && !win.wantSelection) win.askWhenReady(win.pendingQuestion) }
    }

    // ---- every command, for the menu button (F10), the top bar and search (src/ui/CommandList.qml) ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Ask Professor")
        helpAbout: "app:org.zirah.Ask"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go"),
                { id: "chat", title: qsTr("Chat"), icon: Look.icons.chat }]
        entries: () => {
            const onChat = win.page === "chat"
            const n = chat.turns.length
            const last = n > 0 ? chat.turns[n - 1] : null
            const toChat = qsTr("Go back to the chat first")
            const askFirst = qsTr("Ask something first")
            const notReady = qsTr("The AI isn’t ready yet")
            return [
                { id: "newChat", menu: "file", label: qsTr("New Chat"), shortcut: "Ctrl+N", words: qsTr("start fresh") },
                { id: "files", menu: "file", label: qsTr("Hand It Files…"), shortcut: "Ctrl+O", enabled: onChat && chat.canAsk,
                  reason: onChat ? notReady : toChat, words: qsTr("attach document picture") },
                { separator: true, menu: "file" },
                { id: "export", menu: "file", label: qsTr("Export Chat"), enabled: onChat && n > 0, reason: onChat ? askFirst : toChat,
                  submenu: win.exportEntries() },
                { id: "copyAnswer", menu: "edit", label: qsTr("Copy the Last Answer"), enabled: onChat && !!last && (last.answer || "") !== "",
                  reason: onChat ? askFirst : toChat },
                { id: "editQuestion", menu: "edit", label: qsTr("Edit My Last Question"), enabled: onChat && chat.canEditLast,
                  reason: onChat ? askFirst : toChat, words: qsTr("change ask again") },
                { separator: true, menu: "edit" },
                commands.std("preferences"),
                { id: "sidebar", menu: "view", label: qsTr("Sidebar"), checked: win.sidebarOpen },
                { id: "sheet", menu: "view", label: qsTr("Side Sheet"), shortcut: "Ctrl+Shift+S", checked: win.sheetOpen,
                  enabled: onChat, reason: toChat, words: qsTr("writing document") },
                { id: "chatPage", menu: "go", label: qsTr("Chat"), checked: onChat },
                { id: "allChats", menu: "go", label: qsTr("All Chats"), shortcut: "Ctrl+H", checked: win.page === "chats" && win.chatsFilter !== "starred",
                  words: qsTr("history") },
                { id: "starred", menu: "go", label: qsTr("Starred Chats"), checked: win.page === "chats" && win.chatsFilter === "starred" },
                { id: "projects", menu: "go", label: qsTr("Projects"), checked: win.page === "projects" },
                { separator: true, menu: "go" },
                { id: "searchChats", menu: "go", label: qsTr("Search Chats…"), shortcut: "Ctrl+K", words: qsTr("find history") },
                { id: "again", menu: "chat", label: qsTr("Try Again"), enabled: onChat && n > 0 && chat.canAgain(n - 1),
                  reason: onChat ? askFirst : toChat, words: qsTr("another answer") },
                { id: "stop", menu: "chat", label: qsTr("Stop Answering"), shortcut: "Esc", enabled: chat.answering,
                  reason: qsTr("The professor isn’t answering") },
                { separator: true, menu: "chat" },
                { id: "rename", menu: "chat", label: qsTr("Rename…"), enabled: onChat && n > 0 && !chat.privateChat, reason: onChat ? askFirst : toChat },
                { id: "star", menu: "chat", label: chat.starred ? qsTr("Unstar") : qsTr("Star"), enabled: onChat && n > 0 && !chat.privateChat,
                  reason: onChat ? askFirst : toChat },
                { id: "move", menu: "chat", label: qsTr("Move to Project"), enabled: onChat && !chat.privateChat, reason: toChat,
                  submenu: win.projectEntries("move:", chat.project) },
                { id: "private", menu: "chat", label: qsTr("Private Chat"), checked: chat.privateChat, enabled: onChat, reason: toChat,
                  words: qsTr("not kept") },
                { separator: true, menu: "chat" },
                { id: "delete", menu: "chat", label: qsTr("Delete Chat…"), enabled: onChat && chat.chatId !== "", reason: onChat ? askFirst : toChat }
            ]
        }
        onTriggered: (id) => win.run(id)
    }
    // One way in for the menus, the keys and the top bar
    function run(id) {
        if (id === "newChat") newChat("")
        else if (id === "files") { if (page === "chat" && chat.canAsk) pickFiles() }
        else if (id === "copyAnswer") {
            const t = chat.turns[chat.turns.length - 1]
            if (t) { Clipboard.copy(chat.wholeAnswer(t)); toast(qsTr("Copied to the clipboard.")) }
        }
        else if (id === "editQuestion") chat.editLast()
        else if (id === "preferences") settingsOpen = true
        else if (id === "sidebar") sidebarOpen = !sidebarOpen
        else if (id === "sheet") { if (page === "chat") toggleSheet() }
        else if (id === "chatPage") page = "chat"
        else if (id === "allChats") { if (page === "chats" && chatsFilter !== "starred") page = "chat"; else showChats("all") }
        else if (id === "starred") showChats("starred")
        else if (id === "projects") showProjects()
        else if (id === "searchChats") searchChats()
        else if (id === "again") chat.again(chat.turns.length - 1)
        else if (id === "stop") chat.stop()
        else if (["rename", "star", "private", "delete", "newProject"].includes(id) || id.startsWith("move:") || id.startsWith("export:")) {
            menuFor = { kind: "current", ids: chat.chatId !== "" ? [chat.chatId] : [] }
            chose(id)
        }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+N"; onActivated: win.run("newChat") }
    Shortcut { sequence: "Ctrl+K"; onActivated: win.run("searchChats") }
    Shortcut { sequence: "Ctrl+H"; onActivated: win.run("allChats") }
    Shortcut { sequence: "Ctrl+O"; enabled: win.page === "chat" && chat.canAsk; onActivated: win.run("files") }
    Shortcut { sequence: "Ctrl+Shift+S"; enabled: win.page === "chat"; onActivated: win.run("sheet") }
    Shortcut { sequence: "Ctrl+,"; onActivated: win.run("preferences") }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            commands: commands
            title: win.title
            clear: true
            active: win.active || Ask.demo !== ""
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
            // With the sidebar hidden: the way back to it, and New chat
            Row {
                visible: !win.sidebarOpen
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                IconButton {
                    height: titleBar.controlHeight   // (the slim title row)
                    objectName: "showSidebar"
                    icon: Look.icons.sidebar
                    tip: qsTr("Show the sidebar")
                    color: titleBar.ink
                    onClicked: win.sidebarOpen = true
                }
                IconButton {
                    height: titleBar.controlHeight   // (the slim title row)
                    objectName: "titleNewChat"
                    icon: Look.icons.plus
                    tip: qsTr("New chat (Ctrl+N)")
                    color: titleBar.ink
                    onClicked: win.newChat("")
                }
            }
        }

        Panel {
            id: sidePanel
            kind: "side"
            visible: win.sidebarOpen
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 268
            height: frame.height - y - frame.gap
            Sidebar {
                id: sidebar
                anchors.fill: parent
                host: win
                current: chat.chatId
                page: win.page
            }
        }

        Panel {
            id: panel
            x: win.sidebarOpen ? sidePanel.x + sidePanel.width + frame.gap : frame.gap
            y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: frame.width - x - frame.gap
            height: frame.height - y - frame.gap

            Item {
                anchors.fill: parent
                visible: win.page === "chat"
                readonly property real sheetWidth: win.sheetOpen ? Math.min(400, Math.max(300, width * 0.38)) : 0
                ChatView {
                    id: chat
                    width: parent.width - parent.sheetWidth
                    height: parent.height
                    host: win
                }
                SideSheet {
                    id: sideSheet
                    visible: win.sheetOpen
                    x: parent.width - width
                    width: parent.sheetWidth
                    height: parent.height
                    host: win
                    doc: win.sheetDoc
                    from: qsTr("From this chat")
                }
            }
            ChatsPage {
                id: chatsPage
                anchors.fill: parent
                visible: win.page === "chats"
                host: win
            }
            ProjectsPage {
                id: projects
                anchors.fill: parent
                visible: win.page === "projects"
                host: win
            }
        }

        // A short message, above the composer
        Rectangle {
            visible: win.message !== ""
            z: 140
            anchors.horizontalCenter: panel.horizontalCenter
            anchors.bottom: panel.bottom; anchors.bottomMargin: win.page === "chat" ? 150 : 24
            width: Math.min(panel.width - 40, toastRow.implicitWidth + 28)
            height: toastRow.implicitHeight + 16
            radius: Look.square ? 0 : 8
            color: Look.mono ? Look.paper : (Look.dark ? "#F4F4F5" : "#1E293B")
            border.width: Look.mono ? 1 : 0
            border.color: Look.ink
            Row {
                id: toastRow
                anchors.centerIn: parent
                spacing: 12
                Text {
                    id: toastText
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, panel.width - 68 - (toastAction.visible ? toastAction.width + 12 : 0))
                    wrapMode: Text.Wrap
                    horizontalAlignment: Text.AlignHCenter
                    text: win.message
                    color: Look.mono ? Look.ink : (Look.dark ? "#18181B" : "#FFFFFF")
                    font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Text {
                    id: toastAction
                    visible: win.messageAction !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    text: win.messageAction
                    color: Look.mono ? Look.ink : (Look.dark ? "#1D4ED8" : "#93C5FD")
                    font.family: win.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold
                    MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: { if (win.messageDo) win.messageDo(); win.message = "" } }
                }
            }
            MouseArea { anchors.fill: parent; z: -1; onClicked: win.message = "" }
        }

        // ---- over everything ----
        ModelsMenu { id: models; onAddModel: addModel.open() }
        OptionsPopover { id: options; view: chat; menu: menu }
        FilePicker {
            id: picker
            // above the sheets: Add a model opens it from inside its own sheet
            z: 133
            onPicked: (path) => {
                picker.close()
                const to = win.pickedTo
                win.pickedTo = null
                if (to) to(picker.kind === "model" ? path : [path])
                else chat.handFiles([path])
            }
        }
        AddModelSheet { id: addModel; host: win }
        SettingsSheet { id: settings; host: win }
        SaveSheet { id: saveSheet; host: win }
        AskText { id: ask }
        ContextMenu {
            id: menu
            onChosen: (id) => win.chose(id)
        }
        PrintOverlay {
            id: printer
            anchors.fill: parent
            onWantDocument: (o, forPrint) => printer.deliver(Ask.printPdf(win.printWords, win.printTitle, o), forPrint)
            onDone: (r) => {
                if (r.printed) win.toast(qsTr("Sent to %1").arg(r.printerLabel || r.printer))
                else if (r.saved) win.toast(qsTr("Saved as “%1”").arg(r.saved))
            }
        }
        ConfirmDialog { id: confirmDialog }
    }
    function openModels(from) { models.openFor(from) }
    function openAddModel() { addModel.open() }
    function openOptions(from) { options.openFor(from) }

    // ---- a name to type: renaming a chat or a project ----
    component AskText: Item {
        id: askText
        anchors.fill: parent
        visible: false
        z: 135
        property var then: null
        function ask(title, value, action, fn) {
            heading.text = title
            field.text = value
            go.text = action
            then = fn
            visible = true
            field.input.forceActiveFocus()
            field.input.selectAll()
        }
        function finish() {
            const v = field.text.trim()
            if (v !== "" && then) then(v)
            visible = false
        }
        Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, Look.dark ? 0.45 : 0.25) }
        MouseArea { anchors.fill: parent; onClicked: askText.visible = false }
        Rectangle {
            anchors.centerIn: parent
            width: Math.min(parent.width - 48, 420)
            height: askCol.implicitHeight + 40
            radius: Look.popR
            color: Look.pop
            border.width: 1; border.color: Look.popBorder
            MouseArea { anchors.fill: parent }
            Column {
                id: askCol
                x: 20; y: 20
                width: parent.width - 40
                spacing: 14
                Text { id: heading; color: Look.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold }
                Field { id: field; objectName: "renameField"; width: parent.width; name: heading.text; onAccepted: askText.finish(); Keys.onEscapePressed: askText.visible = false }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { text: qsTr("Cancel"); onClicked: askText.visible = false }
                    PushButton { id: go; objectName: "renameNow"; primary: true; enabled: field.text.trim() !== ""; onClicked: askText.finish() }
                }
            }
        }
    }

    // ---- pictures of the design's steps (--demo STEP with ZIRAH_AI_SAMPLE) ----
    Timer {
        id: demoTimer
        interval: 300
        onTriggered: {
            const step = Ask.demo
            const first = AiHistory.chats.length ? AiHistory.chats[0].id : ""
            if (step === "answer") { if (first) win.openChat(first); demoLater.restart() }
            else if (step === "answering") chat.send(qsTr("When should I plant peas, lettuce and carrots in a cold town? Make me a calendar."))
            else if (step === "files") { if (first) win.openChat(first); chat.dragInfo = { count: 3, ok: [{ name: "Allotment rules.docx" }, { name: "seeds-2026.pdf" }, { name: "garden-sketch.jpg" }], refused: [{ name: "holiday.mp4", why: qsTr("the professor reads words, not videos") }] } }
            else if (step === "models") { if (first) win.openChat(first); demoLater.restart() }
            else if (step === "options") { if (first) win.openChat(first); demoLater.restart() }
            else if (step === "chats") win.showChats("all")
            else if (step === "search") { win.searchChats(); demoLater.restart() }
            else if (step === "projects") { const p = AiHistory.projects; if (p.length) win.openProject(p[0].id); else win.showProjects() }
            else if (step === "settings") { if (first) win.openChat(first); win.settingsOpen = true }
            else if (step === "addmodel" || step === "addcopies" || step === "addtoobig") { addModel.open(); demoLater.restart() }
            else if (step === "menu") { if (first) win.openChat(first); demoLater.restart() }
            else if (step === "code" || step === "codemenu") { if (first) win.openChat(first) }
        }
    }
    Timer {
        id: demoLater
        interval: 900
        onTriggered: {
            const step = Ask.demo
            if (step === "answer") win.toggleSheet()
            else if (step === "models") win.openModels(chat.composerItem)
            else if (step === "options") win.openOptions(chat.composerItem)
            else if (step === "search") sidebar.demoSearch("tax")
            else if (step === "addmodel") addModel.demoLook("Qwen/Qwen3-14B-GGUF")
            else if (step === "addcopies") addModel.demoLook("meta-models/Muse-Glimmer-1.5-30B")
            else if (step === "addtoobig") addModel.demoLook("sample/DeepSeek-V4-Flash-GGUF")
            else if (step === "menu") win.rowMenu(chat.chatId, 360, 120)
        }
    }
    Component.onCompleted: if (Ask.demo !== "") demoTimer.start()
}
