import QtQuick
import Zirah.Ui
import Zirah.Terminal
import "Looks.js" as Looks

// "Your own colours": a card beside the Looks sheet where a colour scheme is
// made or changed. Its name; what it starts from (any scheme, the wallpaper,
// another terminal's file); the background, text, cursor and selection as
// four big swatches; the 16 colours on the scheme's own background, each
// with how well it reads there (contrast, "4.6"). A faint one (under 3 : 1
// for red to cyan and their brights, under 4.5 : 1 for the text) gets a mark
// and Fix it, which only makes it lighter or darker. A click on a colour
// opens a small chooser. Export writes the files other terminals read.
// While it's open the page wears what's being made (tryScheme).
Glass {
    id: ed
    kind: "menu"
    property string wallpaper: ""         // the desktop's picture (a path), for "From the wallpaper"
    property ContextMenu menu: null       // the window's menu, for Start from and Export (a list of its own without)
    property var scheme: null             // what's being made: { kind, bg, fg, cursor, selection, selectionText, palette: [16] }
    property string oldName: ""           // its name when opened ("" for a new one)
    property string startFrom: ""         // a scheme's name, ":wallpaper" or ":file"
    property string note: ""              // what Fix, Import or Export did
    property bool noteBad: false
    property string waiting: ""           // the file picker this card asked for
    property bool deleting: false         // Delete was pressed once: the next press deletes
    property string chooserKey: ""        // the colour the chooser is open for ("bg", "fg", "cursor", "selection", "p0".."p15")
    property Item chooserFrom: null
    property string menuFor: ""           // which list the window's menu shows for us: "export"
    signal tryScheme(var scheme)
    signal closed()

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool square: t.appRadius === 0
    readonly property bool mono: t.style === "mono"
    readonly property var formats: SchemeTools.formats()
    readonly property string name: nameField.text.replace(/\s+/g, " ").trim()
    readonly property bool zirahName: Looks.SCHEMES.some(s => s.name === name)
    readonly property bool replaces: name !== "" && name !== oldName && TerminalApp.ownSchemes.some(s => s.name === name)
    readonly property bool canSave: !!scheme && name !== "" && !zirahName
    readonly property color warnInk: mono ? c.text : (t.dark ? "#FBBF24" : "#B45309")
    readonly property color okInk: mono ? c.text : (t.dark ? "#4ADE80" : "#15803D")
    readonly property var names: [qsTr("Black"), qsTr("Red"), qsTr("Green"), qsTr("Yellow"), qsTr("Blue"), qsTr("Magenta"), qsTr("Cyan"), qsTr("White"),
                                  qsTr("Bright black"), qsTr("Bright red"), qsTr("Bright green"), qsTr("Bright yellow"),
                                  qsTr("Bright blue"), qsTr("Bright magenta"), qsTr("Bright cyan"), qsTr("Bright white")]
    // The colours that are hard to read on the background, most important first
    readonly property var faint: {
        if (!scheme) return []
        const out = []
        for (const k of ["fg", "p1", "p2", "p3", "p4", "p5", "p6", "p9", "p10", "p11", "p12", "p13", "p14"])
            if (ratio(get(k), scheme.bg) < least(k)) out.push(k)
        return out
    }
    readonly property var startOptions: Looks.SCHEMES.concat(TerminalApp.ownSchemes.filter(s => s.name !== oldName))
                                        .map(s => ({ value: s.name, label: s.name }))
    readonly property var exportOptions: formats.map(f => ({ value: f.id, label: f.name }))
    implicitWidth: 560
    implicitHeight: col.implicitHeight + 28
    visible: false
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Your own colours")

    // ---- colours as text ----------------------------------------------------------
    function alpha(col, a) { const q = Qt.color(String(col)); return Qt.rgba(q.r, q.g, q.b, a) }
    function hex(col) {
        const q = Qt.color(String(col))
        const h = (v) => ("0" + Math.round(Math.max(0, Math.min(1, v)) * 255).toString(16)).slice(-2)
        return ("#" + h(q.r) + h(q.g) + h(q.b)).toUpperCase()
    }
    // "#AARRGGBB" laid on a background, as "#RRGGBB"
    function solid(col, over) {
        const a = Qt.color(String(col || over)), b = Qt.color(String(over))
        return hex(Qt.rgba(a.r * a.a + b.r * (1 - a.a), a.g * a.a + b.g * (1 - a.a), a.b * a.a + b.b * (1 - a.a), 1))
    }
    function isHex(s) { return /^#?[0-9A-Fa-f]{6}$/.test(String(s || "").trim()) }
    function ratio(a, b) { return SchemeTools.contrast(a, b) }
    function fmt(r) { return Number(r).toFixed(1) }
    // "4.6 : 1", kept whole and left to right inside an Urdu sentence
    function said(r) { return "\u2066" + fmt(r) + " : 1\u2069" }
    function least(k) { return k === "fg" ? 4.5 : 3 }
    function kindOf(bg) { return ratio(bg, "#FFFFFF") >= ratio(bg, "#000000") ? "dark" : "light" }
    function nameOf(k) {
        return k === "bg" ? qsTr("Background") : k === "fg" ? qsTr("Text") : k === "cursor" ? qsTr("Cursor")
             : k === "selection" ? qsTr("Selection") : names[parseInt(k.slice(1))]
    }

    // ---- the scheme -------------------------------------------------------------
    function get(k) { return !scheme ? "#000000" : k.charAt(0) === "p" ? scheme.palette[parseInt(k.slice(1))] : scheme[k] }
    function withColour(k, v) {
        const s = Object.assign({}, scheme, { palette: scheme.palette.slice() })
        if (k.charAt(0) === "p") s.palette[parseInt(k.slice(1))] = v
        else s[k] = v
        if (k === "bg") s.kind = kindOf(v)
        return s
    }
    function set(k, v) { scheme = withColour(k, hex(v)) }
    // The colours of another scheme, the name kept
    function take(s, from) {
        if (!s || !s.palette || s.palette.length < 16) return false
        const bg = solid(s.bg, "#000000")
        scheme = { kind: kindOf(bg), bg: bg, fg: solid(s.fg, bg), cursor: solid(s.cursor || s.fg, bg),
                   selection: solid(s.selection || s.fg, bg), selectionText: isHex(s.selectionText) ? hex(s.selectionText) : "",
                   palette: s.palette.slice(0, 16).map(x => solid(x, bg)) }
        startFrom = from
        return true
    }
    function clean(over) {
        const s = over || scheme
        return { name: name !== "" ? name : qsTr("Your own colours"), kind: s.kind, bg: s.bg, fg: s.fg, cursor: s.cursor,
                 selection: s.selection, selectionText: s.selectionText || "", palette: s.palette.slice() }
    }
    onSchemeChanged: if (visible && scheme) tryScheme(clean())

    /** Open with a copy of a scheme: { name, isNew, startFrom, kind, bg, fg, … }. */
    function open(s) {
        oldName = s.isNew ? "" : (s.name || "")
        nameField.text = s.name || ""
        note = ""; noteBad = false; deleting = false; chooserKey = ""; menuFor = ""
        listPop.visible = false
        flick.contentY = 0
        take(s, s.startFrom || "")
        visible = true
        tryScheme(clean())
        if (s.isNew) { nameField.input.selectAll(); nameField.input.forceActiveFocus() }
        else ed.forceActiveFocus()
    }
    function finish() {
        chooserKey = ""; listPop.visible = false
        visible = false
        closed()
    }
    function cancel() { finish() }
    function save() {
        if (!visible || !canSave) return
        const s = clean()
        s.from = "own"
        TerminalApp.saveScheme(s, oldName)
        // What the page wore while it was made, it keeps
        if (TerminalApp.pairOn) {
            if (s.kind === "light") TerminalApp.dayScheme = s.name
            else TerminalApp.nightScheme = s.name
        } else {
            TerminalApp.scheme = s.name
        }
        finish()
    }
    function remove() {
        if (!deleting) { deleting = true; deleteWait.restart(); return }
        TerminalApp.removeScheme(oldName)
        finish()
    }
    Timer { id: deleteWait; interval: 4000; onTriggered: ed.deleting = false }

    // ---- fix: lighter or darker until it reads well, its hue kept ----------------
    function fixed(k) { return hex(SchemeTools.fix(get(k), scheme.bg, 4.5)) }
    function fix(k) {
        const before = ratio(get(k), scheme.bg)
        const to = fixed(k)
        scheme = withColour(k, to)
        note = qsTr("%1 now reads %2 (it was %3).").arg(nameOf(k)).arg(said(ratio(to, scheme.bg))).arg(said(before))
        noteBad = false
    }
    function fixAll() {
        let s = scheme
        for (const k of faint) {
            const to = hex(SchemeTools.fix(k.charAt(0) === "p" ? s.palette[parseInt(k.slice(1))] : s[k], s.bg, 4.5))
            s = Object.assign({}, s, { palette: s.palette.slice() })
            if (k.charAt(0) === "p") s.palette[parseInt(k.slice(1))] = to
            else s[k] = to
        }
        const n = faint.length
        scheme = s
        note = qsTr("%n colour(s) made easier to read.", "", n)
        noteBad = false
    }

    // ---- start from, the wallpaper, files ---------------------------------------
    function startWith(name) {
        if (take(Looks.scheme(name, TerminalApp.ownSchemes), name)) note = ""
    }
    function wallpaperPath() {
        const w = wallpaper || ""
        return w.startsWith("file://") ? decodeURIComponent(w.slice(7)) : w
    }
    function fromWallpaper() {
        const path = wallpaperPath()
        if (path === "") return
        if (take(SchemeTools.fromPicture(path, scheme ? scheme.kind === "dark" : true), ":wallpaper")) { note = ""; return }
        note = qsTr("Zirah couldn’t take colours from the wallpaper."); noteBad = true
    }
    function importFile() {
        note = ""
        waiting = "import-scheme:editor"
        TerminalApp.chooseFile("import-scheme:editor", qsTr("Import colours from another terminal"))
    }
    function imported(path) {
        const r = SchemeTools.readFile(path)
        if (!r || !r.ok || !take(r.scheme, ":file")) {
            note = (r && r.error) ? r.error : qsTr("Zirah found no colours it can read in that file.")
            noteBad = true
            return
        }
        if (nameField.text.trim() === "" && r.scheme.name) nameField.text = String(r.scheme.name).slice(0, 40)
        note = qsTr("The colours of %1.").arg("\u2068" + path.split("/").pop() + "\u2069")
        noteBad = false
    }
    function exportAs(id) {
        const f = formats.find(x => x.id === id)
        if (!f || !scheme) return
        const ext = !f.ext ? "" : (String(f.ext).charAt(0) === "." ? f.ext : "." + f.ext)
        // A file name of its own: no slashes
        const file = (name !== "" ? name : qsTr("My colours")).replace(/[\/\\:]/g, "-")
        waiting = "export-scheme:" + id
        TerminalApp.chooseFile(waiting, qsTr("Export colours for %1").arg(f.name), true, file + ext)
    }
    function exported(id, path) {
        const err = SchemeTools.writeFile(clean(), id, path)
        noteBad = !!err
        note = err ? err : qsTr("Saved as %1.").arg("\u2068" + path.split("/").pop() + "\u2069")
    }
    Connections {
        target: TerminalApp
        function onFileChosen(purpose, path) {
            if (purpose !== ed.waiting || !ed.visible) return
            ed.waiting = ""
            if (purpose === "import-scheme:editor") ed.imported(path)
            else if (purpose.startsWith("export-scheme:")) ed.exported(purpose.slice(14), path)
        }
    }

    // ---- lists: the window's menu, or one of our own -------------------------------
    function openList(kind, anchor) {
        const opts = kind === "export" ? exportOptions : startOptions
        if (menu) {
            const p = anchor.mapToItem(menu, 0, anchor.height + 2)
            menu.menuWidth = Math.max(anchor.width, 200)
            menuFor = kind
            menu.openAt(p.x, p.y, opts.map((o, i) => ({ id: "looks:" + i, label: o.label, checked: kind === "start" && o.value === startFrom })), false)
        } else {
            listPop.show(kind, opts, anchor)
        }
    }
    function listPicked(kind, value) {
        if (kind === "export") exportAs(value)
        else startWith(value)
    }
    Connections {
        target: ed.menu
        enabled: ed.menuFor !== ""
        function onChosen(id) {
            const kind = ed.menuFor
            ed.menuFor = ""
            if (!id.startsWith("looks:")) return
            const o = (kind === "export" ? ed.exportOptions : ed.startOptions)[parseInt(id.slice(6))]
            if (o) ed.listPicked(kind, o.value)
        }
        // (the menu closes before it reports the choice)
        function onClosed() { Qt.callLater(() => ed.menuFor = "") }
    }

    // ---- the chooser ---------------------------------------------------------------
    function openChooser(k, from) {
        listPop.visible = false
        chooserKey = k
        chooserFrom = from
        hexField.text = get(k)
        hexField.warn = false
        const p = from.mapToItem(ed, 0, from.height + 6)
        chooser.x = Math.max(8, Math.min(p.x - 10, ed.width - chooser.width - 8))
        let y = p.y
        if (y + chooser.height > ed.height - 8) y = p.y - from.height - 12 - chooser.height
        chooser.y = Math.max(8, Math.min(y, ed.height - chooser.height - 8))
        grid.at = Math.max(0, chooser.colours.indexOf(get(k)))
        grid.forceActiveFocus()
    }
    function closeChooser() {
        const back = chooserFrom
        chooserKey = ""
        tryScheme(clean())
        if (back) back.forceActiveFocus()
    }
    function choose(col) {
        const k = chooserKey
        set(k, col)
        closeChooser()
    }

    Keys.onEscapePressed: {
        if (chooserKey !== "") closeChooser()
        else if (listPop.visible) listPop.visible = false
        else cancel()
    }
    Keys.onReturnPressed: save()
    Keys.onEnterPressed: save()

    component Ring: Rectangle {
        anchors.fill: parent
        anchors.margins: -3
        radius: Theme.t.appRadius === 0 ? 0 : 9
        color: "transparent"
        border.width: 2
        border.color: Theme.c.accent
    }
    // The mark on a colour that's hard to read
    component Faint: Rectangle {
        width: 15; height: 15
        radius: Theme.t.appRadius === 0 ? 0 : 7.5
        color: ed.mono ? "#FFFFFF" : "#F59E0B"
        border.width: ed.mono ? 1 : 0
        border.color: "#000000"
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("Hard to read")
        Text {
            anchors.centerIn: parent
            text: "!"
            color: ed.mono ? "#000000" : "#111827"
            font.family: Theme.t.font; font.pixelSize: 10; font.weight: Font.ExtraBold
        }
    }

    // Background, Text, Cursor, Selection
    component BigSwatch: Rectangle {
        id: big
        required property var modelData
        readonly property string key: modelData
        readonly property string value: ed.get(key)
        readonly property bool weak: ed.faint.indexOf(key) >= 0
        width: (bigGrid.width - (bigGrid.columns - 1) * bigGrid.spacing) / bigGrid.columns
        height: 40
        radius: ed.square ? 0 : 8
        color: bigMouse.containsMouse ? ed.c.hover : ed.c.card
        border.width: 1
        border.color: ed.c.cardBorder
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: ed.nameOf(key) + ", " + value + (key === "fg" ? ", " + qsTr("%1 to 1").arg(ed.fmt(ed.ratio(value, ed.get("bg")))) : "")
        Keys.onReturnPressed: ed.openChooser(key, big)
        Keys.onEnterPressed: ed.openChooser(key, big)
        Keys.onSpacePressed: ed.openChooser(key, big)
        Rectangle {
            id: chip
            x: 7; anchors.verticalCenter: parent.verticalCenter
            width: 26; height: 26
            radius: ed.square ? 0 : 4
            color: big.value
            border.width: 1
            border.color: ed.alpha(ed.c.text, ed.mono ? 1 : 0.18)
        }
        Column {
            anchors.left: chip.right; anchors.leftMargin: 7
            anchors.right: parent.right; anchors.rightMargin: 4
            anchors.verticalCenter: parent.verticalCenter
            Text {
                width: parent.width
                text: ed.nameOf(big.key)
                elide: Text.ElideRight
                color: ed.c.text
                font.family: ed.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                text: big.value
                textFormat: Text.PlainText
                elide: Text.ElideRight
                color: ed.c.muted
                font.family: ed.t.monoFont; font.pixelSize: Theme.fs(10.5)
            }
        }
        Faint { visible: big.weak; x: chip.x + chip.width - 9; y: chip.y - 6 }
        MouseArea { id: bigMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: ed.openChooser(big.key, big) }
        Ring { visible: big.activeFocus }
    }

    // One of the 16, on the scheme's own background, with its contrast under it
    component PaletteSwatch: Item {
        id: sw
        required property int modelData
        property int base: 0                      // 0 for Normal, 8 for Bright
        readonly property int index16: base + modelData
        readonly property string key: "p" + index16
        readonly property string value: ed.scheme ? ed.scheme.palette[index16] : "#000000"
        readonly property bool weak: ed.faint.indexOf(key) >= 0
        readonly property real r: ed.scheme ? ed.ratio(value, ed.scheme.bg) : 0
        readonly property bool lightPage: !!ed.scheme && ed.scheme.kind === "light"
        width: palettePanel.swatchW
        height: 46
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: ed.names[index16] + ", " + value + ", " + qsTr("%1 to 1").arg(ed.fmt(r)) + (weak ? ", " + qsTr("hard to read") : "")
        Keys.onReturnPressed: ed.openChooser(key, sw)
        Keys.onEnterPressed: ed.openChooser(key, sw)
        Keys.onSpacePressed: ed.openChooser(key, sw)
        Rectangle {   // the ring on a faint one
            visible: sw.weak
            x: -2; y: -2; width: parent.width + 4; height: 32
            radius: ed.square ? 0 : 6
            color: "transparent"
            border.width: 2
            border.color: ed.mono ? "#FFFFFF" : sw.lightPage ? "#B45309" : "#FBBF24"
        }
        Rectangle {
            width: parent.width; height: 28
            radius: ed.square ? 0 : 4
            // Mono: one bit, as the board draws it (the page itself wears the colours)
            color: ed.mono ? (sw.modelData === 0 ? "#000000" : "#FFFFFF") : sw.value
            border.width: 1
            border.color: ed.mono ? "#FFFFFF" : ed.alpha(ed.scheme ? ed.scheme.fg : "#FFFFFF", 0.16)
        }
        Faint { visible: sw.weak; x: parent.width - 9; y: -6 }
        Text {
            y: 31
            width: parent.width
            horizontalAlignment: Text.AlignHCenter
            text: sw.modelData === 0 ? "\u2014" : ed.fmt(sw.r)
            textFormat: Text.PlainText
            color: ed.mono ? "#FFFFFF" : sw.weak ? (sw.lightPage ? "#B45309" : "#FBBF24") : ed.alpha(ed.scheme ? ed.scheme.fg : "#FFFFFF", 0.7)
            font.family: ed.t.monoFont; font.pixelSize: Theme.fs(10); font.weight: sw.weak ? Font.ExtraBold : Font.Medium
        }
        MouseArea { id: swMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: ed.openChooser(sw.key, sw) }
        HoverTip { target: sw; hovered: swMouse.containsMouse; text: sw.Accessible.name }
        Ring { visible: sw.activeFocus }
    }

    // A small chip: a file kind Zirah reads and writes
    component FormatChip: Rectangle {
        required property var modelData
        width: chipText.implicitWidth + 14; height: 20
        radius: ed.square ? 0 : 10
        color: ed.mono ? "transparent" : ed.alpha(ed.c.text, ed.t.dark ? 0.08 : 0.05)
        border.width: ed.mono ? 1 : 0
        border.color: ed.c.text
        Text {
            id: chipText
            anchors.centerIn: parent
            text: parent.modelData.name
            textFormat: Text.PlainText
            color: ed.c.text
            font.family: ed.t.font; font.pixelSize: Theme.fs(11)
        }
    }

    // Takes the pointer over the card, so nothing under it is tried
    MouseArea { anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.NoButton }

    Flickable {
        id: flick
        anchors.fill: parent
        anchors.margins: 1
        clip: true
        contentHeight: col.height + 26
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds

        Column {
            id: col
            x: 13; y: 13
            width: flick.width - 26
            spacing: 10

            // ---- back, name, export
            Item {
                width: parent.width
                height: 30
                Item {
                    id: back
                    width: backRow.implicitWidth + 10; height: 28
                    anchors.verticalCenter: parent.verticalCenter
                    activeFocusOnTab: true
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Back to Colours")
                    Keys.onReturnPressed: ed.cancel()
                    Keys.onSpacePressed: ed.cancel()
                    Rectangle { anchors.fill: parent; radius: ed.square ? 0 : 7; color: backMouse.containsMouse ? ed.c.hover : "transparent" }
                    Row {
                        id: backRow
                        x: 2; anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.4; path: "M15 5.5l-6.5 6.5l6.5 6.5"; color: ed.c.accent }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Colours")
                            color: ed.c.accent
                            font.family: ed.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        }
                    }
                    MouseArea { id: backMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: ed.cancel() }
                    Ring { visible: back.activeFocus }
                }
                Field {
                    id: nameField
                    anchors.left: back.right; anchors.leftMargin: 8
                    anchors.right: exportButton.left; anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    name: qsTr("Name")
                    placeholder: qsTr("Name these colours")
                    warn: ed.zirahName
                    input.maximumLength: 40
                    input.activeFocusOnTab: true
                    onAccepted: ed.save()
                }
                PushButton {
                    id: exportButton
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    height: 28
                    fontSize: 12
                    icon: "M12 4v11 M7.5 8.5L12 4l4.5 4.5 M5 15v4h14v-4"
                    text: qsTr("Export…")
                    enabled: ed.exportOptions.length > 0
                    onClicked: ed.openList("export", exportButton)
                }
            }
            Text {
                width: parent.width
                visible: ed.zirahName || ed.replaces
                text: ed.zirahName ? qsTr("Zirah has colours of that name. Choose another.")
                                   : qsTr("Saving replaces your colours of that name.")
                wrapMode: Text.Wrap
                color: ed.zirahName ? ed.warnInk : ed.c.muted
                font.family: ed.t.font; font.pixelSize: Theme.fs(12)
            }

            // ---- start from: a scheme, the wallpaper or a file
            Item {
                id: startLine
                readonly property bool narrow: startLeft.width + startRight.width + 16 > width
                width: parent.width
                height: narrow ? startLeft.height + 6 + startRight.height : Math.max(startLeft.height, startRight.height)
                Row {
                    id: startLeft
                    spacing: 8
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Start from")
                        color: ed.c.muted
                        font.family: ed.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Dropdown {
                        id: startList
                        width: 170; height: 28
                        menu: ed.menu
                        fontSize: 12.5
                        options: ed.startOptions
                        current: ed.startFrom
                        text: ed.startFrom === ":wallpaper" ? qsTr("The wallpaper")
                            : ed.startFrom === ":file" ? qsTr("A file")
                            : (startList.labelFor(ed.startFrom) || qsTr("Choose…"))
                        activeFocusOnTab: true
                        Keys.onReturnPressed: startList.open()
                        Keys.onSpacePressed: startList.open()
                        onPicked: (v) => ed.startWith(v)
                        onClicked: ed.openList("start", startList)
                        Ring { visible: startList.activeFocus; radius: ed.square ? 0 : 10 }
                    }
                }
                Row {
                    id: startRight
                    x: startLine.narrow ? 0 : startLine.width - width
                    y: startLine.narrow ? startLeft.height + 6 : 0
                    spacing: 8
                    PushButton {
                        height: 28
                        fontSize: 12
                        text: qsTr("From the wallpaper")
                        enabled: ed.wallpaperPath() !== ""
                        onClicked: ed.fromWallpaper()
                    }
                    PushButton {
                        height: 28
                        fontSize: 12
                        text: qsTr("Import…")
                        onClicked: ed.importFile()
                    }
                }
            }

            // ---- background, text, cursor, selection
            Grid {
                id: bigGrid
                width: parent.width
                columns: width >= 440 ? 4 : 2
                spacing: 8
                Repeater { model: ["bg", "fg", "cursor", "selection"]; delegate: BigSwatch {} }
            }

            // ---- the 16, on the scheme's background
            Rectangle {
                id: palettePanel
                readonly property real labelW: Math.min(60, Math.max(44, rowsWidest.width + 6))
                readonly property real swatchW: (width - 20 - labelW - 7 * 6) / 8
                width: parent.width
                height: paletteRows.height + 24
                radius: ed.square ? 0 : 8
                color: ed.mono ? "#000000" : (ed.scheme ? ed.scheme.bg : "#000000")
                border.width: 1
                border.color: ed.mono ? ed.c.text : ed.c.cardBorder
                Accessible.role: Accessible.Grouping
                Accessible.name: qsTr("The 16 colours")
                Text {   // (only measures the widest of the two words)
                    id: rowsWidest
                    visible: false
                    text: qsTr("Normal").length >= qsTr("Bright").length ? qsTr("Normal") : qsTr("Bright")
                    font.family: ed.t.font; font.pixelSize: Theme.fs(11)
                }
                Column {
                    id: paletteRows
                    x: 10; y: 14
                    width: parent.width - 20
                    spacing: 8
                    Repeater {
                        model: [{ label: qsTr("Normal"), base: 0 }, { label: qsTr("Bright"), base: 8 }]
                        delegate: Row {
                            id: paletteRow
                            required property var modelData
                            spacing: 6
                            Text {
                                width: palettePanel.labelW - 6
                                height: 28
                                verticalAlignment: Text.AlignVCenter
                                text: paletteRow.modelData.label
                                elide: Text.ElideRight
                                color: ed.mono ? "#FFFFFF" : ed.alpha(ed.scheme ? ed.scheme.fg : "#FFFFFF", 0.65)
                                font.family: ed.t.font; font.pixelSize: Theme.fs(11)
                            }
                            Repeater {
                                model: 8
                                delegate: PaletteSwatch { base: paletteRow.modelData.base }
                            }
                        }
                    }
                }
            }

            // ---- the first faint colour, and Fix it
            Rectangle {
                id: fixCard
                readonly property string key: ed.faint.length ? ed.faint[0] : ""
                readonly property string to: key !== "" ? ed.fixed(key) : ""
                readonly property bool lighter: key !== "" && Qt.color(to).hslLightness > Qt.color(ed.get(key)).hslLightness
                visible: key !== ""
                width: parent.width
                height: Math.max(fixText.implicitHeight, fixButtons.height) + 18
                radius: ed.square ? 0 : 8
                color: ed.mono ? "transparent" : ed.alpha("#F59E0B", 0.14)
                border.width: ed.mono ? 1 : 0
                border.color: ed.c.text
                Accessible.role: Accessible.AlertMessage
                Accessible.name: fixText.text.replace(/<[^>]+>/g, "")
                PathIcon {
                    id: fixMark
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    size: 16; lineWidth: 2.2
                    path: "M12 4l9 16H3z M12 10v4 M12 17.2v0.1"
                    color: ed.warnInk
                }
                Text {
                    id: fixText
                    anchors.left: fixMark.right; anchors.leftMargin: 10
                    anchors.right: fixButtons.left; anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    textFormat: Text.StyledText
                    wrapMode: Text.Wrap
                    text: {
                        if (fixCard.key === "") return ""
                        const k = fixCard.key
                        const now = ed.said(ed.ratio(ed.get(k), ed.scheme.bg)), then = ed.said(ed.ratio(fixCard.to, ed.scheme.bg))
                        let s = (fixCard.lighter
                                 ? qsTr("<b>%1</b> is hard to read on this background: %2. Fix it makes it lighter until it reads well (%3) and keeps its hue.")
                                 : qsTr("<b>%1</b> is hard to read on this background: %2. Fix it makes it darker until it reads well (%3) and keeps its hue."))
                                .arg(ed.nameOf(k)).arg(now).arg(then)
                        if (ed.faint.length > 1) s += " " + qsTr("%n more are hard to read too.", "", ed.faint.length - 1)
                        return s
                    }
                    color: ed.warnInk
                    font.family: ed.t.font; font.pixelSize: Theme.fs(12)
                }
                Column {
                    id: fixButtons
                    anchors.right: parent.right; anchors.rightMargin: 10
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    PushButton {
                        width: Math.max(implicitWidth, fixAllButton.visible ? fixAllButton.implicitWidth : 0)
                        height: 28
                        fontSize: 12
                        primary: true
                        text: qsTr("Fix it")
                        onClicked: ed.fix(fixCard.key)
                    }
                    PushButton {
                        id: fixAllButton
                        visible: ed.faint.length > 1
                        height: 28
                        fontSize: 12
                        text: qsTr("Fix all")
                        onClicked: ed.fixAll()
                    }
                }
            }
            Text {
                width: parent.width
                visible: ed.note !== ""
                text: ed.note
                wrapMode: Text.Wrap
                color: ed.noteBad ? ed.warnInk : ed.okInk
                font.family: ed.t.font; font.pixelSize: Theme.fs(12)
                Accessible.role: Accessible.StaticText
                Accessible.name: text
            }

            // ---- the files other terminals use
            Flow {
                width: parent.width
                spacing: 6
                Text {
                    height: 20
                    verticalAlignment: Text.AlignVCenter
                    text: qsTr("Opens and saves")
                    color: ed.c.muted
                    font.family: ed.t.font; font.pixelSize: Theme.fs(11.5)
                }
                Repeater { model: ed.formats; delegate: FormatChip {} }
            }

            // ---- delete, cancel, save
            Item {
                width: parent.width
                height: 32
                PushButton {
                    visible: ed.oldName !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    height: 30
                    fontSize: 12.5
                    danger: ed.deleting
                    text: ed.deleting ? qsTr("Delete “%1”?").arg(ed.oldName) : qsTr("Delete")
                    onClicked: ed.remove()
                }
                Row {
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    PushButton {
                        height: 30
                        fontSize: 12.5
                        text: qsTr("Cancel")
                        onClicked: ed.cancel()
                    }
                    PushButton {
                        height: 30
                        fontSize: 12.5
                        primary: true
                        enabled: ed.canSave
                        text: qsTr("Save")
                        onClicked: ed.save()
                    }
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 3 }

    // ---- the chooser: a grid of colours and a #RRGGBB field ----------------------
    Glass {
        id: chooser
        kind: "menu"
        z: 50
        visible: ed.chooserKey !== ""
        width: grid.width + 20
        height: chooserCol.height + 20
        // Twelve hues in four lightnesses, then twelve greys
        readonly property var colours: {
            const out = []
            for (const l of [0.28, 0.45, 0.62, 0.8])
                for (let h = 0; h < 12; ++h) out.push(ed.hex(Qt.hsla(h / 12, 0.75, l, 1)))
            for (let g = 0; g < 12; ++g) out.push(ed.hex(Qt.rgba(g / 11, g / 11, g / 11, 1)))
            return out
        }
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Choose a colour for %1").arg(ed.chooserKey !== "" ? ed.nameOf(ed.chooserKey) : "")
        Keys.onEscapePressed: ed.closeChooser()
        // (Enter in the chooser chooses a colour; it never saves the scheme)
        Keys.onReturnPressed: {}
        Keys.onEnterPressed: {}

        MouseArea { anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.NoButton }
        Column {
            id: chooserCol
            x: 10; y: 10
            spacing: 8
            // What it is now, and how it reads
            Row {
                spacing: 8
                Rectangle {
                    width: 22; height: 22
                    radius: ed.square ? 0 : 4
                    color: ed.chooserKey !== "" ? ed.get(ed.chooserKey) : "transparent"
                    border.width: 1
                    border.color: ed.alpha(ed.c.text, ed.mono ? 1 : 0.2)
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: grid.width - 30
                    elide: Text.ElideRight
                    text: {
                        const k = ed.chooserKey
                        if (k === "" || !ed.scheme) return ""
                        // The background is read against the text; the others against the background
                        const r = k === "bg" ? ed.ratio(ed.scheme.fg, ed.scheme.bg) : ed.ratio(ed.get(k), ed.scheme.bg)
                        return ed.nameOf(k) + "  \u2068" + ed.get(k) + "\u2069  " + ed.said(r)
                    }
                    color: ed.c.text
                    font.family: ed.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                }
            }
            FocusScope {
                id: grid
                property int at: 0
                readonly property int cols: 12
                width: cols * 21 - 3
                height: Math.ceil(chooser.colours.length / cols) * 21 - 3
                activeFocusOnTab: true
                Accessible.role: Accessible.Table
                Accessible.name: qsTr("Colours")
                Keys.onLeftPressed: at = Math.max(0, at - 1)
                Keys.onRightPressed: at = Math.min(chooser.colours.length - 1, at + 1)
                Keys.onUpPressed: at = Math.max(0, at - cols)
                Keys.onDownPressed: at = Math.min(chooser.colours.length - 1, at + cols)
                Keys.onReturnPressed: ed.choose(chooser.colours[at])
                Keys.onEnterPressed: ed.choose(chooser.colours[at])
                Keys.onSpacePressed: ed.choose(chooser.colours[at])
                onAtChanged: if (activeFocus && ed.chooserKey !== "") ed.tryScheme(ed.clean(ed.withColour(ed.chooserKey, chooser.colours[at])))
                Repeater {
                    model: chooser.colours
                    delegate: Rectangle {
                        id: cell
                        required property string modelData
                        required property int index
                        readonly property bool lit: grid.activeFocus && grid.at === index
                        x: (index % grid.cols) * 21
                        y: Math.floor(index / grid.cols) * 21
                        width: 18; height: 18
                        radius: ed.square ? 0 : 4
                        color: modelData
                        border.width: lit || cellMouse.containsMouse ? 2 : 1
                        border.color: lit || cellMouse.containsMouse ? ed.c.text : ed.alpha(ed.c.text, 0.15)
                        Accessible.role: Accessible.Cell
                        Accessible.name: modelData
                        MouseArea {
                            id: cellMouse
                            anchors.fill: parent
                            hoverEnabled: true
                            cursorShape: Qt.PointingHandCursor
                            // Pointing tries it on the page
                            onEntered: ed.tryScheme(ed.clean(ed.withColour(ed.chooserKey, cell.modelData)))
                            onExited: ed.tryScheme(ed.clean())
                            onClicked: ed.choose(cell.modelData)
                        }
                        HoverTip { target: cell; hovered: cellMouse.containsMouse; text: cell.modelData }
                    }
                }
            }
            Row {
                spacing: 8
                Field {
                    id: hexField
                    width: grid.width - useButton.width - 8
                    mono: true
                    name: qsTr("Colour as #RRGGBB")
                    placeholder: "#RRGGBB"
                    input.maximumLength: 7
                    input.activeFocusOnTab: true
                    onEdited: warn = text !== "" && !ed.isHex(text)
                    onAccepted: useButton.use()
                    Keys.onEscapePressed: ed.closeChooser()
                }
                PushButton {
                    id: useButton
                    height: 30
                    fontSize: 12
                    text: qsTr("Use")
                    enabled: ed.isHex(hexField.text)
                    function use() {
                        const v = hexField.text.trim()
                        if (!ed.isHex(v)) { hexField.warn = true; return }
                        ed.choose(v.charAt(0) === "#" ? v : "#" + v)
                    }
                    onClicked: use()
                }
            }
        }
    }

    // ---- a list of our own (Start from, Export) when the window lends no menu ----
    Glass {
        id: listPop
        kind: "menu"
        z: 60
        visible: false
        width: 220
        height: Math.min(listView.contentHeight + 12, 280)
        property string listKind: ""
        property var options: []
        function show(k, opts, anchor) {
            listPop.listKind = k
            listPop.options = opts
            const p = anchor.mapToItem(ed, 0, anchor.height + 4)
            listPop.x = Math.max(8, Math.min(p.x, ed.width - listPop.width - 8))
            listPop.y = Math.max(8, Math.min(p.y, ed.height - listPop.height - 8))
            listView.currentIndex = Math.max(0, opts.findIndex(o => k === "start" && o.value === ed.startFrom))
            listPop.visible = true
            listView.forceActiveFocus()
        }
        Keys.onEscapePressed: visible = false
        MouseArea { anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.NoButton }
        ListView {
            id: listView
            anchors.fill: parent
            anchors.margins: 6
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: listPop.options
            keyNavigationEnabled: true
            Accessible.role: Accessible.List
            Keys.onReturnPressed: pickCurrent()
            Keys.onEnterPressed: pickCurrent()
            Keys.onEscapePressed: listPop.visible = false
            function pickCurrent() {
                const o = listPop.options[currentIndex]
                listPop.visible = false
                if (o) ed.listPicked(listPop.listKind, o.value)
            }
            delegate: Rectangle {
                id: item
                required property var modelData
                required property int index
                width: ListView.view.width
                height: 28
                radius: ed.square ? 0 : 6
                color: ListView.isCurrentItem || itemMouse.containsMouse ? ed.c.hover : "transparent"
                Accessible.role: Accessible.ListItem
                Accessible.name: modelData.label
                Text {
                    x: 10
                    width: parent.width - 20
                    anchors.verticalCenter: parent.verticalCenter
                    text: item.modelData.label
                    textFormat: Text.PlainText
                    elide: Text.ElideRight
                    color: ed.c.text
                    font.family: ed.t.font; font.pixelSize: Theme.fs(12.5)
                }
                MouseArea {
                    id: itemMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    onClicked: { listView.currentIndex = item.index; listView.pickCurrent() }
                }
            }
        }
    }
}
