import QtQuick
import Zirah.Ui
import Zirah.Terminal
import "Looks.js" as Looks

// Terminal's palette, Ctrl+Shift+P (0.9.6): one place for everything. A
// search field at the top of the page over what Terminal can do, grouped: the
// saved commands, recent ones from the shell's history, the servers in
// ~/.ssh/config, the Lockers boxes, every action with its keys and a few
// settings. Typing filters (every word has to be there); Up and Down choose,
// Enter picks, Esc closes. A command is typed at the prompt and runs only
// when the person presses Enter there. A saved command's blanks (▢) are
// filled in here first, Tab going from one to the next.
//
// Main.qml closes the palette when it acts on one of its signals.
Item {
    id: finder                          // (not "palette": every Item has a palette property)
    property var actions: []             // [{ id, name, group, keys, hidden }] (Main.qml's key table)
    property var look: null              // the page's look (Looks.js): the dimmed page, the prompt's colours
    property real radius: 0              // the dimmed page's corners
    signal typeCommand(string command)
    signal runAction(string id)
    signal openTab(var command)          // ["ssh", host] or ["box", name]
    signal setSetting(string key, var value)   // background (plain, see-through), picture-choose, bell, scheme
    signal saveRequested()
    signal pressKeys(int key, int modifiers, string text)    // a modern command's keys (fzf's Ctrl+R…)
    signal closeRequested()

    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    // The chosen row: the accent, softly (black in Mono)
    readonly property color pickBg: mono ? t.text : Qt.rgba(Qt.color(t.accent).r, Qt.color(t.accent).g, Qt.color(t.accent).b, t.dark ? 0.22 : 0.12)
    readonly property color pickInk: mono ? t.popSolid : t.text
    readonly property string blank: "▢"

    property string query: ""
    property var entries: []             // everything there is, before typing
    property var rows: []                // what shows: headings, entries, a line, "Save a command…"
    property int current: -1
    property int count: 0                // entries found for the words typed
    property var filling: null           // a saved command whose blanks are being filled: { label, parts }
    property var values: []              // what was typed in each blank

    // ---- icons (24-unit line drawings) -------------------------------------------------
    readonly property var icons: ({
        save: "M5 4h11l3 3v13H5z M8 4v5h7 M8 20v-6h8v6",
        clock: "M12 3.5a8.5 8.5 0 1 0 0 17a8.5 8.5 0 1 0 0-17z M12 7.5V12l3 2",
        server: "M4 4.5h16v6H4z M4 13.5h16v6H4z M7.5 7.5h0.1 M7.5 16.5h0.1",
        bell: "M6 16V11a6 6 0 0 1 12 0v5l1.5 2h-15z M10 20.5h4",
        picture: "M4 5h16v14H4z M4 16l5-5l4 4l3-3l4 4 M15.5 9.5h0.1",
        plain: "M4 5h16v14H4z",
        through: "M4 5h16v14H4z M4 12h16 M12 5v14",
        looks: "M12 3.5a8.5 8.5 0 1 0 0 17c1.2 0 1.8-0.8 1.8-1.7c0-1.3-1-1.6-1-2.6c0-0.9 0.7-1.5 1.6-1.5H17a3.5 3.5 0 0 0 3.5-3.5c0-4.3-3.8-7.7-8.5-7.7z M8.8 11a1 1 0 1 1-2 0a1 1 0 1 1 2 0 M11.5 7.5a1 1 0 1 1-2 0a1 1 0 1 1 2 0 M16 7.8a1 1 0 1 1-2 0a1 1 0 1 1 2 0",
        shell: "M5 7l4 4-4 4 M11 17h8 M14 7h5",
        plus: "M12 5v14 M5 12h14",
        up: "M12 19V5 M6 11l6-6l6 6",
        down: "M12 5v14 M6 13l6 6l6-6",
        left: "M19 12H5 M11 6l-6 6l6 6",
        right: "M5 12h14 M13 6l6 6l-6 6",
        copy: "M8 8h11v12H8z M5 16V4h11",
        paste: "M9 4h6v3H9z M8 5.5H6a1 1 0 0 0-1 1V20a1 1 0 0 0 1 1h12a1 1 0 0 0 1-1V6.5a1 1 0 0 0-1-1h-2 M9 12h6 M9 16h4",
        select: "M4 8V4h4 M16 4h4v4 M20 16v4h-4 M8 20H4v-4",
        find: "M16.5 10.5a6 6 0 1 1-12 0a6 6 0 1 1 12 0 M15 15l5 5",
        zoomIn: "M16.5 10.5a6 6 0 1 1-12 0a6 6 0 1 1 12 0 M15 15l5 5 M10.5 7.5v6 M7.5 10.5h6",
        zoomOut: "M16.5 10.5a6 6 0 1 1-12 0a6 6 0 1 1 12 0 M15 15l5 5 M7.5 10.5h6",
        zoom: "M4 9V4h5 M20 9V4h-5 M4 15v5h5 M20 15v5h-5",
        tab: "M3.5 8.5h17v10a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2z M3.5 8.5V6a2 2 0 0 1 2-2h5l2 4.5",
        split: "M5.5 4.5h13a2 2 0 0 1 2 2v11a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2v-11a2 2 0 0 1 2-2z M12 4.5v15",
        stack: "M5.5 4.5h13a2 2 0 0 1 2 2v11a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2v-11a2 2 0 0 1 2-2z M3.5 12h17",
        window: "M4 5h16v14H4z M4 9h16",
        close: "M6 6L18 18 M18 6L6 18",
        files: "M3.5 7.5a2 2 0 0 1 2-2h4l2 2h7a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2z",
        link: "M10 14a4 4 0 0 0 5.7 0l3-3a4 4 0 0 0-5.7-5.7l-1 1 M14 10a4 4 0 0 0-5.7 0l-3 3a4 4 0 0 0 5.7 5.7l1-1",
        clear: "M4 20h16 M7 16l9-9l3 3l-9 9H7z",
        settings: "M4 7h10 M18 7h2 M4 17h4 M12 17h8 M18 7a2 2 0 1 1-4 0a2 2 0 1 1 4 0 M12 17a2 2 0 1 1-4 0a2 2 0 1 1 4 0",
        tick: "M5 12.5l4.5 4.5L19 7.5"
    })
    // An action's icon, by its id (Main.qml's), or by a word in it
    function iconFor(id) {
        const I = icons
        const known = {
            copy: I.copy, paste: I.paste, selectAll: I.select, find: I.find, newTab: I.tab, newWindow: I.window,
            splitSide: I.split, splitRight: I.split, splitKey: I.split, otherPane: I.split, splitStack: I.stack, splitDown: I.stack,
            closePane: I.close, closeTab: I.close, closeWindow: I.close, commands: I.shell, palette: I.shell, files: I.files,
            zoomIn: I.zoomIn, zoomOut: I.zoomOut, zoomReset: I.find, zoomPane: I.zoom, zoomSide: I.zoom, clear: I.clear,
            settings: I.settings, colours: I.looks, looks: I.looks, lastCommand: I.up, previousCommand: I.up, nextCommand: I.down,
            nextTab: I.right, previousTab: I.left, prevTab: I.left, moveTabRight: I.right, moveTabLeft: I.left,
            pickLink: I.link, links: I.link, copyOutput: I.copy, copyLastOutput: I.copy
        }
        if (known[id]) return known[id]
        const s = String(id).toLowerCase()
        if (s.indexOf("tab") >= 0) return I.tab
        if (s.indexOf("split") >= 0 || s.indexOf("pane") >= 0 || s.indexOf("side") >= 0) return I.split
        if (s.indexOf("zoom") >= 0) return I.zoom
        if (s.indexOf("copy") >= 0) return I.copy
        if (s.indexOf("paste") >= 0) return I.paste
        if (s.indexOf("find") >= 0 || s.indexOf("search") >= 0) return I.find
        if (s.indexOf("window") >= 0) return I.window
        if (s.indexOf("link") >= 0) return I.link
        return I.shell
    }

    // ---- small helpers ----------------------------------------------------------------------
    // A small square's colours for a hue, in this theme (as ContextMenu's tiles)
    function mixColor(a, b, f) { a = Qt.color(a); b = Qt.color(b); return Qt.rgba(a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, 1) }
    function tint(hue) {
        if (!hue) return { bg: mono ? t.popSolid : Qt.rgba(Qt.color(t.text).r, Qt.color(t.text).g, Qt.color(t.text).b, 0.07), ink: t.text, ring: mono ? t.text : "transparent" }
        const h = Qt.color(hue)
        if (mono) return { bg: t.popSolid, ink: t.text, ring: t.text }
        if (t.dark) return { bg: Qt.rgba(h.r, h.g, h.b, 0.3), ink: mixColor(h, "#FFFFFF", 0.55), ring: "transparent" }
        if (t.style === "unix") return { bg: mixColor(h, "#D3D6DE", 0.78), ink: mixColor(h, "#1F2330", 0.45), ring: "transparent" }
        if (t.style === "gray") return { bg: mixColor(h, "#FFFFFF", 0.8), ink: mixColor(h, "#000000", 0.35), ring: "transparent" }
        return { bg: mixColor(h, "#FFFFFF", 0.85), ink: mixColor(h, "#0F172A", 0.3), ring: "transparent" }
    }
    function fold(s) { return Say.fold(String(s || "")).toLowerCase() }
    // A person's keys for an action: theirs (Settings › Keys) or its own
    function keysFor(a) {
        const mine = TerminalApp.keyOverrides[a.id]
        return mine !== undefined ? mine : (a.keys || [])
    }
    // "Ctrl+Shift+T" as keys: ["Ctrl", "Shift", "T"] ("Ctrl++": the plus key)
    function caps(seq) {
        if (!seq) return []
        let parts = String(seq).split("+")
        if (seq.length > 1 && seq.charAt(seq.length - 1) === "+") { parts = parts.filter(p => p !== ""); parts.push("+") }
        const shown = { "Meta": "Super", "Up": "↑", "Down": "↓", "Left": "←", "Right": "→", "PgDown": "PgDn", "Return": "Enter" }
        return parts.map(p => shown[p] || p)
    }
    function blanksIn(command) { return String(command).split(blank).length - 1 }
    // When a command was run: "just now", "10 min ago", "yesterday", "3 Dec"
    function ago(when) {
        if (!when) return ""
        const s = Math.max(0, Date.now() / 1000 - when)
        if (s < 60) return qsTr("just now")
        if (s < 3600) { const m = Math.floor(s / 60); return m === 1 ? qsTr("1 min ago") : qsTr("%n min ago", "", m) }
        if (s < 86400) { const h = Math.floor(s / 3600); return h === 1 ? qsTr("1 hour ago") : qsTr("%n hours ago", "", h) }
        const d = Math.floor(s / 86400)
        if (d === 1) return qsTr("yesterday")
        if (d < 7) return qsTr("%n days ago", "", d)
        return Say.date(new Date(when * 1000), "d MMMM")
    }

    // ---- what there is ----------------------------------------------------------------------------
    function refresh() {
        const out = []
        const add = (e) => {
            e.hay = fold([e.label, e.sub, e.command, e.group, (e.caps || []).join("+"), e.also || ""].join(" "))
            out.push(e)
        }
        const savedGroup = qsTr("Saved commands"), recentGroup = qsTr("Recent"), serverGroup = qsTr("Servers"),
              boxGroup = qsTr("Boxes"), actionGroup = qsTr("Actions")
        const saved = TerminalApp.commands
        saved.forEach((c, i) => {
            const n = blanksIn(c.command)
            add({ kind: "saved", group: savedGroup, label: c.name || c.command, sub: c.command, mono: true, icon: icons.save,
                  index: i, command: c.command, blanks: n,
                  chip: n === 0 ? "" : n === 1 ? qsTr("1 blank to fill") : qsTr("%n blanks to fill", "", n) })
        })
        const known = saved.map(c => c.command)
        TerminalApp.recentCommands(40).filter(r => known.indexOf(r.command) < 0).forEach((r, i) => {
            add({ kind: "recent", group: recentGroup, label: r.command, sub: ago(r.when), icon: icons.clock, command: r.command, rank: i })
        })
        TerminalApp.sshHosts().forEach(h => {
            add({ kind: "host", group: serverGroup, label: h.name, sub: qsTr("Opens a tab: %1").arg("ssh " + (h.detail || h.name)),
                  icon: icons.server, hue: "#0891B2", target: ["ssh", h.name] })
        })
        BoxFolders.boxes.forEach(b => {
            add({ kind: "box", group: boxGroup, label: b.name, sub: qsTr("Opens a tab inside it"), letter: b.letter || "?",
                  boxHue: b.hue || "#475569", target: ["box", b.name] })
        })
        actions.filter(a => !a.hidden).forEach(a => {
            add({ kind: "action", group: actionGroup, label: a.name, icon: iconFor(a.id), id: a.id, caps: caps(keysFor(a)[0]) })
        })
        // A few settings, as actions. The background as it is now: "" is
        // see-through with effects and plain on the Basic level
        const bg = TerminalApp.background !== "" ? TerminalApp.background : (Theme.level === "Basic" ? "plain" : "see-through")
        const setting = (label, icon, key, value, now, typed) =>
            add({ kind: "setting", group: actionGroup, label: label, icon: icon, key: key, value: value, now: now, typed: !!typed })
        setting(qsTr("Background: Plain"), icons.plain, "background", "plain", bg === "plain")
        setting(qsTr("Background: See-through"), icons.through, "background", "see-through", bg === "see-through")
        setting(qsTr("Background: Picture…"), icons.picture, "picture-choose", true, false)
        setting(qsTr("Bell: Flash"), icons.bell, "bell", "flash", TerminalApp.bell === "flash")
        setting(qsTr("Bell: Sound"), icons.bell, "bell", "sound", TerminalApp.bell === "sound")
        setting(qsTr("Bell: Off"), icons.bell, "bell", "off", TerminalApp.bell === "off")
        // (the colours only once something is typed: there are many)
        const scheme = TerminalApp.pairOn ? null : TerminalApp.scheme
        setting(qsTr("Colours: Match the desktop"), icons.looks, "scheme", "", scheme === "", true)
        Looks.SCHEMES.concat(TerminalApp.ownSchemes).forEach(s =>
            setting(qsTr("Colours: %1").arg(s.name), icons.looks, "scheme", s.name, scheme === s.name, true))
        // The modern commands that come with Zirah (0.9.14,
        // /usr/share/zirah/shell/tools.sh), each with what it's for and an
        // example; choosing one types it at the prompt (Tab goes from blank to
        // blank), or presses its keys. The commands' names are never translated;
        // "also" finds each by the classic command it stands beside (grep: rg).
        const toolGroup = qsTr("Modern commands")
        const tool = (label, example, command, also) =>
            add({ kind: "tool", group: toolGroup, label: label, sub: example, mono: true, icon: icons.shell, command: command, also: also || "" })
        const keys = (label, seq, key, mods, text) =>
            add({ kind: "key", group: toolGroup, label: label, icon: icons.shell, caps: caps(seq), key: key, mods: mods, text: text || "", also: "fzf" })
        tool(qsTr("List files, with their signs and colours"), "ll   ls   la", "ll", "eza")
        tool(qsTr("Show a folder and what's in it as a tree"), "tree -L 2", "tree -L 2", "eza")
        tool(qsTr("Find words in files"), "rg TODO src", "rg " + blank, "grep ripgrep")
        tool(qsTr("Find files and folders by name"), "fd report", "fd " + blank, "find fdfind")
        tool(qsTr("Find any file on this computer by name"), "locate budget.ods", "locate " + blank, "plocate find")
        tool(qsTr("Show a file with colours and line numbers"), "bat notes.md", "bat " + blank, "cat less batcat")
        keys(qsTr("Find a command you typed before"), "Ctrl+R", Qt.Key_R, Qt.ControlModifier)
        keys(qsTr("Find a file and put its name at the prompt"), "Ctrl+T", Qt.Key_T, Qt.ControlModifier)
        keys(qsTr("Find a folder and go into it"), "Alt+C", Qt.Key_C, Qt.AltModifier, "c")
        tool(qsTr("Find a file for any command: type ** and press Tab"), "cd **⇥   bat **⇥", "cd **", "fzf")
        tool(qsTr("Go to a folder you've been in, from part of its name"), "z proj   zi", "z " + blank, "cd zoxide")
        tool(qsTr("See git's changes in colour, line by line"), "git diff", "git diff", "delta diff")
        tool(qsTr("Read and pick from JSON"), "jq .name package.json", "jq . " + blank)
        tool(qsTr("How full the disks are"), "duf", "duf", "df")
        tool(qsTr("What takes the space in a folder"), "dust ~/Downloads", "dust " + blank, "du")
        tool(qsTr("Go through a folder's sizes and delete what you don't need"), "ncdu ~", "ncdu ~", "du")
        tool(qsTr("Processor, memory, disks and programs, live"), "btop", "btop", "top htop")
        tool(qsTr("Programs running now, with what they use"), "procs firefox", "procs " + blank, "ps")
        tool(qsTr("Short examples for a command"), "tldr tar", "tldr " + blank, "help")
        tool(qsTr("A command's full manual"), "man tar", "man " + blank, "help apropos")
        tool(qsTr("Replace words in files"), "sd old new notes.md", "sd " + blank + " " + blank + " " + blank, "sed")
        tool(qsTr("Time commands and compare them"), "hyperfine 'make'", "hyperfine " + blank, "time")
        tool(qsTr("Ask a web address and read its answer"), "xh example.org", "xh " + blank, "curl wget http")
        tool(qsTr("Keep programs running in a terminal you can come back to"), "tmux new -s work", "tmux new -s " + blank, "screen")
        tool(qsTr("Edit a file, with the mouse and Ctrl+S to save"), "micro notes.md", "micro " + blank, "nano vim")
        tool(qsTr("Run a command again whenever files change"), "ls *.md | entr make", "ls " + blank + " | entr " + blank, "watch")
        tool(qsTr("See a file's bytes"), "hexyl photo.jpg", "hexyl " + blank, "hexdump xxd od")
        tool(qsTr("This computer at a glance"), "fastfetch", "fastfetch", "neofetch")
        entries = out
        filter()
    }

    // The rows for what's typed: every word has to be in an entry (its name,
    // command, line under it, group or keys), in any order
    function filter() {
        const words = fold(query).split(/\s+/).filter(w => w !== "")
        const typed = words.length > 0
        const out = []
        let group = "", n = 0
        entries.forEach(e => {
            if (!typed && (e.typed || (e.kind === "recent" && e.rank >= 5))) return
            if (typed && !words.every(w => e.hay.indexOf(w) >= 0)) return
            if (e.group !== group) { out.push({ kind: "head", label: e.group }); group = e.group }
            out.push(e)
            ++n
        })
        if (n === 0) out.push({ kind: "none", label: qsTr("Nothing found for “%1”.").arg(query.trim()) })
        out.push({ kind: "sep" })
        out.push({ kind: "save", label: qsTr("Save a command…"), icon: icons.plus })
        count = n
        rows = out
        current = -1
        step(1)
        list.positionViewAtBeginning()
    }
    function usable(i) { const r = rows[i]; return !!r && r.kind !== "head" && r.kind !== "sep" && r.kind !== "none" }
    function step(dir) {
        let i = current
        for (let n = 0; n < rows.length; ++n) {
            i = (i + dir + rows.length) % rows.length
            if (usable(i)) { current = i; list.positionViewAtIndex(i, ListView.Contain); return }
        }
    }
    function page(dir) { for (let n = 0; n < 8; ++n) step(dir) }
    function heightOf(r, i) {
        switch (r.kind) {
        case "head": return i === 0 ? 22 : 30
        case "sep": return 9
        case "none": return 40
        default: return r.sub ? 42 : 34
        }
    }
    readonly property real rowsHeight: rows.reduce((sum, r, i) => sum + heightOf(r, i), 0)

    function choose(i) {
        const r = rows[i]
        if (!r || !usable(i)) return
        switch (r.kind) {
        case "saved": if (r.blanks > 0) startFilling(r); else typeCommand(r.command); break
        case "recent": typeCommand(r.command); break
        case "host": case "box": openTab(r.target); break
        case "action": runAction(r.id); break
        case "setting": setSetting(r.key, r.value); break
        case "tool": typeCommand(r.command); break
        case "key": pressKeys(r.key, r.mods, r.text); break
        case "save": saveRequested(); break
        }
    }
    function forget(r) {
        if (!r || r.kind !== "saved") return
        confirm.ask(qsTr("Forget “%1”?").arg(r.label), r.command, qsTr("Forget"), () => TerminalApp.removeCommand(r.index))
    }

    // ---- a saved command's blanks ------------------------------------------------------------------
    // The command in pieces: its words, and a field for each ▢
    readonly property var pieces: {
        if (!filling) return []
        const out = []
        filling.parts.forEach((p, i) => {
            if (p !== "") out.push({ text: p, blank: -1 })
            if (i < filling.parts.length - 1) out.push({ text: "", blank: i })
        })
        return out
    }
    function startFilling(r) {
        const parts = String(r.command).split(blank)
        values = parts.slice(1).map(() => "")
        filling = { label: r.label, parts: parts }
        Qt.callLater(() => focusBlank(0))
    }
    function stopFilling() { filling = null; input.forceActiveFocus() }
    function focusBlank(i) {
        const n = filling ? filling.parts.length - 1 : 0
        if (n === 0) return
        i = (i + n) % n
        for (let k = 0; k < pieceRep.count; ++k) {
            const d = pieceRep.itemAt(k)
            if (d && d.blank === i) { d.focusField(); return }
        }
    }
    function filled() {
        let s = filling.parts[0]
        for (let i = 1; i < filling.parts.length; ++i) s += (values[i - 1] || "") + filling.parts[i]
        return s
    }

    function open() {
        filling = null
        query = ""
        input.text = ""
        refresh()
        input.forceActiveFocus()
    }
    Component.onCompleted: if (visible) open()
    onVisibleChanged: if (visible) open()
    onActiveFocusChanged: if (activeFocus) Qt.callLater(() => { if (filling) focusBlank(0); else input.forceActiveFocus() })
    Connections {
        target: TerminalApp
        function onCommandsChanged() { if (finder.visible) finder.refresh() }
    }
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Commands and actions")

    // ---- the dimmed page --------------------------------------------------------------------------
    Rectangle {
        anchors.fill: parent
        visible: !finder.mono
        radius: finder.radius
        color: finder.look ? Qt.rgba(Qt.color(finder.look.bg).r, Qt.color(finder.look.bg).g, Qt.color(finder.look.bg).b, 0.55) : Qt.rgba(0, 0, 0, 0.3)
    }
    Canvas {
        anchors.fill: parent
        visible: finder.mono
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            const tile = ctx.createImageData(2, 2)
            for (let i = 0; i < 4; ++i) tile.data[4 * i + 3] = (i === 0 || i === 3) ? 255 : 0
            const p = ctx.createPattern(tile, "repeat")
            if (p) { ctx.fillStyle = p; ctx.fillRect(0, 0, width, height) }
        }
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()
    }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: finder.closeRequested() }

    // A row's icon on its small square
    component Tile: Rectangle {
        id: tile
        property string path: ""
        property string hue: ""
        readonly property var tn: finder.tint(hue)
        width: 24; height: 24
        radius: finder.square ? 0 : 6
        color: tn.bg
        border.width: Qt.color(tn.ring).a > 0 ? 1 : 0
        border.color: tn.ring
        PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2; path: tile.path; color: tile.tn.ink }
    }
    // Keys as they look on the keyboard, left to right in every language
    component Caps: Row {
        id: capsRow
        property var keys: []
        property bool upright: true
        spacing: 3
        Repeater {
            model: capsRow.keys
            KeyCap {
                required property var modelData
                text: modelData
                size: 10.5
                height: 21
                width: Math.max(21, implicitWidth - 4)
            }
        }
    }

    // A key and what it does, for the line at the bottom
    component Hint: Row {
        property alias keys: hintCaps.keys
        property alias text: hintText.text
        spacing: 5
        Caps { id: hintCaps; anchors.verticalCenter: parent.verticalCenter }
        Text {
            id: hintText
            anchors.verticalCenter: parent.verticalCenter
            color: finder.t.muted
            font.family: finder.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }

    // ---- the card ------------------------------------------------------------------------------------
    Glass {
        id: card
        kind: "menu"
        radius: finder.square ? 0 : 14
        width: Math.min(600, finder.width - 32)
        height: col.height + 20
        anchors.horizontalCenter: parent.horizontalCenter
        y: Math.max(8, Math.min(28, (finder.height - height) / 4))
        readonly property real listRoom: Math.max(120, finder.height - y - 12 - 20 - search.height - footer.height - 2 * col.spacing)
        Keys.onEscapePressed: finder.closeRequested()
        MouseArea { anchors.fill: parent }        // presses on the card stay on it

        Column {
            id: col
            x: 10; y: 10
            width: parent.width - 20
            spacing: 4

            // The search field: what's typed filters the rows
            Rectangle {
                id: search
                width: parent.width; height: 40
                radius: finder.square ? 0 : 9
                color: finder.t.fieldBg
                border.width: 2
                border.color: finder.mono ? finder.t.text : finder.t.accent
                PathIcon {
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    size: 17; lineWidth: 2
                    path: finder.icons.find
                    color: finder.t.fieldText; opacity: 0.6
                }
                TextInput {
                    id: input
                    x: 40
                    width: parent.width - x - found.width - 24
                    anchors.verticalCenter: parent.verticalCenter
                    clip: true
                    color: finder.t.fieldText
                    selectionColor: finder.mono ? finder.t.text : finder.t.accent
                    selectedTextColor: finder.mono ? finder.t.popSolid : "#FFFFFF"
                    selectByMouse: true
                    font.family: finder.t.font; font.pixelSize: Theme.fs(14)
                    Accessible.role: Accessible.EditableText
                    Accessible.name: qsTr("Find an action, a command, a server or a setting")
                    Accessible.description: found.text
                    onTextEdited: { finder.query = text; finder.filter() }
                    Keys.onUpPressed: finder.step(-1)
                    Keys.onDownPressed: finder.step(1)
                    Keys.onPressed: (e) => {
                        if (e.key === Qt.Key_PageUp) { finder.page(-1); e.accepted = true }
                        else if (e.key === Qt.Key_PageDown) { finder.page(1); e.accepted = true }
                        // Shift+Delete forgets the saved command that's chosen (after asking)
                        else if (e.key === Qt.Key_Delete && (e.modifiers & Qt.ShiftModifier) && finder.rows[finder.current]
                                 && finder.rows[finder.current].kind === "saved") { finder.forget(finder.rows[finder.current]); e.accepted = true }
                    }
                    Keys.onReturnPressed: finder.choose(finder.current)
                    Keys.onEnterPressed: finder.choose(finder.current)
                    Keys.onEscapePressed: finder.closeRequested()
                    // Tab: a saved command with blanks waits for them
                    Keys.onTabPressed: {
                        const r = finder.rows[finder.current]
                        if (r && r.kind === "saved" && r.blanks > 0) finder.startFilling(r)
                    }
                    Text {
                        anchors.fill: parent
                        verticalAlignment: Text.AlignVCenter
                        visible: input.text === "" && !input.preeditText
                        text: qsTr("Type to find actions, commands, servers and settings")
                        elide: Text.ElideRight
                        color: finder.t.muted
                        font: input.font
                    }
                }
                Text {
                    id: found
                    anchors.right: parent.right; anchors.rightMargin: 12
                    anchors.verticalCenter: parent.verticalCenter
                    text: finder.query.trim() === "" ? "" : finder.count === 1 ? qsTr("1 found") : qsTr("%n found", "", finder.count)
                    color: finder.t.muted
                    font.family: finder.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }

            // The rows
            Item {
                width: parent.width
                height: finder.filling ? fillPanel.height : Math.min(finder.rowsHeight, card.listRoom)
                visible: height > 0

                ListView {
                    id: list
                    anchors.fill: parent
                    visible: !finder.filling
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    model: finder.rows
                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("Found")
                    delegate: Item {
                        id: row
                        required property var modelData
                        required property int index
                        readonly property string kind: modelData.kind
                        readonly property bool item: kind !== "head" && kind !== "sep" && kind !== "none"
                        readonly property bool lit: item && index === finder.current
                        readonly property color ink: lit ? finder.pickInk : finder.t.text
                        readonly property color quiet: lit && finder.mono ? finder.pickInk : finder.t.muted
                        width: ListView.view.width - (bar.visible ? 10 : 0)
                        height: finder.heightOf(modelData, index)
                        Accessible.role: item ? Accessible.ListItem : Accessible.StaticText
                        Accessible.name: (modelData.label || "") + (modelData.sub ? ", " + modelData.sub : "")
                                         + (modelData.chip ? ", " + modelData.chip : "") + (modelData.now ? ", " + qsTr("chosen now") : "")
                        Accessible.selected: lit

                        // A group's heading
                        Text {
                            visible: row.kind === "head"
                            x: 9; anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                            width: parent.width - 18
                            elide: Text.ElideRight
                            text: row.modelData.label || ""
                            color: finder.t.muted
                            font.family: finder.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold
                            font.capitalization: Font.AllUppercase; font.letterSpacing: 0.6
                        }
                        Rectangle {
                            visible: row.kind === "sep"
                            x: 6; y: 4; width: parent.width - 12; height: 1
                            color: finder.t.divider
                        }
                        Text {
                            visible: row.kind === "none"
                            x: 9; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 18
                            elide: Text.ElideRight
                            text: row.modelData.label || ""
                            color: finder.t.muted
                            font.family: finder.t.font; font.pixelSize: Theme.fs(12.5)
                        }

                        Rectangle {
                            visible: row.item
                            anchors.fill: parent
                            radius: finder.square ? 0 : 7
                            color: row.lit ? finder.pickBg : "transparent"
                        }
                        MouseArea {
                            anchors.fill: parent
                            enabled: row.item
                            hoverEnabled: true
                            onEntered: finder.current = row.index
                            onClicked: finder.choose(row.index)
                        }
                        // Its icon: a line drawing on a small square, or a box's letter
                        Tile {
                            visible: row.item && row.kind !== "box"
                            x: 9; anchors.verticalCenter: parent.verticalCenter
                            path: row.modelData.icon || ""
                            hue: row.modelData.hue || ""
                        }
                        BoxTile {
                            visible: row.kind === "box"
                            x: 9; anchors.verticalCenter: parent.verticalCenter
                            size: 24
                            letter: row.modelData.letter || "?"
                            hue: row.modelData.boxHue || "#475569"
                        }
                        Column {
                            visible: row.item
                            x: 42
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - x - trailing.width - 18
                            spacing: 1
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                text: row.modelData.label || ""
                                color: row.kind === "save" && !row.lit ? finder.t.accentInk : row.ink
                                font.family: finder.t.font; font.pixelSize: Theme.fs(12.5)
                                font.weight: row.kind === "save" ? Font.DemiBold : Font.Medium
                            }
                            Text {
                                visible: !!row.modelData.sub
                                width: parent.width
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                text: row.modelData.sub || ""
                                color: row.quiet
                                font.family: row.modelData.mono ? finder.t.monoFont : finder.t.font
                                font.pixelSize: Theme.fs(11)
                            }
                        }
                        // On the right: blanks to fill, its keys, a tick for the
                        // setting in use, and forgetting a saved command
                        Row {
                            id: trailing
                            visible: row.item
                            anchors.right: parent.right; anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            Rectangle {
                                visible: !!row.modelData.chip
                                anchors.verticalCenter: parent.verticalCenter
                                width: chipText.implicitWidth + 14; height: 19
                                radius: finder.square ? 0 : 9.5
                                color: finder.mono ? finder.t.popSolid : Qt.rgba(Qt.color(finder.t.accent).r, Qt.color(finder.t.accent).g, Qt.color(finder.t.accent).b, 0.16)
                                border.width: finder.mono ? 1 : 0
                                border.color: finder.t.text
                                Text {
                                    id: chipText
                                    anchors.centerIn: parent
                                    text: row.modelData.chip || ""
                                    color: finder.mono ? finder.t.text : finder.t.accentInk
                                    font.family: finder.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
                                }
                            }
                            Caps {
                                visible: !!row.modelData.caps && row.modelData.caps.length > 0
                                anchors.verticalCenter: parent.verticalCenter
                                keys: row.modelData.caps || []
                            }
                            PathIcon {
                                visible: !!row.modelData.now
                                anchors.verticalCenter: parent.verticalCenter
                                size: 15; lineWidth: 2.6
                                path: finder.icons.tick
                                color: row.lit && finder.mono ? finder.pickInk : finder.t.accentInk
                            }
                            Rectangle {
                                id: forgetButton
                                visible: row.kind === "saved" && (row.lit || forgetMouse.containsMouse)
                                anchors.verticalCenter: parent.verticalCenter
                                width: 22; height: 22
                                radius: finder.square ? 0 : 11
                                color: forgetMouse.containsMouse ? Qt.rgba(0.5, 0.5, 0.5, 0.25) : "transparent"
                                PathIcon { anchors.centerIn: parent; size: 10; lineWidth: 3; path: finder.icons.close; color: row.quiet }
                                MouseArea { id: forgetMouse; anchors.fill: parent; hoverEnabled: true; onClicked: finder.forget(row.modelData) }
                                HoverTip { target: forgetButton; hovered: forgetMouse.containsMouse; text: forgetButton.Accessible.name }
                                Accessible.role: Accessible.Button
                                Accessible.name: qsTr("Forget “%1”").arg(row.modelData.label || "")
                                Accessible.onPressAction: finder.forget(row.modelData)
                            }
                        }
                    }
                }
                ScrollBar { id: bar; flickable: list; anchors.right: parent.right; height: parent.height; visible: !finder.filling && bar.needed }

                // Filling a saved command's blanks: the command as at the
                // prompt, in the terminal's colours, with a field for each ▢
                Column {
                    id: fillPanel
                    visible: !!finder.filling
                    width: parent.width
                    topPadding: 6
                    bottomPadding: 6
                    spacing: 8
                    Text {
                        x: 4
                        width: parent.width - 8
                        elide: Text.ElideRight
                        text: finder.filling ? qsTr("Fill the blanks in “%1”").arg(finder.filling.label) : ""
                        color: finder.t.text
                        font.family: finder.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Rectangle {
                        id: prompt
                        width: parent.width
                        height: pieceFlow.implicitHeight + 20
                        radius: finder.square ? 0 : 8
                        color: finder.mono ? "#000000" : (finder.look ? finder.look.bg : "#0F172A")
                        border.width: finder.mono ? 1 : 0
                        border.color: finder.t.text
                        readonly property color ink: finder.mono ? "#FFFFFF" : (finder.look ? finder.look.fg : "#E2E8F0")
                        readonly property color green: finder.mono ? "#FFFFFF" : (finder.look && finder.look.palette ? finder.look.palette[2] : "#4ADE80")
                        readonly property color accent: finder.mono ? "#FFFFFF" : (finder.look ? finder.look.cursor : "#60A5FA")
                        readonly property string family: TerminalApp.fontFamily !== "" ? TerminalApp.fontFamily : finder.t.monoFont
                        Flow {
                            id: pieceFlow
                            property bool upright: true          // a command reads left to right
                            x: 12; y: 10
                            width: parent.width - 24
                            spacing: 0
                            Text {
                                text: "❯ "
                                height: 24; verticalAlignment: Text.AlignVCenter
                                color: prompt.green
                                font.family: prompt.family; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
                            }
                            Repeater {
                                id: pieceRep
                                model: finder.pieces
                                delegate: Item {
                                    id: piece
                                    required property var modelData
                                    readonly property int blank: modelData.blank
                                    function focusField() { field.forceActiveFocus(); field.selectAll() }
                                    width: blank < 0 ? Math.min(words.implicitWidth, pieceFlow.width) : hole.width + 2
                                    height: blank < 0 ? Math.max(24, words.implicitHeight) : 24
                                    Text {
                                        id: words
                                        visible: piece.blank < 0
                                        width: parent.width
                                        height: parent.height
                                        verticalAlignment: Text.AlignVCenter
                                        wrapMode: Text.WrapAnywhere
                                        textFormat: Text.PlainText
                                        text: piece.modelData.text
                                        color: prompt.ink
                                        font.family: prompt.family; font.pixelSize: Theme.fs(13)
                                    }
                                    Rectangle {
                                        id: hole
                                        visible: piece.blank >= 0
                                        x: 1; y: 1
                                        width: Math.max(46, field.contentWidth + 14); height: 22
                                        radius: finder.square ? 0 : 4
                                        color: finder.mono ? "#000000" : Qt.rgba(Qt.color(prompt.accent).r, Qt.color(prompt.accent).g, Qt.color(prompt.accent).b, field.activeFocus ? 0.28 : 0.16)
                                        border.width: field.activeFocus ? 1.5 : 1
                                        border.color: finder.mono ? "#FFFFFF" : Qt.rgba(Qt.color(prompt.accent).r, Qt.color(prompt.accent).g, Qt.color(prompt.accent).b, field.activeFocus ? 1 : 0.5)
                                        TextInput {
                                            id: field
                                            x: 7
                                            width: parent.width - 14
                                            anchors.verticalCenter: parent.verticalCenter
                                            enabled: piece.blank >= 0
                                            color: prompt.ink
                                            selectionColor: prompt.accent
                                            selectedTextColor: finder.mono ? "#000000" : (finder.look ? finder.look.bg : "#0F172A")
                                            font.family: prompt.family; font.pixelSize: Theme.fs(13)
                                            Accessible.role: Accessible.EditableText
                                            Accessible.name: qsTr("Blank %1 of %2").arg(piece.blank + 1).arg(finder.filling ? finder.filling.parts.length - 1 : 0)
                                            onTextEdited: if (piece.blank >= 0) finder.values[piece.blank] = text
                                            Keys.onTabPressed: finder.focusBlank(piece.blank + 1)
                                            Keys.onBacktabPressed: finder.focusBlank(piece.blank - 1)
                                            Keys.onReturnPressed: finder.typeCommand(finder.filled())
                                            Keys.onEnterPressed: finder.typeCommand(finder.filled())
                                            Keys.onEscapePressed: finder.stopFilling()
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // What the keys do here
            Item {
                id: footer
                width: parent.width
                height: hints.implicitHeight + 12
                readonly property var r: finder.rows[finder.current]
                readonly property string enterSays: finder.filling ? qsTr("types it at the prompt; it runs when you press Enter there")
                    : !r ? "" : r.kind === "action" || r.kind === "setting" || r.kind === "key" ? qsTr("does it")
                    : r.kind === "host" || r.kind === "box" ? qsTr("opens the tab")
                    : r.kind === "save" ? qsTr("saves a command")
                    : r.kind === "saved" && r.blanks > 0 ? qsTr("fills in its blanks first")
                    : qsTr("types it at the prompt; it runs when you press Enter there")
                Rectangle { x: -4; width: parent.width + 8; height: 1; color: finder.t.divider }
                Flow {
                    id: hints
                    x: 4; y: 8
                    width: parent.width - 8
                    spacing: 14
                    Hint { visible: !finder.filling; keys: ["↑", "↓"]; text: qsTr("choose") }
                    Hint { keys: ["Enter"]; text: footer.enterSays; visible: text !== "" }
                    Hint { keys: ["Tab"]; text: finder.filling ? qsTr("next blank") : qsTr("goes to the next blank") }
                    Hint { visible: !!finder.filling; keys: ["Esc"]; text: qsTr("back") }
                }
            }
        }
    }

    ConfirmDialog {
        id: confirm
        onClosed: if (finder.visible) input.forceActiveFocus()
    }
}
