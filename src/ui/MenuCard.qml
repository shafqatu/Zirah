import QtQuick
import Zirah.Ui

// The menu card: a search field, the menus down the side and the chosen
// one's commands beside them (CommandList.qml in a window: its menu button
// and F10). Typing searches every menu at once, by name and by each command's
// other words; Enter runs the first, and the last row hands the words to Zirah
// Help. `single`: one list, no side and no search (a classic drop-down from a
// menu word in a window's row, or the shell's Window card: WindowMenu.qml).
// Drawn as ContextMenu.qml draws its rows, in every theme. Everything shown
// is plain text: the top bar shows apps' lists with it.
//
// Rows besides commands (ContextMenu's entries): { separator }, { heading }
// (a small muted title), { note } (muted words), { slot } (an item the host
// gives in `slots`, by name, about `height` tall: the shell's little screens of Arrange).
FocusScope {
    id: card
    property var menus: []             // [{ id, title, icon }]
    property var entries: []           // [entry] with `menu`
    property string menu: ""           // the menu shown
    property bool single: false
    property real singleWidth: 280
    property real maxWidth: 560
    property real maxHeight: 520
    property string keyHint: "F10"     // the key cap at the end of the search field ("" for none)
    property var slots: ({})           // slot name → Component
    signal chosen(string id, var entry)
    signal searchHelp(string text)
    signal closeAsked()
    signal sideways(int step)          // single: Left and Right, for a menu bar's neighbours

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool strong: t.appRadius === 0 || t.style === "gel"
    readonly property bool searching: !single && query.trim() !== ""
    property string query: ""
    property string zone: "list"       // where the keyboard is: "rail" or "list"
    property int current: -1           // the lit row (keyboard or pointer)
    property var sub: null             // a submenu opened in place: { label, entries }

    width: single ? singleWidth : Math.min(560, maxWidth)
    height: Math.min(maxHeight, (single ? 6 + 6 : 48 + 8) + bodyHeight)

    // ---- what's shown ----
    readonly property var menuEntries: entries.filter(e => !!e && e.menu === menu)
    readonly property var rows: {
        if (searching) return results
        if (sub) return [{ back: true, label: sub.label }].concat(sub.entries)
        return single ? entries.filter(e => !!e) : menuEntries
    }
    readonly property var results: searching ? find(query) : []
    readonly property bool icons: !searching && rows.some(e => !!e && !!e.icon && !e.slot)

    function menuOf(id) { for (const m of menus) if (m && m.id === id) return m; return null }
    function load(m, e, menuId) {
        menus = m || []
        entries = e || []
        sub = null
        query = ""
        field.text = ""
        const first = menus.find(x => entries.some(y => y && y.menu === x.id))
        menu = menuId !== "" && menuOf(menuId) ? menuId : (first ? first.id : (menus.length ? menus[0].id : ""))
        current = -1
        zone = "list"
        flick.contentY = 0
    }
    // The first command that runs now (the arrows still reach greyed ones, to read why)
    function firstReady() {
        const ready = rows.findIndex(e => selectable(e) && e.enabled !== false)
        return ready >= 0 ? ready : step(-1, 1)
    }
    function begin(fromKeyboard) {
        current = fromKeyboard ? firstReady() : -1
        if (single) keys.forceActiveFocus(); else field.forceActiveFocus()
    }
    function reset() { query = ""; field.text = ""; sub = null; current = -1; zone = "list" }
    function search(text) { if (!single) field.text = text }
    function choose(i) {
        const e = rows[i]
        if (!e) return
        if (e.help) { searchHelp(query.trim()); return }
        if (e.back) { closeSub(); return }
        const item = e.result ? e.entry : e
        if (!selectable(e) || item.enabled === false) return
        if (item.submenu && item.submenu.length) { sub = { label: item.label, entries: item.submenu }; current = fromKeys ? step(-1, 1) : -1; return }
        chosen(item.id, item)
    }
    property bool fromKeys: false
    function closeSub() { sub = null; current = -1; flick.contentY = 0 }
    function pick(id) { menu = id; sub = null; current = -1; flick.contentY = 0 }
    // A row the keyboard can land on (a greyed one too: its reason shows)
    function selectable(e) { return !!e && !e.separator && !e.heading && !e.note && !e.slot }
    function step(from, dir) {
        for (let n = 0, i = from; n < rows.length; ++n) {
            i = (i + dir + rows.length) % rows.length
            if (selectable(rows[i])) return i
        }
        return -1
    }
    function railStep(dir) {
        const i = menus.findIndex(m => m.id === menu)
        if (menus.length) pick(menus[(i + dir + menus.length) % menus.length].id)
    }
    function hasRtl(s) { return /[\u0590-\u08FF\uFB1D-\uFDFF\uFE70-\uFEFF]/.test(s) }

    // ---- search: every menu at once ----
    function find(q) {
        const needle = Say.fold(q.trim())
        if (needle === "") return []
        const found = []
        const seen = {}
        const consider = (e, menuId) => {
            if (!selectable(e) || !e.label || e.back || seen[e.id]) return
            const label = Say.fold(e.label)
            const at = label.indexOf(needle)
            let score = -1, via = ""
            if (at === 0) score = 0
            else if (at > 0) score = /[\s\-–(“"]/.test(label.charAt(at - 1)) ? 1 : 2
            else {
                for (const w of String(e.words || "").split(/\s+/)) {
                    if (w !== "" && Say.fold(w).indexOf(needle) >= 0) { score = 3; via = w; break }
                }
            }
            if (score < 0) return
            seen[e.id] = true
            const m = menuOf(menuId)
            found.push({ result: true, entry: e, score: score, order: found.length, via: via, menuTitle: m ? m.title : "",
                         menuIcon: m ? m.icon : "", menuUpright: !!m && m.upright === true, spans: via === "" ? Say.foldFind(e.label, [q.trim()]) : [] })
        }
        for (const e of entries) {
            if (!e) continue
            if (e.submenu && e.submenu.length) { for (const s of e.submenu) consider(s, e.menu) }
            else consider(e, e.menu)
        }
        found.sort((a, b) => a.score - b.score || a.order - b.order)
        const out = found.slice(0, 60)
        out.push({ separator: true }, { help: true, label: qsTr("Search Zirah Help for “%1”").arg(q.trim()) })
        return out
    }

    // ---- sizes ----
    readonly property real rowH: 28
    // A command's first line; a second (detail, why it's greyed, the other word) adds 16
    function lineHeight(e) { return e && (e.result || e.help) ? 36 : rowH }
    function rowHeight(e) {
        if (!e) return 0
        if (e.separator) return 9
        if (e.heading) return 26
        if (e.note) return 46
        if (e.slot) return e.height || 92
        return lineHeight(e) + (e.detail ? 16 : 0)
    }
    // The tallest menu (or submenu), so moving between them or searching doesn't
    // change the card's size (the top bar's panel can't resize while it's shown)
    function listHeight(list) { return list.reduce((s, e) => s + rowHeight(e), 0) }
    readonly property real steadyList: {
        let most = single ? listHeight(entries.filter(e => !!e)) : 0
        if (!single) for (const m of menus) most = Math.max(most, listHeight(entries.filter(e => !!e && e.menu === m.id)))
        for (const e of entries) if (e && e.submenu && e.submenu.length) most = Math.max(most, rowH + listHeight(e.submenu))
        return most
    }
    readonly property real railHeight: menus.length * 32 + 8
    // (a note wraps to as many lines as its language needs, taller in Urdu's Nastaliq: its rows as drawn)
    readonly property bool hasNote: rows.some(r => !!r && !!r.note)
    readonly property real bodyHeight: single ? (hasNote ? Math.max(steadyList, col.implicitHeight) : steadyList)
                                              : Math.max(railHeight, steadyList, 160)
    TextMetrics { id: railWords; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        text: card.menus.reduce((w, m) => m && m.title && m.title.length > w.length ? m.title : w, "") }
    readonly property real railWidth: single || searching ? 0 : Math.min(200, Math.max(140, Math.ceil(railWords.advanceWidth) + 64))

    // A small square's colours, as ContextMenu.qml tints them
    function mixColor(a, b, f) { a = Qt.color(a); b = Qt.color(b); return Qt.rgba(a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, 1) }
    readonly property var tile: {
        const h = Qt.color(c.accent)
        if (t.style === "mono") return { bg: t.popSolid, ink: t.text, ring: t.text }
        if (t.dark) return { bg: Qt.rgba(h.r, h.g, h.b, 0.3), ink: mixColor(h, "#FFFFFF", 0.55), ring: "transparent" }
        if (t.style === "unix") return { bg: mixColor(h, "#D3D6DE", 0.78), ink: mixColor(h, "#1F2330", 0.45), ring: "transparent" }
        if (t.style === "gray") return { bg: mixColor(h, "#FFFFFF", 0.8), ink: mixColor(h, "#000000", 0.35), ring: "transparent" }
        return { bg: mixColor(h, "#FFFFFF", 0.85), ink: mixColor(h, "#0F172A", 0.3), ring: "transparent" }
    }

    // ---- keys ----
    // While the card is open its keys are its own: a window's Shortcut on Esc, Enter or the
    // arrows (a dialog's Esc, Files' Enter) must not run past it (Qt asks the focused item first)
    function claimKey(event) {
        const k = event.key
        if (k === Qt.Key_Escape || k === Qt.Key_Return || k === Qt.Key_Enter || k === Qt.Key_Up || k === Qt.Key_Down
            || k === Qt.Key_Left || k === Qt.Key_Right || k === Qt.Key_Home || k === Qt.Key_End
            || k === Qt.Key_PageUp || k === Qt.Key_PageDown)
            event.accepted = true
    }
    function keyPressed(event) {
        fromKeys = true
        const k = event.key
        if (k === Qt.Key_Down || k === Qt.Key_Up) {
            const dir = k === Qt.Key_Down ? 1 : -1
            if (zone === "rail" && !searching && !single) railStep(dir)
            else current = step(current < 0 && dir < 0 ? 0 : current, dir)
            event.accepted = true
        } else if (k === Qt.Key_Return || k === Qt.Key_Enter) {
            if (zone === "rail" && !searching && !single) { zone = "list"; current = step(-1, 1) }
            else if (current >= 0) choose(current)
            else if (searching) choose(step(-1, 1))
            event.accepted = true
        } else if (k === Qt.Key_Escape) {
            if (searching) { field.text = "" }
            else if (sub) closeSub()
            else closeAsked()
            event.accepted = true
        } else if ((k === Qt.Key_Left || k === Qt.Key_Right) && (single || !searching)) {
            // Toward the side or away from it: the side is on the right in a
            // window turned round (src/language), where the search field keeps its arrows
            const back = single ? k === Qt.Key_Left : (k === Qt.Key_Left) !== Say.rightToLeft
            if (back) {
                if (sub) closeSub()
                else if (single) sideways(-1)
                else { zone = "rail"; current = -1 }
            } else {
                const e = rows[current]
                if (zone === "rail" && !single) { zone = "list"; current = step(-1, 1) }
                else if (e && !e.result && e.submenu && e.submenu.length && e.enabled !== false) choose(current)
                else if (single) sideways(1)
            }
            event.accepted = true
        }
    }
    // The keyboard's row stays in sight
    onCurrentChanged: {
        const r = rowItems.itemAt(current)
        if (!r) return
        if (r.y < flick.contentY) flick.contentY = r.y
        else if (r.y + r.height > flick.contentY + flick.height) flick.contentY = r.y + r.height - flick.height
    }
    // Typed: the first result lit, so Enter runs it (once the results are there)
    onQueryChanged: { current = -1; zone = "list"; flick.contentY = 0; Qt.callLater(card.lightFirst) }
    function lightFirst() { if (searching) current = firstReady() }

    Item { id: keys; focus: card.single; Keys.onPressed: (event) => card.keyPressed(event); Keys.onShortcutOverride: (event) => card.claimKey(event) }

    // ---- the search field ----
    Rectangle {
        id: search
        visible: !card.single
        x: 8; y: 8
        width: card.width - 16; height: 32
        radius: card.c.fieldRadius
        color: card.c.fieldBg
        border.width: field.activeFocus && !card.c.square ? 2 : 1
        border.color: field.activeFocus ? card.c.accent : card.c.fieldBorder
        PathIcon {
            id: glass
            x: 10; anchors.verticalCenter: parent.verticalCenter
            size: 15; lineWidth: 2
            path: "M11 4a7 7 0 1 0 0 14 7 7 0 0 0 0-14z M16.5 16.5L21 21"
            color: card.c.muted
        }
        TextInput {
            id: field
            x: 32; width: parent.width - x - (cap.visible ? cap.width + 14 : 10)
            anchors.verticalCenter: parent.verticalCenter
            focus: !card.single
            clip: true
            color: card.c.fieldText
            selectionColor: card.c.accent
            selectedTextColor: "#FFFFFF"
            selectByMouse: true
            font.family: card.t.font; font.pixelSize: Theme.fs(13)
            Accessible.role: Accessible.EditableText
            Accessible.name: qsTr("Find a command")
            onTextChanged: card.query = text
            Keys.onPressed: (event) => card.keyPressed(event)
            Keys.onShortcutOverride: (event) => card.claimKey(event)
            Text {
                anchors.fill: parent
                verticalAlignment: Text.AlignVCenter
                visible: field.text === "" && !field.preeditText
                text: qsTr("Find a command")
                elide: Text.ElideRight
                color: card.c.muted
                font: field.font
            }
        }
        KeyCap {
            id: cap
            visible: card.keyHint !== ""
            anchors.right: parent.right; anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            size: 10
            text: card.keyHint
        }
    }

    // ---- the menus down the side ----
    Rectangle {
        id: rail
        visible: card.railWidth > 0
        x: 8; y: 48
        width: card.railWidth; height: Math.min(card.height - y - 8, railCol.implicitHeight + 8)
        radius: card.t.popRadius > 0 ? 6 : 0
        color: card.t.style === "mono" ? "transparent" : card.c.segBg
        border.width: card.t.style === "mono" ? 1 : 0
        border.color: card.t.text
        Column {
            id: railCol
            x: 4; y: 4
            width: parent.width - 8
            Repeater {
                model: card.menus
                delegate: Rectangle {
                    id: title
                    required property var modelData
                    required property int index
                    readonly property bool lit: card.menu === modelData.id
                    readonly property bool keyed: lit && card.zone === "rail"
                    width: railCol.width; height: 32
                    radius: card.t.popRadius > 0 ? 5 : 0
                    color: lit ? (card.strong ? card.t.cSelBg : card.t.hover) : (railMouse.containsMouse ? card.t.hover : "transparent")
                    border.width: keyed ? 1 : 0
                    border.color: card.strong ? card.t.cSelText : card.c.accent
                    readonly property color ink: lit && card.strong ? card.t.cSelText : card.t.text
                    Accessible.role: Accessible.PageTab
                    Accessible.name: modelData.title || ""
                    Accessible.selected: lit
                    PathIcon {
                        // (a menu's icon that keeps its way in right-to-left: Playback's ▷; src/language/turner.h)
                        property bool upright: title.modelData.upright === true
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        size: 15; lineWidth: 2
                        path: title.modelData.icon || ""
                        color: title.lit && !card.strong ? card.c.accent : title.ink
                    }
                    Text {
                        x: 34; width: parent.width - x - 22
                        anchors.verticalCenter: parent.verticalCenter
                        text: title.modelData.title || ""
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: title.ink
                        font.family: card.t.font; font.pixelSize: Theme.fs(13)
                        font.weight: title.lit ? Font.DemiBold : Font.Normal
                    }
                    PathIcon {
                        visible: title.lit
                        anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                        size: 12; lineWidth: 2.4
                        path: "M9 6l6 6-6 6"
                        color: title.ink
                    }
                    MouseArea {
                        id: railMouse
                        anchors.fill: parent; hoverEnabled: true
                        onClicked: { card.fromKeys = false; card.pick(title.modelData.id); card.zone = "list" }
                    }
                }
            }
        }
    }

    // ---- the commands ----
    Flickable {
        id: flick
        x: card.railWidth > 0 ? 8 + card.railWidth + 8 : (card.single ? 6 : 8)
        y: card.single ? 6 : 48
        width: card.width - x - (card.single ? 6 : 8) - (bar.visible ? 10 : 0)
        height: card.height - y - (card.single ? 6 : 8)
        contentHeight: col.implicitHeight
        clip: contentHeight > height
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            width: flick.width
            Repeater {
                id: rowItems
                model: card.rows
                delegate: Item {
                    id: row
                    required property var modelData
                    required property int index
                    readonly property var e: modelData.result ? modelData.entry : modelData
                    readonly property bool usable: e.enabled !== false
                    readonly property bool lit: card.current === index && card.selectable(modelData)
                    // A greyed entry under the pointer or the keyboard says why
                    readonly property bool why: !usable && lit && !!e.reason
                    readonly property bool via: !!modelData.result && !!modelData.via
                    readonly property bool second: why || via || !!e.detail
                    readonly property bool plainRow: !modelData.separator && !modelData.heading && !modelData.note && !modelData.slot
                    width: col.width
                    height: modelData.slot ? slotLoader.height
                          : modelData.note ? noteText.implicitHeight + 14
                          : modelData.separator || modelData.heading ? card.rowHeight(modelData)
                          : card.lineHeight(modelData) + (second ? 16 : 0)
                    Accessible.role: modelData.separator ? Accessible.Separator : Accessible.MenuItem
                    Accessible.name: modelData.heading || modelData.note || e.label || ""
                    Accessible.description: e.reason || ""
                    Accessible.checkable: e.checked !== undefined
                    Accessible.checked: !!e.checked

                    Rectangle {
                        visible: !!row.modelData.separator
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width; height: 1; color: card.t.divider
                    }
                    Text {
                        visible: !!row.modelData.heading
                        x: 10; width: parent.width - 20
                        anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.heading || ""
                        textFormat: Text.PlainText
                        elide: Text.ElideRight
                        color: card.t.muted
                        font.family: card.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium
                    }
                    Text {
                        id: noteText
                        visible: !!row.modelData.note
                        x: 10; width: parent.width - 20; y: 7
                        text: row.modelData.note || ""
                        textFormat: Text.PlainText
                        wrapMode: Text.Wrap
                        color: card.t.muted
                        font.family: card.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Loader {
                        id: slotLoader
                        active: !!row.modelData.slot
                        width: parent.width
                        sourceComponent: active ? card.slots[row.modelData.slot] || null : null
                    }

                    Rectangle {
                        id: face
                        visible: row.plainRow
                        anchors.fill: parent
                        radius: card.t.popRadius > 0 ? 5 : 0
                        color: row.lit ? (card.strong && row.usable ? card.t.cSelBg : card.t.hover) : "transparent"
                        readonly property bool inverse: row.lit && card.strong && row.usable
                        readonly property color ink: inverse ? card.t.cSelText : (row.e.danger ? card.t.danger : card.t.text)
                        readonly property color quiet: inverse ? card.t.cSelText : card.t.muted
                        readonly property real line: card.lineHeight(row.modelData)

                        // Search results: the command's icon (or its menu's) in a small tinted square
                        Rectangle {
                            id: tileBox
                            visible: !!row.modelData.result || !!row.modelData.help
                            x: 8; y: (face.line - height) / 2
                            width: 24; height: 24
                            radius: card.t.popRadius > 0 ? 5 : 0
                            color: card.tile.bg
                            border.width: Qt.color(card.tile.ring).a > 0 ? 1 : 0
                            border.color: card.tile.ring
                            opacity: row.usable ? 1 : 0.45
                            PathIcon {
                                property bool upright: !row.modelData.help && (row.e.icon ? row.e.upright === true : row.modelData.menuUpright === true)
                                anchors.centerIn: parent
                                size: 15; lineWidth: 2.1
                                path: row.modelData.help ? "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18z M9.5 9.5a2.5 2.5 0 1 1 3.5 2.3c-.6.3-1 .9-1 1.6v.6 M12 17h.01"
                                    : (row.e.icon || row.modelData.menuIcon || "")
                                color: card.tile.ink
                            }
                        }
                        // A command's own line icon
                        PathIcon {
                            property bool upright: row.e.upright === true
                            visible: !tileBox.visible && !!row.e.icon && !row.modelData.back
                            x: 10; y: (face.line - height) / 2
                            size: 15; lineWidth: 2
                            path: row.e.icon || ""
                            color: face.ink
                            opacity: row.usable ? 1 : 0.45
                        }
                        // Back out of a submenu
                        PathIcon {
                            visible: !!row.modelData.back
                            x: 8; y: (face.line - height) / 2
                            size: 12; lineWidth: 2.4
                            path: "M15 6l-6 6 6 6"
                            color: face.ink
                        }

                        // The words: a tick, the label (the match in bold), its menu
                        Item {
                            id: words
                            x: tileBox.visible ? 42 : (row.modelData.back ? 26 : (card.icons ? 34 : 10))
                            y: (face.line - height) / 2
                            width: parent.width - x - tail.width - 16
                            height: label.implicitHeight
                            opacity: row.usable ? 1 : 0.45
                            readonly property string tick: row.e.checked === true ? "✓  " : (row.e.checked === false ? "     " : "")
                            readonly property var spans: row.modelData.spans || []
                            // Split for the bold match only where the words read from the left
                            // (splitting a word of Urdu would break its letters apart)
                            readonly property bool split: spans.length >= 2 && !card.hasRtl(row.e.label || "")
                            Text {
                                id: label
                                visible: !words.split
                                width: Math.min(implicitWidth, words.width - (menuName.visible ? menuName.implicitWidth + 8 : 0))
                                text: words.tick + (row.e.label || "")
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: face.ink
                                font.family: card.t.font; font.pixelSize: Theme.fs(13)
                                font.weight: row.modelData.back ? Font.DemiBold : Font.Normal
                            }
                            Row {
                                id: splitRow
                                visible: words.split
                                property bool upright: true   // (src/language: these three read as one)
                                readonly property string whole: row.e.label || ""
                                readonly property int from: words.spans[0] || 0
                                readonly property int to: words.spans[1] || 0
                                Text { text: splitRow.whole.slice(0, splitRow.from); textFormat: Text.PlainText; color: face.ink; font.family: card.t.font; font.pixelSize: Theme.fs(13) }
                                Text { text: splitRow.whole.slice(splitRow.from, splitRow.to); textFormat: Text.PlainText; color: face.ink; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold }
                                Text {
                                    text: splitRow.whole.slice(splitRow.to)
                                    textFormat: Text.PlainText
                                    color: face.ink; font.family: card.t.font; font.pixelSize: Theme.fs(13)
                                    width: Math.max(0, Math.min(implicitWidth, words.width - (menuName.visible ? menuName.implicitWidth + 8 : 0) - x))
                                    elide: Text.ElideRight
                                }
                            }
                            // In search: the menu it's in
                            Text {
                                id: menuName
                                visible: !!row.modelData.result && text !== ""
                                x: (words.split ? splitRow.width : label.width) + 8
                                anchors.baseline: label.baseline
                                text: row.modelData.menuTitle || ""
                                textFormat: Text.PlainText
                                color: face.quiet
                                font.family: card.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        // Under it: why it's greyed, or the other word search found it by
                        Row {
                            visible: row.second
                            x: words.x; y: words.y + words.height + 1
                            spacing: 4
                            opacity: row.usable ? 1 : 0.8
                            PathIcon {
                                visible: row.why
                                anchors.verticalCenter: parent.verticalCenter
                                size: 11; lineWidth: 2.2
                                path: "M12 3a9 9 0 1 0 0 18 9 9 0 0 0 0-18z M12 11v5 M12 8h.01"
                                color: face.quiet
                            }
                            Text {
                                width: Math.min(implicitWidth, words.width - 16)
                                text: row.why ? (row.e.reason || "") : row.via ? qsTr("Found by its other word “%1”").arg(row.modelData.via) : (row.e.detail || "")
                                textFormat: Text.PlainText
                                elide: Text.ElideRight
                                color: face.quiet
                                font.family: card.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }

                        // At the end: the keys, "Enter runs it", or a submenu's arrow
                        Row {
                            id: tail
                            anchors.right: parent.right; anchors.rightMargin: 10
                            y: (face.line - height) / 2
                            spacing: 6
                            opacity: row.usable ? 1 : 0.45
                            KeyCap {
                                visible: card.searching && row.lit && row.usable && (!!row.modelData.result || !!row.modelData.help)
                                anchors.verticalCenter: parent.verticalCenter
                                size: 9.5
                                text: qsTr("Enter")
                            }
                            Text {
                                visible: card.searching && row.lit && row.usable && (!!row.modelData.result || !!row.modelData.help)
                                anchors.verticalCenter: parent.verticalCenter
                                text: qsTr("runs it")
                                color: face.quiet
                                font.family: card.t.font; font.pixelSize: Theme.fs(11)
                            }
                            Text {
                                visible: text !== "" && !(card.searching && row.lit && row.usable)
                                anchors.verticalCenter: parent.verticalCenter
                                text: row.e.shortcut || ""
                                textFormat: Text.PlainText
                                color: face.quiet
                                font.family: card.t.font; font.pixelSize: Theme.fs(11)
                            }
                            PathIcon {
                                visible: !row.modelData.result && !!row.e.submenu && row.e.submenu.length > 0
                                anchors.verticalCenter: parent.verticalCenter
                                size: 12; lineWidth: 2.4
                                path: "M9 6l6 6-6 6"
                                color: face.ink
                            }
                        }
                        MouseArea {
                            anchors.fill: parent; hoverEnabled: true
                            onEntered: { card.fromKeys = false; card.current = row.index }
                            onExited: if (card.current === row.index && !card.fromKeys) card.current = -1
                            onClicked: { card.fromKeys = false; card.choose(row.index) }
                        }
                    }
                }
            }
        }
    }
    ScrollBar { id: bar; flickable: flick; anchors.right: parent.right; anchors.rightMargin: 2; y: flick.y; height: flick.height }
}
