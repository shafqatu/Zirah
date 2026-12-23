import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// The top bar's items in three zones, from where reading starts: start,
// middle and end (Shell.topBar.layout, the person's order; BarItems.qml
// names them). The middle is centred on the screen; if it would touch
// another item it slides toward the end until it doesn't. Status items next
// to each other are drawn by one StatusArea, so they group as they always
// did (barmodel.js). TopBar.qml draws the bar with it; ArrangeBar.qml a copy
// to arrange (arrange: every item on its own, outlined, with a picture where
// it shows nothing now). The canvas board "TopBarYourWay" (21 Dec 2026).
Item {
    id: zones
    property var layout: Shell.topBar.layout || BarItems.preset("own")
    property int level: 0
    property bool arrange: false
    // Arranging: the item being dragged (faint in its place), the item chosen
    // with the keyboard (a ring), and where a drop would land ({ zone, index })
    property string lifted: ""
    property string picked: ""
    property var hot: null
    // A maximized window shares the bar's row (TopBar.qml): its own menu
    // button stands for the app's name there, which goes, and counts 0 wide
    // at every level (plan; never its size as it is now)
    property bool hideApp: false
    // The bar's own items in its » menu, with no room even at its tightest
    // (TopBar.movedOff): they keep their place, 0 wide and unseen
    property var movedOff: []
    signal act(string action, Item from)
    readonly property var t: Theme.t
    readonly property var sz: probe.sz
    readonly property var pal: probe.pal
    readonly property var onBarIds: BarItems.all(layout)
    readonly property real gap: arrange ? 6 : 4
    // Each piece has half the gap on either side instead of the rows' spacing:
    // a piece with nothing to show is 0 wide but never hidden, because the
    // lights and the keyboard work out their width from their own visibility
    // (width: visible ? … : 0), which a hidden piece would take from them for good
    readonly property real pad: gap / 2
    readonly property bool mono: t.style === "mono"
    // The middle zone's box, for its label while arranging (ArrangeBar.qml)
    readonly property rect middleBox: Qt.rect(midRow.x + pad, 0, midRow.width - 2 * pad, height)
    // While arranging on a narrow screen every item shows and an empty middle
    // has no room left on the bar: its label below the bar takes drops instead
    readonly property bool middleSqueezed: midRow.squeezed
    // How far the start's items reach, the app's name left out, and how far
    // in from the other end the end's items begin: a maximized window's title
    // bar goes between (TopBar.qml, Shell.setBarRoom); and whether anything
    // is in the middle, where it would go
    readonly property real startReach: {
        const changed = [zones.layout, startRow.implicitWidth, startRow.x]
        let w = startRow.x
        for (let i = 0; i < startRep.count; ++i) { const p = startRep.itemAt(i); if (p && p.first !== "app") w += p.width }
        return w
    }
    readonly property real endReach: width - endRow.x
    readonly property bool middleUsed: midRep.count > 0
    readonly property bool square: t.style === "unix" || t.style === "gray" || mono
    // (only for the sizes and colours of the status items)
    StatusArea { id: probe; order: []; measureOnly: true; visible: false }

    // A zone's pieces: status items side by side are one piece
    function pieces(ids) {
        const out = []
        for (const id of ids || []) {
            const status = BarItems.statusIds.indexOf(id) >= 0
            const last = out.length ? out[out.length - 1] : null
            if (status && !arrange && last && last.status) last.ids.push(id)
            else out.push({ status: status, ids: [id] })
        }
        return out
    }

    // Pieces made and gone, so the sums below are made again with the new ones
    property int built: 0
    // What the bar plans with (TopBar.qml), at each of its levels: everything
    // but the status items, which it measures at each level itself. Made only
    // of the pieces' plans, never of what they show now, so the bar's choice
    // can't feed back on itself (BarSlot.plan); items in » still count.
    readonly property var plans: {
        const changed = [zones.layout, zones.built]
        const out = []
        for (let l = 0; l < 4; ++l) {
            let w = 14
            for (const r of [startRep, midRep, endRep]) {
                let n = 0
                for (let i = 0; i < r.count; ++i) {
                    const p = r.itemAt(i)
                    if (!p || (!p.status && p.plan[l] <= 0)) continue
                    if (!p.status) w += p.plan[l]
                    ++n
                }
                if (n > 1) w += (n - 1) * gap
            }
            out.push(w + (midRep.count > 0 ? 24 : 12))
        }
        return out
    }
    // How many status pieces there are (the bar leaves a little room between them)
    readonly property int segments: {
        const changed = [zones.layout, zones.built]
        let n = 0
        for (const r of [startRep, midRep, endRep]) for (let i = 0; i < r.count; ++i) { const p = r.itemAt(i); if (p && p.status) ++n }
        return n
    }
    // The bar's own items that may go into » when even the tightest level has
    // no room (TopBar.movedOff), in the order they go: by kind
    // (BarItems.moveOrder), then the one nearest the middle first. w: the room
    // each leaves at that level.
    readonly property var movable: {
        const changed = [zones.layout, zones.built]
        const out = []
        for (const [zone, r] of [["start", startRep], ["middle", midRep], ["end", endRep]])
            for (let i = 0; i < r.count; ++i) {
                const p = r.itemAt(i)
                if (!p || p.status) continue
                const rank = BarItems.moveRank(p.first)
                if (rank < 0 || p.plan[3] <= 0) continue
                const inner = zone === "middle" ? 2 : zone === "start" ? i / r.count : (r.count - 1 - i) / r.count
                out.push({ id: p.first, w: p.plan[3] + gap, rank: rank, inner: inner })
            }
        out.sort((a, b) => a.rank - b.rank || b.inner - a.inner)
        return out
    }

    // Which zone a point along the bar is in, and the item there ("" between)
    function zoneAt(x) {
        const midL = midRow.x + pad - (arrange ? 0 : 6), midR = midRow.x + midRow.width - pad + (arrange ? 0 : 6)
        if (!midRow.squeezed && x >= midL && x <= midR) return "middle"
        return x < midRow.x + midRow.width / 2 ? "start" : "end"
    }
    function piecesOf(zone) {
        const r = zone === "start" ? startRep : zone === "middle" ? midRep : endRep
        const out = []
        for (let i = 0; i < r.count; ++i) { const p = r.itemAt(i); if (p) out.push(p) }
        return out
    }
    function itemAt(x, y) {
        for (const zone of ["start", "middle", "end"])
            for (const p of piecesOf(zone)) {
                if (!p.shown || p.off) continue
                const q = p.mapToItem(zones, 0, 0)
                if (x < q.x || x >= q.x + p.width || y < 0 || y >= zones.height) continue
                // (status items side by side are one piece: which of them)
                if (p.status && p.content && !arrange) return p.content.itemAt(x - p.content.mapToItem(zones, 0, 0).x) || p.first
                return p.first
            }
        return ""
    }
    function pieceOf(id) {
        for (const zone of ["start", "middle", "end"])
            for (const p of piecesOf(zone)) if (p.modelData.ids.indexOf(id) >= 0) return p
        return null
    }
    function rectOf(id) {
        const p = pieceOf(id)
        if (!p || !p.shown || p.off) return null
        const q = p.mapToItem(zones, 0, 0)
        return Qt.rect(q.x + pad, q.y, p.width - 2 * pad, p.height)
    }
    // Where a drop at x would land: the zone, and the place among the others there
    function dropAt(x) {
        const zone = zoneAt(x)
        let index = 0
        for (const p of piecesOf(zone)) {
            if (p.first === lifted || !p.shown) continue
            const q = p.mapToItem(zones, 0, 0)
            if (q.x + p.width / 2 < x) ++index
        }
        if (zone === "start") index = Math.max(1, index)
        if (zone === "end") index = Math.min(index, Math.max(0, (layout.end || []).filter(k => k !== lifted).length - 1))
        return { zone: zone, index: index }
    }

    component Piece: Item {
        id: piece
        required property var modelData
        required property int index
        property string zone: ""
        readonly property string first: modelData.ids[0]
        readonly property bool status: modelData.status
        readonly property Item content: loader.item
        readonly property real realWidth: content ? content.implicitWidth : 0
        readonly property bool empty: realWidth <= 0
        // (the app's name while a window shares the row: 0 at every level, never in »)
        readonly property var plan: status || !content || hidden ? [0, 0, 0, 0] : content.plan
        readonly property bool isPinned: BarItems.pinned.indexOf(first) >= 0
        readonly property bool isLocked: !isPinned && BarItems.staysOn.indexOf(first) >= 0
        // In the bar's » menu: 0 wide and unseen, but still made, so it plans as
        // before (never hidden: see pad above)
        readonly property bool off: zones.movedOff.indexOf(first) >= 0
        // Arranging: in the real bar's » menu now (a » on it)
        readonly property bool inMore: zones.arrange && BarItems.movedOff.indexOf(first) >= 0
        readonly property real inner: zones.arrange ? Math.max(realWidth, empty ? pic.implicitWidth : 0) + 8 : realWidth
        readonly property bool hidden: zones.hideApp && first === "app" && !zones.arrange
        readonly property bool shown: inner > 0 && !hidden
        width: shown && !off ? inner + 2 * zones.pad : 0
        height: zones.height
        visible: !hidden
        opacity: off ? 0 : zones.arrange && zones.lifted === first ? 0.3 : 1
        enabled: !off

        Loader {
            id: loader
            x: zones.pad + (zones.arrange ? 4 : 0)
            anchors.verticalCenter: parent.verticalCenter
            sourceComponent: piece.status ? statusPiece : slotPiece
            opacity: zones.arrange && piece.empty ? 0 : 1
        }
        Component {
            id: statusPiece
            StatusArea {
                id: statusArea
                order: piece.modelData.ids
                level: zones.level
                forceMore: zones.movedOff.length > 0
                onAct: (action) => zones.act(action, statusArea)
            }
        }
        Component {
            id: slotPiece
            BarSlot {
                item: piece.first
                sz: zones.sz
                pal: zones.pal
                level: zones.level
                arrange: zones.arrange
                onAct: (action, from) => zones.act(action, from)
            }
        }
        // Arranging: a picture where it shows nothing now, a dashed outline,
        // and a pin (stays at its end) or a lock (stays on the bar)
        BarPicture {
            id: pic
            anchors.centerIn: parent
            visible: zones.arrange && piece.empty
            item: piece.first
            sz: zones.sz
            faint: true
        }
        Shape {
            visible: zones.arrange
            anchors.fill: parent
            anchors.topMargin: 2; anchors.bottomMargin: 2
            anchors.leftMargin: zones.pad; anchors.rightMargin: zones.pad
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: zones.picked === piece.first ? (zones.mono ? zones.t.barText : Theme.c.accent)
                           : Qt.alpha(zones.t.barText, zones.mono ? 1 : 0.45)
                strokeWidth: zones.picked === piece.first ? 2 : 1.2
                strokeStyle: zones.picked === piece.first ? ShapePath.SolidLine : ShapePath.DashLine
                dashPattern: [3, 2.5]
                fillColor: zones.picked === piece.first && !zones.mono ? Qt.alpha(Theme.c.accent, 0.12) : "transparent"
                PathRectangle {
                    x: 0.5; y: 0.5
                    width: piece.inner - 1; height: piece.height - 5
                    radius: zones.square ? 0 : 6
                }
            }
        }
        Rectangle {
            visible: zones.arrange && (piece.isPinned || piece.isLocked || piece.inMore)
            anchors { right: parent.right; rightMargin: zones.pad - 4; bottom: parent.bottom; bottomMargin: -5 }
            width: 15; height: 15
            radius: zones.square ? 2 : 7.5
            color: zones.mono ? "#FFFFFF" : zones.t.popSolid
            border.width: 1
            border.color: zones.mono ? "#000000" : Qt.alpha(zones.t.text, 0.3)
            PathIcon {
                anchors.centerIn: parent
                size: 10
                lineWidth: 2.4
                color: zones.t.text
                path: piece.inMore ? "M6.5 7l5 5-5 5 M12.5 7l5 5-5 5" : BarItems.icons[piece.isPinned ? "pin" : "lock"]
            }
        }
    }

    Row {
        id: startRow
        x: 6 - zones.pad
        height: zones.height
        Repeater { id: startRep; onItemAdded: ++zones.built; onItemRemoved: ++zones.built; model: zones.pieces(zones.layout.start); delegate: Piece { zone: "start" } }
    }
    Row {
        id: endRow
        x: zones.width - 8 - width + zones.pad
        height: zones.height
        Repeater { id: endRep; onItemAdded: ++zones.built; onItemRemoved: ++zones.built; model: zones.pieces(zones.layout.end); delegate: Piece { zone: "end" } }
    }
    // The middle, centred; toward the end if it would touch the start's items.
    // While arranging an empty middle is a box to drop into.
    Row {
        id: midRow
        readonly property bool empty: zones.arrange && midRep.count === 0
        readonly property real want: empty ? 120 + 2 * zones.pad : implicitWidth
        // (each row's ends are half a gap past what it shows)
        readonly property real lo: startRow.x + startRow.width + 12 - 2 * zones.pad
        readonly property real hi: endRow.x - 12 - want + 2 * zones.pad
        readonly property bool squeezed: empty && hi < lo
        width: squeezed ? 0 : want
        height: zones.height
        x: Math.round(Math.max(lo, Math.min(hi, (zones.width - want) / 2)))
        Repeater { id: midRep; onItemAdded: ++zones.built; onItemRemoved: ++zones.built; model: zones.pieces(zones.layout.middle); delegate: Piece { zone: "middle" } }
    }
    Shape {
        visible: zones.arrange
        x: zones.middleBox.x - 3; width: zones.middleBox.width + 6
        height: zones.height
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            readonly property bool lit: zones.hot !== null && zones.hot.zone === "middle"
            strokeColor: lit ? (zones.mono ? zones.t.barText : Theme.c.accent) : Qt.alpha(zones.t.barText, zones.mono ? 1 : 0.35)
            strokeWidth: lit ? 2 : 1.4
            strokeStyle: lit ? ShapePath.SolidLine : ShapePath.DashLine
            dashPattern: [4, 3]
            fillColor: lit && !zones.mono ? Qt.alpha(Theme.c.accent, 0.14) : (zones.mono ? "transparent" : Qt.alpha(zones.t.barText, 0.05))
            PathRectangle { x: 1; y: 1; width: zones.middleBox.width + 4; height: zones.height - 2; radius: zones.square ? 0 : 8 }
        }
    }
    // Where a dragged item would land: a line in the accent between two items
    Rectangle {
        id: marker
        readonly property var at: {
            if (!zones.arrange || zones.hot === null) return null
            const list = zones.piecesOf(zones.hot.zone).filter(p => p.first !== zones.lifted && p.shown)
            if (list.length === 0) return zones.hot.zone === "middle" && !midRow.squeezed ? Qt.point(midRow.x + midRow.width / 2, 0) : null
            const i = Math.min(zones.hot.index, list.length)
            const ref = i < list.length ? list[i] : list[list.length - 1]
            const q = ref.mapToItem(zones, 0, 0)
            // (between two pieces, where their half gaps meet)
            return Qt.point(i < list.length ? q.x : q.x + ref.width, 0)
        }
        visible: at !== null
        x: at ? at.x - width / 2 : 0
        y: 3
        width: 3; height: zones.height - 6
        radius: zones.square ? 0 : 1.5
        color: zones.mono ? zones.t.barText : Theme.c.accent
    }
}
