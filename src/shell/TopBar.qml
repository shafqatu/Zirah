import QtQuick
import QtQuick.Window
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Shell

// The top bar: the items the person chose, in their order, in three zones
// from where reading starts (BarZones.qml; Control Panel › Appearance › Top
// bar, or right-click the bar › Arrange the top bar…, ArrangeBar.qml). By
// default Start, Overview and the focused app at the start; the lights that
// come and go, the keyboard, the professor and the status items (in the
// style chosen there: StatusArea.qml, barmodel.js) at the end, Power last.
//
// The bar is 30, 34 or 40 pixels high (Compact, Standard, Large). The window
// is always 40 high and only its top part is drawn, takes input and keeps
// windows away: resizing a shown layer surface leaves stale pixels with the
// software renderer, so the size never changes after the first frame.
Window {
    id: win
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint
    height: 40
    width: Screen.width
    readonly property var t: Theme.t
    readonly property int barH: Shell.barHeight
    // A maximized window is up in the bar's row (Shell.barJoined, src/decoration):
    // the bar draws its items over the window's title bar, with no background
    // of its own, and takes clicks only at its two ends. Not while arranging.
    readonly property bool joined: Shell.barJoined && !Shell.arrangingBar
    Component.onCompleted: {
        Layer.setup(win, Layer.Top, Layer.AnchorTop | Layer.AnchorLeft | Layer.AnchorRight,
                    barH, Layer.KeyboardNone, "zirah-bar")
        updateInput()
        visible = true
        tellRoom.start()
    }
    onBarHChanged: { Layer.setExclusiveZone(win, barH); updateInput(); repaint.kick() }
    onWidthChanged: updateInput()
    onJoinedChanged: { updateInput(); repaint.kick() }
    function updateInput() {
        if (!joined) { Layer.setInputRect(win, 0, 0, width, barH); return }
        const s = Math.ceil(zones.startReach), e = Math.ceil(zones.endReach)
        Layer.setInputRects(win, [Qt.rect(0, 0, s, barH), Qt.rect(width - e, 0, e, barH)])
    }

    // Where the window's title bar can go: between the ends, told a moment
    // after they settle (Shell.setBarRoom steps them by 8)
    Timer {
        id: tellRoom
        interval: 200
        onTriggered: { Shell.setBarRoom(Math.ceil(zones.startReach) + 4, Math.ceil(zones.endReach) + 4, zones.middleUsed); win.updateInput() }
    }
    Connections {
        target: zones
        function onStartReachChanged() { tellRoom.restart() }
        function onEndReachChanged() { tellRoom.restart() }
        function onMiddleUsedChanged() { tellRoom.restart() }
    }
    Component.onDestruction: tellRoom.stop()

    // Where one of the bar's things is on the screen, for the professor's ring
    // (GuideHost.qml): start, over, app, quick (the network, sound and battery
    // signs), clock, power, face. Null when it isn't there.
    function guideRect(what) {
        if (what === "signs") what = "quick"
        const id = ({ start: "start", over: "over", app: "app", face: "professor" })[what]
        if (id) {
            const r = zones.rectOf(id)
            return r ? Qt.rect(Math.round(r.x), Math.round(r.y), Math.round(r.width), Math.round(r.height)) : null
        }
        const r = statusRect(what)
        return r ? Qt.rect(Math.round(r.x), Math.round(r.y), Math.round(r.width), Math.round(r.height)) : null
    }
    // The status items that open `action`, as one box (StatusRow.cellRect), wherever they are
    function statusRect(action) {
        for (const zone of ["start", "middle", "end"])
            for (const p of zones.piecesOf(zone)) {
                if (!p.status || !p.content) continue
                const r = p.content.cellRect(action)
                if (!r) continue
                const q = p.content.mapToItem(bar, r.x, r.y)
                return Qt.rect(q.x, q.y, r.width, r.height)
            }
        return null
    }

    // Where the item clicked is, so its panel opens under it when it isn't at
    // the end of the bar (Popup.qml): the cell of a status item, or the item
    function place(action, from) {
        if (["once", "travel", "activity", "network", "sharing", "updates"].indexOf(action) >= 0) return
        let r = from.cellRect ? from.cellRect(action) : null
        const q = from.mapToItem(bar, r ? r.x : 0, 0)
        const w = r ? r.width : from.width
        Shell.setBarPlace(action, { x: Math.round(q.x), w: Math.round(w), zone: zones.zoneAt(q.x + w / 2), at: Date.now() })
    }

    // What a click on an item opens
    function act(action, from) {
        if (from) place(action, from)
        if (action === "activity") Shell.openTaskManager()
        else if (action === "network") Security.openNetworkMonitor()
        else if (action === "power") Shell.togglePanel("power")
        else if (action === "sharing") Shell.openSettingsPage("sharing")
        else if (action === "screenshared") Shell.togglePanel("screenshared")
        else if (action === "updates") Shell.openSettingsPage("updates")
        else if (action !== "") Shell.togglePanel(action)
    }

    // The roomiest level, 0 … 3, at which everything fits: the status items as
    // measured at that level (m0…m3, with the camera's and remote access's
    // lights) beside everything else as it would be at that level
    // (BarZones.plans). Neither is made of what the bar shows now, so the
    // choice can't feed back on itself: once it did, and the desktop stopped
    // answering (0.9.6).
    readonly property var statusOrder: ["priv", "remote"].concat(zones.onBarIds.filter(k => BarItems.statusIds.indexOf(k) >= 0))
    readonly property real joins: Math.max(0, zones.segments - 1) * 4
    // A maximized window in the bar's row needs room of its own between the bar's
    // ends: its three buttons, its menu button where the app's menus aren't on
    // the bar, and a short title (or Files' tools and search). So the bar plans
    // with it: the app's menus fold and items go into » for it, as for any item.
    // Fixed for the look (TitleBar.qml's sums: 12 before the buttons, 12 after
    // the menu button and around the title, 32 for the ends' steps of 8), never
    // measured off the window, and only while a window is in the row; whether
    // one joins never depends on the room.
    readonly property real titleMin: 160
    readonly property real windowRoom: !joined ? 0
        : 12 + 3 * t.wbSize + 2 * t.wbGap + (zones.onBarIds.indexOf("menus") >= 0 ? 0 : 12 + 38) + 12 + titleMin + 12 + 32
    function need(m, l) { return m.implicitWidth + zones.plans[l] + joins + windowRoom }
    readonly property int level: need(m0, 0) <= width ? 0 : need(m1, 1) <= width ? 1 : need(m2, 2) <= width ? 2 : 3
    // No room even at level 3: the bar's own items that go into its » menu,
    // beside the power button, until the rest fits (BarZones.movable has them
    // in the order they go; MorePanel.qml lists them). With the » counted in
    // (mMore), whether or not it shows already.
    readonly property var movedOff: {
        if (level < 3 || need(m3, 3) <= width) return []
        let over = need(mMore, 3) - width
        const out = []
        for (const c of zones.movable) {
            if (over <= 0) break
            out.push(c.id)
            over -= c.w
        }
        return out
    }
    Binding { target: BarItems; property: "movedOff"; value: win.movedOff }

    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }
    Item {
    anchors.fill: parent
    opacity: win.width > 1 && win.height > 1 ? 1 : 0   // see Popup.qml

    // Hidden copies of all the status items, one per level, only to measure (they draw nothing)
    Item {
        y: -100; opacity: 0; enabled: false
        StatusArea { id: m0; order: win.statusOrder; level: 0; measureOnly: true }
        StatusArea { id: m1; order: win.statusOrder; level: 1; measureOnly: true }
        StatusArea { id: m2; order: win.statusOrder; level: 2; measureOnly: true }
        StatusArea { id: m3; order: win.statusOrder; level: 3; measureOnly: true }
        StatusArea { id: mMore; order: win.statusOrder; level: 3; forceMore: true; measureOnly: true }
    }

    Item {
        id: bar
        width: parent.width
        height: win.barH
        Glass { kind: "bar"; anchors.fill: parent; shadow: false; visible: !win.joined }
        Rectangle { visible: !win.joined; anchors.bottom: parent.bottom; width: parent.width; height: 1; color: win.t.barBorder }

        // A right click anywhere on the bar: arrange it, take that item off,
        // its settings (BarMenu.qml). Under the items, which keep their left clicks.
        MouseArea {
            anchors.fill: parent
            acceptedButtons: Qt.RightButton
            Accessible.ignored: true
            onClicked: (mouse) => {
                const item = zones.itemAt(mouse.x, mouse.y)
                // The bell has its own: Do Not Disturb for a while, which apps may notify (BellMenu.qml)
                const menu = item === "bell" ? "bellmenu" : "barmenu"
                Shell.setBarPlace(menu, { x: Math.round(mouse.x) - 12, w: 24, zone: item === "bell" ? "middle" : "start", at: Date.now(), item: item })
                Shell.togglePanel(menu)
            }
        }

        // The top-right corner is the power button too, so a pointer thrown
        // into the corner lands on it (the button itself sits a little way
        // in). Under the items, which keep their own clicks.
        MouseArea {
            anchors { right: parent.right; top: parent.top; bottom: parent.bottom }
            width: 38
            cursorShape: Qt.PointingHandCursor
            Accessible.ignored: true
            onClicked: win.act("power", null)
        }

        BarZones {
            id: zones
            anchors.fill: parent
            level: win.level
            hideApp: win.joined
            movedOff: win.movedOff
            onAct: (action, from) => win.act(action, from)
        }

        // An update waits for a restart: a dot on the power button, always the
        // last item (where StatusRow puts a cell's badge; updates.cpp)
        Rectangle {
            visible: SystemUpdates.ready
            x: bar.width - 8 + 1 - width
            y: Math.round((win.barH - zones.sz.cap) / 2) + 1
            width: 8; height: 8
            radius: win.t.style === "unix" || win.t.style === "gray" || win.t.style === "mono" ? 2 : 4
            color: win.t.style === "mono" ? "#000000" : "#F59E0B"
            border.width: 1
            border.color: win.t.style === "mono" ? "#FFFFFF" : win.t.barSolid
        }

        // Just this once's and Travel's lists hang under their pills (MainParts.qml);
        // the list reaches a little past the pill's end, as drawn
        readonly property Item lights: { const p = zones.layout && zones.built >= 0 && zones.pieceOf("lights"); return p && p.content ? p.content.lightsItem : null }
        function pill(item, extra) {
            const moved = [zones.layout, zones.level, zones.plans, zones.movedOff, win.width]
            if (!item || item.width <= 0) return Qt.rect(0, 0, 0, 0)
            const q = item.mapToItem(bar, 0, 0)
            return Qt.rect(q.x, 0, item.width + extra, win.barH)
        }
        Binding { target: Once; property: "pill"; value: bar.pill(bar.lights ? bar.lights.onceItem : null, 136) }
        Binding { target: TravelGuard; property: "pill"; value: bar.pill(bar.lights ? bar.lights.travelItem : null, 0) }
    }
    }
}
