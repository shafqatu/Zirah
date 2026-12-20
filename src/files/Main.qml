import QtQuick
import QtQuick.Window
import QtCore
import Ferrix.Ui
import Ferrix.App
import Ferrix.Files
import Ferrix.Clouds

// Ferrix Files. The window as USB Maker draws it: the theme's backdrop with
// the sidebar, the folder and the details pane floating on it as panels.
// Wayfire adds the outline, shadow and resize margin of the theme around it.
Window {
    id: win
    width: 1160; height: 720
    minimumWidth: 640; minimumHeight: 420
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: cloudPage === "all" ? qsTr("Cloud drives") : cloudPage.startsWith("bin:") ? qsTr("Recently deleted")
         : folder.filter ? qsTr("“%1” in %2").arg(folder.filter).arg(folder.title) : folder.title

    // The desktop's look, live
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
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0

    // ---- colours shared by the views -----------------------------------------
    function alpha(col, a) { const q = Qt.color(col); return Qt.rgba(q.r, q.g, q.b, a) }
    function mix(a, b, f) { a = Qt.color(a); b = Qt.color(b); return Qt.rgba(a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, 1) }
    // Selection: a solid band (a list row, a name) in the theme's selection
    // colour, or the accent where that is only a tint; and a soft one behind
    // a selected icon
    readonly property bool solidSel: Qt.color(t.cSelBg).a > 0.99
    readonly property color selStrong: solidSel ? t.cSelBg : t.accent
    readonly property color selStrongText: solidSel ? t.cSelText : t.onAccent
    readonly property color selSoft: mono ? "transparent" : alpha(t.accent, t.dark ? 0.24 : (square ? 0.16 : 0.13))
    readonly property color selRing: mono ? t.cText : alpha(t.accent, t.dark ? 0.75 : 0.55)
    readonly property color hoverFill: mono ? t.cHover : (t.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.045))
    readonly property color divider: c.divider

    // ---- what's shown, remembered between runs --------------------------------
    Settings {
        id: prefs
        category: "view"
        property string mode: "grid"
        property bool details: true
        property string sortKey: "name"
        property bool sortDescending: false
    }
    readonly property bool listMode: prefs.mode === "list"
    function setMode(m) { prefs.mode = m; Qt.callLater(() => { win.revealCurrent(); win.focusView() }) }
    property bool detailsOn: prefs.details
    onDetailsOnChanged: prefs.details = detailsOn
    // The guide (GuidePane.qml) takes the details' place
    property bool guideOn: false
    readonly property bool guideShown: guideOn && !sideBySide && cloudPage === "" && versionsPath === ""
    readonly property bool detailsShown: detailsOn && !guideOn && frame.width >= 860 && !sideBySide && cloudPage === "" && versionsPath === ""

    // ---- tabs: several folders in one window, each with its own history ----
    property var tabs: [({})]
    property int tab: 0
    readonly property string folderTitle: folder.title
    readonly property string folderPath: folder.path
    function saveTab() {
        const list = tabs.slice()
        list[tab] = { state: folder.saveState(), title: folder.title }
        tabs = list
    }
    function switchTab(i) {
        if (i === tab || i < 0 || i >= tabs.length) return
        saveTab()
        tab = i
        toolbar.clearSearch()
        folder.restoreState(tabs[i].state)
        focusView()
    }
    function newTab(path) {
        saveTab()
        const list = tabs.slice()
        const at = path || folder.path
        list.push({ state: { path: at, back: [], forward: [] }, title: "" })
        tabs = list
        tab = list.length - 1
        toolbar.clearSearch()
        folder.restoreState(list[tab].state)
        focusView()
    }
    function closeTab(i) {
        if (tabs.length <= 1) { win.close(); return }
        saveTab()
        const list = tabs.slice()
        list.splice(i, 1)
        const wasOpen = i === tab
        tabs = list
        tab = i < tab ? tab - 1 : Math.min(tab, list.length - 1)
        if (wasOpen) folder.restoreState(list[tab].state)
        focusView()
    }

    // ---- older versions of a file, in the folder's place (VersionsView.qml) ----
    property string versionsPath: ""
    property string versionsKey: ""
    // In the home folder; the Trash, cloud drives and other disks have none
    function hasVersions(path) { return path.startsWith(FileOps.homePath + "/") && !folder.isTrash && !folder.isApps && !inCloud }
    function showVersions(path, key) { versionsKey = key || ""; versionsPath = path }
    function hideVersions() {
        const path = versionsPath
        versionsPath = ""
        folder.refresh()
        const row = folder.indexOfPath(path)
        if (row >= 0 && !isSelected(path)) selectRow(row, 0)
        focusView()
    }

    // ---- side by side: a second folder beside this one ----
    property bool sideBySide: false
    function toggleSideBySide() {
        sideBySide = !sideBySide
        if (sideBySide) sidePane.show(sidePane.folder.path || folder.path)
    }
    property bool settled: false
    Timer { interval: 400; running: true; onTriggered: win.settled = true }

    FolderModel {
        id: folder
        sortKey: prefs.sortKey
        sortDescending: prefs.sortDescending
        Component.onCompleted: win.start()
        onPathChanged: {
            win.setSelection([])
            win.currentRow = -1
            win.anchorRow = -1
            win.renamingPath = ""
            win.updateVolume()
            win.cloudPage = ""
        }
        onErrorChanged: if (error) win.toast(error)
        onContentsChanged: {
            win.modelRevision++
            // Selected things that went away (trashed, renamed elsewhere) aren't selected any more
            const kept = win.selection.filter(p => folder.indexOfPath(p) >= 0)
            if (kept.length !== win.selection.length) win.setSelection(kept)
            // Rows move when the order changes: the keyboard's place follows what's chosen
            if (win.selection.length) {
                win.currentRow = folder.indexOfPath(win.selection[win.selection.length - 1])
                win.anchorRow = folder.indexOfPath(win.selection[0])
            }
            if (win.currentRow >= folder.count) win.currentRow = folder.count - 1
            win.updateVolume()
            if (win.pendingSelect !== "") {
                const row = folder.indexOfPath(win.pendingSelect)
                if (row >= 0) { win.pendingSelect = ""; win.selectRow(row, 0); win.revealCurrent() }
            }
        }
    }
    property alias folderModel: folder
    // Special folders (Documents, Pictures…) wear their place's sign
    readonly property var placeGlyphs: {
        const m = {}
        for (const p of FileOps.places)
            if (p.path.startsWith("/") && p.path !== "/" && p.path !== FileOps.trashPath && p.path !== FileOps.homePath) m[p.path] = p.icon
        return m
    }

    // Free space where this folder is (the status line), kept fresh with the drives' poll
    property var volume: ({})
    function updateVolume() { volume = folder.isApps ? ({}) : FileOps.volumeOf(folder.path) }
    Connections { target: FileOps; function onDrivesChanged() { win.updateVolume() } }

    // ---- start: a folder, or a file to show in its folder ---------------------
    property string pendingSelect: ""
    property bool showUnpacked: false     // go into what the archive had in it (--unpack)
    function start() {
        // Locked drives already here when Files opens aren't asked about;
        // ones plugged in from now on are
        const locked = {}
        for (const d of FileOps.drives) if (d.state === "locked") locked[d.key] = true
        lockedSeen = locked
        drivesListed = true
        const args = Qt.application.arguments
        const older = args.indexOf("--older-versions") > 0   // (the other apps' File menus)
        let search = ""
        for (const a of args) if (a.startsWith("--search=")) search = a.slice(9)
        if (search) Qt.callLater(() => toolbar.searchText = search)
        for (let i = 1; i < args.length; ++i) {
            let a = args[i]
            if (a === "applications:" || a === "recent:" || a === "network:") { folder.path = a; return }
            if (a.startsWith("file://")) a = decodeURIComponent(a.substring(7))
            if (!a.startsWith("/")) continue
            if (FileOps.isDir(a)) { folder.path = a; return }
            const slash = a.lastIndexOf("/")
            pendingSelect = a
            folder.path = slash > 0 ? a.substring(0, slash) : "/"
            if (older) showVersions(a, "")
            // An archive opened just this once (src/once): unpacked beside itself in its locker, and shown
            else if (args.indexOf("--unpack") > 0 && FileOps.unpacksOnOpen(a)) Qt.callLater(() => {
                const why = FileOps.unpack(a)
                if (why) toast(why)
                else showUnpacked = true
            })
            return
        }
        folder.path = FileOps.homePath
    }
    // Opens the folder a search result is in, with it selected
    function showInFolder(path) {
        const slash = path.lastIndexOf("/")
        pendingSelect = path
        folder.path = slash > 0 ? path.substring(0, slash) : "/"
        toolbar.clearSearch()
        const row = folder.indexOfPath(path)
        if (row >= 0) { pendingSelect = ""; selectRow(row, 0); revealCurrent() }
        focusView()
    }

    function clearSearchField() { toolbar.clearSearch() }

    // ---- selection ----------------------------------------------------------
    property var selected: ({})         // path → true
    property var selection: []          // the selected paths, in the order chosen
    property int currentRow: -1         // the keyboard's place
    property int anchorRow: -1          // where Shift ranges start
    property bool keyboardMoved: false  // shows the focus ring after the keyboard moved it
    property string renamingPath: ""
    function setSelection(list) {
        const m = {}
        for (const p of list) m[p] = true
        selected = m
        selection = list
    }
    function isSelected(path) { return selected[path] === true }
    function selectRow(row, mods) {
        const p = folder.pathAt(row)
        if (!p) return
        if (mods & Qt.ControlModifier) {
            setSelection(isSelected(p) ? selection.filter(x => x !== p) : selection.concat([p]))
            anchorRow = row
        } else if ((mods & Qt.ShiftModifier) && anchorRow >= 0) {
            const a = Math.min(anchorRow, row), b = Math.max(anchorRow, row)
            const list = []
            for (let i = a; i <= b; ++i) list.push(folder.pathAt(i))
            setSelection(list)
        } else {
            setSelection([p])
            anchorRow = row
        }
        currentRow = row
    }
    function selectRows(rows, add) {
        const list = add ? selection.slice() : []
        for (const r of rows) {
            const p = folder.pathAt(r)
            if (p && list.indexOf(p) < 0) list.push(p)
        }
        setSelection(list)
    }
    function selectAll() {
        const list = []
        for (let i = 0; i < folder.count; ++i) list.push(folder.pathAt(i))
        setSelection(list)
    }
    property int modelRevision: 0
    readonly property int selectedRow: { modelRevision; return selection.length === 1 ? folder.indexOfPath(selection[0]) : -1 }

    // ---- the view -----------------------------------------------------------
    readonly property Item view: listMode ? listView.view : gridView.view
    function focusView() { if (view) view.forceActiveFocus() }
    function revealCurrent() {
        if (currentRow < 0 && selection.length) currentRow = folder.indexOfPath(selection[0])
        if (currentRow >= 0 && view) view.positionViewAtIndex(currentRow, ListView.Contain)
    }
    onCurrentRowChanged: if (currentRow >= 0 && view) view.positionViewAtIndex(currentRow, ListView.Contain)

    // Type a name's first letters to go to it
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
        if (folder.isApps) {
            // Applications isn't a folder: open, uninstall, search
            if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) { if (selection.length === 1) openRow(selectedRow) }
            else if (e.key === Qt.Key_Delete) uninstallSelection()
            else if (alt && e.key === Qt.Key_Left) folder.back()
            else if (alt && e.key === Qt.Key_Right) folder.forward()
            else if (ctrl && e.key === Qt.Key_F) toolbar.focusSearch()
            else if (ctrl && e.key === Qt.Key_I) detailsOn = !detailsOn
            else if (e.key === Qt.Key_Escape) setSelection([])
            else if (typeToSelect(e)) return
            else return
            e.accepted = true
            return
        }
        if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) { if (selection.length === 1) openRow(selectedRow) }
        else if (e.key === Qt.Key_Delete) trashSelection()
        else if (e.key === Qt.Key_F2) startRename()
        else if (e.key === Qt.Key_Backspace || (alt && e.key === Qt.Key_Up)) folder.up()
        else if (alt && e.key === Qt.Key_Left) folder.back()
        else if (alt && e.key === Qt.Key_Right) folder.forward()
        else if (ctrl && e.key === Qt.Key_A) selectAll()
        else if (ctrl && !shift && e.key === Qt.Key_Z) undo()
        else if (ctrl && e.key === Qt.Key_T) newTab("")
        else if (ctrl && e.key === Qt.Key_W) closeTab(tab)
        else if (ctrl && (e.key === Qt.Key_Tab || e.key === Qt.Key_Backtab)) { if (tabs.length > 1) switchTab((tab + (shift || e.key === Qt.Key_Backtab ? tabs.length - 1 : 1)) % tabs.length) }
        else if (e.key === Qt.Key_F3) toggleSideBySide()
        else if (ctrl && shift && e.key === Qt.Key_C) run("copypath")
        else if (ctrl && e.key === Qt.Key_L) toolbar.startPathEdit("")
        else if (ctrl && e.key === Qt.Key_C && selection.length) run("copy")
        else if (ctrl && e.key === Qt.Key_X && selection.length && !folder.isTrash) run("cut")
        else if (ctrl && e.key === Qt.Key_V && !folder.isTrash) run("paste")
        else if (ctrl && e.key === Qt.Key_H) folder.showHidden = !folder.showHidden
        else if (ctrl && e.key === Qt.Key_F) toolbar.focusSearch()
        else if (ctrl && e.key === Qt.Key_I) detailsOn = !detailsOn
        else if (ctrl && e.key === Qt.Key_1) setMode("grid")
        else if (ctrl && e.key === Qt.Key_2) setMode("list")
        else if (ctrl && shift && e.key === Qt.Key_N && !folder.isTrash) newFolder()
        else if (e.key === Qt.Key_Escape) { if (folder.filter) toolbar.clearSearch(); else setSelection([]) }
        else if (e.key === Qt.Key_Space && !ctrl && !alt && selection.length >= 1) quickLook.show(selection[0])
        else if (startTyping(e)) return
        else return
        e.accepted = true
    }
    // Typing in a folder: the path as text, going on from here (the name
    // typed is chosen in the folder as you go); in the Trash, the first
    // letters of a name choose it
    function startTyping(e) {
        if ((e.modifiers & (Qt.ControlModifier | Qt.AltModifier)) || !e.text || e.text.trim() === "" || e.text.charCodeAt(0) < 32) return false
        if (!toolbar.startPathEdit(e.text)) return typeToSelect(e)
        e.accepted = true
        return true
    }
    // Quick Look's arrows: the next item along, chosen; its path
    function stepSelection(delta) {
        if (folder.count === 0) return ""
        const from = currentRow >= 0 ? currentRow : (selection.length ? folder.indexOfPath(selection[0]) : -1)
        const to = Math.max(0, Math.min(folder.count - 1, from + delta))
        keyboardMoved = true
        selectRow(to, 0)
        revealCurrent()
        return folder.pathAt(to)
    }
    function selectMatch(prefix) {
        const row = folder.find(prefix, 0)
        if (row >= 0) { keyboardMoved = true; selectRow(row, 0); revealCurrent() }
    }
    function copyPaths(list) {
        if (!list.length) return
        FileOps.copyPaths(list)
        toast(list.length === 1 ? qsTr("Copied %1").arg(list[0]) : qsTr("%1 paths copied.").arg(list.length))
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

    // ---- actions -----------------------------------------------------------
    function openRow(row) {
        const p = folder.pathAt(row)
        if (!p) return
        // A big file that's only at the service, on a metered network: ask first
        if (inCloud && !folder.isDirAt(row) && Clouds.metered && (Clouds.state.settings || {}).metered !== "normal") {
            const it = folder.itemAt(row)
            if (it.cloud === "online" && it.size > 50e6 && askedBig !== p) {
                confirm.ask(qsTr("Fetch “%1” on a metered network?").arg(it.name),
                            qsTr("It’s %1, and this network counts what comes down.").arg(it.sizeText), qsTr("Fetch it"),
                            () => { win.askedBig = p; win.openRow(row) }, { danger: false })
                return
            }
        }
        if (inCloud && !folder.isDirAt(row) && (!Clouds.online || cloudDrive.status === "offline") && folder.itemAt(row).cloud === "online") {
            toast(!Clouds.online ? qsTr("“%1” is only at %2, and there’s no internet now.").arg(folder.nameAt(row)).arg(cloudDrive.label)
                                 : qsTr("“%1” is only at %2, which can’t be reached right now.").arg(folder.nameAt(row)).arg(cloudDrive.name))
            return
        }
        if (folder.isApps) { const why = FileOps.openApp(folder.appIdAt(row)); if (why) toast(why); return }
        if (folder.isTrash) { toast(qsTr("Put it back to open it.")); return }
        if (folder.isDirAt(row)) { folder.path = p; return }
        if (FileOps.unpacksOnOpen(p)) { const why = FileOps.unpack(p); if (why) toast(why); return }
        const msg = FileOps.open(p)
        if (msg) toast(msg)
    }
    function openPath(p) {
        const row = folder.indexOfPath(p)
        if (row >= 0) { openRow(row); return }
        if (FileOps.isDir(p)) { folder.path = p; return }
        if (FileOps.unpacksOnOpen(p)) { const why = FileOps.unpack(p); if (why) toast(why); return }
        const msg = FileOps.open(p)
        if (msg) toast(msg)
    }
    function newFolder() {
        if (folder.isTrash || folder.isApps) return
        const name = FileOps.newFolder(folder.path)
        if (!name) { toast(qsTr("Couldn't make a folder here.")); return }
        if (folder.filter) { folder.filter = ""; toolbar.clearSearch() }
        folder.refresh()
        const row = folder.indexOfName(name)
        if (row >= 0) { selectRow(row, 0); renamingPath = folder.pathAt(row); revealCurrent() }
    }
    function trashSelection() {
        if (!selection.length) return
        if (folder.isApps) { uninstallSelection(); return }
        if (inCloud) { cloudDelete(selection); return }
        if (folder.isTrash) { deleteSelection(); return }
        const msg = FileOps.moveToTrash(selection)
        const n = selection.length
        setSelection([])
        folder.refresh()
        toast(msg || (n === 1 ? qsTr("Moved to the Trash.") : qsTr("%1 items moved to the Trash.").arg(n)), !msg)
    }
    function deleteSelection() {
        const list = selection
        confirm.ask(list.length === 1 ? qsTr("Delete this item for good?") : qsTr("Delete %1 items for good?").arg(list.length),
                    qsTr("It can't be put back afterwards."), qsTr("Delete"),
                    () => { const msg = FileOps.deleteForever(list); setSelection([]); folder.refresh(); if (msg) toast(msg) })
    }
    function emptyTrash() {
        confirm.ask(qsTr("Empty the Trash?"), qsTr("Everything in it is deleted for good, older versions too."), qsTr("Empty Trash"),
                    () => { const msg = FileOps.emptyTrash(); folder.refresh(); if (msg) toast(msg) })
    }
    function finishRename(path, name) {
        if (renamingPath !== path) return
        renamingPath = ""
        const msg = FileOps.rename(path, name)
        if (msg) { toast(msg); focusView(); return }
        folder.refresh()
        const slash = path.lastIndexOf("/")
        const row = folder.indexOfPath(path.substring(0, slash + 1) + name.trim())
        if (row >= 0) selectRow(row, 0)
        focusView()
    }
    function startRename() {
        if (folder.isTrash || folder.isApps) return
        if (selection.length === 1) {
            currentRow = folder.indexOfPath(selection[0])
            revealCurrent()
            renamingPath = selection[0]
        } else if (selection.length > 1) renameMany.ask(selection)   // several: the rename dialog
    }
    function restoreSelection() {
        const msg = FileOps.restore(selection)
        setSelection([])
        folder.refresh()
        toast(msg || qsTr("Put back where it was."))
    }
    // Files dropped on a folder (here, in the sidebar, the path): moved, or copied from another disk
    function dropInto(urls, dir) {
        const paths = FileOps.localPaths(urls)
        if (!paths.length) return false
        if (dir === FileOps.trashPath) {
            const list = paths.filter(p => !p.startsWith(FileOps.trashPath + "/"))
            if (!list.length) return false
            const why = FileOps.moveToTrash(list)
            setSelection([])
            folder.refresh()
            toast(why || (list.length === 1 ? qsTr("Moved to the Trash.") : qsTr("%1 items moved to the Trash.").arg(list.length)), !why)
            return true
        }
        const why = FileOps.transfer(paths, dir)
        if (why) toast(why)
        return why === ""
    }

    property string message: ""
    property bool messageUndo: false   // the message offers Undo
    property int seenUndo: 0
    // A message; with offerUndo, an Undo button beside it (for what just happened)
    function toast(text, offerUndo) {
        message = text
        messageUndo = offerUndo === true && FileOps.undoText !== ""
        seenUndo = FileOps.undoSerial
        toastTimer.restart()
    }
    Timer { id: toastTimer; interval: 6000; onTriggered: { win.message = ""; win.messageUndo = false } }
    function undo() {
        const said = FileOps.undo()
        folder.refresh()
        if (said) toast(said)
        else if (message) { message = ""; messageUndo = false }
    }

    Connections {
        target: FileOps
        function onReveal(path) {
            const slash = path.lastIndexOf("/")
            if (path.substring(0, slash) !== folder.path) return
            if (showUnpacked) {
                showUnpacked = false
                if (FileOps.isDir(path)) { folder.path = path; return }
            }
            folder.refresh()
            pendingSelect = path
            const row = folder.indexOfPath(path)
            if (row >= 0) { pendingSelect = ""; selectRow(row, 0); revealCurrent() }
        }
        function onDone(message) { folder.refresh(); if (message) win.toast(message, FileOps.undoSerial !== win.seenUndo) }
        function onEjected(path, message) {
            if (folder.path === path || folder.path.startsWith(path + "/")) folder.path = FileOps.homePath
            win.toast(message)
        }
        function onDriveOpened(key, path, message) {
            if (path) { toolbar.clearSearch(); folder.path = path }
            if (message && !unlockDialog.visible) win.toast(message)
        }
        function onFormatted(key, path, message) {
            // A failure stays in the dialog to read; the rest is said here
            const inDialog = formatDialog.visible && formatDialog.working && path === ""
            formatDialog.finished(message, path !== "")
            if (path) { toolbar.clearSearch(); folder.path = path }
            if (!inDialog) win.toast(message)
        }
    }

    // ---- drives: open, eject, format (FileOps, fileops-drives.cpp) ----
    function openDrive(d) {
        const why = FileOps.openDrive(d.key)
        if (why) toast(why)
    }
    function unlockDrive(d) { unlockDialog.ask(d) }
    function connectToServer(address) { connectDialog.ask(address) }

    // ---- cloud drives (src/clouds: the sidebar's section, the banner, the
    // details pane's card, Share a link, Recently deleted, All drives) ----
    property string cloudPage: ""          // "all" or "bin:<drive id>"; "" shows the folder
    property string askedBig: ""
    readonly property var cloudDrive: { Clouds.state; return Clouds.driveFor(folder.path) }
    readonly property bool inCloud: cloudDrive.id !== undefined
    readonly property var cloudPageDrive: { if (!cloudPage.startsWith("bin:")) return ({}); for (const d of Clouds.drives) if (d.id === cloudPage.slice(4)) return d; return ({}) }
    function showCloudPage(p) { cloudPage = p; setSelection([]) }
    function askConfirm(title, body, action, accept, options) { confirm.ask(title, body, action, accept, options) }
    function openCloud(path) { cloudPage = ""; toolbar.clearSearch(); folder.path = path; focusView() }
    property var menuCloud: null
    function cloudMenu(x, y, d) {
        menuCloud = d
        menu.openAt(x, y, [
            { id: "clouddrive:open", label: qsTr("Open"), enabled: d.mounted === true },
            { id: "clouddrive:bin", label: qsTr("Recently deleted") },
            { id: "clouddrive:sync", label: qsTr("Look for changes now"), enabled: d.mounted === true },
            { separator: true },
            { id: "clouddrive:pause", label: Clouds.paused ? qsTr("Resume uploads") : qsTr("Pause uploads") },
            { id: "clouddrive:all", label: qsTr("All drives") },
            { id: "clouddrive:accounts", label: qsTr("Accounts…") } ])
    }
    function cloudDriveAction(id, d) {
        if (id === "clouddrive:open") openCloud(d.mount)
        else if (id === "clouddrive:bin") showCloudPage("bin:" + d.id)
        else if (id === "clouddrive:sync") Clouds.ask("syncNow", {}, () => toast(qsTr("Looking for changes in %1…").arg(d.name)))
        else if (id === "clouddrive:pause") Clouds.ask("pause", { on: !Clouds.paused }, () => {})
        else if (id === "clouddrive:all") showCloudPage("all")
        else if (id === "clouddrive:accounts") { const why = Clouds.openAccounts(""); if (why) toast(why) }
    }
    function keepFolder(path, room) {
        const go = () => Clouds.ask("keep", { path: path }, (r) => {
            if (r.error) toast(r.error)
            else toast(qsTr("Keeping “%1” on this computer: its files are coming down.").arg(path.split("/").pop()))
        })
        if (room && room.bytes > room.free) { toast(qsTr("“%1” is bigger than the room this computer has.").arg(path.split("/").pop())); return }
        if (room && room.bytes > 2e9)
            confirm.ask(qsTr("Keep “%1” on this computer?").arg(path.split("/").pop()),
                        qsTr("Its %1 come down and stay, in step with %2.").arg(Clouds.sizeText(room.bytes)).arg(cloudDrive.label), qsTr("Keep it"), go, { danger: false })
        else go()
    }
    function stopKeeping(path) {
        confirm.ask(qsTr("Stop keeping “%1” on this computer?").arg(path.split("/").pop()),
                    qsTr("Changes made here go up first. Then the copy here is removed; the files stay at %1, and open from there.").arg(cloudDrive.label || qsTr("the service")),
                    qsTr("Stop keeping"), () => Clouds.ask("unkeep", { path: path }, (r) => toast(r.error || qsTr("“%1” is online only again.").arg(path.split("/").pop()))), { danger: false })
    }
    function shareLink(path) { shareSheet.ask(path) }
    function openOnWeb(path) {
        Clouds.ask("web", { path: path }, (r) => {
            if (r.error) { toast(r.error); return }
            const why = Clouds.openUrl(r.url)
            if (why) toast(why)
        })
    }
    function sendLinkNearby(url) {
        const why = FileOps.sendNearby([url])
        if (why) toast(why)
    }
    // Deleting in a cloud drive: to the service's bin (not this computer's
    // Trash, which would fetch it all first), or gone at once where there's none
    function cloudDelete(list) {
        const d = cloudDrive
        const none = d.bin === "none"
        const n = list.length
        const what = n === 1 ? qsTr("“%1”").arg(list[0].split("/").pop()) : qsTr("%1 items").arg(n)
        confirm.ask(none ? qsTr("Delete %1 for good?").arg(what) : qsTr("Move %1 to %2’s bin?").arg(what).arg(d.label),
                    none ? qsTr("This server has no bin, so it can’t be put back.")
                         : qsTr("It goes from every device. %1").arg(d.bin === "list" ? qsTr("Put it back from Recently deleted.") : qsTr("Put it back from the bin on %1’s web page.").arg(d.label)),
                    none ? qsTr("Delete") : qsTr("Move to bin"),
                    () => { const msg = FileOps.deleteForever(list); setSelection([]); folder.refresh(); toast(msg || (none ? qsTr("Deleted.") : qsTr("Moved to %1’s bin.").arg(d.label))) })
    }
    // A locked drive plugged in while Files is open: ask for its password then
    property var lockedSeen: ({})
    property bool drivesListed: false
    Connections {
        target: FileOps
        function onDrivesChanged() {
            // (a stick that goes and comes back is asked about again)
            const seen = win.lockedSeen, now = {}
            let ask = null
            for (const d of FileOps.drives) {
                if (d.state !== "locked") continue
                now[d.key] = true
                if (!seen[d.key] && win.drivesListed && !ask) ask = d
            }
            win.lockedSeen = now
            win.drivesListed = true
            if (ask && win.active && !unlockDialog.visible && !formatDialog.visible) unlockDialog.ask(ask)
        }
    }
    function ejectDrive(d) {
        // Leave it first, so nothing here keeps it busy
        if (d.path && (folder.path === d.path || folder.path.startsWith(d.path + "/"))) folder.path = FileOps.homePath
        const why = FileOps.eject(d.key)
        if (why) toast(why)
    }
    function formatDrive(d) {
        if (!d.canFormat) { toast(d.busy ? qsTr("“%1” is busy. Try again in a moment.").arg(d.name) : qsTr("“%1” can’t be formatted.").arg(d.name)); return }
        formatDialog.ask(d)
    }
    // A place's right-click menu (a pinned folder: take it off; any: Terminal)
    property var menuPlace: null
    function placeMenu(x, y, place) {
        menuPlace = place
        const list = []
        if (place.path.startsWith("/")) list.push({ id: "placeterminal", label: qsTr("Open in Terminal") })
        if (place.pinned) list.push({ separator: true }, { id: "unpin", label: qsTr("Remove from Sidebar") })
        if (list.length && list[0].separator) list.shift()
        if (list.length) menu.openAt(x, y, list)
    }
    property var menuDrive: null
    function driveMenu(x, y, d) {
        menuDrive = d
        const idle = !d.busy
        menu.openAt(x, y, [
            { id: "drive:open", label: d.state === "locked" ? qsTr("Unlock…") : qsTr("Open"), enabled: idle && d.state !== "blank" },
            { separator: true },
            { id: "drive:viruses", label: qsTr("Check for viruses"), detail: qsTr("On this computer only"), icon: lensMark },
            { id: "drive:format", label: qsTr("Format…"), enabled: idle && d.canFormat, danger: true },
            { id: "drive:eject", label: qsTr("Eject"), enabled: idle && d.drive !== "" } ].filter(i => i.id !== "drive:viruses" || (d.state === "open" && FileOps.canCheckViruses())))
    }
    function driveAction(id, d) {
        if (!d) return
        if (id === "drive:open") { if (d.state === "open") { toolbar.clearSearch(); folder.path = d.path } else if (d.state === "locked") unlockDrive(d); else openDrive(d) }
        else if (id === "drive:viruses") { const why = FileOps.checkForViruses([d.path]); if (why) toast(why) }
        else if (id === "drive:format") formatDrive(d)
        else if (id === "drive:eject") ejectDrive(d)
    }

    // The selected app in Applications goes through the shell's Uninstall dialog
    function uninstallSelection() {
        if (!folder.isApps || selection.length !== 1) return
        const why = FileOps.uninstallApp(folder.appIdAt(selectedRow))
        if (why) toast(why)
    }
    function installPackages(paths) {
        for (const p of paths) {
            const why = FileOps.installPackage(p)
            if (why) { toast(why); return }
        }
    }

    function itemMenu(x, y) {
        const one = selection.length === 1
        if (folder.isApps) {
            menu.openAt(x, y, [
                { id: "open", label: qsTr("Open"), shortcut: "Enter", enabled: one },
                { separator: true },
                { id: "uninstall", label: qsTr("Uninstall…"), enabled: one } ])
            return
        }
        if (folder.isTrash) {
            menu.openAt(x, y, [
                { id: "restore", label: qsTr("Put Back") },
                { separator: true },
                { id: "delete", label: qsTr("Delete for Good…"), danger: true, shortcut: "Delete" } ])
            return
        }
        const item = one ? folder.itemAt(selectedRow) : null
        const picture = one && /\.(jpe?g|png|webp)$/i.test(selection[0])
        const pkg = one && item && item.kind === "pkg"
        const list = [
            { id: "open", label: qsTr("Open"), shortcut: "Enter", enabled: one },
            { id: "quicklook", label: qsTr("Quick Look"), shortcut: "Space", enabled: one } ]
        // (a file that's only at a cloud service would have to come down to tell what it is)
        const once = one && item && !item.isDir && ["online", "fetching"].indexOf(item.cloud) < 0 && FileOps.canOpenOnce(selection[0])
        if (one && item && !item.isDir && hasVersions(selection[0])) list.push({ id: "versions", label: qsTr("Older Versions…") })
        if (one && item && item.where) list.push({ id: "reveal", label: qsTr("Show in Folder") })
        list.push({ id: "rename", label: one ? qsTr("Rename…") : qsTr("Rename %1 Items…").arg(selection.length), shortcut: "F2" })
        if (pkg) list.splice(1, 0, { id: "install", label: qsTr("Install…") })
        const isDir = one && item && item.isDir
        if (one && !isDir && !folder.isTrash) list.splice(1, 0, { id: "openwith", label: qsTr("Open With…") })
        if (isDir) list.splice(1, 0, { id: "newtab", label: qsTr("Open in New Tab") })
        if (isDir) list.push({ id: "pin", label: qsTr("Pin to Sidebar") }, { id: "terminal", label: qsTr("Open in Terminal") })
        if (isDir && FileOps.hasMarkdown(selection[0])) list.push({ id: "readnotes", label: qsTr("Read in Notes") })
        if (sideBySide && sidePane.folder.path.startsWith("/") && !folder.isTrash) {
            const there = sidePane.folder.title
            list.push({ separator: true }, { id: "copyother", label: qsTr("Copy to “%1”").arg(there) }, { id: "moveother", label: qsTr("Move to “%1”").arg(there) })
        }
        const archive = one && FileOps.isArchive(selection[0])
        if (archive) list.splice(1, 0, { id: "unpack", label: qsTr("Unpack") })
        if (!archive) list.push({ id: "compress", label: selection.length === 1 ? qsTr("Compress to Zip") : qsTr("Compress %1 Items to Zip").arg(selection.length), enabled: !FileOps.busy })
        // Right under Open, whatever else came between
        if (once) list.splice(1, 0, { id: "once", label: qsTr("Open just this once"), detail: qsTr("Thrown away when it closes"), icon: hourglass })
        // (not what's only at a cloud service: checking it would fetch it all)
        if (FileOps.canCheckViruses() && !selection.slice(0, 300).some(p => ["online", "fetching"].indexOf((folder.itemAt(folder.indexOfPath(p)) || {}).cloud) >= 0))
            list.splice(once ? 2 : 1, 0, { id: "viruses", label: qsTr("Check for viruses"), detail: qsTr("On this computer only"), icon: lensMark })
        if (one && item && !item.isDir && Meaning.on && ["online", "fetching"].indexOf(item.cloud) < 0 && (Meaning.pictures || !/\.(jpe?g|png|webp|gif|heic|avif|bmp|tiff?)$/i.test(selection[0])))
            list.push({ id: "similar", label: qsTr("Find similar") })
        if (picture) list.push({ id: "wallpaper", label: qsTr("Set as Wallpaper") })
        // Workflows ›: the ones that take these files (Ferrix Workflows), asked for now, filled in when known
        workflowFiles = FileWorkflows.filesFor(selection)
        if (workflowFiles.length) {
            FileWorkflows.ask(workflowFiles)
            list.push({ id: "workflows", label: qsTr("Workflows"), icon: flowMark, submenu: workflowMenu() })
        }
        // To a phone or computer nearby (Nearby Share, LocalSend's protocol)
        if (folder.path.startsWith("/")) list.push({ id: "nearby", label: qsTr("Send to a Nearby Device…") })
        // Cloud drives: keep a folder here, share a link, the service's page
        if (inCloud && one) {
            const kept = Clouds.keptFor(selection[0])
            const cloudItems = []
            if (isDir && kept.path === undefined) cloudItems.push({ id: "cloud:keep", label: qsTr("Keep on This Computer") })
            if (isDir && kept.path !== undefined && cloudDrive.mount + "/" + kept.path === selection[0]) cloudItems.push({ id: "cloud:unkeep", label: qsTr("Stop Keeping (Free Up Space)") })
            if (cloudDrive.canShare) cloudItems.push({ id: "cloud:share", label: qsTr("Share a Link…") })
            cloudItems.push({ id: "cloud:web", label: qsTr("Open on the Web") })
            list.push({ separator: true })
            for (const c of cloudItems) list.push(c)
        }
        const trashItem = inCloud ? { id: "trash", label: cloudDrive.bin === "none" ? qsTr("Delete…") : qsTr("Delete (to %1’s Bin)…").arg(cloudDrive.label), shortcut: "Delete" }
                                  : { id: "trash", label: qsTr("Move to Trash"), shortcut: "Delete" }
        const cameFrom = one && item && !item.isDir && FileOps.cameFrom(selection[0]).known ? [{ id: "origin", label: qsTr("Where it came from"), icon: globeMark }] : []
        menu.openAt(x, y, list.concat([{ separator: true }], cameFrom, [
            { id: "copy", label: qsTr("Copy"), shortcut: "Ctrl+C" },
            { id: "cut", label: qsTr("Cut"), shortcut: "Ctrl+X" },
            { id: "copypath", label: selection.length === 1 ? qsTr("Copy Path") : qsTr("Copy Paths"), shortcut: "Ctrl+Shift+C" },
            { separator: true },
            { id: "tag", swatches: tagSwatches(selection) },
            { separator: true },
            { id: "details", label: qsTr("Show Details"), shortcut: "Ctrl+I", checked: win.detailsOn && !win.guideOn },
            { separator: true },
            trashItem ]))
    }
    // "Check for viruses" (src/viruscheck)
    readonly property string lensMark: "M11 4a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M16 16l4.5 4.5"
    // "Open it just this once" (src/once)
    readonly property string hourglass: "M7 3h10 M7 21h10 M8 3c0 4.5 8 4.5 8 9s-8 4.5-8 9 M16 3c0 4.5-8 4.5-8 9s8 4.5 8 9"
    readonly property string globeMark: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M3 12h18 M12 3c2.5 2.6 3.8 5.6 3.8 9s-1.3 6.4-3.8 9c-2.5-2.6-3.8-5.6-3.8-9s1.3-6.4 3.8-9z"
    // In Downloads, where files come from the internet all the time, the globe says what it means
    readonly property bool inDownloads: FileOps.places.some(p => p.fx === "downloads" && p.path === folder.path)
    // ---- Workflows › (Ferrix Workflows that start from "Right-click in Files") ----
    readonly property string flowMark: "M3 5h7v5H3z M14 14h7v5h-7z M10 7.5c4 0 0 9 4 9"
    property var workflowFiles: []      // the files (no folders) the open menu's workflows would get
    function workflowMenu() {
        const rows = []
        const found = FileWorkflows.list
        if (FileWorkflows.asking) {
            rows.push({ id: "wf-wait", label: qsTr("Looking for workflows…"), enabled: false })
        } else if (!found.length) {
            rows.push({ id: "wf-none", label: qsTr("No workflow takes these"), enabled: false })
        } else {
            const kind = FileWorkflows.kind
            rows.push({ heading: kind === "pictures" ? qsTr("Workflows that take pictures")
                               : kind === "pdf" ? qsTr("Workflows that take PDFs")
                               : kind === "text" ? qsTr("Workflows that take text files")
                               : qsTr("Workflows that take these files") })
            for (const w of found)
                rows.push({ id: "wf:" + w.id, label: w.name, tile: w.hue, icon: flowMark,
                            detail: w.takes === "pictures" ? qsTr("Takes pictures") : w.takes === "pdf" ? qsTr("Takes PDFs")
                                  : w.takes === "text" ? qsTr("Takes text files") : qsTr("Takes any file") })
        }
        rows.push({ separator: true }, { id: "wf-new", label: qsTr("New workflow from these…"), icon: "M12 5v14 M5 12h14" })
        return rows
    }
    Connections { target: FileWorkflows; function onListChanged() { menu.setSubmenu("workflows", win.workflowMenu()) } }
    // ---- colour tags ----
    function tagColor(key) {
        for (const c of FileOps.tagColors) if (c.key === key) return c.color
        return "#94A3B8"
    }
    function tagSwatches(paths) {
        const on = FileOps.tagsOf(paths)
        return FileOps.tagColors.map(c => ({ key: c.key, color: c.color, label: c.label, on: on.indexOf(c.key) >= 0 }))
    }
    function toggleTag(key) {
        if (!selection.length) return
        const on = FileOps.tagsOf(selection).indexOf(key) < 0
        const why = FileOps.setTag(selection, key, on)
        folder.refresh()
        if (why) toast(why)
    }
    // ---- the guide, and "Show me on my screen" (GuidePane.qml, src/common/helpmark.h) ----
    // The file his ring goes around: the chosen one, else the first that isn't a folder
    readonly property int guideRow: {
        modelRevision
        if (selection.length === 1) return selectedRow
        for (let i = 0; i < Math.min(60, folder.count); ++i) if (!(folder.itemAt(i) || {}).isDir) return i
        return folder.count > 0 ? 0 : -1
    }
    // The right-click menu, at the chosen file or at an empty place, as a right click opens it
    function guideMenu(empty) {
        // (beside the guide, not over it)
        const most = guidePanel.mapToItem(menu, 0, 0).x - menu.menuWidth - 12
        if (empty) { const e = emptySpot.mapToItem(menu, 20, 10); backgroundMenu(Math.min(e.x, most), e.y); return }
        const it = (listMode ? listView : gridView).view.itemAtIndex(selectedRow)
        const p = it ? it.mapToItem(menu, Math.min(it.width * 0.62, 260), it.height * 0.5) : viewArea.mapToItem(menu, 60, 60)
        itemMenu(Math.min(p.x, most), p.y)
    }
    function backgroundMenu(x, y) {
        if (folder.isApps) return
        if (folder.isRecent) {
            menu.openAt(x, y, [{ id: "clearrecent", label: qsTr("Clear Recent"), enabled: folder.count > 0 },
                               { separator: true },
                               { id: "grid", label: qsTr("As Icons"), shortcut: "Ctrl+1", checked: !win.listMode },
                               { id: "list", label: qsTr("As List"), shortcut: "Ctrl+2", checked: win.listMode }])
            return
        }
        if (folder.isTrash) {
            menu.openAt(x, y, [{ id: "empty", label: qsTr("Empty Trash…"), enabled: !FileOps.trashEmpty, danger: true }])
            return
        }
        const undoEntry = FileOps.undoText ? [{ id: "undo", label: FileOps.undoText, shortcut: "Ctrl+Z", enabled: !FileOps.busy }, { separator: true }] : []
        menu.openAt(x, y, undoEntry.concat([
            { id: "newfolder", label: qsTr("New Folder"), shortcut: "Ctrl+Shift+N" },
            { id: "paste", label: qsTr("Paste"), shortcut: "Ctrl+V", enabled: FileOps.canPaste },
            { id: "copypath", label: qsTr("Copy Path"), shortcut: "Ctrl+Shift+C" },
            { id: "gopath", label: qsTr("Go to Path…"), shortcut: "Ctrl+L" },
            { id: "terminalhere", label: qsTr("Open in Terminal") },
            { separator: true },
            { id: "grid", label: qsTr("As Icons"), shortcut: "Ctrl+1", checked: !win.listMode },
            { id: "list", label: qsTr("As List"), shortcut: "Ctrl+2", checked: win.listMode },
            { separator: true },
            { id: "hidden", label: qsTr("Show Hidden Files"), shortcut: "Ctrl+H", checked: folder.showHidden },
            { id: "details", label: qsTr("Show Details"), shortcut: "Ctrl+I", checked: win.detailsOn && !win.guideOn } ]))
    }
    function sortMenu(x, y) {
        const key = prefs.sortKey
        menu.openAt(x, y, [
            { id: "sort:name", label: qsTr("Name"), checked: key === "name" },
            { id: "sort:kind", label: qsTr("Kind"), checked: key === "kind" },
            { id: "sort:size", label: qsTr("Size"), checked: key === "size" },
            { id: "sort:modified", label: qsTr("Date Modified"), checked: key === "modified" },
            { separator: true },
            { id: "order:asc", label: key === "modified" ? qsTr("Oldest First") : key === "size" ? qsTr("Smallest First") : qsTr("A to Z"), checked: !prefs.sortDescending },
            { id: "order:desc", label: key === "modified" ? qsTr("Newest First") : key === "size" ? qsTr("Largest First") : qsTr("Z to A"), checked: prefs.sortDescending } ])
    }
    function sortBy(key) {
        // Clicking the current column turns the order round
        if (prefs.sortKey === key) prefs.sortDescending = !prefs.sortDescending
        else { prefs.sortKey = key; prefs.sortDescending = key === "modified" || key === "size" }
    }
    function run(id) {
        if (id.startsWith("size:")) { const s = id.slice(5).split("x"); win.width = s[0]; win.height = s[1]; return }   // (tests)
        if (id.startsWith("sort:")) { prefs.sortKey = id.slice(5); return }
        if (id.startsWith("crumb:")) { toolbar.clearSearch(); folder.path = id.slice(6); return }
        if (id.startsWith("drive:")) { driveAction(id, menuDrive); return }
        if (id.startsWith("clouddrive:")) { if (menuCloud) cloudDriveAction(id, menuCloud); return }
        if (id === "cloud:keep") { const p = selection[0]; Clouds.ask("keepInfo", { path: p }, (r) => win.keepFolder(p, r.error ? null : r)); return }
        if (id === "cloud:unkeep") { stopKeeping(selection[0]); return }
        if (id === "cloud:share") { shareLink(selection[0]); return }
        if (id === "cloud:web") { openOnWeb(selection[0]); return }
        if (id.startsWith("cloudpage:")) { showCloudPage(id.slice(10)); return }   // (tests: "cloudpage:all", "cloudpage:bin:<id>")
        if (id.startsWith("tag:")) { toggleTag(id.slice(4)); return }
        if (id.startsWith("wf:")) { const why = FileWorkflows.run(id.slice(3), workflowFiles); if (why) toast(why); return }
        switch (id) {
        case "open": openRow(selectedRow); break
        case "viruses": { const why = FileOps.checkForViruses(selection); if (why) toast(why); break }
        case "once": { const why = FileOps.openOnce(selection[0]); if (why) toast(why); break }
        case "origin": if (selection.length === 1) originSheet.ask(selection[0], folder.itemAt(selectedRow)); break
        case "menu": itemMenu(600, 90); break        // (for tests)
        case "reveal": showInFolder(selection[0]); break
        case "versions": showVersions(selection[0], ""); break
        case "versions:put": if (versionsView.item) versionsView.item.old.putBack(); break        // (these three for tests)
        case "versions:first": if (versionsView.item) versionsView.item.old.index = 0; break
        case "versions:now": if (versionsView.item) versionsView.item.old.index = 999; break
        case "rename": startRename(); break
        case "copy": FileOps.copy(selection); toast(selection.length === 1 ? qsTr("Copied. Paste it into another folder.") : qsTr("%1 items copied.").arg(selection.length)); break
        case "cut": FileOps.cut(selection); toast(qsTr("Ready to move. Paste it into another folder.")); break
        case "trash": trashSelection(); break
        case "wallpaper": { const why = FileOps.setAsWallpaper(selection[0]); toast(why || qsTr("It’s your wallpaper now. Find it in Control Panel › Wallpaper.")); break }
        case "restore": restoreSelection(); break
        case "delete": deleteSelection(); break
        case "empty": emptyTrash(); break
        case "newfolder": newFolder(); break
        case "gopath": toolbar.startPathEdit(""); break
        case "undo": undo(); break
        case "unpack": { const why = FileOps.unpack(selection[0]); if (why) toast(why); break }
        case "compress": { const why = FileOps.compress(selection); if (why) toast(why); break }
        case "openwith": openWith.ask(selection[0]); break
        case "similar": Meaning.findSimilar(selection[0]); break
        case "nearby": { const why = FileOps.sendNearby(selection); if (why) toast(why); break }
        case "wf-new": { const why = FileWorkflows.create(workflowFiles); if (why) toast(why); break }
        case "newtab": newTab(selection[0]); break
        case "copyother": { const why = FileOps.copyTo(selection, sidePane.folder.path); if (why) toast(why); break }
        case "moveother": { const why = FileOps.moveTo(selection, sidePane.folder.path); if (why) toast(why); break }
        case "pin": { const why = FileOps.pin(selection[0]); toast(why || qsTr("Pinned to the sidebar.")); break }
        case "terminal": { const why = FileOps.openInTerminal(selection[0]); if (why) toast(why); break }
        case "readnotes": { const why = FileOps.readInNotes(selection[0]); if (why) toast(why); break }
        case "terminalhere": { const why = FileOps.openInTerminal(folder.path); if (why) toast(why); break }
        case "clearrecent": FileOps.clearRecent(); folder.refresh(); toast(qsTr("Recent is cleared.")); break
        case "unpin": { if (menuPlace) { const why = FileOps.unpin(menuPlace.path); if (why) toast(why) } break }
        case "placeterminal": { if (menuPlace) { const why = FileOps.openInTerminal(menuPlace.path); if (why) toast(why) } break }
        case "quicklook": if (selection.length) quickLook.show(selection[0]); break
        case "copypath": copyPaths(selection.length && !folder.isApps ? selection : (toolbar.canEditPath ? [folder.path] : [])); break
        case "paste": FileOps.paste(folder.path); break
        case "hidden": folder.showHidden = !folder.showHidden; break
        case "uninstall": uninstallSelection(); break
        case "install": installPackages(selection); break
        case "details": guideOn = false; detailsOn = !detailsOn; break
        case "guide": guideOn = true; break
        case "guide:0": case "guide:1": case "guide:2": guideOn = true; guidePane.show(Number(id.slice(6))); break   // (tests)
        case "grid": setMode("grid"); break
        case "list": setMode("list"); break
        case "order:asc": prefs.sortDescending = false; break
        case "order:desc": prefs.sortDescending = true; break
        }
    }

    // ---- window --------------------------------------------------------------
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
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }

        Panel {
            id: sidePanel
            kind: "side"
            visible: win.versionsPath === ""
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: Math.round(Math.min(228, Math.max(192, frame.width * 0.175)))
            height: frame.height - y - frame.gap
            Sidebar {
                id: sidebar
                anchors.fill: parent
                host: win
                currentPath: folder.path
                onPlaceClicked: (path) => { win.cloudPage = ""; toolbar.clearSearch(); folder.path = path; win.focusView() }
            }
        }

        Panel {
            id: contentPanel
            visible: win.versionsPath === ""
            anchors.left: sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: win.sideBySide ? splitPanel.left : guidePanel.visible ? guidePanel.left : detailsPanel.left
            anchors.rightMargin: win.sideBySide ? frame.gap : Math.min(frame.gap, Math.max(detailsPanel.width, guidePanel.width))
            y: sidePanel.y; height: sidePanel.height

            Toolbar {
                id: toolbar
                z: 3   // its path suggestions hang over the files
                width: parent.width
                host: win
                folder: folder
                onEscapePressed: win.focusView()
            }

            TabBar {
                id: tabBar
                anchors.top: toolbar.bottom
                width: parent.width
                host: win
                visible: win.tabs.length > 1
            }
            // In a cloud drive: the drive, how full, what it's doing
            CloudBanner {
                id: cloudBanner
                host: win
                drive: win.cloudDrive
                visible: win.inCloud && win.cloudPage === ""
                anchors.top: tabBar.bottom; anchors.topMargin: 10
                x: 14; width: parent.width - 28
            }
            Item {
                id: viewArea
                anchors.top: cloudBanner.visible ? cloudBanner.bottom : tabBar.bottom
                anchors.topMargin: cloudBanner.visible ? 4 : 0
                anchors.bottom: meaningStrip.top
                width: parent.width
                clip: true

                // An empty place, for his ring ("right-click an empty place")
                Item { id: emptySpot; objectName: "guideRoom"; anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 26; width: 92; height: 60 }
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

                // All cloud drives, and a drive's Recently deleted
                Rectangle {
                    anchors.fill: parent
                    visible: win.cloudPage !== ""
                    z: 3
                    color: win.c.bg
                    CloudDrives { anchors.fill: parent; host: win; visible: win.cloudPage === "all" }
                    CloudBin { anchors.fill: parent; host: win; visible: win.cloudPage.startsWith("bin:"); driveId: win.cloudPage.startsWith("bin:") ? win.cloudPage.slice(4) : "" }
                }
                // Network: other computers' shared folders
                NetworkView {
                    anchors.fill: parent
                    visible: folder.isNetwork
                    host: win
                    z: 2
                }
                // An empty folder, no search results, an empty Trash
                EmptyState {
                    anchors.fill: parent
                    visible: folder.count === 0 && !folder.searching && folder.path !== "" && !folder.isNetwork
                    host: win
                }
                // Clicks and drops on an empty folder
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

                // Files dropped on the folder's empty space come here; on
                // Applications, software packages install (after the installer's question)
                DropArea {
                    id: folderDrop
                    anchors.fill: parent
                    z: -2
                    keys: ["text/uri-list"]
                    property bool ok: false
                    onEntered: (drag) => {
                        if (folder.isApps) ok = FileOps.packagesIn(drag.urls).length > 0
                        else if (folder.isTrash) ok = FileOps.localPaths(drag.urls).some(p => !p.startsWith(FileOps.trashPath + "/"))
                        else ok = FileOps.canTransfer(FileOps.localPaths(drag.urls), folder.path)
                        if (!ok) drag.accepted = false
                    }
                    onExited: ok = false
                    onDropped: (drop) => {
                        ok = false
                        if (folder.isApps) {
                            const pkgs = FileOps.packagesIn(drop.urls)
                            if (!pkgs.length) { win.toast(qsTr("Only software packages can be dropped here.")); return }
                            drop.accept(Qt.CopyAction)
                            win.installPackages(pkgs)
                            return
                        }
                        if (win.dropInto(drop.urls, folder.path)) drop.accept(Qt.MoveAction)
                    }
                }
                Rectangle {
                    visible: folderDrop.ok
                    anchors.fill: parent; anchors.margins: 6
                    color: win.mono ? "transparent" : win.alpha(win.t.accent, 0.06)
                    radius: win.square ? 0 : 10
                    border.width: 2
                    border.color: win.mono ? win.t.cText : win.t.accent
                }
            }

            // What means the same as what's typed (search by meaning, when it's on)
            MeaningStrip {
                id: meaningStrip
                anchors.bottom: statusBar.top
                width: parent.width
                host: win
            }

            // ---- the status line ----
            Item {
                id: statusBar
                anchors.bottom: parent.bottom
                width: parent.width; height: Math.round(Theme.fs(12) * 1.4 + 16)
                Rectangle { width: parent.width; height: 1; color: win.divider }
                Row {
                    id: statusLeft
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    // Busy: three dots going round
                    Row {
                        visible: FileOps.busy || folder.searching
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        Repeater {
                            model: 3
                            delegate: Rectangle {
                                required property int index
                                width: 5; height: 5; radius: win.square ? 0 : 2.5
                                color: win.mono ? win.t.cText : win.t.accent
                                opacity: (dotTimer.step % 3) === index ? 1 : 0.3
                            }
                        }
                        Timer { id: dotTimer; property int step: 0; interval: 260; repeat: true; running: parent.visible && !Theme.reduceMotion; onTriggered: step++ }
                    }
                    Text {
                        id: statusText
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, statusBar.width - freeRow.width - 60)
                        elide: Text.ElideRight
                        color: win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        text: win.statusLine
                    }
                }
                // Free space on this folder's disk, or the Trash's button
                Row {
                    id: freeRow
                    anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    visible: !folder.isTrash && win.volume.freeText !== undefined && !win.inCloud
                    Row {   // what the globe on a file says
                        visible: win.inDownloads && folder.webCount > 0 && contentPanel.width > 480
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        rightPadding: 10
                        CloudBadge { state_: "web"; size: 16; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("came from the internet")
                            color: win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 54; height: 5; radius: win.square ? 0 : 2.5
                        color: win.mono ? "transparent" : win.alpha(win.c.text, 0.12)
                        border.width: win.mono ? 1 : 0; border.color: win.t.cText
                        Rectangle {
                            width: Math.max(height, parent.width * (win.volume.used || 0)); height: parent.height; radius: parent.radius
                            color: win.mono ? win.t.cText : ((win.volume.used || 0) > 0.9 ? win.t.warnDot : win.c.accent)
                        }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("%1 free").arg(win.volume.freeText || "")
                        color: win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Text {
                    visible: folder.isTrash && folder.count > 0
                    anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Empty Trash…")
                    color: win.t.danger; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    MouseArea { anchors.fill: parent; anchors.margins: -6; cursorShape: Qt.PointingHandCursor; onClicked: win.emptyTrash() }
                    Accessible.role: Accessible.Button
                    Accessible.name: text
                }
            }

            // In a cloud drive: what the badges mean
            Row {
                visible: win.inCloud && win.cloudPage === ""
                anchors.right: parent.right; anchors.rightMargin: 16
                anchors.verticalCenter: statusBar.verticalCenter
                spacing: 12
                Repeater {
                    model: [{ s: "kept", w: qsTr("Kept here") }, { s: "here", w: qsTr("Here for now") }, { s: "online", w: qsTr("Online only") },
                            { s: "uploading", w: qsTr("Uploading") }, { s: "needs", w: qsTr("Needs you") }]
                    delegate: Row {
                        required property var modelData
                        spacing: 4
                        visible: contentPanel.width > 760 || modelData.s !== "uploading"
                        CloudBadge { state_: modelData.s; size: 13; anchors.verticalCenter: parent.verticalCenter }
                        Text { text: modelData.w; anchors.verticalCenter: parent.verticalCenter; color: win.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
            // Cloud drives: what's going up
            CloudUploads {
                z: 21
                host: win
                drive: win.cloudDrive
                visible: win.inCloud && win.cloudPage === "" && (win.cloudDrive.queue || []).length > 0 && !jobPanel.visible
                anchors.right: parent.right; anchors.rightMargin: 14
                anchors.bottom: statusBar.top; anchors.bottomMargin: 14
                width: Math.min(380, contentPanel.width - 28)
            }

            // The long job: copying, moving, unpacking, zipping
            JobPanel {
                id: jobPanel
                z: 21
                anchors.right: parent.right; anchors.rightMargin: 14
                anchors.bottom: statusBar.top; anchors.bottomMargin: 14
                width: Math.min(380, contentPanel.width - 28)
            }

            // Messages (with Undo for what just happened)
            Glass {
                kind: "menu"
                z: 20
                visible: win.message !== ""
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: statusBar.top; anchors.bottomMargin: jobPanel.visible ? jobPanel.height + 26 : 14
                readonly property real undoWidth: win.messageUndo ? undoButton.implicitWidth + 10 : 0
                width: Math.min(messageText.implicitWidth + 32 + undoWidth, contentPanel.width - 40)
                height: messageText.implicitHeight + 18
                Text {
                    id: messageText
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, contentPanel.width - 72 - parent.undoWidth)
                    wrapMode: Text.Wrap
                    text: win.message
                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                }
                Rectangle {
                    id: undoButton
                    visible: win.messageUndo
                    z: 2
                    anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                    implicitWidth: undoLabel.implicitWidth + 16
                    width: implicitWidth; height: undoLabel.implicitHeight + 10
                    radius: win.square ? 0 : 6
                    color: undoMouse.containsMouse ? win.t.hover : "transparent"
                    Text {
                        id: undoLabel
                        anchors.centerIn: parent
                        text: qsTr("Undo")
                        color: win.mono ? win.t.text : win.t.accent
                        font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        font.underline: win.mono
                    }
                    MouseArea {
                        id: undoMouse
                        anchors.fill: parent
                        hoverEnabled: true
                        cursorShape: Qt.PointingHandCursor
                        onClicked: win.undo()
                    }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Undo")
                }
                Accessible.role: Accessible.AlertMessage
                Accessible.name: win.message
            }
        }

        // Side by side: the second folder, a panel of its own
        Panel {
            id: splitPanel
            kind: "content"
            visible: win.sideBySide && win.versionsPath === ""
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height
            width: visible ? Math.round((frame.width - sidePanel.width - frame.gap * 4) * 0.42) : 0
            SidePane {
                id: sidePane
                anchors.fill: parent
                host: win
                onCloseRequested: win.sideBySide = false
            }
        }

        // The details pane: a third panel on the right, slid in and out
        Panel {
            id: detailsPanel
            kind: "side"
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height
            readonly property real full: Math.round(Math.min(292, Math.max(236, frame.width * 0.205)))
            width: win.detailsShown ? full : 0
            visible: width > 1
            // Slides in and out (not when the window first opens)
            Behavior on width { enabled: win.settled; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
            DetailsPane {
                anchors.right: parent.right
                width: detailsPanel.full - 2
                height: parent.height
                host: win
            }
        }

        // The guide: what can be done with what's chosen
        Panel {
            id: guidePanel
            kind: "side"
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height
            readonly property real full: Math.round(Math.min(304, Math.max(232, frame.width * 0.26)))
            width: win.guideShown ? full : 0
            visible: width > 1
            Behavior on width { enabled: win.settled; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
            GuidePane {
                id: guidePane
                anchors.right: parent.right
                width: guidePanel.full - 2
                height: parent.height
                host: win
            }
        }

        // Older versions of a file: the whole window until Back
        Loader {
            id: versionsView
            y: sidePanel.y
            width: parent.width; height: parent.height - y
            active: win.versionsPath !== ""
            focus: active
            sourceComponent: VersionsView {
                host: win
                path: win.versionsPath
                startAt: win.versionsKey
                onClosed: win.hideVersions()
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

        // What an item hands over when it's dragged out of the window: an app's
        // id (the Trash, here or in the dock, uninstalls it) or files (into a
        // folder here or elsewhere; a software package onto Applications
        // installs it). A real drag, so the shell's surfaces take it too.
        Item {
            id: itemDrag
            property var payload: ({})
            property var keys: []
            width: 52; height: 52
            opacity: 0   // the drag shows the item's picture; this only carries the data
            Drag.dragType: Drag.Automatic
            Drag.supportedActions: Qt.CopyAction | Qt.MoveAction
            Drag.proposedAction: Qt.CopyAction   // (folders here decide for themselves: moved on the same disk)
            Drag.keys: keys
            Drag.mimeData: payload
            Drag.hotSpot.x: 26
            Drag.hotSpot.y: 26
            property bool dragging: false
            Drag.active: dragging
            onDraggingChanged: if (!dragging) { x = 0; y = 0 }
            function prepare(source, appId, paths) {
                if (appId) {
                    payload = { "application/x-ferrix-app": appId }
                    keys = ["application/x-ferrix-app"]
                } else {
                    // RFC 2483: one URI per line
                    payload = { "text/uri-list": paths.map(p => "file://" + p.split("/").map(encodeURIComponent).join("/")).join("\r\n") }
                    keys = ["text/uri-list"]
                }
                source.grabToImage((r) => itemDrag.Drag.imageSource = r.url)
            }
        }

        // Keys go back to the files when a menu or dialog closes.
        // (a press on the guide goes through the menu it opened)
        ContextMenu { id: menu; passThrough: win.guideShown ? guidePanel : null; onChosen: (id) => win.run(id); onClosed: win.focusView() }
        ConfirmDialog { id: confirm; onClosed: win.focusView() }
        FormatDialog { id: formatDialog; onClosed: win.focusView() }
        QuickLook { id: quickLook; host: win; onClosed: win.focusView() }
        OpenWithDialog { id: openWith; onClosed: win.focusView(); onMessage: (text) => win.toast(text) }
        UnlockDialog { id: unlockDialog; onClosed: win.focusView() }
        ConnectDialog { id: connectDialog; onClosed: win.focusView(); onOpened: (path) => { toolbar.clearSearch(); folder.path = path } }
        RenameDialog { id: renameMany; onClosed: win.focusView(); onDone: (text) => { folder.refresh(); win.toast(text, true) } }
        // Something is there already: replace it, keep both or skip it
        ReplaceDialog { id: replaceDialog; onClosed: win.focusView() }
        ShareSheet { id: shareSheet; host: win }
        OriginSheet { id: originSheet; host: win }
    }
    property alias dragCarrier: itemDrag
    property alias popupMenu: menu

    // The status line: what's here, what's chosen, what's happening
    readonly property string statusLine: {
        if (FileOps.busy) return FileOps.busyText
        const n = folder.count
        if (folder.isApps) return folder.statusText
        if (selection.length === 1) {
            const origin = folder.originOf(selection[0])
            if (origin) return origin
        }
        if (selection.length > 0) {
            const m = folder.measure(selection)
            let what = selection.length === n && n > 1 ? qsTr("All %1 selected").arg(n) : qsTr("%1 of %2 selected").arg(selection.length).arg(n)
            if (m.files > 0) what += " · " + m.sizeText
            return what
        }
        if (folder.filter) {
            const found = n === 1 ? qsTr("1 result") : qsTr("%1 results").arg(n)
            return folder.searching ? qsTr("%1 so far · looking in folders inside %2…").arg(found).arg(folder.title) : found
        }
        const dirs = folder.folderCount
        if (n === 0) return qsTr("Empty")
        const items = n === 1 ? qsTr("1 item") : qsTr("%1 items").arg(n)
        if (dirs === 0 || dirs === n) return items
        return qsTr("%1 · %2, %3").arg(items).arg(dirs === 1 ? qsTr("1 folder") : qsTr("%1 folders").arg(dirs))
                                  .arg(n - dirs === 1 ? qsTr("1 file") : qsTr("%1 files").arg(n - dirs))
    }
}
