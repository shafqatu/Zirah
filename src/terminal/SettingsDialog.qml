import QtQuick
import Zirah.Ui
import Zirah.Terminal
import "Looks.js" as Looks

// Terminal's Settings in one window (0.9.6): a large card over the dimmed
// page, with five pages down its side, Looks, Type, Profiles, Behaviour and
// Keys. Every change takes at once, in every Terminal window, and all of it
// is kept in one plain file (~/.config/zirah/terminal.conf) that can be
// copied to another computer. Esc closes (while a key is being chosen, it
// stops choosing).
//
// Keys: every action's keys can be changed. The next key combination pressed
// on a row becomes its keys; Zirah refuses the ones that belong to programs
// in a terminal (Ctrl with a letter, Alt with a letter, F1, F10) and says
// which action has them already before it moves them.
Item {
    id: dialog
    property string page: "looks"        // looks, type, profiles, behaviour, keys
    property var actions: []             // [{ id, name, group, keys, hidden }] (Main.qml's key table)
    property var look: null              // the page's look now (Looks.js), for previews
    property var baseLook: null          // the desktop theme's look (Looks.look), for Match the desktop
    property string themeName: ""
    property string themeFont: ""        // the desktop's monospaced font ("": the theme's)
    property int themeSize: baseLook ? Math.round(baseLook.size * Theme.textScale) : 13
    property real themeLineSpacing: baseLook && baseLook.lineHeight ? baseLook.lineHeight : 1.2
    property string themeCursor: baseLook && baseLook.cursorShape ? baseLook.cursorShape : "block"
    property string wallpaper: ""
    property var readability: null
    property real radius: 0              // the dimmed page's corners
    readonly property ContextMenu menu: listMenu   // the lists' menu, for the panes inside
    signal closeRequested()
    signal tried(var scheme)                 // a scheme (its name, or a whole one) to show for now; undefined: as it is
    signal editSchemeRequested(var scheme)

    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.appRadius === 0
    readonly property bool narrow: card.width < 600
    // The chosen row: the accent, softly (black in Mono)
    readonly property color pickBg: mono ? t.text : Qt.rgba(Qt.color(t.accent).r, Qt.color(t.accent).g, Qt.color(t.accent).b, t.dark ? 0.22 : 0.12)
    readonly property color pickInk: mono ? t.popSolid : t.text
    readonly property color ring: mono ? t.text : t.accent
    // Amber words for "not these keys"
    readonly property color warnInk: mono ? t.text : t.dark ? "#FBBF24" : "#B45309"
    readonly property string file: "~/.config/zirah/terminal.conf"

    readonly property var pages: [
        { id: "looks", label: qsTr("Looks", "the terminal's colours, background and font"), icon: "M12 3.5a8.5 8.5 0 1 0 0 17c1.2 0 1.8-0.8 1.8-1.7c0-1.3-1-1.6-1-2.6c0-0.9 0.7-1.5 1.6-1.5H17a3.5 3.5 0 0 0 3.5-3.5c0-4.3-3.8-7.7-8.5-7.7z M8.8 11a1 1 0 1 1-2 0a1 1 0 1 1 2 0 M11.5 7.5a1 1 0 1 1-2 0a1 1 0 1 1 2 0 M16 7.8a1 1 0 1 1-2 0a1 1 0 1 1 2 0" },
        { id: "type", label: qsTr("Type", "lettering: font, size, spacing, cursor"), icon: "M5 6V4h14v2 M12 4v16 M9 20h6" },
        { id: "profiles", label: qsTr("Profiles"), icon: "M12 12a4 4 0 1 0 0-8a4 4 0 1 0 0 8z M4.5 20c1.2-3.6 4-5 7.5-5s6.3 1.4 7.5 5" },
        { id: "behaviour", label: qsTr("Behaviour"), icon: "M4 7h10 M18 7h2 M4 17h4 M12 17h8 M18 7a2 2 0 1 1-4 0a2 2 0 1 1 4 0 M12 17a2 2 0 1 1-4 0a2 2 0 1 1 4 0" },
        { id: "keys", label: qsTr("Keys", "keyboard: shortcuts"), icon: "M3 7h18v10H3z M6.5 10h1 M10 10h1 M13.5 10h1 M17 10h1 M7 14h10" }
    ]
    readonly property var icons: ({
        shell: "M5 7l4 4-4 4 M11 17h8 M14 7h5",
        server: "M4 4.5h16v6H4z M4 13.5h16v6H4z M7.5 7.5h0.1 M7.5 16.5h0.1",
        tabs: "M3.5 8.5h17v10a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2z M3.5 8.5V6a2 2 0 0 1 2-2h5l2 4.5",
        bell: "M6 16V11a6 6 0 0 1 12 0v5l1.5 2h-15z M10 20.5h4",
        progress: "M3.5 9h17v6h-17z M3.5 9h9v6",
        paste: "M9 4h6v3H9z M8 5.5H6a1 1 0 0 0-1 1V20a1 1 0 0 0 1 1h12a1 1 0 0 0 1-1V6.5a1 1 0 0 0-1-1h-2 M9 12h6 M9 16h4",
        shield: "M12 3l7 3v5c0 4.5-3 8-7 10c-4-2-7-5.5-7-10V6z",
        copy: "M8 8h11v12H8z M5 16V4h11",
        sides: "M5.5 4.5h13a2 2 0 0 1 2 2v11a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2v-11a2 2 0 0 1 2-2z M12 4.5v15",
        pointer: "M6 3l12 7l-5 1.5l3 6l-2.5 1.2l-3-6L6 16z",
        lines: "M4 6h16 M4 10h16 M4 14h16 M4 18h10",
        edit: "M4 20h4L19 9l-4-4L4 16z",
        close: "M6 6L18 18 M18 6L6 18",
        plus: "M12 5v14 M5 12h14",
        file: "M6 3h8l4 4v14H6z M14 3v4h4 M9 12h6 M9 16h6",
        find: "M16.5 10.5a6 6 0 1 1-12 0a6 6 0 1 1 12 0 M15 15l5 5",
        warn: "M12 4l9 16H3z M12 10v4 M12 17h0.1"
    })

    // ---- small helpers ------------------------------------------------------------------------
    function mixColor(a, b, f) { a = Qt.color(a); b = Qt.color(b); return Qt.rgba(a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, 1) }
    // A small square's colours for a hue, in this theme (as ContextMenu's tiles); "" a plain one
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
    // Keep a path or a command left to right inside a sentence in any language
    function ltr(s) { return "\u2066" + s + "\u2069" }
    function actionById(id) {
        for (let i = 0; i < actions.length; ++i) if (actions[i].id === id) return actions[i]
        return null
    }
    // A person's keys for an action: theirs (keyOverrides; [] is none) or its own
    function keysFor(a) {
        if (!a) return []
        const mine = TerminalApp.keyOverrides[a.id]
        return mine !== undefined ? mine : (a.keys || [])
    }

    // ---- key combinations, as QKeySequence's portable text ----------------------------------------
    readonly property int modMask: Qt.ControlModifier | Qt.AltModifier | Qt.ShiftModifier | Qt.MetaModifier
    readonly property var modOrder: ["ctrl", "alt", "shift", "meta"]
    // "Ctrl+Shift+T" → ["Ctrl", "Shift", "T"] ("Ctrl++" ends in the plus key)
    function split(seq) {
        if (!seq) return []
        let parts = String(seq).split("+")
        if (seq.length > 1 && seq.charAt(seq.length - 1) === "+") { parts = parts.filter(p => p !== ""); parts.push("+") }
        return parts
    }
    // …as the keys show on the keyboard
    function caps(seq) {
        const shown = { "Meta": "Super", "Up": "↑", "Down": "↓", "Left": "←", "Right": "→", "PgDown": "PgDn", "Return": "Enter" }
        return split(seq).map(p => shown[p] || p)
    }
    function display(seq) { return split(seq).map(p => p === "Meta" ? "Super" : p).join("+") }
    // The same keys written either way ("Meta+Ctrl+X", "Ctrl+Meta+x") compare equal
    function norm(seq) {
        const p = split(seq)
        if (p.length === 0) return ""
        const key = p[p.length - 1].toUpperCase()
        const mods = p.slice(0, -1).map(m => m.toLowerCase().replace("control", "ctrl"))
        return modOrder.filter(m => mods.indexOf(m) >= 0).concat([key]).join("+")
    }
    // Modifiers in the order Ctrl, Alt, Shift, Meta, ending in "+"
    function modsText(m) {
        let s = ""
        if (m & Qt.ControlModifier) s += "Ctrl+"
        if (m & Qt.AltModifier) s += "Alt+"
        if (m & Qt.ShiftModifier) s += "Shift+"
        if (m & Qt.MetaModifier) s += "Meta+"
        return s
    }
    function isModifierKey(key) {
        return [Qt.Key_Shift, Qt.Key_Control, Qt.Key_Meta, Qt.Key_Alt, Qt.Key_AltGr, Qt.Key_CapsLock, Qt.Key_NumLock,
                Qt.Key_ScrollLock, Qt.Key_Super_L, Qt.Key_Super_R, Qt.Key_Hyper_L, Qt.Key_Hyper_R, Qt.Key_Mode_switch].indexOf(key) >= 0
    }
    // A key's name in QKeySequence's portable text: letters in capitals, "Up", "PgDown", "F5", "`", "="…
    function keyName(key) {
        if (key >= Qt.Key_F1 && key <= Qt.Key_F35) return "F" + (key - Qt.Key_F1 + 1)
        switch (key) {
        case Qt.Key_Space: return "Space"
        case Qt.Key_Escape: return "Esc"
        case Qt.Key_Tab: return "Tab"
        case Qt.Key_Backtab: return "Backtab"
        case Qt.Key_Backspace: return "Backspace"
        case Qt.Key_Return: return "Return"
        case Qt.Key_Enter: return "Enter"
        case Qt.Key_Insert: return "Ins"
        case Qt.Key_Delete: return "Del"
        case Qt.Key_Pause: return "Pause"
        case Qt.Key_Print: return "Print"
        case Qt.Key_Home: return "Home"
        case Qt.Key_End: return "End"
        case Qt.Key_Left: return "Left"
        case Qt.Key_Up: return "Up"
        case Qt.Key_Right: return "Right"
        case Qt.Key_Down: return "Down"
        case Qt.Key_PageUp: return "PgUp"
        case Qt.Key_PageDown: return "PgDown"
        case Qt.Key_Menu: return "Menu"
        }
        // Letters, digits and signs: the key's character (Qt's codes are its capital)
        if (key > 0x20 && key < 0x01000000) return String.fromCodePoint(key).toUpperCase()
        return ""
    }
    // Why these keys can't be an action's, or "": programs in a terminal get
    // Ctrl and Alt with a letter (Ctrl+C stops one, Alt+. is the shell's last
    // word), F1 (help) and F10 (menus); keys without Ctrl or Alt are typed
    function refusal(m, key) {
        const ctrl = (m & Qt.ControlModifier) !== 0, alt = (m & Qt.AltModifier) !== 0
        const shift = (m & Qt.ShiftModifier) !== 0, meta = (m & Qt.MetaModifier) !== 0
        if (key >= Qt.Key_F1 && key <= Qt.Key_F35) {
            if ((key === Qt.Key_F1 || key === Qt.Key_F10) && !ctrl && !alt)
                return qsTr("F1 and F10 belong to programs in a terminal, for their help and menus. Add Ctrl or Alt.")
            return ""
        }
        if (!ctrl && !alt)
            return meta ? qsTr("Keys with Super belong to the desktop. Use Ctrl or Alt.")
                        : qsTr("Add Ctrl or Alt: without them the keys are typed into the terminal.")
        const sign = key > 0x20 && key < 0x01000000
        if (alt && !ctrl && sign)
            return qsTr("Alt with a letter belongs to programs in a terminal, like the shell’s Alt+. and Emacs. Add Ctrl.")
        // Ctrl with @, A to Z, [ \ ] ^ _, / or Space sends a control code (Ctrl+C, Ctrl+D, Ctrl+Z…)
        if (ctrl && !alt && !shift && ((key >= 0x40 && key <= 0x5F) || key === 0x2F || key === Qt.Key_Space))
            return qsTr("Ctrl with a letter belongs to programs in a terminal: Ctrl+C stops one. Add Shift.")
        return ""
    }
    // The action (another than `id`) that has these keys now, or null
    function owner(seq, id) {
        const n = norm(seq)
        for (let i = 0; i < actions.length; ++i) {
            const a = actions[i]
            if (a.id !== id && keysFor(a).some(k => norm(k) === n)) return a
        }
        return null
    }
    // New keys for an action; its own keys again are a reset (no override kept)
    function assign(id, keys) {
        const a = actionById(id)
        if (!a) return
        const own = a.keys || []
        if (keys.length === own.length && keys.every((k, i) => norm(k) === norm(own[i]))) TerminalApp.resetKeys(id)
        else TerminalApp.setKeys(id, keys)
    }

    // Choosing keys: the row that waits for them, the modifiers held, and a
    // word under a row (refused: why not; clash: whose they are)
    property string capturing: ""
    property string held: ""
    readonly property var noNote: ({ id: "", kind: "", text: "", keys: [], other: "" })
    property var note: noNote
    property Item refocus: null           // back here when a list's menu or a question closes

    function startCapture(id) { note = noNote; held = ""; capturing = id }
    function stopCapture() {
        capturing = ""; held = ""
        if (note.kind === "refused") note = noNote
    }
    function clash(id, keys, other) {
        note = { id: id, kind: "clash", keys: keys, other: other.id,
                 text: qsTr("%1 is already %2").arg(display(keys[0])).arg(other.name) }
    }
    // "Use it here instead": the keys leave the other action and come here
    function useHere(row) {
        const n = note
        const other = actionById(n.other)
        if (other) assign(other.id, keysFor(other).filter(k => !n.keys.some(x => norm(x) === norm(k))))
        assign(n.id, n.keys)
        note = noNote
        if (row) row.forceActiveFocus()
    }
    function resetRow(a, row) {
        // Its own keys may have gone to another action meanwhile
        const own = a.keys || []
        for (let i = 0; i < own.length; ++i) {
            const other = owner(own[i], a.id)
            if (other) { clash(a.id, own, other); return }
        }
        TerminalApp.resetKeys(a.id)
        if (row) row.forceActiveFocus()
    }
    function keyPressed(row, e) {
        const id = row.aid
        if (capturing !== id) {
            if (note.id === id && note.kind === "clash") {
                if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) { useHere(row); e.accepted = true; return }
                if (e.key === Qt.Key_Escape) { note = noNote; e.accepted = true; return }
            }
            if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) { startCapture(id); e.accepted = true; return }
            if (e.key === Qt.Key_Up || e.key === Qt.Key_Down) {
                const next = row.nextItemInFocusChain(e.key === Qt.Key_Down)
                if (next) next.forceActiveFocus()
                e.accepted = true
            }
            return
        }
        e.accepted = true
        if (e.isAutoRepeat) return
        const m = e.modifiers & modMask
        if (isModifierKey(e.key)) { held = modsText(m); return }
        if (e.key === Qt.Key_Escape && m === 0) { stopCapture(); return }
        if ((e.key === Qt.Key_Backspace || e.key === Qt.Key_Delete) && m === 0) { assign(id, []); stopCapture(); return }
        const name = keyName(e.key)
        if (name === "") return
        const why = refusal(m, e.key)
        if (why !== "") { held = ""; note = { id: id, kind: "refused", text: why, keys: [], other: "" }; return }
        const seq = modsText(m) + name
        const other = owner(seq, id)
        capturing = ""; held = ""
        if (other) { clash(id, [seq], other); return }
        note = noNote
        assign(id, [seq])
    }
    function keyReleased(row, e) {
        if (capturing !== row.aid) return
        e.accepted = true
        if (!isModifierKey(e.key)) return
        let m = e.modifiers & modMask
        // (the event can still name the modifier let go of)
        if (e.key === Qt.Key_Control) m &= ~Qt.ControlModifier
        if (e.key === Qt.Key_Shift) m &= ~Qt.ShiftModifier
        if (e.key === Qt.Key_Alt) m &= ~Qt.AltModifier
        if (e.key === Qt.Key_Meta || e.key === Qt.Key_Super_L || e.key === Qt.Key_Super_R) m &= ~Qt.MetaModifier
        held = modsText(m)
    }

    // ---- pages and focus ------------------------------------------------------------------------------
    function pageIndex() { for (let i = 0; i < pages.length; ++i) if (pages[i].id === page) return i; return 0 }
    function stepPage(d) {
        const i = (pageIndex() + d + pages.length) % pages.length
        page = pages[i].id
        const tab = tabRep.itemAt(i)
        if (tab) tab.forceActiveFocus()
    }
    function focusPage() { const tab = tabRep.itemAt(pageIndex()); if (tab) tab.forceActiveFocus() }
    // Scroll the page so a row the keyboard reached is in sight
    function reveal(item) {
        let f = item ? item.parent : null
        while (f && (f.contentY === undefined || f.contentItem === undefined || f.flickableDirection === undefined)) f = f.parent
        if (!f) return
        const p = item.mapToItem(f.contentItem, 0, 0)
        if (p.y < f.contentY + 4) f.contentY = Math.max(0, p.y - 12)
        else if (p.y + item.height > f.contentY + f.height - 4) f.contentY = Math.max(0, Math.min(f.contentHeight - f.height, p.y + item.height - f.height + 12))
    }
    onPageChanged: { capturing = ""; held = ""; note = noNote }
    onVisibleChanged: if (visible) Qt.callLater(focusPage); else { capturing = ""; held = ""; note = noNote }
    Component.onCompleted: if (visible) Qt.callLater(focusPage)    // (Main makes it in a Loader)
    onActiveFocusChanged: if (activeFocus) Qt.callLater(focusPage)
    Accessible.role: Accessible.Dialog
    Accessible.name: qsTr("Terminal Settings")

    // ---- the dimmed page ---------------------------------------------------------------------------------
    Rectangle {
        anchors.fill: parent
        visible: !dialog.mono
        radius: dialog.radius
        color: dialog.look ? Qt.rgba(Qt.color(dialog.look.bg).r, Qt.color(dialog.look.bg).g, Qt.color(dialog.look.bg).b, 0.55) : Qt.rgba(0, 0, 0, 0.3)
    }
    Canvas {
        anchors.fill: parent
        visible: dialog.mono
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
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onPressed: dialog.closeRequested() }

    // ---- parts ----------------------------------------------------------------------------------------------
    // The keyboard's place
    component FocusRing: Rectangle {
        anchors.fill: parent
        anchors.margins: 1
        color: "transparent"
        radius: dialog.square ? 0 : 6
        border.width: 2
        border.color: dialog.ring
    }
    // A button the keyboard reaches too
    component Btn: FButton {
        id: b
        property string keys: ""        // the form's own keys for it: its tip names them
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: if (enabled) clicked()
        Keys.onReturnPressed: if (enabled) clicked()
        Keys.onEnterPressed: if (enabled) clicked()
        Keys.onSpacePressed: if (enabled) clicked()
        Rectangle {
            visible: b.activeFocus
            anchors.fill: parent; anchors.margins: -3
            radius: dialog.square ? 0 : b.t.pRadius + 3
            color: "transparent"
            border.width: 2; border.color: dialog.ring
        }
        HoverHandler { id: bHover }
        HoverTip { target: b; hovered: bHover.hovered && b.keys !== ""; text: b.text + " (" + b.keys + ")" }
    }
    // A word in the accent that does something (Reset, Show in Files)
    component LinkBtn: Text {
        id: lb
        signal clicked()
        color: dialog.mono ? dialog.t.text : dialog.t.accentInk
        font.family: dialog.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        font.underline: dialog.mono || lbMouse.containsMouse
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: text
        Accessible.onPressAction: clicked()
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        Keys.onSpacePressed: clicked()
        MouseArea { id: lbMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lb.clicked() }
        FocusRing { visible: lb.activeFocus; anchors.margins: -4 }
    }
    // A small round button with a line icon
    component IconBtn: Rectangle {
        id: ib
        property string path: ""
        property string tip: ""
        property string keys: ""
        signal clicked()
        width: 26; height: 26
        radius: dialog.square ? 0 : 6
        color: ibMouse.containsMouse ? dialog.t.hover : "transparent"
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: tip
        Accessible.onPressAction: clicked()
        Keys.onReturnPressed: clicked()
        Keys.onEnterPressed: clicked()
        Keys.onSpacePressed: clicked()
        PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.2; path: ib.path; color: dialog.t.text }
        MouseArea { id: ibMouse; anchors.fill: parent; hoverEnabled: true; onClicked: ib.clicked() }
        HoverTip { target: ib; hovered: ibMouse.containsMouse; text: ib.keys !== "" ? ib.tip + " (" + ib.keys + ")" : ib.tip }
        FocusRing { visible: ib.activeFocus; anchors.margins: 0 }
    }
    // A row's icon on its small square
    component Tile: Rectangle {
        id: tile
        property string path: ""
        property string hue: ""
        readonly property var tn: dialog.tint(hue)
        width: 26; height: 26
        radius: dialog.square ? 0 : 7
        color: tn.bg
        border.width: Qt.color(tn.ring).a > 0 ? 1 : 0
        border.color: tn.ring
        PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2; path: tile.path; color: tile.tn.ink }
    }
    // Keys as on the keyboard, left to right in every language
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
    // A page's name at its top (room on the right for the close button)
    component PageTitle: Item {
        id: pt
        property string text: ""
        default property alias extra: extraSlot.data
        width: parent ? parent.width : 0
        height: 30
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - extraSlot.width - 46
            elide: Text.ElideRight
            text: pt.text
            color: dialog.t.text
            font.family: dialog.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.Bold
            Accessible.role: Accessible.StaticText
            Accessible.name: text
        }
        Item {
            id: extraSlot
            anchors.right: parent.right; anchors.rightMargin: 30
            anchors.verticalCenter: parent.verticalCenter
            width: childrenRect.width; height: childrenRect.height
        }
    }
    // A small heading over a group of rows
    component SectionHead: Text {
        width: parent ? parent.width : 0
        topPadding: 8
        elide: Text.ElideRight
        color: dialog.t.muted
        font.family: dialog.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold
        font.capitalization: Font.AllUppercase; font.letterSpacing: 0.6
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
    // A muted line of help
    component Help: Text {
        width: parent ? parent.width : 0
        wrapMode: Text.Wrap
        color: dialog.t.muted
        font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
    }
    // Rows on a card, each drawing the line above it
    component CardBox: Rectangle {
        default property alias rows: box.data
        width: parent ? parent.width : 0
        height: box.implicitHeight + 2
        radius: dialog.square ? 0 : 10
        color: dialog.t.cardBg
        border.width: 1
        border.color: dialog.t.cardBorder
        Column { id: box; x: 1; y: 1; width: parent.width - 2 }
    }
    // A page that scrolls
    component Scroller: Item {
        id: sc
        default property alias content: column.data
        Flickable {
            id: flick
            anchors.fill: parent
            contentHeight: column.implicitHeight + 36
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: column
                x: 20; y: 16
                width: flick.width - 40 - (bar.visible ? 4 : 0)
                spacing: 10
            }
        }
        ScrollBar { id: bar; flickable: flick; anchors.right: parent.right; anchors.rightMargin: 2; y: 4; height: parent.height - 8 }
    }
    // A Dropdown the keyboard opens too (Space or Enter)
    component DropBox: Item {
        id: db
        property alias options: ddx.options
        property alias current: ddx.current
        property string name: ""
        signal picked(var value)
        implicitWidth: 200; implicitHeight: 30
        activeFocusOnTab: true
        function open() { dialog.refocus = db; ddx.open() }
        Keys.onSpacePressed: open()
        Keys.onReturnPressed: open()
        Keys.onEnterPressed: open()
        onActiveFocusChanged: if (activeFocus) dialog.reveal(db)
        Accessible.role: Accessible.ComboBox
        Accessible.name: name
        Accessible.description: ddx.text
        Accessible.onPressAction: open()
        Dropdown {
            id: ddx
            anchors.fill: parent
            menu: listMenu
            fontSize: 12.5
            Accessible.ignored: true
            onAwaitingChanged: if (awaiting) dialog.refocus = db
            onPicked: (v) => db.picked(v)
        }
        FocusRing { visible: db.activeFocus; anchors.margins: -2; radius: dialog.square ? 0 : 8 }
    }
    // Segments the keyboard moves through too (Left and Right)
    component SegBox: Item {
        id: sb
        property alias options: seg.options
        property alias current: seg.current
        property string name: ""
        signal picked(var value)
        implicitWidth: seg.implicitWidth; implicitHeight: seg.implicitHeight
        width: implicitWidth; height: implicitHeight
        activeFocusOnTab: true
        function move(d) {
            const values = seg.options.map(o => typeof o === "string" ? o : o.value)
            const i = Math.max(0, Math.min(values.length - 1, values.indexOf(seg.current) + (Say.rightToLeft ? -d : d)))
            if (values[i] !== seg.current) sb.picked(values[i])
        }
        Keys.onLeftPressed: move(-1)
        Keys.onRightPressed: move(1)
        onActiveFocusChanged: if (activeFocus) dialog.reveal(sb)
        Accessible.role: Accessible.Grouping
        Accessible.name: name
        Segmented { id: seg; fontSize: 12; onPicked: (v) => sb.picked(v) }
        FocusRing { visible: sb.activeFocus; anchors.margins: -3; radius: dialog.square ? 0 : 9 }
    }
    // A setting that is on or off: its icon, what it does, a line on how, a switch
    component SwitchRow: Item {
        id: sr
        property string title: ""
        property string sub: ""
        property string icon: ""
        property string hue: ""
        property bool checked: false
        property bool first: false
        signal toggled(bool on)
        width: parent ? parent.width : 0
        height: Math.max(52, texts.implicitHeight + 18)
        activeFocusOnTab: true
        onActiveFocusChanged: if (activeFocus) dialog.reveal(sr)
        Keys.onSpacePressed: sr.toggled(!sr.checked)
        Keys.onReturnPressed: sr.toggled(!sr.checked)
        Keys.onEnterPressed: sr.toggled(!sr.checked)
        Accessible.role: Accessible.CheckBox
        Accessible.name: title
        Accessible.description: sub
        Accessible.checkable: true
        Accessible.checked: checked
        Accessible.onToggleAction: sr.toggled(!sr.checked)
        Accessible.onPressAction: sr.toggled(!sr.checked)
        Rectangle { anchors.fill: parent; color: srMouse.containsMouse ? dialog.t.hover : "transparent" }
        Rectangle { visible: !sr.first; width: parent.width; height: 1; color: dialog.t.divider }
        MouseArea { id: srMouse; anchors.fill: parent; hoverEnabled: true; onClicked: sr.toggled(!sr.checked) }
        Tile { x: 12; anchors.verticalCenter: parent.verticalCenter; path: sr.icon; hue: sr.hue }
        Column {
            id: texts
            x: 50
            anchors.verticalCenter: parent.verticalCenter
            width: sr.width - x - sw.width - 26
            spacing: 1
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: sr.title
                color: dialog.t.text
                font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
            Text {
                visible: text !== ""
                width: parent.width
                wrapMode: Text.Wrap
                text: sr.sub
                color: dialog.t.muted
                font.family: dialog.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        Toggle {
            id: sw
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            checked: sr.checked
            name: sr.title
            Accessible.ignored: true
            onToggled: (on) => sr.toggled(on)
        }
        FocusRing { visible: sr.activeFocus }
    }
    // A setting with a few choices, in a list
    component PickRow: Item {
        id: pr
        property string title: ""
        property string sub: ""
        property string icon: ""
        property string hue: ""
        property alias options: pick.options
        property alias current: pick.current
        property real pickWidth: 130
        property bool first: false
        signal picked(var value)
        width: parent ? parent.width : 0
        height: Math.max(52, prTexts.implicitHeight + 18)
        Rectangle { visible: !pr.first; width: parent.width; height: 1; color: dialog.t.divider }
        Tile { x: 12; anchors.verticalCenter: parent.verticalCenter; path: pr.icon; hue: pr.hue }
        Column {
            id: prTexts
            x: 50
            anchors.verticalCenter: parent.verticalCenter
            width: pr.width - x - pick.width - 26
            spacing: 1
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: pr.title
                color: dialog.t.text
                font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
            Text {
                visible: text !== ""
                width: parent.width
                wrapMode: Text.Wrap
                text: pr.sub
                color: dialog.t.muted
                font.family: dialog.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        DropBox {
            id: pick
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            width: pr.pickWidth; height: 28
            name: pr.title
            onPicked: (v) => pr.picked(v)
        }
    }
    // A profile Zirah made: its icon (or a box's letter), name, a line, its keys
    component InfoRow: Item {
        id: ir
        property string title: ""
        property string sub: ""
        property bool monoSub: false
        property string icon: ""
        property string hue: ""
        property string letter: ""
        property string boxHue: ""
        property var keys: []
        property bool first: false
        width: parent ? parent.width : 0
        // (as tall as its lines are: Urdu's Nastaliq needs more than Latin letters)
        height: Math.max(sub !== "" ? 48 : 40, irWords.implicitHeight + 10)
        Accessible.role: Accessible.StaticText
        Accessible.name: title + (sub !== "" ? ", " + sub : "")
        Rectangle { visible: !ir.first; width: parent.width; height: 1; color: dialog.t.divider }
        Tile { visible: ir.letter === ""; x: 12; anchors.verticalCenter: parent.verticalCenter; path: ir.icon; hue: ir.hue }
        BoxTile { visible: ir.letter !== ""; x: 12; anchors.verticalCenter: parent.verticalCenter; size: 26; letter: ir.letter || "?"; hue: ir.boxHue || "#475569" }
        Column {
            id: irWords
            x: 50
            anchors.verticalCenter: parent.verticalCenter
            width: ir.width - x - irCaps.width - 24
            spacing: 1
            Text {
                width: parent.width
                elide: Text.ElideRight
                text: ir.title
                color: dialog.t.text
                font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
            Text {
                visible: text !== ""
                width: parent.width
                elide: Text.ElideRight
                textFormat: Text.PlainText
                text: ir.sub
                color: dialog.t.muted
                font.family: ir.monoSub ? dialog.t.monoFont : dialog.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        Caps {
            id: irCaps
            anchors.right: parent.right; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            keys: ir.keys
        }
    }
    // A label on the left, its control filling the rest (the profile form)
    component FormLine: Item {
        id: fl
        property string label: ""
        default property alias control: flSlot.data
        width: parent ? parent.width : 0
        height: Math.max(30, flSlot.height)
        Text {
            width: 96
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            text: fl.label
            color: dialog.t.text
            font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        }
        Item {
            id: flSlot
            x: 104
            anchors.verticalCenter: parent.verticalCenter
            width: fl.width - x
            height: childrenRect.height
        }
    }

    // ---- the card ---------------------------------------------------------------------------------------------
    Glass {
        id: card
        kind: "menu"
        radius: dialog.square ? 0 : 14
        // (Frosted's sheet is a breath of grey, so its white cards stand out)
        fill: dialog.t.style === "frosted" && !dialog.t.dark ? "#F8FAFC" : dialog.t.popSolid
        width: Math.min(760, dialog.width - 24)
        height: Math.min(560, dialog.height - 24)
        anchors.centerIn: parent
        Keys.onEscapePressed: dialog.closeRequested()
        MouseArea { anchors.fill: parent }        // presses on the card stay on it

        // The pages, down the side
        Item {
            id: side
            width: dialog.narrow ? 56 : 184
            height: parent.height
            Item {
                anchors.fill: parent; anchors.margins: 1
                clip: true
                Rectangle {
                    width: parent.width + 24; height: parent.height
                    radius: Math.max(0, card.radius - 1)
                    color: dialog.t.dark ? Qt.rgba(1, 1, 1, 0.04) : (dialog.mono || dialog.t.bevel) ? "transparent" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.035)
                }
            }
            Rectangle { x: side.width - 1; y: 1; width: 1; height: parent.height - 2; color: dialog.t.divider }
            Column {
                x: 8; y: 14
                width: side.width - 16
                spacing: 2
                Text {
                    visible: !dialog.narrow
                    width: parent.width
                    leftPadding: 10; bottomPadding: 10
                    elide: Text.ElideRight
                    text: qsTr("Terminal Settings")
                    color: dialog.t.text
                    font.family: dialog.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
                }
                Item { visible: dialog.narrow; width: 1; height: 26 }
                Repeater {
                    id: tabRep
                    model: dialog.pages
                    delegate: Rectangle {
                        id: tab
                        required property var modelData
                        required property int index
                        readonly property bool on: dialog.page === modelData.id
                        width: parent.width; height: 34
                        radius: dialog.square ? 0 : 7
                        color: on ? dialog.pickBg : tabMouse.containsMouse ? dialog.t.hover : "transparent"
                        activeFocusOnTab: true
                        Accessible.role: Accessible.PageTab
                        Accessible.name: modelData.label
                        Accessible.selectable: true
                        Accessible.selected: on
                        Accessible.onPressAction: dialog.page = modelData.id
                        Keys.onUpPressed: dialog.stepPage(-1)
                        Keys.onDownPressed: dialog.stepPage(1)
                        Keys.onReturnPressed: dialog.page = modelData.id
                        Keys.onEnterPressed: dialog.page = modelData.id
                        Keys.onSpacePressed: dialog.page = modelData.id
                        PathIcon {
                            x: dialog.narrow ? (parent.width - width) / 2 : 10
                            anchors.verticalCenter: parent.verticalCenter
                            size: 16; lineWidth: 1.9
                            path: tab.modelData.icon
                            color: tab.on ? dialog.pickInk : dialog.t.text
                        }
                        Text {
                            visible: !dialog.narrow
                            x: 36
                            width: parent.width - x - 8
                            anchors.verticalCenter: parent.verticalCenter
                            elide: Text.ElideRight
                            text: tab.modelData.label
                            color: tab.on ? dialog.pickInk : dialog.t.text
                            font.family: dialog.t.font; font.pixelSize: Theme.fs(13)
                            font.weight: tab.on ? Font.DemiBold : Font.Normal
                        }
                        MouseArea { id: tabMouse; anchors.fill: parent; hoverEnabled: true; onClicked: dialog.page = tab.modelData.id }
                        FocusRing { visible: tab.activeFocus }
                    }
                }
            }
        }

        // The page
        Item {
            id: content
            x: side.width
            width: card.width - side.width
            height: card.height - footer.height
            Loader {
                id: pageLoader
                anchors.fill: parent
                sourceComponent: ({ looks: looksPage, type: typePage, profiles: profilesPage, behaviour: behaviourPage, keys: keysPage })[dialog.page] || looksPage
            }
        }

        IconBtn {
            x: card.width - width - 12; y: 14
            path: dialog.icons.close
            tip: qsTr("Close")
            keys: "Esc"
            onClicked: dialog.closeRequested()
        }

        // Where the settings are kept
        Item {
            id: footer
            x: side.width
            y: card.height - height
            width: card.width - side.width
            height: Math.max(40, keptIn.implicitHeight + 18)
            Rectangle { width: parent.width - 1; height: 1; color: dialog.t.divider }
            PathIcon {
                id: fileIcon
                x: 20; anchors.verticalCenter: parent.verticalCenter
                size: 15; lineWidth: 1.9
                path: dialog.icons.file
                color: dialog.t.muted
            }
            Text {
                id: keptIn
                x: 42
                width: parent.width - x - showIt.width - 30
                anchors.verticalCenter: parent.verticalCenter
                wrapMode: Text.Wrap
                // (two lines cut French off at "un autre ord…", 27 Dec 2026: the
                // footer grows instead; four only so a very narrow window can't
                // take the pages' room)
                maximumLineCount: 4
                elide: Text.ElideRight
                text: qsTr("Your settings are in one plain file, %1, so you can copy them to another computer.").arg(dialog.ltr(dialog.file))
                color: dialog.t.muted
                font.family: dialog.t.font; font.pixelSize: Theme.fs(11.5)
            }
            LinkBtn {
                id: showIt
                anchors.right: parent.right; anchors.rightMargin: 18
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Show in Files")
                onClicked: TerminalApp.openInFiles(TerminalApp.homePath() + "/.config/zirah")
            }
        }
    }

    // ---- Looks: colours and the background (ColoursPane, BackgroundPane) ----------------------------------------
    Component {
        id: looksPage
        Scroller {
            PageTitle { text: qsTr("Looks", "the terminal's colours, background and font") }
            ColoursPane {
                width: parent.width
                themeName: dialog.themeName
                baseLook: dialog.baseLook
                wallpaper: dialog.wallpaper
                onTried: (name) => dialog.tried(name)
                onEditScheme: (scheme) => dialog.editSchemeRequested(scheme)
            }
            BackgroundPane {
                width: parent.width
                look: dialog.look
                readability: dialog.readability
            }
        }
    }

    // ---- Type: the font, its size and lines, the cursor (TypePane) --------------------------------------------------
    Component {
        id: typePage
        Scroller {
            PageTitle { text: qsTr("Type", "lettering: font, size, spacing, cursor") }
            TypePane {
                width: parent.width
                themeFont: dialog.themeFont !== "" ? dialog.themeFont : dialog.t.monoFont
                baseLook: dialog.baseLook
                themeSize: dialog.themeSize
                themeLineSpacing: dialog.themeLineSpacing
                themeCursor: dialog.themeCursor
            }
        }
    }

    // ---- Behaviour ---------------------------------------------------------------------------------------------------------
    Component {
        id: behaviourPage
        Scroller {
            PageTitle { text: qsTr("Behaviour") }
            CardBox {
                SwitchRow {
                    first: true
                    icon: dialog.icons.tabs; hue: "#2563EB"
                    title: qsTr("Open the tabs you had last time")
                    sub: qsTr("Same folders and sides. The programs in them don’t start again.")
                    checked: TerminalApp.restoreTabs
                    onToggled: (on) => TerminalApp.restoreTabs = on
                }
                SwitchRow {
                    icon: dialog.icons.bell; hue: "#7C3AED"
                    title: qsTr("Tell me when a long command finishes")
                    sub: qsTr("When it took over 30 s and you weren’t looking")
                    checked: TerminalApp.notifyLong
                    onToggled: (on) => TerminalApp.notifyLong = on
                }
                SwitchRow {
                    icon: dialog.icons.progress; hue: "#0891B2"
                    title: qsTr("Show progress in the tab and the Dock")
                    sub: qsTr("For programs that report it, like downloads and copies")
                    checked: TerminalApp.showProgress
                    onToggled: (on) => TerminalApp.showProgress = on
                }
                SwitchRow {
                    icon: dialog.icons.paste; hue: "#D97706"
                    title: qsTr("Ask before risky pastes")
                    sub: qsTr("Several lines, sudo, or a script from the internet")
                    checked: TerminalApp.pasteAsk
                    onToggled: (on) => TerminalApp.pasteAsk = on
                }
                SwitchRow {
                    icon: dialog.icons.shield; hue: "#DC2626"
                    title: qsTr("Tint the tab when you are root")
                    sub: qsTr("A red edge and a badge too, here and on servers")
                    checked: TerminalApp.rootTint
                    onToggled: (on) => TerminalApp.rootTint = on
                }
                SwitchRow {
                    icon: dialog.icons.copy; hue: "#16A34A"
                    title: qsTr("Copy text as soon as it is selected")
                    sub: qsTr("Middle click pastes it, as on other Linux desktops")
                    checked: TerminalApp.copyOnSelect
                    onToggled: (on) => TerminalApp.copyOnSelect = on
                }
                SwitchRow {
                    icon: dialog.icons.sides; hue: "#475569"
                    title: qsTr("Dim the sides you aren’t typing in")
                    sub: qsTr("When a tab is split, the side in front stays bright")
                    checked: TerminalApp.dimSides
                    onToggled: (on) => TerminalApp.dimSides = on
                }
                SwitchRow {
                    icon: dialog.icons.pointer; hue: "#DB2777"
                    title: qsTr("Click in a command to move the cursor there")
                    sub: qsTr("At the prompt, as in a text field")
                    checked: TerminalApp.clickMoves
                    onToggled: (on) => TerminalApp.clickMoves = on
                }
                PickRow {
                    icon: dialog.icons.bell; hue: "#CA8A04"
                    title: qsTr("Bell")
                    sub: qsTr("When a program rings it")
                    pickWidth: 120
                    options: [{ value: "flash", label: qsTr("Flash") }, { value: "sound", label: qsTr("Sound") }, { value: "off", label: qsTr("Off") }]
                    current: TerminalApp.bell
                    onPicked: (v) => TerminalApp.bell = v
                }
                PickRow {
                    icon: dialog.icons.lines; hue: "#0D9488"
                    title: qsTr("Keep this many old lines")
                    sub: qsTr("To scroll back to; more use more memory")
                    pickWidth: 120
                    options: {
                        const n = [1000, 5000, 10000, 50000, 100000]
                        if (n.indexOf(TerminalApp.scrollbackLines) < 0) n.push(TerminalApp.scrollbackLines)
                        return n.sort((a, b) => a - b).map(v => ({ value: v, label: Say.number(v) }))
                    }
                    current: TerminalApp.scrollbackLines
                    onPicked: (v) => TerminalApp.scrollbackLines = v
                }
            }
        }
    }

    // ---- Profiles ---------------------------------------------------------------------------------------------------------------
    Component {
        id: profilesPage
        Scroller {
            id: pp
            readonly property var hosts: TerminalApp.sshHosts()
            readonly property var newTab: dialog.actionById("newTab")
            readonly property var schemeOptions: [{ value: "", label: qsTr("As the window") }]
                .concat(Looks.SCHEMES.map(s => ({ value: s.name, label: s.name })))
                .concat(TerminalApp.ownSchemes.map(s => ({ value: s.name, label: s.name })))
            // The form: a new profile ("" oldName) or one being changed
            property bool editing: false
            property string oldName: ""
            property string scheme: ""
            property string background: ""
            property string picture: ""
            property bool choosing: false
            property string problem: ""

            function edit(p) {
                oldName = p ? p.name : ""
                nameField.text = p ? p.name : ""
                commandField.text = p ? (p.command || "") : ""
                folderField.text = p && p.folder ? TerminalApp.displayPath(p.folder) : ""
                scheme = p ? (p.scheme || "") : ""
                background = p ? (p.background || "") : ""
                picture = p ? (p.picture || "") : ""
                problem = ""
                editing = true
                Qt.callLater(() => { nameField.input.forceActiveFocus(); dialog.reveal(form) })
            }
            function cancel() { editing = false; problem = ""; choosing = false }
            function save() {
                const name = nameField.text.trim()
                if (name === "") { problem = qsTr("Give it a name."); nameField.input.forceActiveFocus(); return }
                if (TerminalApp.profiles.some(p => p.name === name && p.name !== oldName)) {
                    problem = qsTr("There is a profile called “%1” already.").arg(name); nameField.input.forceActiveFocus(); return
                }
                if (background === "picture" && picture === "") { problem = qsTr("Choose a picture, or another background."); return }
                let folder = folderField.text.trim()
                if (folder === "~") folder = TerminalApp.homePath()
                else if (folder.startsWith("~/")) folder = TerminalApp.homePath() + folder.slice(1)
                TerminalApp.saveProfile({ name: name, command: commandField.text.trim(), folder: folder, scheme: scheme,
                                          background: background, picture: background === "picture" ? picture : "" }, oldName)
                editing = false
                problem = ""
            }
            function choosePicture() {
                choosing = true
                TerminalApp.chooseFile("profile-picture", qsTr("A picture for this profile"))
            }
            function remove(p) {
                confirm.ask(qsTr("Remove “%1”?").arg(p.name), qsTr("Tabs open with it stay as they are."), qsTr("Remove"),
                            () => TerminalApp.removeProfile(p.name))
            }
            Connections {
                target: TerminalApp
                function onFileChosen(purpose, path) {
                    if (purpose !== "profile-picture" || !pp.choosing) return
                    pp.choosing = false
                    if (path) { pp.picture = path; pp.background = "picture" }
                }
            }

            PageTitle { text: qsTr("Profiles") }
            Help { text: qsTr("New tab ▾ lists them all. The first ones are made for you: nothing to set up.") }

            SectionHead { text: qsTr("Made for you") }
            CardBox {
                InfoRow {
                    first: true
                    icon: dialog.icons.shell; hue: "#2563EB"
                    title: qsTr("Zirah")
                    sub: qsTr("zsh, in your home folder")
                    keys: pp.newTab ? dialog.caps(dialog.keysFor(pp.newTab)[0]) : []
                }
                Item {
                    width: parent.width; height: Math.max(28, boxesHead.implicitHeight + 3)
                    Rectangle { width: parent.width; height: 1; color: dialog.t.divider }
                    SectionHead { id: boxesHead; x: 12; width: parent.width - 24; topPadding: 9; text: qsTr("Boxes, from Lockers") }
                }
                Repeater {
                    model: BoxFolders.boxes
                    InfoRow {
                        required property var modelData
                        title: modelData.name
                        sub: modelData.system ? qsTr("%1 box").arg(modelData.system) : qsTr("Linux box")
                        letter: modelData.letter || "?"
                        boxHue: modelData.hue || "#475569"
                    }
                }
                InfoRow {
                    visible: BoxFolders.boxes.length === 0
                    icon: "M12 3l8 4.5v9L12 21l-8-4.5v-9z M4 7.5l8 4.5l8-4.5 M12 12v9"
                    title: qsTr("No boxes yet")
                    sub: qsTr("Lockers makes them: Ubuntu, Fedora, Arch and more")
                }
                Item {
                    width: parent.width; height: Math.max(28, serversHead.implicitHeight + 3)
                    Rectangle { width: parent.width; height: 1; color: dialog.t.divider }
                    SectionHead { id: serversHead; x: 12; width: parent.width - 24; topPadding: 9; text: qsTr("Servers, from ~/.ssh/config") }
                }
                Repeater {
                    model: pp.hosts
                    InfoRow {
                        required property var modelData
                        icon: dialog.icons.server; hue: "#0891B2"
                        title: modelData.name
                        sub: modelData.detail || ""
                        monoSub: true
                    }
                }
                InfoRow {
                    visible: pp.hosts.length === 0
                    icon: dialog.icons.server
                    title: qsTr("No servers yet")
                    sub: qsTr("The computers you name in ~/.ssh/config show here")
                }
            }

            Item {
                width: parent.width; height: 34
                SectionHead { width: parent.width - addButton.width - 12; anchors.bottom: parent.bottom; anchors.bottomMargin: 4; text: qsTr("Your own") }
                Btn {
                    id: addButton
                    anchors.right: parent.right; anchors.bottom: parent.bottom
                    visible: !pp.editing
                    text: qsTr("Add a Profile…")
                    onClicked: pp.edit(null)
                }
            }

            // Adding or changing one: a preview of the tab, then its settings
            Rectangle {
                id: form
                visible: pp.editing
                width: parent.width
                height: visible ? formCol.implicitHeight + 28 : 0
                radius: dialog.square ? 0 : 10
                color: dialog.t.cardBg
                border.width: dialog.mono ? 1 : 2
                border.color: dialog.mono ? dialog.t.text : Qt.rgba(Qt.color(dialog.t.accent).r, Qt.color(dialog.t.accent).g, Qt.color(dialog.t.accent).b, 0.5)
                Keys.onEscapePressed: pp.cancel()
                Accessible.role: Accessible.Form
                Accessible.name: pp.oldName === "" ? qsTr("New profile") : qsTr("Profile “%1”").arg(pp.oldName)
                Column {
                    id: formCol
                    x: 14; y: 14
                    width: parent.width - 28
                    spacing: 10

                    // The tab as it will look: its colours, picture, folder and command
                    Rectangle {
                        id: preview
                        readonly property var scheme: Looks.scheme(pp.scheme, TerminalApp.ownSchemes)
                        readonly property var colours: scheme ? scheme : (dialog.look || { bg: "#0F172A", fg: "#E2E8F0", palette: ["", "", "#4ADE80", "", "#60A5FA"] })
                        readonly property bool monoPage: dialog.mono && !scheme
                        width: parent.width; height: 64
                        radius: dialog.square ? 0 : 8
                        color: monoPage ? "#000000" : colours.bg
                        border.width: 1
                        border.color: dialog.mono ? dialog.t.text : Qt.rgba(0.5, 0.55, 0.6, 0.35)
                        clip: true
                        Accessible.role: Accessible.Graphic
                        Accessible.name: qsTr("How its tabs will look")
                        Image {
                            anchors.fill: parent; anchors.margins: 1
                            visible: pp.background === "picture" && pp.picture !== ""
                            source: visible ? "file://" + pp.picture : ""
                            fillMode: Image.PreserveAspectCrop
                            sourceSize.width: 640
                            asynchronous: true
                            opacity: 0.45
                        }
                        Column {
                            property bool upright: true      // a path and a command read left to right
                            x: 12; y: 10
                            width: parent.width - 24
                            spacing: 2
                            Text {
                                width: parent.width
                                elide: Text.ElideMiddle
                                text: folderField.text.trim() !== "" ? folderField.text.trim() : "~"
                                color: preview.monoPage ? "#FFFFFF" : (preview.colours.palette[4] || preview.colours.fg)
                                font.family: dialog.t.monoFont; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold
                            }
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                text: "❯ " + (commandField.text.trim() !== "" ? commandField.text.trim() : "zsh")
                                color: preview.monoPage ? "#FFFFFF" : preview.colours.fg
                                font.family: dialog.t.monoFont; font.pixelSize: Theme.fs(12.5)
                            }
                        }
                    }

                    FormLine {
                        label: qsTr("Name")
                        Field {
                            id: nameField
                            width: parent.width
                            name: qsTr("Name")
                            placeholder: qsTr("Like “Python 3” or “Logs”")
                            warn: pp.problem !== "" && text.trim() === ""
                            onAccepted: pp.save()
                        }
                    }
                    FormLine {
                        label: qsTr("Command")
                        Field {
                            id: commandField
                            width: parent.width
                            mono: true
                            name: qsTr("Command")
                            placeholder: qsTr("Empty: your shell")
                            onAccepted: pp.save()
                        }
                    }
                    FormLine {
                        label: qsTr("Folder")
                        Field {
                            id: folderField
                            width: parent.width
                            name: qsTr("Folder")
                            placeholder: qsTr("Empty: your home folder")
                            onAccepted: pp.save()
                        }
                    }
                    FormLine {
                        label: qsTr("Colours")
                        DropBox {
                            width: Math.min(parent.width, 260); height: 30
                            name: qsTr("Colours")
                            options: pp.schemeOptions
                            current: pp.scheme
                            onPicked: (v) => pp.scheme = v
                        }
                    }
                    FormLine {
                        label: qsTr("Background")
                        Flow {
                            width: parent.width
                            spacing: 8
                            SegBox {
                                name: qsTr("Background")
                                options: [{ label: qsTr("As the window"), value: "" }, { label: qsTr("Plain"), value: "plain" },
                                          { label: qsTr("Picture…"), value: "picture" }]
                                current: pp.background
                                onPicked: (v) => {
                                    if (v === "picture" && pp.picture === "") pp.choosePicture()
                                    else pp.background = v
                                }
                            }
                            Text {
                                visible: pp.background === "picture" && pp.picture !== ""
                                height: 30
                                verticalAlignment: Text.AlignVCenter
                                text: pp.picture.replace(/^.*\//, "")
                                elide: Text.ElideMiddle
                                width: Math.min(implicitWidth, 160)
                                color: dialog.t.muted
                                font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
                            }
                            LinkBtn {
                                visible: pp.background === "picture" && pp.picture !== ""
                                height: 30
                                verticalAlignment: Text.AlignVCenter
                                text: qsTr("Change…")
                                onClicked: pp.choosePicture()
                            }
                        }
                    }
                    Text {
                        visible: pp.problem !== ""
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: pp.problem
                        color: dialog.warnInk
                        font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: text
                    }
                    Row {
                        anchors.right: parent.right
                        spacing: 8
                        Btn { text: qsTr("Cancel"); keys: "Esc"; onClicked: pp.cancel() }
                        Btn { text: pp.oldName === "" ? qsTr("Add") : qsTr("Save"); keys: "Enter"; primary: true; onClicked: pp.save() }
                    }
                }
            }

            CardBox {
                visible: TerminalApp.profiles.length > 0
                Repeater {
                    model: TerminalApp.profiles
                    // One of the person's own: a small page in its colours, its name and command
                    delegate: Item {
                        id: own
                        required property var modelData
                        required property int index
                        readonly property var scheme: Looks.scheme(modelData.scheme || "", TerminalApp.ownSchemes)
                        readonly property var colours: scheme ? scheme : (dialog.look || { bg: "#0F172A", fg: "#E2E8F0", palette: ["", "", "#4ADE80"] })
                        width: parent.width
                        height: Math.max(48, ownWords.implicitHeight + 10)
                        activeFocusOnTab: true
                        onActiveFocusChanged: if (activeFocus) dialog.reveal(own)
                        Keys.onReturnPressed: pp.edit(modelData)
                        Keys.onEnterPressed: pp.edit(modelData)
                        Keys.onDeletePressed: pp.remove(modelData)
                        Accessible.role: Accessible.ListItem
                        Accessible.name: modelData.name + ", " + ownSub.text
                        Accessible.description: qsTr("Enter changes it, Delete removes it")
                        Rectangle { anchors.fill: parent; color: ownMouse.containsMouse ? dialog.t.hover : "transparent" }
                        Rectangle { visible: own.index > 0; width: parent.width; height: 1; color: dialog.t.divider }
                        MouseArea { id: ownMouse; anchors.fill: parent; hoverEnabled: true; onClicked: pp.edit(own.modelData) }
                        Rectangle {
                            x: 12; anchors.verticalCenter: parent.verticalCenter
                            width: 26; height: 26
                            radius: dialog.square ? 0 : 7
                            color: dialog.mono && !own.scheme ? "#000000" : own.colours.bg
                            border.width: 1
                            border.color: dialog.mono ? dialog.t.text : Qt.rgba(0.5, 0.55, 0.6, 0.4)
                            clip: true
                            Image {
                                anchors.fill: parent; anchors.margins: 1
                                visible: own.modelData.background === "picture" && !!own.modelData.picture
                                source: visible ? "file://" + own.modelData.picture : ""
                                sourceSize: Qt.size(52, 52)
                                fillMode: Image.PreserveAspectCrop
                                asynchronous: true
                            }
                            Text {
                                anchors.centerIn: parent
                                text: "❯"
                                color: dialog.mono && !own.scheme ? "#FFFFFF" : (own.colours.palette[2] || own.colours.fg)
                                font.family: dialog.t.monoFont; font.pixelSize: 13; font.weight: Font.Bold
                            }
                        }
                        Column {
                            id: ownWords
                            x: 50
                            anchors.verticalCenter: parent.verticalCenter
                            width: own.width - x - ownButtons.width - 20
                            spacing: 1
                            Text {
                                width: parent.width
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                text: own.modelData.name
                                color: dialog.t.text
                                font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                            }
                            Text {
                                id: ownSub
                                width: parent.width
                                elide: Text.ElideRight
                                textFormat: Text.PlainText
                                text: [own.modelData.command || qsTr("Your shell"),
                                       own.modelData.folder ? TerminalApp.displayPath(own.modelData.folder) : "",
                                       own.modelData.scheme || ""].filter(x => x !== "").join("  ·  ")
                                color: dialog.t.muted
                                font.family: dialog.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                        Row {
                            id: ownButtons
                            anchors.right: parent.right; anchors.rightMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            IconBtn { path: dialog.icons.edit; tip: qsTr("Change “%1”").arg(own.modelData.name); onClicked: pp.edit(own.modelData) }
                            IconBtn { path: dialog.icons.close; tip: qsTr("Remove “%1”").arg(own.modelData.name); onClicked: pp.remove(own.modelData) }
                        }
                        FocusRing { visible: own.activeFocus }
                    }
                }
            }
            Help {
                visible: TerminalApp.profiles.length === 0 && !pp.editing
                text: qsTr("None yet. A profile opens a tab with its own command, folder, colours and background: Python, a log, a project.")
            }
        }
    }

    // ---- Keys ---------------------------------------------------------------------------------------------------------------------
    Component {
        id: keysPage
        Scroller {
            id: kp
            property string find: ""
            // (keys are compared only while something is typed, so rows stay put when keys change)
            function matches(a) {
                const q = dialog.fold(find).trim()
                if (q === "") return true
                return dialog.fold(a.name).indexOf(q) >= 0 || dialog.fold(dialog.keysFor(a).map(dialog.display).join(" ")).indexOf(q) >= 0
            }
            readonly property var shown: dialog.actions.filter(a => !a.hidden && matches(a))
            readonly property var groups: {
                const g = []
                shown.forEach(a => { if (g.indexOf(a.group) < 0) g.push(a.group) })
                return g
            }

            PageTitle {
                text: qsTr("Keys", "keyboard: shortcuts")
                Field {
                    width: dialog.narrow ? 130 : 170; height: 28
                    name: qsTr("Find a key")
                    placeholder: qsTr("Find a key")
                    onEdited: kp.find = text
                }
            }

            Repeater {
                model: kp.groups
                delegate: Column {
                    id: group
                    required property var modelData
                    width: parent.width
                    spacing: 4
                    SectionHead { text: group.modelData }
                    CardBox {
                        Repeater {
                            model: kp.shown.filter(a => a.group === group.modelData)
                            // An action and its keys; Enter or a click waits for new ones
                            delegate: Item {
                                id: kr
                                required property var modelData
                                required property int index
                                readonly property string aid: modelData.id
                                readonly property var keys: dialog.keysFor(modelData)
                                readonly property bool changed: TerminalApp.keyOverrides[aid] !== undefined
                                readonly property bool capturing: dialog.capturing === aid
                                readonly property bool noted: dialog.note.id === aid
                                readonly property bool clash: noted && dialog.note.kind === "clash"
                                width: parent.width
                                height: 40 + (noted ? message.height + 10 : 0)
                                activeFocusOnTab: true
                                Accessible.role: Accessible.Button
                                Accessible.name: modelData.name + ": " + (keys.length > 0 ? keys.map(dialog.display).join(", ") : qsTr("no keys"))
                                Accessible.description: capturing ? qsTr("Press the new keys. Esc stops; Backspace takes its keys away.")
                                                                  : noted ? dialog.note.text : qsTr("Enter changes its keys")
                                Accessible.onPressAction: { kr.forceActiveFocus(); dialog.startCapture(kr.aid) }
                                onActiveFocusChanged: {
                                    if (activeFocus) dialog.reveal(kr)
                                    else if (capturing) dialog.stopCapture()
                                }
                                // While choosing, the keys come here, not to Terminal's shortcuts
                                Keys.onShortcutOverride: (e) => { if (kr.capturing) e.accepted = true }
                                Keys.onPressed: (e) => dialog.keyPressed(kr, e)
                                Keys.onReleased: (e) => dialog.keyReleased(kr, e)

                                Rectangle {
                                    anchors.fill: parent
                                    color: kr.capturing && !dialog.mono ? dialog.pickBg : krMouse.containsMouse ? dialog.t.hover : "transparent"
                                }
                                Rectangle { visible: kr.index > 0; width: parent.width; height: 1; color: dialog.t.divider }
                                MouseArea {
                                    id: krMouse
                                    anchors.fill: parent
                                    hoverEnabled: true
                                    onClicked: { kr.forceActiveFocus(); dialog.startCapture(kr.aid) }
                                }
                                Text {
                                    x: 12
                                    height: 40
                                    width: kr.width - x - right.width - 24
                                    verticalAlignment: Text.AlignVCenter
                                    elide: Text.ElideRight
                                    text: kr.modelData.name
                                    color: dialog.t.text
                                    font.family: dialog.t.font; font.pixelSize: Theme.fs(12.5)
                                }
                                Row {
                                    id: right
                                    anchors.right: parent.right; anchors.rightMargin: 12
                                    height: 40
                                    spacing: 8
                                    LinkBtn {
                                        visible: kr.changed && !kr.capturing
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: qsTr("Reset")
                                        Accessible.name: qsTr("Reset the keys of %1").arg(kr.modelData.name)
                                        onClicked: dialog.resetRow(kr.modelData, kr)
                                    }
                                    // Waiting for the new keys (and showing the ones held so far)
                                    Rectangle {
                                        visible: kr.capturing
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: waiting.implicitWidth + 18; height: 24
                                        radius: dialog.square ? 0 : 5
                                        color: dialog.mono ? dialog.t.popSolid : "transparent"
                                        border.width: 2
                                        border.color: dialog.ring
                                        Text {
                                            id: waiting
                                            anchors.centerIn: parent
                                            text: dialog.held !== "" ? dialog.display(dialog.held) + "…" : qsTr("Press the new keys…")
                                            color: dialog.mono ? dialog.t.text : dialog.t.accentInk
                                            font.family: dialog.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                                        }
                                    }
                                    Caps {
                                        visible: !kr.capturing && kr.keys.length > 0
                                        anchors.verticalCenter: parent.verticalCenter
                                        keys: dialog.caps(kr.keys[0])
                                    }
                                    Text {
                                        visible: !kr.capturing && kr.keys.length > 1
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: qsTr("or")
                                        color: dialog.t.muted
                                        font.family: dialog.t.font; font.pixelSize: Theme.fs(11)
                                    }
                                    Caps {
                                        visible: !kr.capturing && kr.keys.length > 1
                                        anchors.verticalCenter: parent.verticalCenter
                                        keys: kr.keys.length > 1 ? dialog.caps(kr.keys[1]) : []
                                    }
                                    Text {
                                        visible: !kr.capturing && kr.keys.length > 2
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: "+" + (kr.keys.length - 2)
                                        color: dialog.t.muted
                                        font.family: dialog.t.font; font.pixelSize: Theme.fs(11)
                                    }
                                    Text {
                                        visible: !kr.capturing && kr.keys.length === 0
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: qsTr("No keys")
                                        color: dialog.t.muted
                                        font.family: dialog.t.font; font.pixelSize: Theme.fs(12); font.italic: true
                                    }
                                }
                                // Why not these keys, or whose they are
                                Column {
                                    id: message
                                    visible: kr.noted
                                    x: 12; y: 36
                                    width: kr.width - 24
                                    spacing: 8
                                    Row {
                                        width: parent.width
                                        spacing: 6
                                        PathIcon {
                                            size: 14; lineWidth: 2.2
                                            path: dialog.icons.warn
                                            color: dialog.warnInk
                                        }
                                        Text {
                                            width: parent.width - 20
                                            wrapMode: Text.Wrap
                                            text: kr.noted ? dialog.note.text : ""
                                            color: kr.clash ? dialog.t.text : dialog.warnInk
                                            font.family: dialog.t.font; font.pixelSize: Theme.fs(12)
                                            font.weight: kr.clash ? Font.DemiBold : Font.Normal
                                            Accessible.role: Accessible.AlertMessage
                                            Accessible.name: text
                                        }
                                    }
                                    Row {
                                        visible: kr.clash
                                        spacing: 8
                                        Btn { primary: true; text: qsTr("Use it here instead"); keys: "Enter"; onClicked: dialog.useHere(kr) }
                                        Btn { text: qsTr("Cancel"); keys: "Esc"; onClicked: { dialog.note = dialog.noNote; kr.forceActiveFocus() } }
                                    }
                                }
                                FocusRing { visible: kr.activeFocus }
                            }
                        }
                    }
                }
            }
            Help {
                visible: kp.shown.length === 0
                text: qsTr("No action has “%1” in its name or keys.").arg(kp.find.trim())
            }
            Help {
                text: qsTr("Click a key to change it. If another action has it, Zirah says which before it moves. Backspace takes an action’s keys away.")
            }
            Btn {
                text: qsTr("Reset all keys")
                enabled: Object.keys(TerminalApp.keyOverrides).length > 0
                onClicked: confirm.ask(qsTr("Reset all keys?"), qsTr("Every action gets its own keys back."), qsTr("Reset All"),
                                       () => { dialog.note = dialog.noNote; TerminalApp.resetAllKeys() }, { danger: false })
            }
        }
    }

    ContextMenu {
        id: listMenu
        onClosed: if (dialog.refocus) { const r = dialog.refocus; Qt.callLater(() => r.forceActiveFocus()) }
    }
    ConfirmDialog {
        id: confirm
        onClosed: Qt.callLater(dialog.focusPage)
    }
}
