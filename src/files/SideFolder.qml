import QtQuick
import Zirah.Ui
import Zirah.Files
import Zirah.Clouds

// One of the two sides (SideBySide.qml): whose folder it is, with a way to
// open another place; where in it; what's there, each with a box to tick and
// what it is next to the one on the other side; and what's chosen.
Panel {
    id: side
    required property var host          // the window
    required property var sides         // SideBySide
    property bool onLeft: false
    property SideFolder other: null
    property var marks: ({})
    property bool choosing: false       // another place to open here, instead of the folder
    readonly property alias folder: model
    readonly property string path: model.path
    readonly property bool open: path !== "" && !choosing
    kind: "content"

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    function tint(a) { const q = Qt.color(t.accent); return Qt.rgba(q.r, q.g, q.b, a) }
    readonly property color line: mono ? t.cText : c.divider

    // ---- where it is ----
    property var info: ({ kind: "home", place: "", name: "", crumbs: [] })
    property var volume: ({})
    readonly property string freeText: info.kind === "server" ? model.freeText : volume.freeText || ""
    readonly property var cloud: { Clouds.state; return path.startsWith("/") ? Clouds.driveFor(path) : ({}) }
    readonly property bool inCloud: cloud.id !== undefined
    readonly property string placeName: inCloud ? cloud.name : info.place || ""
    readonly property string name: info.name || ""
    function look() { const at = model.path; if (at) { info = FileOps.sideOf(at); if (info.kind !== "server") volume = FileOps.volumeOf(at) } }
    function show(to) {
        if (!to) return
        model.path = to
        if (model.path) choosing = false
    }
    // (open() is a property's name here, so the places ask for it by this one)
    function openPlace(to) { sides.now = side; show(to); takeFocus() }
    function connectTo(address) { sides.now = side; sides.asking = side; host.connectToServer(address) }
    function openDrive(drive) {
        sides.now = side; sides.asking = side
        if (drive.state === "locked") host.unlockDrive(drive)
        else host.openDrive(drive)
    }
    function takeFocus() { if (open) list.forceActiveFocus(); else places.forceActiveFocus() }

    FolderModel {
        id: model
        sortKey: side.sides.sortKey
        sortDescending: side.sides.sortDescending
        showHidden: side.sides.showHidden
        unhurried: true                 // (the window never waits for a server)
        onPathChanged: {
            side.setSelection([])
            side.current = -1; side.anchorRow = -1; side.renaming = ""
            side.searching = false
            side.awaited = ""
            side.look()
        }
        onErrorChanged: if (error) side.host.toast(error)
        // The same folder read again: the list stays where it was scrolled to
        property string shown: ""
        property real top: 0
        onModelAboutToBeReset: top = path === shown ? list.contentY - list.originY : 0
        onModelReset: { shown = path; Qt.callLater(side.scrollTo, top) }
        // What went away isn't chosen any more
        onContentsChanged: {
            if (side.awaited) {          // a folder just made, a name just changed
                const row = model.indexOfName(side.awaited)
                if (row >= 0) {
                    side.awaited = ""
                    side.choose(row, 0)
                    Qt.callLater(side.reveal, row)
                    if (side.renameAwaited) side.renaming = model.pathAt(row)
                }
            }
            side.keepPlace()
            if (!side.selection.length) return
            const still = side.selection.filter(p => model.indexOfPath(p) >= 0)
            if (still.length !== side.selection.length) side.setSelection(still)
        }
    }
    Connections { target: NetPlaces; function onConnectedChanged() { side.gone() } }
    // The server or the drive it was on isn't here any more
    function gone() {
        if (!path || FileOps.isDir(path)) return
        choosing = true
    }

    // (an app's package shows the app's name; the two sides are compared by the files')
    function fileName(path) { return path.slice(path.lastIndexOf("/") + 1) }
    // A server that takes longer than a moment: say so
    Timer { id: waiting; property bool late: false; interval: 400; running: model.reading; onRunningChanged: if (running) late = false; onTriggered: late = true }

    // ---- what's chosen ----
    property var selection: []
    property var selected: ({})
    property int current: -1            // the keyboard's place
    property string currentPath: ""     // (the file it's on: rows come and go)
    onCurrentChanged: currentPath = current >= 0 ? model.pathAt(current) : ""
    function reveal(row) { if (row >= 0) list.positionViewAtIndex(row, ListView.Contain) }
    function scrollTo(y) { list.forceLayout(); list.contentY = list.originY + Math.max(0, Math.min(y, list.contentHeight - list.height)) }
    function keepPlace() {
        if (current < 0) return
        const row = model.indexOfPath(currentPath)
        const now = row >= 0 ? row : Math.min(current, model.count - 1)
        if (now !== current) { anchorRow = now; current = now }
        currentPath = now >= 0 ? model.pathAt(now) : ""
    }
    property int anchorRow: -1          // where Shift ranges start
    property bool keyboardMoved: false
    property string renaming: ""
    property string awaited: ""         // its name: chosen as soon as it's there
    property bool renameAwaited: false
    function await(name, rename) { awaited = name; renameAwaited = rename; model.refreshSoon() }
    function setSelection(list) {
        const m = {}
        for (const p of list) m[p] = true
        selected = m
        selection = list
    }
    function toggle(row) {
        const p = model.pathAt(row)
        if (!p) return
        setSelection(selected[p] ? selection.filter(x => x !== p) : selection.concat([p]))
        current = row; anchorRow = row
    }
    function choose(row, mods) {
        const p = model.pathAt(row)
        if (!p) return
        if (mods & Qt.ControlModifier) { toggle(row); return }
        if ((mods & Qt.ShiftModifier) && anchorRow >= 0) {
            const some = []
            for (let i = Math.min(anchorRow, row); i <= Math.max(anchorRow, row); ++i) some.push(model.pathAt(i))
            setSelection(some)
        } else {
            setSelection([p])
            anchorRow = row
        }
        current = row
    }
    function chooseAll() {
        const every = []
        for (let i = 0; i < model.count; ++i) every.push(model.pathAt(i))
        setSelection(every)
    }
    // What the other side doesn't have, or has an older one of
    readonly property var fresh: {
        marks; model.count
        const out = []
        for (let i = 0; i < model.count; ++i) {
            const m = marks[fileName(model.pathAt(i))]
            if (m === "only" || m === "newer") out.push(model.pathAt(i))
        }
        return out
    }
    // Chosen again: they weren't copied after all
    function chooseAgain(paths) {
        const here = paths.filter(p => model.indexOfPath(p) >= 0)
        if (here.length && !selection.length) setSelection(here)
    }

    // ---- what can be done here ----
    function openRow(row) {
        const p = model.pathAt(row)
        if (!p) return
        if (model.isDirAt(row)) { model.path = p; return }
        const why = FileOps.unpacksOnOpen(p) ? FileOps.unpack(p) : FileOps.open(p)
        if (why) host.toast(why)
    }
    function newFolder() {
        const made = FileOps.newFolder(path)
        if (!made) { host.toast(qsTr("Couldn't make a folder here.")); return }
        await(made, true)
    }
    function finishRename(from, to) {
        if (renaming !== from) return
        renaming = ""
        const why = FileOps.rename(from, to)
        if (why) host.toast(why)
        await(why ? fileName(from) : to.trim(), false)
        takeFocus()
    }
    readonly property bool onServer: info.kind === "server"
    function trash() {
        if (!selection.length || inCloud) return
        if (onServer) { host.deleteOnServer(selection); return }
        const n = selection.length, why = FileOps.moveToTrash(selection)
        setSelection([])
        model.refreshSoon()
        host.toast(why || (n === 1 ? qsTr("Moved to the Trash.") : qsTr("%1 items moved to the Trash.").arg(n)), !why)
    }
    function menu(x, y) {
        const n = selection.length, entries = []
        if (n > 0) {
            if (n === 1) entries.push({ id: "side:open", label: qsTr("Open"), shortcut: "Enter" }, { separator: true })
            const ready = other.open && other.path !== path
            entries.push({ id: "side:copy", label: ready ? qsTr("Copy to “%1”").arg(other.name) : qsTr("Copy to the other side"), shortcut: "Ctrl+Enter", enabled: ready },
                         { id: "side:move", label: ready ? qsTr("Move to “%1”").arg(other.name) : qsTr("Move to the other side"), enabled: ready },
                         { separator: true })
            if (n === 1) entries.push({ id: "side:rename", label: qsTr("Rename…"), shortcut: "F2" })
            if (onServer) entries.push({ id: "side:trash", label: qsTr("Delete for Good…"), danger: true, shortcut: "Delete" })
            else if (!inCloud) entries.push({ id: "side:trash", label: qsTr("Move to Trash"), shortcut: "Delete" })
            entries.push({ separator: true })
        }
        entries.push({ id: "side:new", label: qsTr("New Folder"), shortcut: "Ctrl+Shift+N" },
                     { id: "side:all", label: qsTr("Select All"), shortcut: "Ctrl+A", enabled: model.count > 0 },
                     { id: "side:hidden", label: qsTr("Show Hidden Files"), shortcut: "Ctrl+H", checked: model.showHidden })
        host.popupMenu.openAt(x, y, entries)
    }
    // This side's commands in the window's list (Main.qml's sideEntries(): "side:" ids,
    // run here through SideBySide.run); the keys are key()'s
    function commandEntries() {
        const n = selection.length
        const ready = open && other.open && other.path !== path
        const some = qsTr("Tick something first"), here = qsTr("Choose a place on this side first")
        const to = ready ? other.name : ""
        const notReady = !other.open ? qsTr("Choose a place on the other side") : other.path === path ? qsTr("Both sides show the same folder") : here
        const e = (menu, list) => list.map(x => Object.assign({ menu: menu }, x))
        return e("file", [
            { id: "side:new", label: qsTr("New Folder"), shortcut: "Ctrl+Shift+N", enabled: open, reason: here, words: qsTr("make create directory") },
            { separator: true },
            { id: "side:open", label: qsTr("Open"), shortcut: "Enter", enabled: open && n === 1, reason: qsTr("Tick one item first") },
            { id: "side:rename", label: qsTr("Rename…"), shortcut: "F2", enabled: open && n === 1, reason: qsTr("Tick one item first") },
            { id: "side:trash", label: onServer ? qsTr("Delete for Good…") : qsTr("Move to Trash"), shortcut: "Del", enabled: open && n > 0 && (onServer || !inCloud),
              reason: inCloud && !onServer ? qsTr("Not in a cloud drive") : some, words: qsTr("delete remove bin") } ]).concat(e("edit", [
            { id: "side:copy", label: to ? qsTr("Copy to “%1”").arg(to) : qsTr("Copy to the Other Side"), shortcut: "Ctrl+Enter", enabled: ready && n > 0, reason: ready ? some : notReady, words: qsTr("send transfer") },
            { id: "side:move", label: to ? qsTr("Move to “%1”").arg(to) : qsTr("Move to the Other Side"), enabled: ready && n > 0, reason: ready ? some : notReady, words: qsTr("send transfer") },
            { separator: true },
            { id: "side:fresh", label: qsTr("Select What’s New"), enabled: open && fresh.length > 0, reason: qsTr("Nothing here is new or newer"), words: qsTr("newer changed tick") },
            { id: "side:all", label: qsTr("Select All"), shortcut: "Ctrl+A", enabled: open && model.count > 0, reason: here, words: qsTr("everything tick") },
            { id: "side:none", label: qsTr("Select None"), shortcut: "Esc", enabled: n > 0, reason: qsTr("Nothing is ticked"), words: qsTr("deselect clear") },
            { separator: true },
            { id: "side:search", label: qsTr("Find…"), shortcut: "Ctrl+F", enabled: open, reason: here, words: qsTr("search look for") } ]), e("view", [
            { id: "side:hidden", label: qsTr("Show Hidden Files"), shortcut: "Ctrl+H", checked: sides.showHidden, words: qsTr("dot files") },
            { id: "side:refresh", label: qsTr("Refresh"), shortcut: "F5", enabled: open, reason: here, words: qsTr("look again reload") } ]), e("go", [
            { id: "side:back", label: qsTr("Back"), shortcut: "Alt+Left", enabled: open && model.canGoBack, reason: qsTr("Nothing to go back to") },
            { id: "side:forward", label: qsTr("Forward"), shortcut: "Alt+Right", enabled: open && model.canGoForward, reason: qsTr("Nothing to go forward to") },
            { id: "side:up", label: qsTr("Enclosing Folder"), shortcut: "Alt+Up", enabled: open && model.canGoUp, reason: qsTr("Already at the top"), words: qsTr("up parent") },
            { separator: true },
            { id: "side:other", label: qsTr("Other Side"), shortcut: "Tab", words: qsTr("switch pane") },
            { id: "side:place", label: qsTr("Open Another Place on This Side"), enabled: path !== "", reason: here, words: qsTr("choose drive server") } ]))
    }
    function run(id) {
        switch (id) {
        case "open": openRow(model.indexOfPath(selection[0])); break
        case "copy": sides.send(side, false); break
        case "move": sides.send(side, true); break
        case "rename": renaming = selection[0] || ""; break
        case "trash": trash(); break
        case "new": newFolder(); break
        case "all": chooseAll(); break
        case "none": setSelection([]); break
        case "fresh": setSelection(fresh); break
        case "hidden": sides.showHidden = !sides.showHidden; break
        case "search": search(); break
        case "refresh": refresh(); break
        case "back": model.back(); break
        case "forward": model.forward(); break
        case "up": model.up(); break
        case "other": sides.turnTo(other); break
        case "place": chip.turn(); break
        }
    }
    function key(e) {
        const ctrl = e.modifiers & Qt.ControlModifier, shift = e.modifiers & Qt.ShiftModifier, alt = e.modifiers & Qt.AltModifier
        const page = Math.max(1, Math.floor(list.height / list.rowHeight))
        const from = current, last = model.count - 1
        let to = -1
        switch (e.key) {
        case Qt.Key_Up: if (!alt) to = from < 0 ? 0 : Math.max(0, from - 1); break
        case Qt.Key_Down: to = from < 0 ? 0 : Math.min(last, from + 1); break
        case Qt.Key_Home: to = 0; break
        case Qt.Key_End: to = last; break
        case Qt.Key_PageUp: to = Math.max(0, from - page); break
        case Qt.Key_PageDown: to = Math.min(last, Math.max(0, from) + page); break
        }
        if (to >= 0 && last >= 0) {
            keyboardMoved = true
            if (shift) { if (anchorRow < 0) anchorRow = Math.max(0, from); choose(to, Qt.ShiftModifier) }
            // Ctrl moves without choosing, so Space can tick one here and one there
            else if (ctrl) current = to
            else choose(to, 0)
            reveal(to)
            e.accepted = true
            return
        }
        if (e.key === Qt.Key_Tab || e.key === Qt.Key_Backtab) sides.turnTo(other)
        else if (e.key === Qt.Key_F3) host.toggleSideBySide()
        else if (ctrl && (e.key === Qt.Key_Return || e.key === Qt.Key_Enter)) sides.send(side, false)
        else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) { if (current >= 0) openRow(current) }
        else if (e.key === Qt.Key_Space) { if (current >= 0) toggle(current) }
        else if (e.key === Qt.Key_Backspace || (alt && e.key === Qt.Key_Up)) model.up()
        else if (alt && e.key === Qt.Key_Left) model.back()
        else if (alt && e.key === Qt.Key_Right) model.forward()
        else if (e.key === Qt.Key_F2) { if (selection.length === 1) renaming = selection[0] }
        else if (e.key === Qt.Key_F5 || (ctrl && e.key === Qt.Key_R)) refresh()
        else if (e.key === Qt.Key_Delete) trash()
        else if (ctrl && e.key === Qt.Key_A) chooseAll()
        else if (ctrl && e.key === Qt.Key_F) search()
        else if (ctrl && e.key === Qt.Key_H) sides.showHidden = !sides.showHidden
        else if (ctrl && shift && e.key === Qt.Key_N) newFolder()
        else if (ctrl && e.key === Qt.Key_Z) host.undo()
        else if (e.key === Qt.Key_Escape) { if (model.filter) endSearch(); else setSelection([]) }
        else if (host.typing(e)) {
            const row = model.find(host.typed, host.typed.length === 1 ? current + 1 : Math.max(0, current))
            if (row >= 0) { keyboardMoved = true; choose(row, 0); reveal(row) }
        }
        else return
        e.accepted = true
    }
    function refresh() { model.refreshSoon(); look() }

    // ---- searching this folder ----
    property bool searching: false
    function search() { if (!open) return; searching = true; searchField.input.forceActiveFocus() }
    function endSearch() { searching = false; searchField.text = ""; model.filter = ""; takeFocus() }

    // A server: three boxes of a rack, the light on
    component Rack: Column {
        spacing: 2
        Repeater {
            model: 3
            delegate: Rectangle {
                id: box
                required property int index
                width: 34; height: 9
                radius: side.square ? 0 : 2.5
                color: side.mono ? side.t.cBg : index === 0 ? side.t.folderC1 : side.t.folderC2
                border.width: side.mono || side.t.bevel ? 1 : 0
                border.color: side.mono ? side.t.cText : side.t.docStroke
                readonly property color mark: side.mono ? side.t.cText : "#FFFFFF"
                Rectangle { x: 4; anchors.verticalCenter: parent.verticalCenter; width: 3; height: 3; radius: 1.5; color: side.mono ? box.mark : "#22C55E" }
                Rectangle { x: 17; anchors.verticalCenter: parent.verticalCenter; width: 13; height: 1.5; color: box.mark; opacity: 0.8 }
            }
        }
    }

    // ---- whose it is: another place from here ----
    readonly property real headRoom: Math.max(68, who.height + 32)   // (both sides' lists begin at the same height)
    Item {
        id: head
        width: parent.width; height: Math.max(side.headRoom, side.other ? side.other.headRoom : 0)
        Rectangle {
            id: chip
            x: 10; anchors.verticalCenter: parent.verticalCenter
            readonly property real most: parent.width - 20 - (tools.visible ? tools.width + 8 : 0)
            width: Math.min(most, 64 + Math.max(placeText.implicitWidth, noteRow.wanted) + 40)
            height: parent.height - 20
            radius: side.square ? 0 : 11
            color: side.mono ? (chipMouse.containsMouse ? side.t.cHover : "transparent")
                 : side.t.bevel && !chipMouse.containsMouse ? "transparent"
                 : side.t.dark ? Qt.rgba(1, 1, 1, chipMouse.containsMouse ? 0.12 : 0.07) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, chipMouse.containsMouse ? 0.08 : 0.045)
            border.width: activeFocus ? 2 : (side.mono || side.t.bevel ? 1 : 0)
            border.color: activeFocus && !side.mono ? side.t.accent : side.line
            activeFocusOnTab: true
            Keys.onReturnPressed: chip.turn()
            Keys.onSpacePressed: chip.turn()
            function turn() { side.sides.now = side; if (side.path) side.choosing = !side.choosing; side.takeFocus() }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Open another place on this side")
            Accessible.description: placeText.text
            FileIcon {
                visible: side.choosing || side.info.kind !== "server"
                x: 0; anchors.verticalCenter: parent.verticalCenter
                scale: 0.56
                kind: side.choosing ? "folder" : side.inCloud || side.info.kind === "drive" ? "drive" : side.info.kind === "home" ? "home" : "folder"
            }
            Rack { visible: !side.choosing && side.info.kind === "server"; x: 17; anchors.verticalCenter: parent.verticalCenter }
            Column {
                id: who
                x: 64; anchors.verticalCenter: parent.verticalCenter
                width: chip.width - 64 - 36
                spacing: 2
                Text {
                    id: placeText
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: side.choosing ? qsTr("Choose a place") : side.placeName
                    textFormat: Text.PlainText
                    color: side.c.text
                    font.family: side.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                }
                Row {
                    id: noteRow
                    width: parent.width
                    spacing: 5
                    readonly property bool server: !side.choosing && side.info.kind === "server"
                    readonly property real wanted: noteText.implicitWidth + (server ? 12 : 0)
                    Rectangle {
                        visible: noteRow.server
                        width: 7; height: 7; radius: 3.5
                        anchors.verticalCenter: parent.verticalCenter
                        color: side.mono ? side.t.cText : side.t.okDot
                    }
                    Text {
                        id: noteText
                        width: parent.width - (noteRow.server ? 12 : 0)
                        elide: Text.ElideRight
                        text: side.choosing ? qsTr("What to open on this side")
                            : noteRow.server ? (side.info.net === "smb" ? qsTr("Connected · Windows share") : qsTr("Connected · SFTP"))
                            : side.freeText ? qsTr("%1 free").arg(side.freeText) : " "
                        color: side.c.muted
                        font.family: side.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
            PathIcon {
                anchors.right: parent.right; anchors.rightMargin: 13; anchors.verticalCenter: parent.verticalCenter
                size: 14; lineWidth: 2.4
                path: side.choosing ? "M6 15l6-6l6 6" : "M6 9l6 6l6-6"
                color: side.c.muted
            }
            MouseArea { id: chipMouse; anchors.fill: parent; hoverEnabled: true; onClicked: chip.turn() }
        }
        Row {
            id: tools
            visible: side.open && head.width >= 330
            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            // (their tips: the side's commands, with their keys, Main.qml's sideEntries)
            ToolButton { icon: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z M12 10.5v5 M9.5 13h5"; label: qsTr("New Folder"); command: "side:new"; onClicked: { side.sides.now = side; side.newFolder() } }
            ToolButton { icon: "M20 11a8 8 0 1 0-2.3 5.7 M20 5v6h-6"; label: qsTr("Look again"); command: "side:refresh"; onClicked: side.refresh() }
            ToolButton {
                icon: "M10.5 4a6.5 6.5 0 1 0 0 13a6.5 6.5 0 0 0 0-13z M15.5 15.5L20 20"
                label: qsTr("Search")
                command: side.searching ? "" : "side:search"
                checkable: true; checked: side.searching
                onClicked: { side.sides.now = side; if (side.searching) side.endSearch(); else side.search() }
            }
        }
        Rectangle { visible: side.open; anchors.bottom: parent.bottom; width: parent.width; height: 1; color: side.line }
    }

    SidePlaces {
        id: places
        visible: side.choosing
        anchors.top: head.bottom; anchors.bottom: parent.bottom
        width: parent.width
        side: side
        Keys.onEscapePressed: if (side.path) chip.turn()
        Keys.onPressed: (e) => { if (e.key === Qt.Key_F3) { side.host.toggleSideBySide(); e.accepted = true } }
    }

    // ---- where in it ----
    Item {
        id: bar
        visible: side.open
        anchors.top: head.bottom
        width: parent.width; height: Math.max(38, Theme.fs(13) + 25)
        ToolButton {
            id: upButton
            x: 8; anchors.verticalCenter: parent.verticalCenter
            width: 28; height: 28; iconSize: 15; lineWidth: 2.2
            icon: "M12 19V5 M6 11l6-6l6 6"
            label: qsTr("Up")
            command: "side:up"
            // (not above what's open of a server or a drive)
            enabled: model.canGoUp && side.path !== side.info.root
            onClicked: model.up()
        }
        Item {
            id: crumbRoom
            visible: !side.searching
            x: 42; width: parent.width - 42 - 12; height: parent.height
            clip: true
            Row {
                anchors.verticalCenter: parent.verticalCenter
                x: Math.min(0, crumbRoom.width - width)     // (the end of a long path shows)
                spacing: 4
                Repeater {
                    id: crumbs
                    model: side.info.crumbs
                    delegate: Row {
                        id: crumb
                        required property var modelData
                        required property int index
                        readonly property bool last: index === crumbs.count - 1
                        readonly property bool goes: modelData.path !== "" && !last
                        spacing: 4
                        PathIcon { visible: crumb.index > 0; size: 11; lineWidth: 2.2; path: "M9 6l6 6l-6 6"; color: side.c.muted; anchors.verticalCenter: parent.verticalCenter }
                        Text {
                            width: Math.min(implicitWidth, crumbRoom.width - 20)
                            elide: Text.ElideMiddle
                            text: crumb.modelData.label
                            textFormat: Text.PlainText
                            color: crumb.last || crumbMouse.containsMouse ? side.c.text : side.c.muted
                            font.family: side.t.font; font.pixelSize: Theme.fs(13); font.weight: crumb.last ? Font.DemiBold : Font.Normal
                            font.underline: crumbMouse.containsMouse
                            MouseArea { id: crumbMouse; anchors.fill: parent; anchors.margins: -4; enabled: crumb.goes; hoverEnabled: crumb.goes; cursorShape: crumb.goes ? Qt.PointingHandCursor : Qt.ArrowCursor; onClicked: side.openPlace(crumb.modelData.path) }
                            Accessible.role: crumb.goes ? Accessible.Link : Accessible.StaticText
                            Accessible.name: text
                        }
                    }
                }
            }
        }
        Field {
            id: searchField
            visible: side.searching
            x: 42; width: parent.width - 42 - 10; anchors.verticalCenter: parent.verticalCenter
            placeholder: qsTr("Search %1").arg(side.name)
            onEdited: model.filter = text.trim()
            onAccepted: side.takeFocus()
            Keys.onEscapePressed: side.endSearch()
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: side.line }
    }

    // ---- what's there ----
    readonly property bool dated: width >= Theme.fs(12) * 44        // room for the date beside the size
    readonly property bool sized: width >= Theme.fs(12) * 27
    readonly property real whenW: dated ? Math.round(Theme.fs(12) * 9) : 0
    readonly property real sizeW: sized ? Math.round(Theme.fs(12) * 5.6) : 0
    ListView {
        id: list
        visible: side.open
        anchors.top: bar.bottom; anchors.bottom: foot.top
        width: parent.width
        readonly property real rowHeight: Math.max(44, side.dated ? 0 : Theme.fs(13) + Theme.fs(11.5) + 20)
        clip: true
        interactive: false
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: false
        currentIndex: -1
        model: side.folder
        Keys.onPressed: (e) => side.key(e)
        onActiveFocusChanged: if (activeFocus) side.sides.now = side
        Accessible.role: Accessible.List
        Accessible.name: side.name
        WheelHandler {
            // Qt on Wayland reports every wheel as a touchpad's
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            onWheel: (e) => {
                const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * 66
                list.contentY = Math.max(list.originY, Math.min(list.originY + Math.max(0, list.contentHeight - list.height), list.contentY - dy))
            }
        }
        // A click beside the files: nothing chosen; the other button: what can be done here
        MouseArea {
            anchors.fill: parent
            z: -1
            acceptedButtons: Qt.LeftButton | Qt.RightButton
            onPressed: (e) => {
                list.forceActiveFocus()
                side.setSelection([])
                if (e.button === Qt.RightButton) { const p = mapToItem(side.host.popupMenu, e.x, e.y); side.menu(p.x, p.y) }
            }
        }

        delegate: Rectangle {
            id: row
            required property int index
            required property string name
            required property string path
            required property string kind
            required property string sizeText
            required property string modifiedText
            required property string icon
            required property string appId
            required property string where
            required property bool badge
            required property bool hidden
            required property bool isDir
            required property bool thumb
            required property real modified
            required property string cloud
            required property bool web
            readonly property bool ticked: side.selected[path] === true
            readonly property string mark: where === "" ? side.marks[side.fileName(path)] || "" : ""
            readonly property bool isCurrent: side.current === index && side.keyboardMoved && list.activeFocus
            width: ListView.view.width; height: list.rowHeight
            color: rowDrop.ok ? (side.mono ? side.t.cHover : side.tint(0.2))
                 : ticked ? (side.mono ? side.t.cHover : side.tint(side.t.dark ? 0.24 : 0.1))
                 : rowMouse.containsMouse ? side.host.hoverFill : "transparent"
            Accessible.role: Accessible.ListItem
            Accessible.name: name
            Accessible.description: markBox.text
            Accessible.selected: ticked

            Rectangle {     // the box to tick
                id: box
                x: 14; anchors.verticalCenter: parent.verticalCenter
                width: 17; height: 17
                radius: side.square ? 0 : 5
                color: row.ticked ? (side.mono ? side.t.cText : side.t.accent) : side.t.dark || side.mono ? "transparent" : Qt.rgba(1, 1, 1, 0.7)
                border.width: row.ticked ? 0 : 1.5
                border.color: side.mono ? side.t.cText : side.t.dark ? Qt.rgba(1, 1, 1, 0.32) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.24)
                PathIcon { visible: row.ticked; anchors.centerIn: parent; size: 11; lineWidth: 3.2; path: "M5.5 12.5l4.5 4.5l9-10"; color: side.mono ? side.t.cBg : side.t.onAccent }
            }
            ItemIcon {
                id: picture
                x: 42; anchors.verticalCenter: parent.verticalCenter
                width: 38; height: 31
                opacity: row.hidden ? 0.62 : 1
                kind: row.kind; path: row.path; thumb: row.thumb; modified: row.modified
                iconSource: row.icon; appId: row.appId; badge: row.badge; cloud: row.cloud; web: row.web
                glyph: row.isDir ? (side.host.placeGlyphs[row.path] || "") : ""
            }
            readonly property real sizeEnd: width - 14 - (side.whenW > 0 ? side.whenW + 8 : 0)
            readonly property real markEnd: sizeEnd - (side.sizeW > 0 ? side.sizeW + 8 : 0)
            Column {
                visible: side.renaming !== row.path
                x: 92; anchors.verticalCenter: parent.verticalCenter
                width: row.markEnd - x - (markBox.visible ? markBox.width + 8 : 0)
                opacity: row.hidden ? 0.62 : 1
                spacing: 2
                Text {
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: row.name
                    textFormat: Text.PlainText
                    color: side.c.text
                    font.family: side.t.font; font.pixelSize: Theme.fs(13); font.weight: row.ticked ? Font.DemiBold : Font.Normal
                }
                Text {
                    visible: row.where !== "" || !side.dated
                    width: parent.width
                    elide: row.where !== "" ? Text.ElideLeft : Text.ElideRight
                    text: row.where !== "" ? row.where : row.modifiedText
                    textFormat: Text.PlainText
                    color: side.c.muted
                    font.family: side.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            // What it is next to the other side's
            Rectangle {
                id: markBox
                readonly property bool strong: row.mark === "newer" && side.onLeft || row.mark === "only" && side.onLeft
                readonly property bool care: row.mark === "different" || row.mark === (side.onLeft ? "older" : "newer")
                readonly property string text: row.mark === "only" ? (side.onLeft ? qsTr("New") : qsTr("Only here"))
                                             : row.mark === "newer" ? (side.onLeft ? qsTr("Newer") : qsTr("Newer here"))
                                             : row.mark === "older" ? (side.onLeft ? qsTr("Newer there") : qsTr("Older here"))
                                             : row.mark === "same" ? qsTr("Same") : row.mark === "different" ? qsTr("Different") : ""
                visible: text !== "" && side.renaming !== row.path
                x: row.markEnd - width; anchors.verticalCenter: parent.verticalCenter
                width: Math.min(markText.implicitWidth + (strong || care ? 16 : 0), row.width * 0.3); height: markText.implicitHeight + 6
                radius: side.square ? 0 : height / 2
                color: side.mono ? "transparent" : care ? Qt.rgba(245 / 255, 158 / 255, 11 / 255, side.t.dark ? 0.28 : 0.2) : strong ? side.tint(side.t.dark ? 0.32 : 0.13) : "transparent"
                border.width: side.mono && (strong || care) ? 1 : 0
                border.color: side.t.cText
                Text {
                    id: markText
                    anchors.centerIn: parent
                    width: Math.min(implicitWidth, parent.width - (markBox.strong || markBox.care ? 12 : 0))
                    elide: Text.ElideRight
                    text: markBox.text
                    color: side.mono ? side.t.cText : markBox.care ? (side.t.dark ? "#FCD34D" : "#92400E")
                         : markBox.strong ? (side.t.bevel ? side.t.cText : side.t.dark ? Qt.lighter(side.t.accent, 1.4) : side.t.accentInk) : side.c.muted
                    font.family: side.t.font; font.pixelSize: Theme.fs(11); font.weight: markBox.strong || markBox.care ? Font.DemiBold : Font.Normal
                }
            }
            Text {
                visible: side.sizeW > 0
                x: row.sizeEnd - width; width: side.sizeW; anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
                text: row.sizeText
                color: side.c.muted
                font.family: side.t.font; font.pixelSize: Theme.fs(12); font.features: { "tnum": 1 }
            }
            Text {
                visible: side.whenW > 0
                x: row.width - 14 - width; width: side.whenW; anchors.verticalCenter: parent.verticalCenter
                horizontalAlignment: Text.AlignRight
                elide: Text.ElideRight
                text: row.modifiedText
                color: side.c.muted
                font.family: side.t.font; font.pixelSize: Theme.fs(12); font.features: { "tnum": 1 }
            }
            Rectangle { x: 14; anchors.bottom: parent.bottom; width: parent.width - 28; height: 1; color: side.line; opacity: side.mono ? 0.3 : 0.6 }
            Rectangle {     // the keyboard's place; a folder that takes what's over it
                visible: row.isCurrent || rowDrop.ok
                anchors.fill: parent; anchors.margins: 2
                color: "transparent"
                radius: side.square ? 0 : 7
                border.width: rowDrop.ok ? 2 : 1.5
                border.color: side.mono ? side.t.cText : rowDrop.ok ? side.t.accent : side.host.selRing
            }

            MouseArea {
                id: rowMouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                enabled: side.renaming !== row.path
                preventStealing: true
                drag.target: side.host.dragCarrier
                drag.threshold: 10
                drag.onActiveChanged: side.host.dragCarrier.dragging = drag.active
                property bool onBox: false
                onPressed: (e) => {
                    list.forceActiveFocus()
                    side.keyboardMoved = false
                    onBox = e.button === Qt.LeftButton && e.x < 38 && !(e.modifiers & Qt.ShiftModifier)
                    if (e.button === Qt.RightButton) {
                        if (!row.ticked) side.choose(row.index, 0)
                        const p = mapToItem(side.host.popupMenu, e.x, e.y)
                        side.menu(p.x, p.y)
                    } else {
                        if (onBox) side.toggle(row.index)
                        else if (!(row.ticked && e.modifiers === Qt.NoModifier)) side.choose(row.index, e.modifiers)
                        else side.current = row.index
                        side.host.dragCarrier.prepare(picture, "", row.ticked ? side.selection : [row.path])
                    }
                }
                onReleased: (e) => {
                    if (!drag.active && !onBox && e.button === Qt.LeftButton && e.modifiers === Qt.NoModifier && side.selection.length > 1) side.choose(row.index, 0)
                }
                onDoubleClicked: (e) => { if (e.button === Qt.LeftButton && e.x >= 38) side.openRow(row.index) }
            }
            DropArea {
                id: rowDrop
                anchors.fill: parent
                enabled: row.isDir
                keys: ["text/uri-list"]
                property bool ok: false
                onEntered: (drag) => { ok = FileOps.canTransfer(FileOps.localPaths(drag.urls), row.path); if (!ok) drag.accepted = false }
                onExited: ok = false
                onDropped: (drop) => { ok = false; if (side.host.dropInto(drop.urls, row.path)) drop.accept(Qt.MoveAction) }
            }

            Rectangle {     // its name, being changed
                visible: side.renaming === row.path
                x: 86; anchors.verticalCenter: parent.verticalCenter
                width: row.markEnd - x; height: nameInput.implicitHeight + 12
                color: side.c.fieldBg
                border.width: 2; border.color: side.mono ? side.t.cText : side.t.accent
                radius: side.square ? 0 : 5
                TextInput {
                    id: nameInput
                    anchors.fill: parent; anchors.leftMargin: 6; anchors.rightMargin: 6
                    verticalAlignment: TextInput.AlignVCenter
                    clip: true
                    selectByMouse: true
                    color: side.c.fieldText; selectionColor: side.t.accent; selectedTextColor: side.t.onAccent
                    font.family: side.t.font; font.pixelSize: Theme.fs(13)
                    Keys.onReturnPressed: side.finishRename(row.path, text)
                    Keys.onEnterPressed: side.finishRename(row.path, text)
                    Keys.onEscapePressed: { side.renaming = ""; side.takeFocus() }
                    onActiveFocusChanged: if (!activeFocus && side.renaming === row.path) side.finishRename(row.path, text)
                    Accessible.name: qsTr("New name")
                }
                function begin() {
                    nameInput.text = row.name
                    nameInput.forceActiveFocus()
                    const dot = row.name.lastIndexOf(".")
                    nameInput.select(0, dot > 0 && !row.isDir ? dot : row.name.length)
                }
                onVisibleChanged: if (visible) begin()
                Component.onCompleted: if (visible) begin()
            }
        }

        Text {
            anchors.centerIn: parent
            visible: side.folder.count === 0 && !side.folder.searching && (!side.folder.reading || waiting.late)
            width: parent.width - 60
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: side.folder.reading ? qsTr("Opening…") : side.folder.filter ? qsTr("Nothing here has a name with that in it.") : qsTr("Empty. Drag things here.")
            color: side.c.muted
            font.family: side.t.font; font.pixelSize: Theme.fs(13)
        }
    }
    ScrollBar { visible: side.open && needed; flickable: list; anchors.right: parent.right; anchors.rightMargin: 1; y: list.y + 2; height: list.height - 4 }
    // Things dropped on the folder itself, not on one in it
    DropArea {
        id: folderDrop
        anchors.fill: list
        z: -1
        enabled: side.open
        keys: ["text/uri-list"]
        property bool ok: false
        onEntered: (drag) => { ok = FileOps.canTransfer(FileOps.localPaths(drag.urls), side.path); if (!ok) drag.accepted = false }
        onExited: ok = false
        onDropped: (drop) => { ok = false; if (side.host.dropInto(drop.urls, side.path)) drop.accept(Qt.MoveAction) }
    }
    Rectangle {
        visible: folderDrop.ok
        anchors.fill: list; anchors.margins: 5
        color: "transparent"
        radius: side.square ? 0 : 10
        border.width: 2
        border.color: side.mono ? side.t.cText : side.t.accent
    }

    // ---- how much is chosen ----
    Item {
        id: foot
        visible: side.open
        anchors.bottom: parent.bottom
        width: parent.width; height: Math.max(44, Theme.fs(12) + 30)
        Rectangle { width: parent.width; height: 1; color: side.line }
        Text {
            x: 14; anchors.verticalCenter: parent.verticalCenter
            width: (freshButton.visible ? freshButton.x : parent.width) - x - 10
            elide: Text.ElideRight
            readonly property var sum: side.selection.length ? side.folder.measure(side.selection) : null
            text: sum ? qsTr("%1 selected").arg(side.selection.length) + (sum.files > 0 ? " · \u2066" + sum.sizeText + "\u2069" : "")
                      : side.folder.reading ? "" : side.folder.statusText + (side.info.kind === "server" && side.freeText ? " · " + qsTr("%1 free").arg(side.freeText) : "")
            color: side.c.text
            font.family: side.t.font; font.pixelSize: Theme.fs(12)
        }
        FButton {
            id: freshButton
            visible: side.other !== null && side.other.open && side.other.path !== side.path && side.folder.count > 0 && foot.width >= implicitWidth + 110
            enabled: side.fresh.length > 0
            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
            height: 28; padding: 12
            font.pixelSize: Theme.fs(12)
            text: qsTr("Select what’s new")
            onClicked: { side.sides.now = side; side.setSelection(side.fresh); list.forceActiveFocus() }
            Accessible.role: Accessible.Button
            Accessible.name: text
        }
    }
}
