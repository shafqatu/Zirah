import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell
import "DockOrder.js" as Order

// The dock: pinned and running apps, then the Trash, along the bottom edge or
// down the left or right edge (Shell.dockPosition). It slides away when a
// window covers it and comes back when the pointer touches that edge. An app
// dragged along it goes where it's let go (DockOrder.js).
Window {
    id: win
    visible: false
    // (its side is where it is on the screen: Layer doesn't swap it in a language read from the right)
    property bool keepSides: true
    color: "transparent"
    flags: Qt.FramelessWindowHint
    readonly property var t: Theme.t
    readonly property string edge: Shell.dockPosition
    readonly property bool vertical: edge !== "bottom"
    property var overlay: null          // Overlay.qml: the app menu opens there (the dock's surface is too small)
    // Where the dock's surface sits on the screen (as report() places it)
    function screenPoint(x, y) {
        if (!vertical) return { x: Math.round((screenW - win.width) / 2) + x, y: screenH - win.height + y }
        const top = Shell.barHeight + Math.round((screenH - Shell.barHeight - win.height) / 2)
        return { x: (edge === "left" ? 0 : screenW - win.width) + x, y: top + y }
    }
    // Where a tile is on the screen, for the professor's ring (GuideHost.qml): an
    // app's id, "trash" or "all". Null when the app isn't in the dock.
    function guideItem(what) {
        if (what === "trash") return trashItem
        if (what === "all") return allItem
        const i = win.shownItems.findIndex(a => a.id === what)
        return i >= 0 ? tiles.itemAt(i) : null
    }
    function guideRect(what) {
        const item = guideItem(what)
        if (!item) return null
        // (all of it: a dock along the bottom is turned round in Urdu or Pashto, its corner 0,0 at the right)
        const p = item.mapToItem(null, 0, 0, item.width, item.height), at = win.screenPoint(p.x, p.y)
        return Qt.rect(Math.round(at.x), Math.round(at.y), Math.round(p.width), Math.round(p.height))
    }
    property bool dropping: false       // an app is being dragged over the Trash
    // Control Panel › Desktop & Dock: the tiles' size (46 at the middle of the
    // slider), and everything else in proportion: the plate around them (64),
    // each app's length along the dock (56), how much a tile grows (14)
    readonly property var prefs: Shell.prefs
    readonly property int tile: 34 + Math.round((prefs["dock.size"] ?? 50) * 0.24)
    // The plate around the tiles: thinner with them when the dock must shrink
    // them (no wide empty plate around small tiles)
    readonly property int plateSize: Math.round((crowded ? restTile : tile) * 64 / 46)
    readonly property int cell: tile + 10
    readonly property int grow: Math.round(tile * 14 / 46)
    readonly property int band: plateSize + 8          // the plate and its margin from the edge
    readonly property string hideMode: prefs["dock.hide"] || "big"   // never, big (when a window covers it), always
    // Across the dock: 64 of plate, 8 of margin, and room for the names
    // (above the tiles at the bottom, beside them on a side).
    // (and room for a tile grown past a thin plate)
    readonly property int depth: Math.max(plateSize, tile + grow + 10) + (vertical ? 168 : 48)
    property bool shown: true
    property bool held: false           // the professor shows something in it (GuideHost.qml): it stays up
    onHeldChanged: if (held) shown = true
    property bool pointerInside: false
    // Along the dock: a slot per app, one for All apps and one for the Trash
    // (the tile and 12 around it), the separator, the plate's margins, and
    // room for the magnification. The window keeps its size while the pointer moves over
    // it: a resize rebuilds the content (remount()), which would cancel a
    // press, so a click or a drag starting as the tiles grow would be lost.
    readonly property int slots: shownItems.length + 2
    readonly property int sepLength: 11
    function restLengthFor(t) { return slots * (t + 12) + sepLength }
    // The longest the dock can be: the screen's width, or its height below the top bar
    readonly property int availLength: Math.max(200, (vertical ? screenH - Shell.barHeight : screenW) - 16)
    readonly property int roomyLength: restLengthFor(tile) + 24 + Math.ceil(2.4 * grow) + 32
    // More apps than fit at the chosen size: as on a Mac, the tiles shrink
    // until all fit, and grow back to full size and more near the pointer
    readonly property bool crowded: roomyLength > availLength
    readonly property int restTile: crowded ? Math.max(14, Math.floor((availLength - 24 - 32 - sepLength) / slots) - 12) : tile
    readonly property int growBy: crowded ? Math.max(grow, tile + grow - restTile) : grow
    readonly property int restLength: restLengthFor(restTile)
    readonly property int plateLength: restLength + 24
    readonly property int dockLength: crowded ? availLength : roomyLength
    width: vertical ? depth : Math.max(120, dockLength)
    height: vertical ? Math.max(120, dockLength) : depth

    // The magnification. Each slot grows by how near its middle (at rest) is
    // to the pointer; the slots then sit so that the point under the pointer
    // stays under it (what's under the pointer is what a click gets), and a
    // dock that would outgrow its window is squeezed to fit.
    readonly property bool magnifyOn: !Theme.reduceMotion && prefs["dock.magnify"] !== false
    property real lastPointer: -1       // along the dock, kept while the tiles shrink back
    readonly property real pointerAlong: pointer.hovered ? (vertical ? pointer.point.position.y - slab.y : pointer.point.position.x - slab.x) : -1
    onPointerAlongChanged: if (pointerAlong >= 0) lastPointer = pointerAlong
    property real lift: pointer.hovered && magnifyOn && dragId === "" ? 1 : 0   // (a dragged app needs the tiles to keep still)
    Behavior on lift { NumberAnimation { duration: Theme.durFast; easing.type: Easing.OutCubic } }
    readonly property var layout: {
        const n = shownItems.length
        // The tiles in the order they stand in (another one while an app is
        // dragged), then All apps (n), the separator (n + 1) and the Trash (n + 2)
        const seq = Order.order(n, dragFrom, dragPlace).concat([n, n + 1, n + 2])
        const rest = seq.map(i => i === n + 1 ? sepLength : restTile + 12)
        const restTotal = rest.reduce((a, b) => a + b, 0)
        const restStart = (dockLength - restTotal) / 2
        const reach = Math.max(110 * tile / 46, 3.2 * (restTile + 12))
        const q = lastPointer, h = lift
        const extra = []
        let at = restStart
        for (let k = 0; k < rest.length; ++k) {
            const mid = at + rest[k] / 2
            at += rest[k]
            let b = 0
            if (seq[k] !== n + 1 && q >= 0 && h > 0) {
                const u = Math.abs(q - mid) / reach
                if (u < 1) b = (1 + Math.cos(Math.PI * u)) / 2
            }
            extra.push(growBy * h * b)
        }
        const grown = extra.reduce((a, b) => a + b, 0)
        const room = dockLength - 40
        const squeeze = restTotal + grown > room ? Math.max(0.2, (room - grown) / restTotal) : 1
        const len = rest.map((r, k) => r * squeeze + extra[k])
        const total = len.reduce((a, b) => a + b, 0)
        let start = (dockLength - total) / 2
        if (q >= 0 && h > 0) {
            const fixed = Math.min(Math.max(q, restStart), restStart + restTotal - 0.01)
            let rs = restStart, ms = 0, j = 0
            while (j < rest.length - 1 && rs + rest[j] <= fixed) { rs += rest[j]; ms += len[j]; ++j }
            start = fixed - (ms + (fixed - rs) / rest[j] * len[j])
            const lo = 20, hi = dockLength - 20 - total
            start = hi >= lo ? Math.min(Math.max(start, lo), hi) : (dockLength - total) / 2
        }
        // Back to each tile's own number, wherever it stands
        const pos = [], size = []
        let p = start
        for (let k = 0; k < seq.length; ++k) {
            if (seq[k] >= 0) { pos[seq[k]] = p; size[seq[k]] = len[k] }
            p += len[k]
        }
        return { pos: pos, len: size, start: start, total: total }
    }

    // Re-arranging: an app held over the dock opens a place among the kept
    // ones, the others make room, and letting go puts it there. One from the
    // launcher, or one that's only open, is kept in the dock from then on.
    property string dragId: ""          // the app being dragged (over the dock, or picked up in it)
    property int dragPlace: -1          // where it would go; -1: nowhere, letting go changes nothing
    property bool ownDrag: false        // it was picked up in the dock
    property bool letGo: false          // dropped here: it takes effect once the drag is over (dragOver())
    readonly property int keptCount: shownItems.filter(a => a.pinned).length
    readonly property int dragFrom: dragId === "" ? -1 : shownItems.findIndex(a => a.id === dragId)
    function dragStarted(id) { dragId = id; dragPlace = -1; ownDrag = true; letGo = false }
    function dragAt(id, x, y) {
        if (id === "" || letGo) return
        dragId = id
        dragPlace = Order.placeAt(vertical ? y : x, dockLength, restTile + 12, sepLength, shownItems.length, keptCount, dragFrom, ownDrag)
    }
    function dragLeft() {
        if (letGo) return
        dragPlace = -1
        if (!ownDrag) dragId = ""
    }
    // The drag has ended, here or anywhere else. Only now may the tiles be made
    // anew: the one being dragged is what the drag comes from.
    function dragOver() {
        const id = dragId, place = letGo ? dragPlace : -1
        const saved = Array.from(Shell.pinned)
        ownDrag = false; letGo = false; dragPlace = -1; dragId = ""
        if (id !== "" && place >= 0) Shell.pinned = Order.reordered(saved, saved.map(p => Shell.app(p).id || ""), id, place)
        syncItems()
    }

    function anchorsFor(e) { return e === "left" ? Layer.AnchorLeft : (e === "right" ? Layer.AnchorRight : Layer.AnchorBottom) }
    Component.onCompleted: {
        syncItems()
        Layer.setup(win, Layer.Top, anchorsFor(edge), 0, Layer.KeyboardNone, "zirah-dock")
        updateInput()
        visible = true
    }
    onEdgeChanged: {
        Layer.setup(win, Layer.Top, anchorsFor(edge), 0, Layer.KeyboardNone, "zirah-dock")
        shown = true
        updateInput(); report(); remount()
    }

    // An app can be kept in the dock a moment before the list of apps knows it
    // (Lockers writes its entry, then pins it). Shell.app() says nothing when
    // that list changes, so the dock counts the changes and looks again.
    property int appsRead: 0
    Connections { target: Shell; function onAppsChanged() { win.appsRead++ } }

    // Items: pinned apps first (in the saved order), then running apps that aren't pinned.
    readonly property var items: {
        if (win.appsRead < 0) return []     // (never: but only a value that's used is followed)
        const byApp = {}
        for (const w of Shell.windows) {
            if (!byApp[w.app]) byApp[w.app] = []
            byApp[w.app].push(w)
        }
        const out = []
        for (const id of Shell.pinned) {
            const a = Shell.app(id)
            if (a.id === undefined) continue
            out.push({ id: a.id, name: a.name, icon: a.icon, windows: byApp[a.id] || [], pinned: true, boxLetter: a.boxLetter || "", boxHue: a.boxHue || "" })
            delete byApp[a.id]
        }
        // Apps open but not kept in the dock, unless Desktop & Dock says not to
        if (win.prefs["dock.running"] !== false) for (const id in byApp) {
            const a = Shell.app(id)
            const w0 = byApp[id][0]
            out.push({ id: id, name: a.name || w0.name, icon: a.icon || w0.icon, windows: byApp[id], pinned: false, boxLetter: a.boxLetter || "", boxHue: a.boxHue || "" })
        }
        // Apps working without a window that show progress (Downloads in the background)
        const progress = AppProgress.entries
        for (const id in progress) {
            const e = progress[id]
            if (!e.progressVisible && !e.countVisible) continue
            if (out.some(o => o.id === id)) continue
            const a = Shell.app(id)
            if (a.id === undefined) continue
            out.push({ id: a.id, name: a.name, icon: a.icon, windows: [], pinned: false })
        }
        return out
    }
    // What the tiles are made from. Shell.windows changes with every window's
    // move, resize and title, which the dock doesn't show; a new list would
    // rebuild every tile. So the tiles get a new list only when what they use
    // changed: the apps, their names and icons, and each window's id and focus
    // (DockItem's click). The windows' other fields here may be out of date.
    property var shownItems: []
    property string shownKey: ""
    function syncItems() {
        if (ownDrag) return             // dragOver() does it
        const key = JSON.stringify(items.map(a => [a.id, a.name, a.icon, a.pinned, a.boxLetter || "", a.boxHue || "",
                                                    a.windows.map(w => [w.id, w.focused])]))
        if (key === shownKey) return
        shownKey = key
        shownItems = items
    }
    onItemsChanged: syncItems()

    // Hide when a window covers the dock's box (or always, or never: Control
    // Panel › Desktop & Dock), unless the pointer is on it.
    Timer {
        id: hideTimer
        interval: win.hideMode === "always" ? 700 : 350
        running: win.hideMode !== "never" && (win.hideMode === "always" || Shell.dockCovered)
                 && !win.pointerInside && !win.held && win.shown && Shell.openPanel !== "launcher"
                 && !dropArea.containsDrag && !win.dropping
        onTriggered: win.shown = false
    }
    onHideModeChanged: if (hideMode === "never") shown = true
    onPointerInsideChanged: if (pointerInside) shown = true
    Connections {
        target: Shell
        function onDockCoveredChanged() { if (!Shell.dockCovered && win.hideMode !== "always") win.shown = true }
        // The launcher brings the dock back, so an app can be dragged to its Trash
        function onOpenPanelChanged() { if (Shell.openPanel === "launcher") win.shown = true }
    }
    // Tell the shell where the dock is, so it knows when windows cover it.
    function report() {
        if (!vertical) { Shell.setDockRect(Math.round((screenW - plateLength) / 2), screenH - band, plateLength, plateSize); return }
        // Centred in the space below the top bar
        const top = Shell.barHeight + Math.round((screenH - Shell.barHeight - plateLength) / 2)
        Shell.setDockRect(edge === "left" ? 8 : screenW - band, top, plateSize, plateLength)
    }
    onWidthChanged: { report(); updateInput(); remount() }
    onHeightChanged: { report(); updateInput(); remount() }
    // See Popup.qml: rebuild the content after a resize of the shown window.
    function remount() {
        if (!visible || width <= 1) return
        const parentItem = slab.parent
        slab.parent = null
        slab.parent = parentItem
    }
    Component.onDestruction: Shell.setDockRect(0, 0, 0, 0)
    // Pointer input only on the plate (or the whole strip while hidden), so
    // the transparent label area above it doesn't block clicks on windows.
    function updateInput() {
        // The plate (and a tile grown past it), or a strip along the screen's edge while hidden
        const band = win.shown ? Math.max(win.band, win.tile + win.grow + 24) : 3
        // (Layer turns a rect round with a window read from the right; a side
        // dock's picture isn't turned, so its rect goes in turned already)
        const side = (x) => Say.rightToLeft ? win.width - x - band : x
        if (edge === "left") Layer.setInputRect(win, side(0), 0, band, win.height)
        else if (edge === "right") Layer.setInputRect(win, side(win.width - band), 0, band, win.height)
        else Layer.setInputRect(win, 0, win.depth - band, win.width, band)
    }
    onShownChanged: updateInput()

    // Screen is an attached property, so watch it through bindings rather
    // than a Connections target (which would resolve to null).
    readonly property real screenW: Screen.width
    readonly property real screenH: Screen.height
    onScreenWChanged: report()
    onScreenHChanged: report()

    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }
    // Pointer tracking for the magnification and the show/hide logic. A hover
    // handler on the parent sees the pointer over every item, including the
    // ones whose mouse areas take the hover themselves.
    Item {
        id: stage
        anchors.fill: parent
        // In a language read from the right a dock down a side stays on the
        // side the person chose (keepSides), so its picture isn't turned round
        // either: turned, it stood at the window's far side, a dock's width
        // into the screen (13 Dec 2026). Along the bottom it's turned with the
        // rest: the apps start from the right.
        property bool upright: win.vertical
        HoverHandler { id: pointer; onHoveredChanged: win.pointerInside = hovered }
        // A drag reaching the dock's edge brings it back, like the pointer does;
        // along the tiles it finds the app its new place. (The Trash's own area
        // lies on top of this one.)
        DropArea {
            id: dropArea
            anchors.fill: parent
            keys: ["application/x-zirah-app"]
            property string appId: ""
            onEntered: (drag) => {
                win.shown = true
                appId = drag.getDataAsString("application/x-zirah-app")
                win.dragAt(appId, drag.x, drag.y)
            }
            onPositionChanged: (drag) => win.dragAt(appId, drag.x, drag.y)
            onExited: win.dragLeft()
            onDropped: (drop) => {
                drop.accept(Qt.MoveAction)
                win.letGo = true
                if (!win.ownDrag) Qt.callLater(win.dragOver)    // (the dock's own: when its tile says so)
            }
        }
        Item {
            id: slab
            opacity: win.width > 1 && win.height > 1 ? 1 : 0   // see Popup.qml
            width: win.width; height: win.height   // not parent.width: remount() unparents it briefly
            // Hidden: slid off past the edge
            x: win.shown ? 0 : (win.edge === "left" ? -win.width : (win.edge === "right" ? win.width : 0))
            y: win.shown || win.vertical ? 0 : win.depth
            Behavior on x { NumberAnimation { duration: Theme.durSlow; easing.type: Easing.OutCubic } }
            Behavior on y { NumberAnimation { duration: Theme.durSlow; easing.type: Easing.OutCubic } }

            // The plate follows the tiles as they grow, inside the fixed window
            Glass {
                id: plate
                kind: "dock"
                x: win.edge === "left" ? 8 : (win.edge === "right" ? parent.width - win.band : win.layout.start - 11)
                y: win.vertical ? win.layout.start - 11 : parent.height - win.band
                width: win.vertical ? win.plateSize : win.layout.total + 22
                height: win.vertical ? win.layout.total + 22 : win.plateSize
                Behavior on x { enabled: win.dragId !== ""; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
                Behavior on y { enabled: win.dragId !== ""; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
                Behavior on width { enabled: win.dragId !== ""; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
                Behavior on height { enabled: win.dragId !== ""; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
            }
            Item {
                id: strip
                // Across the dock: where the tiles stand; along it, each slot
                // where the layout puts it
                // (across, it lies exactly over the plate: the tiles sit in its middle)
                x: win.vertical ? (win.edge === "left" ? 8 : parent.width - win.band) : 0
                y: win.vertical ? 0 : parent.height - win.band
                width: win.vertical ? win.plateSize : parent.width
                height: win.vertical ? parent.height : win.plateSize
                Repeater {
                    id: tiles
                    model: win.shownItems
                    delegate: DockItem {
                        required property var modelData
                        required property int index
                        app: modelData
                        onMenuRequested: (x, y) => {
                            if (!win.overlay) return
                            const p = win.screenPoint(x, y)
                            // Above the dock, or beside it on a side
                            // (a turned-round menu grows to the left of its point: src/language)
                            const rtl = Say.rightToLeft
                            win.overlay.openAppMenu(modelData.id, win.vertical ? (win.edge === "left" ? p.x + (rtl ? 280 : 30) : p.x - (rtl ? 30 : 250)) : p.x + (rtl ? 20 : -20),
                                                    win.vertical ? p.y - 20 : p.y - 150, "dock")
                        }
                        edge: win.edge
                        held: win.ownDrag && index === win.dragFrom
                        onDragStarted: win.dragStarted(modelData.id)
                        onDragFinished: Qt.callLater(win.dragOver)
                        x: win.vertical ? 0 : (win.layout.pos[index] ?? 0) + 1
                        y: win.vertical ? (win.layout.pos[index] ?? 0) + 1 : 0
                        // Making room for a dragged app (not otherwise: the tiles
                        // follow the pointer as they grow)
                        Behavior on x { enabled: win.dragId !== ""; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
                        Behavior on y { enabled: win.dragId !== ""; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
                        tileSize: Math.max(8, Math.round((win.layout.len[index] ?? (win.restTile + 12)) - 12))
                        base: win.tile; rest: win.restTile; across: win.plateSize; grow: win.grow
                    }
                }
                // All apps: the launcher's grid, with every app (10 Dec 2026, the
                // dock keeps favourites and this opens the rest)
                Item {
                    id: allItem
                    readonly property int at: win.shownItems.length
                    readonly property int size: Math.max(8, Math.round((win.layout.len[at] ?? (win.restTile + 12)) - 12))
                    readonly property bool mono: win.t.style === "mono"
                    x: win.vertical ? 0 : (win.layout.pos[at] ?? 0) + 1
                    y: win.vertical ? (win.layout.pos[at] ?? 0) + 1 : 0
                    Behavior on x { enabled: win.dragId !== ""; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
                    Behavior on y { enabled: win.dragId !== ""; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
                    width: win.vertical ? win.plateSize : size + 10; height: win.vertical ? size + 10 : win.plateSize
                    Rectangle {
                        id: allTile
                        readonly property int inset: Math.max(0, Math.round((win.plateSize - win.restTile) / 2))
                        width: allItem.size; height: width; radius: win.t.tileRadius
                        x: win.edge === "left" ? inset : (win.edge === "right" ? allItem.width - inset - width : (allItem.width - width) / 2)
                        y: win.vertical ? (allItem.height - height) / 2 : allItem.height - inset - height
                        // The theme's own drawing (branding/icons: allapps), like the
                        // other tiles; the plain grid only if it isn't installed
                        color: allDrawing.available ? "transparent" : (allItem.mono ? "#FFFFFF" : win.t.accent)
                        border.width: !allDrawing.available && allItem.mono ? 1 : 0; border.color: "#000000"
                        opacity: allMouse.pressed ? 0.8 : 1
                        FxIcon { id: allDrawing; anchors.fill: parent; size: parent.width; maxSize: win.tile + win.grow; iconId: "allapps" }
                        Grid {
                            visible: !allDrawing.available
                            anchors.centerIn: parent
                            columns: 3; spacing: Math.max(2, Math.round(allTile.width * 0.09))
                            Repeater {
                                model: 9
                                Rectangle {
                                    width: Math.max(3, Math.round(allTile.width * 0.15)); height: width
                                    radius: win.t.tileRadius > 0 ? width * 0.28 : 0
                                    color: allItem.mono ? "#000000" : "#FFFFFF"
                                }
                            }
                        }
                    }
                    // A dot while the grid is open, as for a running app
                    Rectangle {
                        width: 4; height: 4; radius: 2
                        readonly property int at: Math.max(1, Math.round(allTile.inset / 2 - 2))
                        x: win.edge === "left" ? at : (win.edge === "right" ? allItem.width - 4 - at : (allItem.width - 4) / 2)
                        y: win.vertical ? (allItem.height - 4) / 2 : allItem.height - 4 - at
                        color: Shell.openPanel === "launcher" ? win.t.text : "transparent"
                    }
                    Rectangle {
                        visible: allMouse.containsMouse
                        width: allLabel.implicitWidth + 20; height: 24; radius: win.t.popRadius > 0 ? 6 : 0
                        x: win.edge === "left" ? allTile.x + allTile.width + 8
                         : win.edge === "right" ? allTile.x - width - 8 : (allItem.width - width) / 2
                        y: win.vertical ? (allItem.height - height) / 2 : allTile.y - height - 6
                        color: win.t.popSolid; border.width: 1; border.color: win.t.popBorder
                        Text { id: allLabel; anchors.centerIn: parent; text: qsTr("All apps"); color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
                    }
                    MouseArea { id: allMouse; anchors.fill: parent; hoverEnabled: true; onClicked: Shell.togglePanel("launcher") }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("All apps")
                }
                Item {
                    readonly property int at: win.shownItems.length + 1
                    x: win.vertical ? 0 : (win.layout.pos[at] ?? 0)
                    y: win.vertical ? (win.layout.pos[at] ?? 0) : 0
                    Behavior on x { enabled: win.dragId !== ""; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
                    Behavior on y { enabled: win.dragId !== ""; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
                    width: win.vertical ? win.plateSize : win.sepLength; height: win.vertical ? win.sepLength : win.plateSize
                    Rectangle {
                        anchors.centerIn: parent
                        width: win.vertical ? Math.round(win.plateSize * 0.7) : 1; height: win.vertical ? 1 : Math.round(win.plateSize * 0.7)
                        color: win.t.divider
                    }
                }
                // Trash
                Item {
                    id: trashItem
                    readonly property int at: win.shownItems.length + 2
                    readonly property int size: Math.max(8, Math.round((win.layout.len[at] ?? (win.restTile + 12)) - 12))
                    x: win.vertical ? 0 : (win.layout.pos[at] ?? 0) + 1
                    y: win.vertical ? (win.layout.pos[at] ?? 0) + 1 : 0
                    Behavior on x { enabled: win.dragId !== ""; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
                    Behavior on y { enabled: win.dragId !== ""; NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
                    width: win.vertical ? win.plateSize : size + 10; height: win.vertical ? size + 10 : win.plateSize
                    Rectangle {
                        id: trashTile
                        // Grows and rings in the accent while an app hovers over it
                        width: win.dropping ? Math.max(trashItem.size, win.restTile + win.growBy) : trashItem.size; height: width; radius: win.t.tileRadius
                        readonly property int inset: Math.max(0, Math.round((win.plateSize - win.restTile) / 2))
                        x: win.edge === "left" ? inset : (win.edge === "right" ? trashItem.width - inset - width : (trashItem.width - width) / 2)
                        y: win.vertical ? (trashItem.height - height) / 2 : trashItem.height - inset - height
                        // The illustrated Trash for the theme draws its own tile
                        color: trashDrawing.available ? "transparent" : (win.t.iconMono ? "#FFFFFF" : (win.t.dark ? Qt.rgba(1, 1, 1, 0.14) : "#E5E7EB"))
                        border.width: trashDrawing.available ? 0 : 1; border.color: win.t.tileBorder
                        FxIcon { id: trashDrawing; anchors.fill: parent; size: parent.width; maxSize: win.tile + win.grow; iconId: "trash" }
                        Image { visible: !trashDrawing.available; anchors.centerIn: parent; width: parent.width * 0.6; height: width; source: "image://icon/user-trash"; sourceSize: Qt.size(96, 96); smooth: true }
                        Rectangle {
                            visible: win.dropping
                            anchors.fill: parent; anchors.margins: -4
                            radius: parent.radius > 0 ? parent.radius + 4 : 0
                            color: "transparent"
                            border.width: 3; border.color: win.t.style === "mono" ? "#000000" : win.t.accent
                        }
                    }
                    // An app dropped here is uninstalled (after the dialog asks)
                    DropArea {
                        anchors.fill: parent
                        keys: ["application/x-zirah-app"]
                        onEntered: (drag) => { win.dropping = true; drag.accept(Qt.MoveAction) }
                        onExited: win.dropping = false
                        onDropped: (drop) => {
                            win.dropping = false
                            const id = drop.getDataAsString("application/x-zirah-app")
                            drop.accept(Qt.MoveAction)
                            if (id) Uninstall.ask(id, "Trash")
                        }
                    }
                    Rectangle {
                        visible: trashMouse.containsMouse || win.dropping
                        width: trashLabel.implicitWidth + 20; height: 24; radius: win.t.popRadius > 0 ? 6 : 0
                        x: win.edge === "left" ? trashTile.x + trashTile.width + 8
                         : win.edge === "right" ? trashTile.x - width - 8 : (trashItem.width - width) / 2
                        y: win.vertical ? (trashItem.height - height) / 2 : trashTile.y - height - 6
                        color: win.t.popSolid; border.width: 1; border.color: win.t.popBorder
                        Text { id: trashLabel; anchors.centerIn: parent; text: win.dropping ? qsTr("Drop to uninstall") : qsTr("Trash"); color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
                    }
                    MouseArea { id: trashMouse; anchors.fill: parent; hoverEnabled: true; onClicked: Shell.openTrash() }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Trash")
                }
            }
        }
    }
}
