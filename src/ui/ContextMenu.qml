import QtQuick
import Zirah.Ui

// A pop-up menu in the theme's style, for right clicks and menu bars.
// Entries: { id, label, detail?, shortcut?, enabled?, checked?, danger?, separator?, icon?, upright?, submenu?, bold?, strong? },
// or a row of colour dots: { id, swatches: [{ key, color, label, on }] } (a
// click chooses "id:key").
// icon: a line icon before the label (an SVG path in a 24-unit box); when an
// entry has one, every label leaves room for it.
// detail: a muted second line under the label, for a choice that needs a word
// about what it does.
// submenu: [entries] shown in a card beside the entry (pointing at it, a
// click, Enter or Right opens it; Left or Escape goes back). setSubmenu(id,
// list) changes one while the menu is open, for choices that come later.
// A submenu's entries are { id, label, enabled?, danger?, separator?, icon? }
// and may also be { heading } (a small muted title), or have detail (a muted
// second line under a bold label) and tile (a colour: the icon in a small
// square tinted with it).
// Keys: Up and Down move, Enter chooses, Escape closes; Left and Right ask
// a menu bar for the neighbouring menu (sideways).
Item {
    id: menu
    anchors.fill: parent
    visible: false
    z: 100
    property var entries: []
    property int current: -1
    property real menuWidth: 230
    // openAt is given points of the window's (mapToItem(null, ...)), made the menu's own
    // once it shows: for a layer that has its size only while something shows on it
    // (the shell's overlay), so the window's points can't be made the menu's before
    property bool windowPoints: false
    // As wide as its longest row needs (a long label and its keys, as in Urdu),
    // never narrower than menuWidth nor wider than the window
    property real fitWidth: menuWidth
    TextMetrics { id: labelMetrics; font.family: menu.t.font; font.pixelSize: Theme.fs(13) }
    TextMetrics { id: keyMetrics; font.family: menu.t.font; font.pixelSize: Theme.fs(11) }
    TextMetrics { id: detailMetrics; font.family: menu.t.font; font.pixelSize: Theme.fs(11) }
    function fit(list) {
        const room = icons ? 24 : 0
        let w = menuWidth
        for (const e of list) {
            if (!e || e.separator) continue
            labelMetrics.text = (e.checked !== undefined ? "✓  " : "") + (e.label || "")
            keyMetrics.text = e.shortcut || ""
            const card = (room ? 34 : 10) + labelMetrics.advanceWidth + (e.shortcut ? 24 + keyMetrics.advanceWidth : 0) + (e.submenu ? 28 : 0) + 12
            w = Math.max(w, Math.ceil(card) - room)
            // (and its second line, whole: "Ukrainian words here aren’t checked yet")
            detailMetrics.text = e.detail || ""
            // (the row is the card less 12; the line starts where the label does and stops 8 short of the end)
            if (e.detail) w = Math.max(w, Math.ceil((room ? 34 : 10) + detailMetrics.advanceWidth + 8 + 12 + 2) - room)
        }
        return width > 0 ? Math.min(w, Math.max(menuWidth, width - 8 - room)) : w
    }
    property real submenuWidth: 270
    // Areas that keep the menu open when pressed (a menu bar handles them)
    property Item passThrough: null
    signal chosen(string id)
    signal closed()
    signal sideways(int step)
    readonly property bool helpFirst: true    // open, it comes first when Help looks for its words (helpmark.h)
    readonly property var t: Theme.t
    readonly property alias cardX: card.x
    readonly property bool icons: entries.some(e => !!e && !!e.icon)
    // Something above the entries (the dock: what an app in a locker did today)
    property Component heading: null

    // The open submenu: the entry it belongs to, its entries, the keyboard's place in it
    property int subOf: -1
    property var subEntries: []
    property int subCurrent: -1
    property var subLists: ({})      // submenus given by setSubmenu since the menu opened
    property real subX: 0
    property real subTop: 0
    property int subWant: -1         // the submenu pointing asks for (-1: none), after a moment
    readonly property bool subIcons: subEntries.some(e => !!e && !!e.icon && !e.tile)

    function usable(i) { return usableIn(entries, i) }
    function usableIn(list, i) {
        const e = list[i]
        return !!e && !e.separator && !e.swatches && !e.heading && e.enabled !== false
    }
    function step(from, dir) { return stepIn(entries, from, dir) }
    function stepIn(list, from, dir) {
        for (let n = 0, i = from; n < list.length; ++n) {
            i = (i + dir + list.length) % list.length
            if (usableIn(list, i)) return i
        }
        return -1
    }
    function openAt(x, y, list, fromKeyboard) {
        subTimer.stop()
        subOf = -1; subEntries = []; subCurrent = -1; subLists = ({})
        entries = list
        fitWidth = fit(list)
        current = fromKeyboard ? step(-1, 1) : -1
        visible = true
        col.forceLayout()   // the real height, before placing the card
        // x and y are the menu's own: mapToItem(menu, ...), or for a point
        // of the window's (mapToItem(null, ...)) menu.mapFromItem(null, ...)
        // (windowPoints: made so here, once the menu shows).
        // In a window turned round for Urdu, Pashto or Arabic (src/language)
        // the menu turns with it, so it opens to the left of the pointer
        // there. (A point of the window's taken as the menu's own lands on the
        // far side of the window there)
        if (windowPoints) { const p = mapFromItem(null, x, y); x = p.x; y = p.y }
        card.x = Math.max(4, Math.min(x, width - card.width - 4))
        card.y = Math.max(4, Math.min(y, height - card.height - 4))
        card.forceActiveFocus()
    }
    function close() {
        if (!visible) return
        subTimer.stop()
        subOf = -1; subEntries = []; subCurrent = -1
        visible = false
        closed()
    }
    // pointer: a click, so a submenu opens without a row lit
    function choose(i, pointer) {
        // (the closed menu can still hold the keyboard: Enter then chose the same again)
        if (!visible || !usable(i)) return
        if (submenuOf(i)) { openSub(i, !pointer); return }
        const id = entries[i].id
        close()
        chosen(id)
    }

    // ---- submenus ----
    function submenuOf(i) {
        const e = entries[i]
        if (!e || !e.submenu) return null
        return subLists[e.id] !== undefined ? subLists[e.id] : e.submenu
    }
    function openSub(i, fromKeyboard) {
        subTimer.stop()
        const list = submenuOf(i)
        if (!list || !usable(i)) return
        current = i
        subOf = i
        subCurrent = -1
        subEntries = list
        subFlick.contentY = 0
        placeSub()
        subCurrent = fromKeyboard ? stepIn(list, -1, 1) : -1
        if (fromKeyboard) subCard.forceActiveFocus()
    }
    function closeSub() {
        subTimer.stop()
        if (subOf < 0) return
        subOf = -1; subEntries = []; subCurrent = -1
        if (visible) card.forceActiveFocus()
    }
    function setSubmenu(id, list) {
        const lists = Object.assign({}, subLists)
        lists[id] = list
        subLists = lists
        if (subOf < 0 || !entries[subOf] || entries[subOf].id !== id) return
        subCurrent = -1
        subEntries = list
        subFlick.contentY = 0
        placeSub()
        subCurrent = subCard.activeFocus ? stepIn(list, -1, 1) : -1
    }
    function placeSub() {
        subCol.forceLayout()
        const row = rows.itemAt(subOf)
        subTop = card.y + col.y + (row ? row.y : 0) - 6
        // Beside the menu; on its left when there's no room on the right
        const right = card.x + card.width - 4
        subX = right + submenuWidth <= width - 4 ? right : Math.max(4, card.x - submenuWidth + 4)
    }
    // Pointing at an entry opens its submenu, or closes the open one, after a moment
    function point(i) {
        current = i
        subWant = submenuOf(i) ? i : -1
        if (subWant === subOf) subTimer.stop()
        else subTimer.restart()
    }
    // A long submenu scrolls: the keyboard's place stays in sight
    onSubCurrentChanged: {
        const row = subRows.itemAt(subCurrent)
        if (!row) return
        if (row.y < subFlick.contentY) subFlick.contentY = row.y
        else if (row.y + row.height > subFlick.contentY + subFlick.height) subFlick.contentY = row.y + row.height - subFlick.height
    }
    function chooseSub(i) {
        if (!visible || !usableIn(subEntries, i)) return
        const id = subEntries[i].id
        close()
        chosen(id)
    }
    // A small square's colours for an entry's own colour (tile), in this theme
    function mixColor(a, b, f) { a = Qt.color(a); b = Qt.color(b); return Qt.rgba(a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f, 1) }
    function tint(hue) {
        const h = Qt.color(hue)
        if (t.style === "mono") return { bg: t.popSolid, ink: t.text, ring: t.text }
        if (t.dark) return { bg: Qt.rgba(h.r, h.g, h.b, 0.3), ink: mixColor(h, "#FFFFFF", 0.55), ring: "transparent" }
        if (t.style === "unix") return { bg: mixColor(h, "#D3D6DE", 0.78), ink: mixColor(h, "#1F2330", 0.45), ring: "transparent" }
        if (t.style === "gray") return { bg: mixColor(h, "#FFFFFF", 0.8), ink: mixColor(h, "#000000", 0.35), ring: "transparent" }
        return { bg: mixColor(h, "#FFFFFF", 0.85), ink: mixColor(h, "#0F172A", 0.3), ring: "transparent" }
    }
    Timer {
        id: subTimer
        interval: 200
        onTriggered: {
            if (menu.subWant >= 0) menu.openSub(menu.subWant, false)
            else menu.closeSub()
        }
    }

    MouseArea {
        anchors.fill: parent
        acceptedButtons: Qt.AllButtons
        onPressed: (e) => {
            if (menu.passThrough) {
                const p = mapToItem(menu.passThrough, e.x, e.y)
                if (menu.passThrough.contains(p)) { e.accepted = false; return }
            }
            menu.close()
        }
    }

    Glass {
        id: card
        kind: "menu"
        width: menu.fitWidth + (menu.icons ? 24 : 0)   // icons bring their own room
        height: col.implicitHeight + 12
        focus: true
        Accessible.role: Accessible.PopupMenu
        Keys.onEscapePressed: { if (menu.subOf >= 0) menu.closeSub(); else menu.close() }
        Keys.onUpPressed: { menu.closeSub(); menu.current = menu.step(menu.current < 0 ? 0 : menu.current, -1) }
        Keys.onDownPressed: { menu.closeSub(); menu.current = menu.step(menu.current, 1) }
        Keys.onLeftPressed: menu.sideways(-1)
        Keys.onRightPressed: { if (menu.usable(menu.current) && menu.submenuOf(menu.current)) menu.openSub(menu.current, true); else menu.sideways(1) }
        Keys.onReturnPressed: menu.choose(menu.current)
        Keys.onEnterPressed: menu.choose(menu.current)
        Keys.onSpacePressed: menu.choose(menu.current)

        Column {
            id: col
            x: 6; y: 6
            width: parent.width - 12
            Loader { width: parent.width; active: menu.heading !== null; visible: active; sourceComponent: menu.heading }
            Repeater {
                id: rows
                model: menu.entries
                delegate: Item {
                    id: entry
                    required property var modelData
                    required property int index
                    readonly property bool usable: modelData.enabled !== false
                    readonly property bool lit: (menu.current === index || menu.subOf === index) && usable && !modelData.separator
                    width: col.width
                    height: modelData.separator ? 9 : (modelData.swatches ? 36 : (modelData.detail ? 44 : 30))
                    Accessible.role: modelData.separator ? Accessible.Separator : Accessible.MenuItem
                    Accessible.name: modelData.label || ""
                    Accessible.description: modelData.detail || ""
                    Accessible.checkable: modelData.checked !== undefined
                    Accessible.checked: !!modelData.checked
                    Rectangle {
                        visible: !!entry.modelData.separator
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width; height: 1; color: menu.t.divider
                    }
                    // Colour dots (tags): a ring round the ones that are on
                    Row {
                        visible: !!entry.modelData.swatches
                        x: 8; anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Repeater {
                            model: entry.modelData.swatches || []
                            delegate: Rectangle {
                                id: swatch
                                required property var modelData
                                width: 22; height: 22; radius: 11
                                color: swatchMouse.containsMouse ? menu.t.hover : "transparent"
                                border.width: modelData.on ? 2 : 0
                                border.color: menu.t.text
                                Rectangle {
                                    anchors.centerIn: parent
                                    width: 14; height: 14; radius: 7
                                    color: menu.t.style === "mono" ? (swatch.modelData.on ? menu.t.text : "transparent") : swatch.modelData.color
                                    border.width: menu.t.style === "mono" ? 1 : 0
                                    border.color: menu.t.text
                                }
                                MouseArea {
                                    id: swatchMouse
                                    anchors.fill: parent; hoverEnabled: true
                                    onClicked: { const id = entry.modelData.id + ":" + swatch.modelData.key; menu.close(); menu.chosen(id) }
                                }
                                HoverTip { target: swatchMouse; hovered: swatchMouse.containsMouse; text: swatch.modelData.label || "" }
                                Accessible.role: Accessible.CheckBox
                                Accessible.name: modelData.label
                                Accessible.checked: !!modelData.on
                            }
                        }
                    }
                    Rectangle {
                        visible: !entry.modelData.separator && !entry.modelData.swatches
                        anchors.fill: parent
                        radius: menu.t.popRadius > 0 ? 5 : 0
                        // Classic themes highlight in the selection colour
                        readonly property bool strong: menu.t.appRadius === 0 || menu.t.style === "gel"
                        color: entry.lit ? (strong ? menu.t.cSelBg : menu.t.hover) : "transparent"
                        readonly property color ink: entry.lit && strong ? menu.t.cSelText
                                                   : (entry.modelData.danger ? menu.t.danger : menu.t.text)
                        PathIcon {
                            // (an icon that keeps its way in right-to-left, e.g. a play triangle: src/language/turner.h)
                            property bool upright: entry.modelData.upright === true
                            visible: !!entry.modelData.icon
                            x: 10; anchors.verticalCenter: parent.verticalCenter
                            size: 15; lineWidth: 2
                            path: entry.modelData.icon || ""
                            color: parent.ink
                            opacity: entry.usable ? 1 : 0.45
                        }
                        Text {
                            id: labelText
                            x: menu.icons ? 34 : 10
                            width: Math.min(implicitWidth, parent.width - x - (keysText.text ? keysText.implicitWidth + 24 : 10) - (entry.modelData.submenu ? 28 : 0))
                            elide: Text.ElideRight
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.verticalCenterOffset: entry.modelData.detail ? -Math.round(detailText.implicitHeight / 2) : 0
                            text: (entry.modelData.checked ? "✓  " : (entry.modelData.checked === false ? "     " : "")) + (entry.modelData.label || "")
                            color: parent.ink
                            opacity: entry.usable ? 1 : 0.45
                            font.family: menu.t.font; font.pixelSize: Theme.fs(13)
                            font.weight: entry.modelData.bold ? Font.Bold : entry.modelData.strong ? Font.DemiBold : Font.Normal   // (spelling: the likeliest word; a pack to add)
                        }
                        Text {
                            id: detailText
                            visible: !!entry.modelData.detail
                            anchors.left: labelText.left; anchors.top: labelText.bottom
                            width: parent.width - labelText.x - 8
                            text: entry.modelData.detail || ""
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: entry.lit && parent.strong ? menu.t.cSelText : menu.t.muted
                            opacity: entry.usable ? 1 : 0.45
                            font.family: menu.t.font; font.pixelSize: Theme.fs(11)
                        }
                        Text {
                            id: keysText
                            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                            text: entry.modelData.shortcut || ""
                            color: entry.lit && parent.strong ? menu.t.cSelText : menu.t.muted
                            opacity: entry.usable ? 1 : 0.45
                            font.family: menu.t.font; font.pixelSize: Theme.fs(11)
                        }
                        // A submenu's chevron
                        PathIcon {
                            visible: !!entry.modelData.submenu
                            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                            size: 12; lineWidth: 2.4
                            path: "M9 6l6 6-6 6"
                            color: parent.ink
                            opacity: entry.usable ? 1 : 0.45
                        }
                        MouseArea {
                            anchors.fill: parent; hoverEnabled: true
                            enabled: entry.usable && !entry.modelData.separator
                            onEntered: menu.point(entry.index)
                            onClicked: menu.choose(entry.index, true)
                        }
                    }
                }
            }
        }
    }

    // The open submenu, beside its entry
    Glass {
        id: subCard
        kind: "menu"
        visible: menu.subOf >= 0
        x: menu.subX
        y: Math.max(4, Math.min(menu.subTop, menu.height - height - 4))
        width: menu.submenuWidth
        height: Math.min(subCol.implicitHeight + 12, menu.height - 8)
        Accessible.role: Accessible.PopupMenu
        Keys.onEscapePressed: menu.closeSub()
        Keys.onLeftPressed: menu.closeSub()
        Keys.onUpPressed: menu.subCurrent = menu.stepIn(menu.subEntries, menu.subCurrent < 0 ? 0 : menu.subCurrent, -1)
        Keys.onDownPressed: menu.subCurrent = menu.stepIn(menu.subEntries, menu.subCurrent, 1)
        Keys.onReturnPressed: menu.chooseSub(menu.subCurrent)
        Keys.onEnterPressed: menu.chooseSub(menu.subCurrent)
        Keys.onSpacePressed: menu.chooseSub(menu.subCurrent)
        // The pointer got here: the submenu stays, its entry stays lit, keys work here
        HoverHandler {
            onHoveredChanged: {
                if (!hovered || menu.subOf < 0) return
                subTimer.stop()
                menu.current = menu.subOf
                subCard.forceActiveFocus()
            }
        }

        // Taller than the window: it scrolls
        Flickable {
            id: subFlick
            x: 6; y: 6
            width: parent.width - 12 - (subBar.visible ? 12 : 0)
            height: parent.height - 12
            contentHeight: subCol.implicitHeight
            clip: contentHeight > height
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: subCol
                width: subFlick.width
                spacing: 2
                Repeater {
                    id: subRows
                    model: menu.subEntries
                    delegate: Item {
                        id: sub
                        required property var modelData
                        required property int index
                        readonly property bool usable: modelData.enabled !== false && !modelData.heading && !modelData.separator
                        readonly property bool lit: menu.subCurrent === index && usable
                        width: subCol.width
                        height: modelData.separator ? 9 : modelData.heading ? 24 : modelData.detail ? 40 : 30
                        Accessible.role: modelData.separator ? Accessible.Separator : modelData.heading ? Accessible.StaticText : Accessible.MenuItem
                        Accessible.name: modelData.heading || modelData.label || ""
                        Accessible.description: modelData.detail || ""
                        Rectangle {
                            visible: !!sub.modelData.separator
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width; height: 1; color: menu.t.divider
                        }
                        Text {
                            visible: !!sub.modelData.heading
                            x: 10; width: parent.width - 20
                            anchors.verticalCenter: parent.verticalCenter
                            text: sub.modelData.heading || ""
                            textFormat: Text.PlainText
                            elide: Text.ElideRight
                            color: menu.t.muted
                            font.family: menu.t.font; font.pixelSize: Theme.fs(11)
                        }
                        Rectangle {
                            id: subRow
                            visible: !sub.modelData.separator && !sub.modelData.heading
                            anchors.fill: parent
                            radius: menu.t.popRadius > 0 ? 5 : 0
                            readonly property bool strong: menu.t.appRadius === 0 || menu.t.style === "gel"
                            color: sub.lit ? (strong ? menu.t.cSelBg : menu.t.hover) : "transparent"
                            readonly property color ink: sub.lit && strong ? menu.t.cSelText
                                                       : (sub.modelData.danger ? menu.t.danger : menu.t.text)
                            readonly property color quiet: sub.lit && strong ? menu.t.cSelText : menu.t.muted
                            readonly property bool hasTile: !!sub.modelData.tile
                            // The icon in a small square tinted with the entry's colour
                            Rectangle {
                                id: tile
                                visible: subRow.hasTile
                                x: 8; anchors.verticalCenter: parent.verticalCenter
                                width: 26; height: 26
                                radius: menu.t.popRadius > 0 ? 4 : 0
                                readonly property var tint: menu.tint(sub.modelData.tile || "#64748B")
                                color: tint.bg
                                border.width: Qt.color(tint.ring).a > 0 ? 1 : 0
                                border.color: tint.ring
                                opacity: sub.usable ? 1 : 0.45
                                PathIcon {
                                    anchors.centerIn: parent
                                    size: 15; lineWidth: 2.2
                                    path: sub.modelData.icon || ""
                                    color: tile.tint.ink
                                }
                            }
                            PathIcon {
                                property bool upright: sub.modelData.upright === true
                                visible: !subRow.hasTile && !!sub.modelData.icon
                                x: 10; anchors.verticalCenter: parent.verticalCenter
                                size: 15; lineWidth: 2.2
                                path: sub.modelData.icon || ""
                                color: subRow.ink
                                opacity: sub.usable ? 1 : 0.45
                            }
                            Column {
                                x: subRow.hasTile ? 43 : (menu.subIcons ? 34 : 10)
                                width: parent.width - x - 8
                                anchors.verticalCenter: parent.verticalCenter
                                opacity: sub.usable ? 1 : 0.45
                                Text {
                                    width: parent.width
                                    text: sub.modelData.label || ""
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: subRow.ink
                                    font.family: menu.t.font; font.pixelSize: Theme.fs(sub.modelData.detail ? 12.5 : 13)
                                    font.weight: sub.modelData.detail ? Font.DemiBold : Font.Normal
                                }
                                Text {
                                    visible: !!sub.modelData.detail
                                    width: parent.width
                                    text: sub.modelData.detail || ""
                                    textFormat: Text.PlainText
                                    elide: Text.ElideRight
                                    color: subRow.quiet
                                    font.family: menu.t.font; font.pixelSize: Theme.fs(11)
                                }
                            }
                            MouseArea {
                                anchors.fill: parent; hoverEnabled: true
                                enabled: sub.usable
                                onEntered: { subTimer.stop(); menu.subCurrent = sub.index }
                                onClicked: menu.chooseSub(sub.index)
                            }
                        }
                    }
                }
            }
        }
        ScrollBar { id: subBar; flickable: subFlick; anchors.right: parent.right; anchors.rightMargin: 2; y: 6; height: parent.height - 12 }
    }
}
