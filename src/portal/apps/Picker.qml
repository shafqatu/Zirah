import QtQuick
import QtQuick.Window
import QtCore
import Zirah.Ui
import Zirah.App
import Zirah.PortalApps

// Zirah's Open and Save window for other apps (the FileChooser portal),
// drawn as Files: the theme's backdrop with the places and the folder
// floating on it as panels, Files' own icons and list, a path you can type,
// and at the bottom the name (Save), the app's filter and questions, and the
// buttons. What the app's filter doesn't take is faded, not hidden, so a
// folder looks the same in every app. The app named at the bottom left gets
// only what is chosen here (xdg-desktop-portal hands it those files alone).
Window {
    id: win
    width: 980; height: 640
    minimumWidth: 660; minimumHeight: 440
    visible: false   // filechooser.cpp shows it once it's ready
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: appName !== "" ? qsTr("%1 · %2").arg(heading).arg(appName) : heading

    // ---- what the app asks (filechooser.cpp) ----
    property QtObject answer: null
    property string mode: "open"            // open, folder, save, savefiles
    property string askTitle: ""
    property string acceptLabel: ""
    property bool multiple: false
    property var filters: []                // [{ name, rules: [{ mime, pattern }] }]
    property int filterIndex: -1
    property var choices: []                // [{ id, label, options: [{ value, label }], initial }]
    property string startFolder: ""
    property string startName: ""
    property var files: []                  // Save files: their names
    property string appName: ""
    property string appId: ""
    property string appIcon: ""

    readonly property bool saving: mode === "save" || mode === "savefiles"
    readonly property bool pickFolder: mode === "folder" || mode === "savefiles"
    readonly property string heading: askTitle !== "" ? askTitle
        : mode === "folder" ? qsTr("Choose a Folder")
        : mode === "save" ? qsTr("Save As")
        : mode === "savefiles" ? qsTr("Save %1 Files").arg(files.length)
        : (multiple ? qsTr("Open Files") : qsTr("Open File"))
    // GTK-style labels carry a mnemonic underscore ("_Open")
    readonly property string acceptText: acceptLabel !== "" ? acceptLabel.replace(/_(.)/g, "$1")
        : mode === "folder" ? qsTr("Choose")
        : mode === "save" ? qsTr("Save")
        : mode === "savefiles" ? qsTr("Save Here")
        : qsTr("Open")

    // ---- the look (as Files) ----
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    function alpha(col, a) { const q = Qt.color(col); return Qt.rgba(q.r, q.g, q.b, a) }
    function mix(a, b, f) { a = Qt.color(a); b = Qt.color(b); return Qt.rgba(a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, 1) }
    readonly property bool solidSel: Qt.color(t.cSelBg).a > 0.99
    readonly property color selStrong: solidSel ? t.cSelBg : t.accent
    readonly property color selStrongText: solidSel ? t.cSelText : t.onAccent
    readonly property color selSoft: mono ? "transparent" : alpha(t.accent, t.dark ? 0.24 : (square ? 0.16 : 0.13))
    readonly property color selRing: mono ? t.cText : alpha(t.accent, t.dark ? 0.75 : 0.55)
    readonly property color hoverFill: mono ? t.cHover : (t.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.045))

    Settings {
        id: prefs
        category: "picker"
        property string mode: "list"
        property string sortKey: "name"
        property bool sortDescending: false
        property bool showHidden: false
    }
    readonly property bool listMode: prefs.mode === "list"
    function setMode(m) { prefs.mode = m; Qt.callLater(() => { win.revealCurrent(); win.focusView() }) }

    // ---- answering (once) ----
    property bool answered: false
    property var picked: ({})               // choice id → its value
    function give(result) {
        if (answered) return
        answered = true
        if (answer) answer.give(result)
    }
    function cancel() { give({ ok: false }) }
    onClosing: if (!answered) cancel()

    function result(paths) {
        give({ ok: true, paths: paths, choices: picked, filterIndex: filterIndex, folder: folder.path.startsWith("/") ? folder.path : "" })
    }

    // ---- the folder ----
    PickerFolder {
        id: folder
        foldersOnly: win.pickFolder
        fileFilter: win.filterIndex >= 0 && win.filterIndex < win.filters.length ? win.filters[win.filterIndex] : ({})
        sortKey: prefs.sortKey
        sortDescending: prefs.sortDescending
        showHidden: prefs.showHidden
        onPathChanged: { win.setSelection([]); win.currentRow = -1; win.problem = "" }
        onShowHiddenChanged: prefs.showHidden = showHidden
    }
    property alias folderModel: folder
    readonly property var placeGlyphs: {
        const m = {}
        for (const p of FileOps.places)
            if (p.path.startsWith("/") && p.path !== "/" && p.path !== FileOps.trashPath && p.path !== FileOps.homePath) m[p.path] = p.icon
        return m
    }

    Component.onCompleted: {
        const c = {}
        for (const ch of choices) c[ch.id] = ch.initial
        picked = c
        folder.path = startFolder !== "" ? startFolder : FileOps.homePath
        if (mode === "save") {
            nameField.text = startName
            Qt.callLater(() => {
                nameField.input.forceActiveFocus()
                const dot = nameField.text.lastIndexOf(".")
                nameField.input.select(0, dot > 0 ? dot : nameField.text.length)
            })
        } else {
            Qt.callLater(win.focusView)
        }
    }

    // ---- choosing (Files' own rules, plus what the app takes) ----
    property var selected: ({})
    property var selection: []
    property int currentRow: -1
    property int anchorRow: -1
    property bool keyboardMoved: false
    property string renamingPath: ""
    function setSelection(list) {
        const m = {}
        for (const p of list) m[p] = true
        selected = m
        selection = list
    }
    function selectRow(row, mods) {
        const p = folder.pathAt(row)
        if (!p) return
        currentRow = row
        if (!folder.takesRow(row)) return          // faded: seen, not chosen
        const many = multiple && mode === "open"
        if (many && (mods & Qt.ControlModifier)) {
            setSelection(selected[p] ? selection.filter(x => x !== p) : selection.concat([p]))
            anchorRow = row
        } else if (many && (mods & Qt.ShiftModifier) && anchorRow >= 0) {
            const a = Math.min(anchorRow, row), b = Math.max(anchorRow, row)
            const list = []
            for (let i = a; i <= b; ++i) if (folder.takesRow(i) && !(folder.isDirAt(i) && !pickFolder)) list.push(folder.pathAt(i))
            setSelection(list)
        } else {
            setSelection([p])
            anchorRow = row
        }
        // Saving: a file clicked gives its name
        if (mode === "save" && !folder.isDirAt(row)) nameField.text = folder.nameAt(row)
    }
    function selectRows(rows, add) {
        const list = add ? selection.slice() : []
        for (const r of rows) {
            const p = folder.pathAt(r)
            if (p && folder.takesRow(r) && list.indexOf(p) < 0) list.push(p)
        }
        setSelection(multiple && mode === "open" ? list : list.slice(-1))
    }
    function selectAll() {
        if (!multiple || mode !== "open") return
        const list = []
        for (let i = 0; i < folder.count; ++i) if (folder.takesRow(i) && !folder.isDirAt(i)) list.push(folder.pathAt(i))
        setSelection(list)
    }
    readonly property Item view: listMode ? listView.view : gridView.view
    function focusView() { if (view) view.forceActiveFocus() }
    function revealCurrent() {
        if (currentRow < 0 && selection.length) currentRow = folder.indexOfPath(selection[0])
        if (currentRow >= 0 && view) view.positionViewAtIndex(currentRow, ListView.Contain)
    }
    onCurrentRowChanged: if (currentRow >= 0 && view) view.positionViewAtIndex(currentRow, ListView.Contain)

    property string typed: ""
    Timer { id: typedTimer; interval: 900; onTriggered: win.typed = "" }
    function viewKey(e) {
        const ctrl = e.modifiers & Qt.ControlModifier
        const alt = e.modifiers & Qt.AltModifier
        const shift = e.modifiers & Qt.ShiftModifier
        const cols = listMode ? 1 : gridView.columns
        const page = Math.max(1, listMode ? Math.floor(listView.view.height / listView.rowHeight)
                                          : Math.floor(gridView.view.height / gridView.view.cellHeight) * cols)
        let to = -1
        const from = currentRow < 0 ? -1 : currentRow
        switch (e.key) {
        case Qt.Key_Left: if (!alt && !listMode) to = Math.max(0, from - 1); break
        case Qt.Key_Right: if (!alt && !listMode) to = Math.min(folder.count - 1, from + 1); break
        case Qt.Key_Up: if (!alt) to = from < 0 ? 0 : Math.max(0, from - cols); break
        case Qt.Key_Down: to = from < 0 ? 0 : Math.min(folder.count - 1, from + cols); break
        case Qt.Key_Home: to = 0; break
        case Qt.Key_End: to = folder.count - 1; break
        case Qt.Key_PageUp: to = Math.max(0, from - page); break
        case Qt.Key_PageDown: to = Math.min(folder.count - 1, Math.max(0, from) + page); break
        }
        if (to >= 0 && folder.count > 0) {
            keyboardMoved = true
            if (shift) { if (anchorRow < 0) anchorRow = Math.max(0, from); selectRow(to, Qt.ShiftModifier) }
            else selectRow(to, 0)
            e.accepted = true
            return
        }
        // (the keys of the window's commands, commandEntries(): while the files have the keyboard)
        if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
            // A folder chosen opens, unless a folder is what's wanted
            if (selection.length === 1 && folder.isDirPath(selection[0]) && !(pickFolder && e.modifiers & Qt.ControlModifier)) openRow(folder.indexOfPath(selection[0]))
            else run("accept")
        }
        else if (e.key === Qt.Key_Backspace || (alt && e.key === Qt.Key_Up)) run("up")
        else if (alt && e.key === Qt.Key_Left) run("back")
        else if (alt && e.key === Qt.Key_Right) run("forward")
        else if (ctrl && e.key === Qt.Key_A) run("selectAll")
        else if (ctrl && e.key === Qt.Key_H) run("hidden")
        else if (ctrl && e.key === Qt.Key_L) run("goToPath")
        else if (ctrl && e.key === Qt.Key_F) run("find")
        else if (ctrl && e.key === Qt.Key_1) run("grid")
        else if (ctrl && e.key === Qt.Key_2) run("list")
        else if (e.key === Qt.Key_Escape) { if (folder.filter) bar.clearSearch(); else run("cancel") }
        else if ((e.text === "/" || e.text === "~") && !ctrl && !alt) bar.startPathEdit(e.text)
        else if (ctrl && shift && e.key === Qt.Key_N) run("newFolder")
        else if (typeToSelect(e)) return
        else return
        e.accepted = true
    }
    function typeToSelect(e) {
        if ((e.modifiers & (Qt.ControlModifier | Qt.AltModifier)) || !e.text || e.text.trim() === "" || e.text.charCodeAt(0) < 32) return false
        typed += e.text
        typedTimer.restart()
        const row = folder.find(typed, typed.length === 1 ? currentRow + 1 : Math.max(0, currentRow))
        if (row >= 0) { keyboardMoved = true; selectRow(row, 0) }
        e.accepted = true
        return true
    }
    function openRow(row) {
        const p = folder.pathAt(row)
        if (!p) return
        if (folder.isDirAt(row)) { bar.clearSearch(); folder.path = p; focusView(); return }
        if (!folder.takesRow(row)) { toast(fadedWhy()); return }
        if (mode === "open") { result([p]); return }
        if (mode === "save") { nameField.text = folder.nameAt(row); accept() }
    }
    function fadedWhy() {
        if (pickFolder) return qsTr("%1 wants a folder: choose one, or open it and choose “%2”.").arg(appName || qsTr("The app")).arg(acceptText)
        const f = filters[filterIndex]
        return f ? qsTr("Not a kind %1 takes here (%2). Another kind may be in the list at the bottom.").arg(appName || qsTr("the app")).arg(f.name)
                 : qsTr("%1 can't take this.").arg(appName || qsTr("The app"))
    }

    // ---- the answer ----
    property string problem: ""
    function accept() {
        problem = ""
        if (mode === "open") {
            const list = selection.filter(p => !folder.isDirPath(p))
            if (list.length) { result(list); return }
            if (selection.length === 1) { folder.path = selection[0]; return }
            problem = multiple ? qsTr("Choose one or more files.") : qsTr("Choose a file.")
            return
        }
        if (mode === "folder") {
            const dir = selection.length === 1 && folder.isDirPath(selection[0]) ? selection[0] : folder.path
            if (!dir.startsWith("/")) { problem = qsTr("Choose a folder."); return }
            result([dir])
            return
        }
        if (mode === "savefiles") {
            const dir = selection.length === 1 && folder.isDirPath(selection[0]) ? selection[0] : folder.path
            if (!dir.startsWith("/")) { problem = qsTr("Choose a folder to save in."); return }
            if (dir !== folder.path) { folder.path = dir }
            if (!folder.writable()) { problem = qsTr("Files can't be saved in %1.").arg(folder.title); return }
            const taken = files.filter(n => folder.exists(n))
            const save = (replace) => result(files.map(n => folder.join(replace ? n : folder.freeName(n))))
            if (!taken.length) { save(true); return }
            confirm.ask(taken.length === 1 ? qsTr("Replace “%1”?").arg(taken[0]) : qsTr("Replace %1 files?").arg(taken.length),
                        taken.length === 1 ? qsTr("A file with that name is already in %1. Replacing it overwrites what's in it.").arg(folder.title)
                                           : qsTr("%1 of these names are already in %2: %3. Replacing them overwrites what's in them.").arg(taken.length).arg(folder.title).arg(taken.join(", ")),
                        qsTr("Replace"), () => save(true),
                        { alt: qsTr("Keep both"), onAlt: () => save(false) })
            return
        }
        // save
        let name = nameField.text.trim()
        problem = folder.checkName(name)
        if (problem) { nameField.input.forceActiveFocus(); return }
        const target = folder.join(name)
        // A folder typed or chosen: go into it
        if (folder.isDirPath(target)) { folder.path = target; nameField.text = ""; return }
        // A name typed without an ending gets the filter's
        if (name.indexOf(".") < 0 && filterIndex >= 0) {
            const ext = folder.extensionFor(filters[filterIndex])
            if (ext !== "") { name += ext; nameField.text = name }
        }
        const path = folder.join(name)
        const slash = path.lastIndexOf("/")
        const dirPath = slash > 0 ? path.slice(0, slash) : "/"
        if (!FileOps.isDir(dirPath)) { problem = qsTr("There is no folder %1.").arg(dirPath); return }
        if (folder.exists(name)) {
            confirm.ask(qsTr("Replace “%1”?").arg(path.slice(slash + 1)),
                        qsTr("A file with that name is already in %1. Replacing it overwrites what's in it.").arg(dirPath.slice(dirPath.lastIndexOf("/") + 1) || "/"),
                        qsTr("Replace"), () => result([path]))
            return
        }
        result([path])
    }
    readonly property bool canAccept: {
        if (mode === "open") return selection.length > 0
        if (mode === "save") return nameField.text.trim() !== ""
        return folder.path.startsWith("/")
    }

    // ---- what Files' list and icons ask of their window, here ----
    function newFolder() {
        if (!folder.path.startsWith("/")) return
        const name = FileOps.newFolder(folder.path)
        if (!name) { toast(qsTr("Couldn't make a folder here.")); return }
        if (folder.filter) { folder.filter = ""; bar.clearSearch() }
        folder.refresh()
        const row = folder.indexOfName(name)
        if (row >= 0) { selectRow(row, 0); renamingPath = folder.pathAt(row); revealCurrent() }
    }
    function finishRename(path, name) {
        renamingPath = ""
        const slash = path.lastIndexOf("/")
        if (name && name !== path.slice(slash + 1)) {
            const why = FileOps.rename(path, name)
            if (why) toast(why)
            folder.refresh()
            const row = folder.indexOfName(name)
            if (row >= 0) selectRow(row, 0)
        }
        focusView()
    }
    function itemMenu(x, y) {}
    function backgroundMenu(x, y) {
        menu.openAt(x, y, [
            { id: "newFolder", label: qsTr("New Folder"), shortcut: "Ctrl+Shift+N", enabled: folder.path.startsWith("/") },
            { separator: true },
            { id: "grid", label: qsTr("As Icons"), shortcut: "Ctrl+1", checked: !win.listMode },
            { id: "list", label: qsTr("As List"), shortcut: "Ctrl+2", checked: win.listMode },
            { separator: true },
            { id: "hidden", label: qsTr("Show Hidden Files"), shortcut: "Ctrl+H", checked: folder.showHidden } ])
        menuAction = run
    }
    property var menuAction: null
    function dropInto(urls, dir) { return false }
    function tagColor(key) {
        for (const c of FileOps.tagColors) if (c.key === key) return c.color
        return "#94A3B8"
    }
    function sortBy(key) {
        if (prefs.sortKey === key) prefs.sortDescending = !prefs.sortDescending
        else { prefs.sortKey = key; prefs.sortDescending = key === "modified" || key === "size" }
    }
    // ---- the window's commands (src/ui/CommandList.qml): the menu button's card
    // (F10), the top bar's menus, the bar's More. Each of the portal's windows
    // has its own list (Open With and Print theirs).
    CommandList {
        id: commands
        window: win
        appName: qsTr("Files")
        helpAbout: "app:org.zirah.FilePicker"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go")]
        entries: () => win.commandEntries()
        onTriggered: (id) => win.run(id)
    }
    // An icon button's tip (HoverTip, ToolButton.qml): its command's name and keys
    function tipOf(id) { return commands.tipOf(id) }
    // The sidebar's places, in its order (PickerSidebar.qml)
    function goPlaces() {
        return FileOps.places.filter(p => p.section === "places" && p.path !== "applications:" && (mode === "open" || p.path !== "recent:"))
                     .concat(FileOps.pins, FileOps.places.filter(p => p.path === "/"))
    }
    function commandEntries() {
        const real = folder.path.startsWith("/")
        const many = multiple && mode === "open"
        const e = (menu, list) => list.map(x => Object.assign({ menu: menu }, x))
        const go = [
            { id: "back", label: qsTr("Back"), shortcut: "Alt+Left", enabled: folder.canGoBack, reason: qsTr("Nothing to go back to"), words: qsTr("previous") },
            { id: "forward", label: qsTr("Forward"), shortcut: "Alt+Right", enabled: folder.canGoForward, reason: qsTr("Nothing to go forward to"), words: qsTr("next") },
            { id: "up", label: qsTr("Enclosing Folder"), shortcut: "Alt+Up", enabled: folder.canGoUp, reason: qsTr("Already at the top"), words: qsTr("up parent") },
            { id: "goToPath", label: qsTr("Go to Path…"), shortcut: "Ctrl+L", enabled: bar.canEditPath, reason: qsTr("Not in Recent"), words: qsTr("location address type") },
            { separator: true } ]
        goPlaces().forEach((p, i) => go.push({ id: "place:" + i, label: p.label, checked: folder.path === p.path }))
        if (FileOps.drives.length)
            go.push({ id: "drives", label: qsTr("Drives"), words: qsTr("usb stick disk"),
                      submenu: FileOps.drives.map((d, i) => ({ id: "openDrive:" + i, label: d.name, enabled: !d.busy && d.state !== "blank" && d.state !== "locked",
                                                              reason: d.state === "locked" ? qsTr("Unlock it in Files first") : d.state === "blank" ? qsTr("It needs formatting first") : qsTr("The drive is busy"),
                                                              checked: !!d.path && folder.path === d.path })) })
        return e("file", [
            { id: "accept", label: acceptText, shortcut: pickFolder ? "Ctrl+Enter" : "Enter", enabled: canAccept,
              reason: mode === "save" ? qsTr("Type a name first") : mode === "open" ? (many ? qsTr("Choose one or more files") : qsTr("Choose a file")) : qsTr("Choose a folder") },
            { id: "cancel", label: qsTr("Cancel"), shortcut: "Esc", words: qsTr("close no") },
            { separator: true },
            { id: "newFolder", label: qsTr("New Folder"), shortcut: "Ctrl+Shift+N", enabled: real, reason: qsTr("Folders can’t be made here"), words: qsTr("make create directory") } ]).concat(e("edit", [
            commands.std("paste", { shortcut: "", enabled: real && FileOps.canPaste, reason: real ? qsTr("Copy something in Files first") : qsTr("Nothing can be pasted here") }),
            { separator: true },
            commands.std("selectAll", { enabled: many && folder.count > 0, reason: many ? qsTr("Nothing to choose here") : qsTr("Only one can be chosen here") }),
            { separator: true },
            commands.std("find", { words: qsTr("search look for") }) ]), e("view", [
            { id: "grid", label: qsTr("As Icons"), shortcut: "Ctrl+1", checked: !listMode, words: qsTr("grid thumbnails") },
            { id: "list", label: qsTr("As List"), shortcut: "Ctrl+2", checked: listMode, words: qsTr("rows columns") },
            { separator: true },
            { id: "sort", label: qsTr("Sort By"), words: qsTr("order arrange"), submenu: sortEntries() },
            { id: "hidden", label: qsTr("Show Hidden Files"), shortcut: "Ctrl+H", checked: folder.showHidden, words: qsTr("dot files") } ]), e("go", go))
    }
    function run(id) {
        if (id === "newfolder") id = "newFolder"     // (its name before)
        if (id.startsWith("sort:")) { prefs.sortKey = id.slice(5); return }
        if (id === "order:asc" || id === "order:desc") { prefs.sortDescending = id === "order:desc"; return }
        if (id.startsWith("crumb:")) { bar.clearSearch(); folder.path = id.slice(6); return }
        if (id.startsWith("place:")) {
            const p = goPlaces()[Number(id.slice(6))]
            if (p) { bar.clearSearch(); folder.path = p.path; focusView() }
            return
        }
        if (id.startsWith("openDrive:")) {
            const d = FileOps.drives[Number(id.slice(10))]
            if (!d || d.busy) return
            if (d.path) { bar.clearSearch(); folder.path = d.path; focusView() }
            else if (d.state !== "blank" && d.state !== "locked") { const why = FileOps.openDrive(d.key); if (why) toast(why) }
            return
        }
        switch (id) {
        case "accept": accept(); break
        case "cancel": cancel(); break
        case "newFolder": newFolder(); break
        case "paste": if (folder.path.startsWith("/")) FileOps.paste(folder.path); break
        case "selectAll": selectAll(); break
        case "find": bar.focusSearch(); break
        case "grid": setMode("grid"); break
        case "list": setMode("list"); break
        case "hidden": folder.showHidden = !folder.showHidden; break
        case "back": folder.back(); break
        case "forward": folder.forward(); break
        case "up": folder.up(); break
        case "goToPath": bar.startPathEdit(""); break
        }
    }
    function sortEntries() {
        const key = prefs.sortKey
        const words = qsTr("sort by order")
        return [
            { id: "sort:name", label: qsTr("Name"), checked: key === "name", words: words },
            { id: "sort:kind", label: qsTr("Kind"), checked: key === "kind", words: words },
            { id: "sort:size", label: qsTr("Size"), checked: key === "size", words: words },
            { id: "sort:modified", label: qsTr("Date Modified"), checked: key === "modified", words: words },
            { separator: true },
            { id: "order:asc", label: key === "modified" ? qsTr("Oldest First") : key === "size" ? qsTr("Smallest First") : qsTr("A to Z"), checked: !prefs.sortDescending, words: words },
            { id: "order:desc", label: key === "modified" ? qsTr("Newest First") : key === "size" ? qsTr("Largest First") : qsTr("Z to A"), checked: prefs.sortDescending, words: words } ]
    }
    function sortMenu(x, y) {
        menu.openAt(x, y, sortEntries())
        menuAction = run
    }
    // A file's path typed in the bar: its folder, with it chosen (Enter then takes it)
    property string pendingSelect: ""
    function showInFolder(path) {
        const slash = path.lastIndexOf("/")
        pendingSelect = path
        bar.clearSearch()
        folder.path = slash > 0 ? path.substring(0, slash) : "/"
        selectPending()
        if (mode === "save") nameField.text = path.slice(slash + 1)
        focusView()
    }
    function selectPending() {
        if (pendingSelect === "") return
        const row = folder.indexOfPath(pendingSelect)
        if (row >= 0) { pendingSelect = ""; selectRow(row, 0); revealCurrent() }
    }
    Connections { target: folder; function onContentsChanged() { win.selectPending() } }
    function selectMatch(prefix) {
        const row = folder.find(prefix, 0)
        if (row >= 0) { keyboardMoved = true; selectRow(row, 0); revealCurrent() }
    }
    function copyPaths(list) {}
    readonly property bool sideBySide: false
    property bool detailsOn: false
    function toggleSideBySide() {}
    function clearSearchField() { bar.clearSearch() }
    property alias dragCarrier: carrier
    property alias popupMenu: menu

    property string message: ""
    function toast(text) { if (!text) return; message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 5000; onTriggered: win.message = "" }
    Connections {
        target: FileOps
        function onDone(message) { folder.refresh() }
        function onDriveOpened(key, path, message) { if (path) { bar.clearSearch(); folder.path = path; win.focusView() } else if (message) win.toast(message) }
    }

    // (not while the menu card is open: Esc closes it)
    Shortcut { sequence: "Escape"; enabled: !bar.editing && !confirm.visible && !menu.visible && !commands.shown; onActivated: folder.filter ? bar.clearSearch() : win.run("cancel") }

    // ---- window ----
    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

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

        Panel {
            id: sidePanel
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: Math.round(Math.min(220, Math.max(180, frame.width * 0.2)))
            height: frame.height - y - frame.gap
            PickerSidebar {
                anchors.fill: parent
                host: win
                currentPath: folder.path
                showRecent: win.mode === "open"
                onPlaceClicked: (path) => { bar.clearSearch(); folder.path = path; win.focusView() }
            }
        }

        Panel {
            id: contentPanel
            anchors.left: sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height

            // Files' own bar: back and forward, the path (click it or type / or ~
            // to type one), a new folder, icons or list, the order, search
            Toolbar {
                id: bar
                z: 3   // its path suggestions hang over the files
                width: parent.width
                picker: true
                host: win
                folder: folder
                commands: commands
                onEscapePressed: win.focusView()
            }

            Item {
                id: viewArea
                anchors.top: bar.bottom; anchors.bottom: bottomBar.top
                width: parent.width
                clip: true
                FileGrid {
                    id: gridView
                    anchors.fill: parent
                    visible: !win.listMode && folder.count > 0
                    host: win
                    active: !win.listMode
                }
                FileList {
                    id: listView
                    anchors.fill: parent
                    visible: win.listMode && folder.count > 0
                    host: win
                    active: win.listMode
                }
                EmptyState {
                    anchors.fill: parent
                    visible: folder.count === 0 && !folder.searching && folder.path !== ""
                    host: win
                }
                MouseArea {
                    anchors.fill: parent
                    z: -1
                    visible: folder.count === 0
                    acceptedButtons: Qt.LeftButton | Qt.RightButton
                    onPressed: (e) => {
                        win.focusView()
                        if (e.button === Qt.RightButton) { const p = mapToItem(frame, e.x, e.y); win.backgroundMenu(p.x, p.y) }
                    }
                }
            }

            // ---- the bottom: name, kinds, the app's questions, the buttons ----
            Rectangle {
                id: bottomBar
                anchors.bottom: parent.bottom
                width: parent.width
                height: bottomCol.implicitHeight + 22
                color: win.mono ? win.c.bg || "#FFFFFF" : (win.t.dark ? Qt.rgba(1, 1, 1, 0.03) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.025))
                Rectangle { width: parent.width; height: 1; color: win.c.divider }

                Column {
                    id: bottomCol
                    x: 14; y: 12
                    width: parent.width - 28
                    spacing: 10

                    // Save: the name, and where it goes
                    Row {
                        visible: win.mode === "save"
                        width: parent.width
                        spacing: 10
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Name")
                            color: win.c.text
                            font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        }
                        Field {
                            id: nameField
                            width: Math.min(420, parent.width - 220)
                            placeholder: qsTr("Name of the file")
                            warn: win.problem !== ""
                            name: qsTr("File name")
                            onAccepted: win.run("accept")
                            onEdited: win.problem = ""
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(0, parent.width - nameField.width - 90)
                            elide: Text.ElideMiddle
                            text: folder.path.startsWith("/") ? qsTr("in %1").arg(folder.title) : ""
                            color: win.c.muted
                            font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                    }
                    // Save files: what comes here
                    Text {
                        visible: win.mode === "savefiles"
                        width: parent.width
                        elide: Text.ElideRight
                        text: qsTr("Saves %1 in %2").arg(win.files.join(", ")).arg(folder.title)
                        color: win.c.text
                        font.family: win.t.font; font.pixelSize: Theme.fs(13)
                    }

                    // The app's kinds of file and its questions
                    Flow {
                        id: extras
                        visible: (win.filters.length > 0 && !win.pickFolder) || win.choices.length > 0
                        width: parent.width
                        spacing: 16
                        Row {
                            visible: win.filters.length > 0 && !win.pickFolder
                            spacing: 8
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("Kind")
                                color: win.c.muted
                                font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                            }
                            Dropdown {
                                width: 200
                                menu: win.popupMenu
                                options: win.filters.map((f, i) => ({ value: i, label: f.name }))
                                current: win.filterIndex
                                onPicked: (v) => { win.filterIndex = v; win.setSelection(win.selection.filter((p) => { const r = folder.indexOfPath(p); return r < 0 || folder.takesRow(r) })) }
                                Accessible.name: qsTr("Kind of file")
                            }
                        }
                        Repeater {
                            model: win.choices
                            delegate: Row {
                                id: choice
                                required property var modelData
                                readonly property bool yesNo: (modelData.options || []).length === 0
                                height: 30
                                spacing: 8
                                Toggle {
                                    visible: choice.yesNo
                                    anchors.verticalCenter: parent.verticalCenter
                                    checked: win.picked[choice.modelData.id] === "true"
                                    name: choice.modelData.label
                                    onToggled: (on) => { const p = Object.assign({}, win.picked); p[choice.modelData.id] = on ? "true" : "false"; win.picked = p }
                                }
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: choice.modelData.label
                                    color: choice.yesNo ? win.c.text : win.c.muted
                                    font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                                }
                                Dropdown {
                                    visible: !choice.yesNo
                                    width: 160
                                    menu: win.popupMenu
                                    options: choice.modelData.options || []
                                    current: win.picked[choice.modelData.id]
                                    onPicked: (v) => { const p = Object.assign({}, win.picked); p[choice.modelData.id] = v; win.picked = p }
                                    Accessible.name: choice.modelData.label
                                }
                            }
                        }
                    }

                    Item {
                        width: parent.width
                        height: 32
                        // Who gets what's chosen (or what's wrong with it)
                        Row {
                            id: who
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.max(0, parent.width - buttons.width - 16)
                            spacing: 8
                            clip: true
                            AppIcon {
                                // (an app with no icon of its own shows none, not an empty tile)
                                visible: win.problem === "" && win.appName !== "" && (win.appIcon !== "" || win.appId.startsWith("org.zirah."))
                                anchors.verticalCenter: parent.verticalCenter
                                size: 22
                                appId: win.appId
                                icon: win.appIcon
                            }
                            PathIcon {
                                visible: win.problem !== ""
                                anchors.verticalCenter: parent.verticalCenter
                                path: "M12 4l9 16H3z M12 10v4 M12 17h.01"
                                size: 18; lineWidth: 2
                                color: win.mono ? win.c.text : (win.t.danger || "#DC2626")
                            }
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                width: who.width - 30
                                elide: Text.ElideRight
                                text: win.problem !== "" ? win.problem
                                    : win.appName === "" ? ""
                                    : win.saving ? qsTr("%1 can write only what you save here").arg(win.appName)
                                    : win.pickFolder ? qsTr("%1 gets only the folder you choose").arg(win.appName)
                                    : qsTr("%1 gets only what you choose").arg(win.appName)
                                color: win.problem !== "" ? (win.mono ? win.c.text : (win.t.danger || "#DC2626")) : win.c.muted
                                font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                                font.weight: win.problem !== "" ? Font.DemiBold : Font.Normal
                            }
                        }

                        Row {
                            id: buttons
                            anchors.right: parent.right
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            PushButton {
                                id: cancelButton
                                text: qsTr("Cancel"); onClicked: win.run("cancel")
                                HoverHandler { id: cancelButtonHover }
                                HoverTip { target: cancelButton; hovered: cancelButtonHover.hovered; command: "cancel"; text: qsTr("Cancel") }
                            }
                            PushButton {
                                id: acceptButton
                                primary: true
                                text: win.acceptText
                                enabled: win.canAccept
                                padding: 18
                                onClicked: win.run("accept")
                                HoverHandler { id: acceptButtonHover }
                                HoverTip { target: acceptButton; hovered: acceptButtonHover.hovered; command: "accept"; text: win.acceptText }
                            }
                        }
                    }
                }
            }
        }

        // The carrier Files' list drags with: here nothing is carried off
        Item {
            id: carrier
            property bool dragging: false
            function prepare(source, appId, paths) {}
            width: 1; height: 1; opacity: 0
            onDraggingChanged: if (!dragging) { x = 0; y = 0 }
        }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 60
            anchors.horizontalCenter: contentPanel.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: bottomBar.height + 26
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
            MouseArea { anchors.fill: parent; onClicked: win.message = "" }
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

        ContextMenu { id: menu; z: 70; onChosen: (id) => { const f = win.menuAction || win.run; win.menuAction = null; f(id) }; onClosed: if (!confirm.visible) win.focusView() }
        ConfirmDialog { id: confirm; z: 80; onClosed: win.focusView() }
    }
}
