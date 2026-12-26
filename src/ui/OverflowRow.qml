import QtQuick
import Zirah.Ui

// A toolbar's row where nothing disappears: buttons that don't fit go into
// More at the row's end, the last ones first, and More lists them from the
// window's CommandList (icon, label, keys, greyed or ticked as there).
//
//   OverflowRow {
//       commands: commands          // the window's CommandList
//       labels: toolbar.showLabels  // More says "More" when the row shows words
//       ToolButton { property string command: "search"; property int keep: 2; … }
//       ToolButton { property string command: "night"; … }
//   }
//
// A child with a `command` (an id of the list) may go into More; `keep`:
// higher goes later (default 0). Children without one always stay. The row
// is as wide as it's made; its height is its tallest child's.
Item {
    id: row
    property var commands: null
    property bool labels: false
    property real spacing: 4
    // More's dots and words: the toolbar's (a title bar's, when the row is in one)
    property color ink: t.toolText
    signal triggered(string id)          // a command chosen in More, when there's no CommandList
    default property alias items: holder.data
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool strong: t.appRadius === 0 || t.style === "gel"
    implicitHeight: Math.max(more.height, holder.childrenRect.height)
    implicitWidth: holder.childrenRect.width

    // Which children are in More now
    property var folded: []
    readonly property bool folding: folded.length > 0

    function foldable(item) { return item && typeof item.command === "string" && item.command !== "" }
    function wanted(item) { return folded.indexOf(item) >= 0 || item.visible }
    function relayout() {
        const kids = holder.children
        // Everything back first, then into More from the end until the rest fits
        const out = []
        const order = []
        for (let i = 0; i < kids.length; ++i) if (foldable(kids[i]) && wanted(kids[i])) order.push(i)
        order.sort((a, b) => ((kids[a].keep || 0) - (kids[b].keep || 0)) || (b - a))
        const widthOf = (skip) => {
            let w = 0, n = 0
            for (let i = 0; i < kids.length; ++i) {
                const k = kids[i]
                if (skip.indexOf(k) >= 0 || !wanted(k) || k.width <= 0) continue
                w += k.width; ++n
            }
            return w + Math.max(0, n - 1) * spacing
        }
        // (More needs room too once it shows)
        let n = 0
        while (n < order.length && widthOf(out) + (out.length > 0 ? more.width + spacing : 0) > row.width) out.push(kids[order[n++]])
        if (out.length !== folded.length || out.some(k => folded.indexOf(k) < 0)) folded = out
        // Lay out what stays, in order
        let x = 0
        for (let i = 0; i < kids.length; ++i) {
            const k = kids[i]
            if (out.indexOf(k) >= 0 || !k.visible) continue
            k.x = x
            k.y = Math.round((row.height - k.height) / 2)
            x += k.width + spacing
        }
        more.x = Math.min(x, row.width - more.width)
    }
    function soon() { Qt.callLater(relayout) }
    onWidthChanged: soon()
    onHeightChanged: soon()
    Component.onCompleted: soon()

    property var heard: []
    Item {
        id: holder
        anchors.fill: parent
        onChildrenChanged: {
            for (let i = 0; i < children.length; ++i) {
                const k = children[i]
                if (row.heard.indexOf(k) >= 0) continue
                row.heard.push(k)
                k.widthChanged.connect(row.soon)
                k.visibleChanged.connect(row.soon)
                // In More, a child is hidden here; its own `visible` comes back when it fits again
                if (row.foldable(k)) hide.createObject(row, { item: k })
            }
            row.soon()
        }
    }
    Component {
        id: hide
        Binding {
            // (its own `item`: Binding.target has no change signal to bind `when` to)
            property Item item: null
            target: item
            property: "visible"
            value: false
            when: row.folded.indexOf(item) >= 0
            restoreMode: Binding.RestoreBindingOrValue
        }
    }

    // More: three dots in a row (and "More" when the row shows words)
    Rectangle {
        id: more
        visible: row.folding
        y: Math.round((row.height - height) / 2)
        width: moreRow.width + 14; height: Math.max(26, moreRow.height + 6)
        radius: row.t.appRadius > 0 ? 6 : 0
        readonly property bool open: !!row.menu && row.menu.visible
        color: open ? (row.strong ? row.t.cSelBg : row.c.hover) : (moreMouse.containsMouse ? row.c.hover : "transparent")
        readonly property color ink: open && row.strong ? row.t.cSelText : row.ink
        Accessible.role: Accessible.ButtonMenu
        Accessible.name: qsTr("More")
        Row {
            id: moreRow
            anchors.centerIn: parent
            spacing: 4
            PathIcon {
                anchors.verticalCenter: parent.verticalCenter
                size: 16; lineWidth: 3
                path: "M5 12h.01 M12 12h.01 M19 12h.01"
                color: more.ink
            }
            Text {
                visible: row.labels
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("More")
                color: more.ink
                font.family: row.t.font; font.pixelSize: Theme.fs(11)
            }
            PathIcon {
                anchors.verticalCenter: parent.verticalCenter
                size: 10; lineWidth: 3
                path: "M5 9l7 7 7-7"
                color: more.ink
            }
        }
        MouseArea {
            id: moreMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: row.openMore(false)
        }
        HoverTip { target: moreMouse; hovered: moreMouse.containsMouse && !row.labels && !more.open; text: qsTr("More") }
    }

    // ---- More's list: the window's own entries for what's folded ----
    property ContextMenu menu: null
    function moreEntries() {
        const all = commands ? commands.collect(true).entries : []
        const list = []
        const kids = holder.children
        for (let i = 0; i < kids.length; ++i) {
            const k = kids[i]
            if (folded.indexOf(k) < 0) continue
            const e = all.find(x => x && x.id === k.command)
            list.push(e ? { id: e.id, label: e.label, shortcut: e.shortcut, enabled: e.enabled, checked: e.checked,
                            icon: e.icon || k.icon || "", upright: e.icon ? e.upright === true : k.upright === true, submenu: e.submenu }
                        : { id: k.command, label: k.text || k.tip || k.command, icon: k.icon || "", upright: k.upright === true })
        }
        return list
    }
    function openMore(fromKeyboard) {
        const w = row.Window.window
        if (!w || !w.contentItem) return
        if (!menu) {
            menu = menuComponent.createObject(w.contentItem)
            menu.chosen.connect((id) => { if (row.commands) row.commands.run(id); else row.triggered(id) })
        }
        if (menu.visible) { menu.close(); return }
        const p = more.mapToItem(null, 0, more.height + 4)
        menu.passThrough = more
        menu.openAt(p.x, p.y, moreEntries(), fromKeyboard)
    }
    Component { id: menuComponent; ContextMenu {} }
}
