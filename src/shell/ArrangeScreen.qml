import QtQuick
import QtQuick.Shapes
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell
import "Arrange.js" as Arrange

// Arrange on one screen (the board SnapLayoutsA, 31 Dec 2026; one of these per
// screen, Main.qml): the card under a window's maximize button, the window's
// future place drawn on the screen, and Fill the rest.
//
// The card: little screens (ArrangeTiles.qml) for the layouts this screen gets
// (Arrange.setFor: every part at least 460 × 340 points), Pin on Top, and Other
// screen when there are two. A snapped window has its part ringed and the card
// adds Back to its own size. The part under the pointer lights up with its
// name, and the screen shows where the window would go and how big.
//
// It opens when the desktop says (Shell.arrange: the pointer rested on the
// button 0.45 s, a right click or a long press on it, ↓ on it, the app's
// Window › Arrange…, or Super+Shift+M) and closes 0.3 s after the pointer has
// left both the button and the card, on Esc, a click elsewhere, or a pick.
// Opened by the pointer it never takes the keyboard from the window (the
// desktop keeps Esc for it); opened by a key it does, and the arrows go from
// part to part, Enter puts the window there.
//
// After a pick that splits the screen, Fill the rest lists this desktop's
// other windows, the one used last first, for the part that's left (once for
// each part left). A part another window already fills isn't asked for, and
// that window isn't listed (Arrange.filled). Not now, Esc or a click elsewhere
// leave it empty. Nothing is asked after Super+arrows or a drag: those never
// come here.
//
// Its places are the screen's own (the desktop's places: upright, never turned
// round in a language read from the right); the cards turn their own rows.
Window {
    id: win
    required property var target          // the screen this one is for
    property bool keepSides: true
    property bool upright: true
    screen: target
    x: target ? target.virtualX : 0
    y: target ? target.virtualY : 0
    width: target ? target.width : 1280
    height: target ? target.height : 800
    visible: false
    color: "transparent"
    flags: Qt.FramelessWindowHint
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    readonly property bool unix: t.style === "unix"
    readonly property bool classic: unix || t.style === "gray"
    readonly property bool gel: t.style === "gel"
    readonly property bool dk: t.dark === true
    readonly property bool rtl: Say.desktopRightToLeft
    function a(c, alpha) { const q = Qt.color(c); return Qt.rgba(q.r, q.g, q.b, alpha) }
    function darker(c, by) { const q = Qt.color(c); return Qt.rgba(q.r * (1 - by), q.g * (1 - by), q.b * (1 - by), 1) }

    readonly property bool open: target !== null && Shell.openPanel === "windowarrange" && Shell.arrange.output === target.name

    // ---- what it's for: set as it opens (begin), kept while it fades ----
    property var ask: ({})
    property double begunAt: 0
    property var w: ({})                   // the window (Shell.windows)
    property var area: ({ x: 0, y: 32, width: 1280, height: 768 })   // the screen's free area, on it
    property var layouts: []
    property bool tall: false
    property var here: null                // {layout, part}: where the window is now
    property var box: ({ x: 0, y: 0, width: 0, height: 0 })          // its maximize button
    property string phase: "card"          // "card", then "fill"
    property bool keyed: false             // opened by a key: it has the keyboard
    property var hot: null                 // {tile, part} under the pointer
    property var at: null                  // the keys': {tile, part} or {foot}
    readonly property var lit: hot ? hot : (at && at.tile !== undefined ? at : null)
    // Closing when the pointer has gone: armed once it was on the button or the card
    property bool armed: false
    property bool buttonIn: false
    readonly property bool cardIn: cardHover.hovered
    onCardInChanged: if (cardIn) armed = true
    property double shownAt: 0

    function windowOf(id) {
        for (const x of Shell.windows) if (x.id === id) return x
        return ({})
    }
    function screenInfo(name) {
        for (const s of Shell.screensHere) if (s.name === name) return s
        return null
    }
    function begin() {
        const s = Shell.arrange
        ask = s
        begunAt = s.at || 0
        w = windowOf(s.id)
        const sc = screenInfo(target.name)
        area = sc && sc.area ? sc.area : { x: 0, y: Shell.barHeight, width: target.width, height: target.height - Shell.barHeight }
        layouts = Arrange.setFor(area.width, area.height)
        tall = area.height > area.width
        here = (w.tiled || 0) !== 0 ? Arrange.partOf({ x: w.x, y: w.y, width: w.width, height: w.height }, area, layouts) : null
        box = buttonBox()
        hot = null
        keyed = s.how === "key"
        at = keyed ? (here && layouts.indexOf(here.layout) >= 0 ? { tile: layouts.indexOf(here.layout), part: here.part } : { tile: 0, part: 0 }) : null
        armed = s.how === "pointer"
        buttonIn = s.how === "pointer"
        phase = "card"
        placed = [s.id]
        done = []
        // (a part picked on the Window card: straight to Fill the rest, if there's anything to fill it with)
        if (s.how === "rest" && !fill(s.layout || "", [s.part || 0])) Qt.callLater(Shell.closeArrange)
    }
    // The button the desktop named; for Super+Shift+M, where a window's own row has it
    // (12 from its edge, the third of three: Theme's wbSize and wbGap)
    function buttonBox() {
        if ((ask.width || 0) > 0) return { x: ask.x, y: ask.y, width: ask.width, height: ask.height }
        const s = t.wbSize || 18, g = t.wbGap || 10
        const wx = w.x || 0, ww = w.width || 0
        return { x: rtl ? wx + ww - 12 - 3 * s - 2 * g : wx + 12 + 2 * (s + g), y: (w.y || 0) + (32 - s) / 2, width: s, height: s }
    }
    function kbdFor(ph, k) { return ph === "fill" ? Layer.KeyboardExclusive : k ? Layer.KeyboardOnDemand : Layer.KeyboardNone }

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorBottom | Layer.AnchorLeft | Layer.AnchorRight,
                    -1, Layer.KeyboardNone, "zirah-overlay")
        updateInput()
        presence.ready = true
    }
    Presence { id: presence; window: win; shown: win.open; linger: 150; onBeforeShow: win.settle() }
    // Laid out and placed before it goes on the screen (Presence.qml)
    function settle() {
        if ((Shell.arrange.at || 0) !== begunAt) begin()
        Layer.setLayer(win, Guide.busy ? Layer.Top : Layer.Overlay)     // (his card stays in front, Popup.qml)
        updateInput()
        shownAt = Date.now()
        Qt.callLater(() => (phase === "fill" ? fillKeys : body).forceActiveFocus())
        repaint.kick()
    }
    // Asked again while it's up (another window's button, Super+Shift+M again…)
    Connections {
        target: Shell
        function onArrangeChanged() {
            if (!win.open || !win.visible || (Shell.arrange.at || 0) === win.begunAt) return
            const was = win.kbdFor(win.phase, win.keyed)
            win.begin()
            if (win.kbdFor(win.phase, win.keyed) !== was) win.again(); else { win.updateInput(); (win.phase === "fill" ? fillKeys : body).forceActiveFocus() }
        }
        function onArrangePointer(inside, pressed) {
            if (!win.open || win.phase !== "card") return
            win.buttonIn = inside
            if (inside) win.armed = true
            // A press anywhere but on the card: a click on the button still maximizes, and the card goes
            if (pressed && !win.cardIn) Shell.closeArrange()
        }
        function onArrangeEsc() { if (win.open) Shell.closeArrange() }
        function onWindowsChanged() { if (win.open && win.visible && win.windowOf(win.ask.id).id === undefined) Shell.closeArrange() }
    }
    // Its keyboard changes (the card's, then Fill the rest's): taken down and put up again,
    // so the desktop gives it the keys as it maps
    function again() {
        if (!open || !visible) return
        visible = false
        up.restart()
    }
    Timer { id: up; interval: 30; onTriggered: if (win.open) { win.settle(); win.visible = true } }
    onOpenChanged: { if (!open) { up.stop(); hot = null; at = null } updateInput() }

    function updateInput() {
        if (!open) { Layer.setInputRect(win, 0, 0, 1, 1); Layer.setKeyboard(win, Layer.KeyboardNone); return }
        if (phase === "fill") Layer.setInputRect(win, 0, 0, width, height)
        else Layer.setInputRect(win, Math.floor(card.x), Math.floor(card.y), Math.ceil(card.width) + 1, Math.ceil(card.height) + 1)
        Layer.setKeyboard(win, kbdFor(phase, keyed))
    }
    onActiveChanged: if (!active && open && visible && (keyed || phase === "fill") && Date.now() - shownAt > 400) Shell.closeArrange()
    // 0.3 s after the pointer left the button and the card
    Timer {
        interval: 300
        running: win.open && win.phase === "card" && win.armed && !win.buttonIn && !win.cardIn
        onTriggered: Shell.closeArrange()
    }

    // ---- placing ----
    // Fill the screen is grid's (maximized, animated as Super+Up). Any other part goes beside the
    // windows snapped there: the desktop moves the line between them for a window that can't be
    // as small as its part (src/desktop-plugin/sizes.hpp), and lets grid put it in its own halves
    // and quarters, animated as Super+arrows, when nothing else has to move.
    function placeIn(id, layout, part) {
        const slot = Arrange.slotOf(layout, part)
        if (slot === "c") Shell.snapWindow(id, slot)
        else { const p = Arrange.part(layout, part); if (p) Shell.placeWindow(id, p[0], p[1], p[2], p[3], slot) }
    }
    function pick(tile, part) {
        const layout = layouts[tile]
        if (!layout || !ask.id) return
        placeIn(ask.id, layout, part)
        if (Arrange.partCount(layout) > 1 && fill(layout, [part])) again()
        else Shell.closeArrange()
    }
    function activate(x) {
        if (!x) return
        if (x.foot !== undefined) { if (foot[x.foot]) runFoot(foot[x.foot].id) }
        else pick(x.tile, x.part)
    }
    readonly property var icons: ({
        pin: "M9 4h6l-1 6 3 3H7l3-3z M12 13v7",
        screen: "M3 5h12v9H3z M7 18h4 M9 14v4 M17 9h4 M19 7l2 2-2 2",
        back: "M9 7l-5 5 5 5 M4 12h12a4 4 0 0 1 4 4v1"
    })
    // The card's foot: Back to its own size for a snapped window, Pin on Top, Other screen with two
    readonly property var foot: {
        const f = []
        if ((w.tiled || 0) !== 0) f.push({ id: "back", label: qsTr("Back to its own size"), d: icons.back,
                                          tip: qsTr("The size and place it had before it was snapped") })
        f.push({ id: "pin", label: w.above ? qsTr("Unpin from Top") : qsTr("Pin on Top"), d: icons.pin,
                 tip: qsTr("Keep it above other windows (Super+Ctrl+T)") })
        if (Shell.screensHere.length > 1) f.push({ id: "screen", label: qsTr("Other screen"), d: icons.screen, chevron: true,
                                                  tip: qsTr("Move it to the other screen, keeping its part") })
        return f
    }
    function runFoot(id) {
        if (id === "back") Shell.snapWindow(ask.id, "restore")
        else if (id === "pin") Shell.toggleOnTop(ask.id)
        else if (id === "screen") {
            const list = Shell.screensHere
            let i = 0
            for (let k = 0; k < list.length; ++k) if (list[k].name === target.name) i = k
            const next = list[(i + 1) % list.length]
            if (next && next.name !== target.name) Shell.windowToScreen(ask.id, next.name)
        }
        Shell.closeArrange()
    }

    // ---- Fill the rest ----
    property string fillLayout: ""
    property var done: []                  // the parts filled
    property var placed: []                // the windows placed
    property int asking: -1                // the part it asks for now
    property var choices: []
    property int chosen: 0
    readonly property var askBox: phase === "fill" && asking >= 0 ? Arrange.partBox(fillLayout, asking, area) : null
    // The part that's left next, and this desktop's windows not placed yet: false when there's none.
    // A part another window already fills isn't left (a window snapped there before: it stays,
    // and isn't offered for another part either)
    function fill(layout, doneParts) {
        fillLayout = layout
        done = doneParts.slice()
        return nextAsk()
    }
    function nextAsk() {
        const here = Shell.windowsHere(target.name)
        const taken = Arrange.filled(fillLayout, area, here, placed, done)
        const rest = Arrange.rest(fillLayout, done.concat(taken.parts))
        const ws = here.filter(x => placed.indexOf(x.id) < 0 && taken.ids.indexOf(x.id) < 0 && !x.fullscreen)
        if (rest.length === 0 || ws.length === 0) return false
        asking = rest[0]
        choices = ws
        chosen = 0
        if (phase !== "fill") { phase = "fill"; Shell.arrangeFills() }
        return true
    }
    function choose(i) {
        const x = choices[i]
        if (!x) return
        Shell.focusWindow(x.id)                // (back from the dock if it was put away)
        placeIn(x.id, fillLayout, asking)
        placed = placed.concat([x.id])
        done = done.concat([asking])
        if (!nextAsk()) Shell.closeArrange()
        else { list.positionViewAtBeginning(); updateInput() }
    }
    // "Files — Documents": the window's own words, without its app's name
    function subOf(x) {
        const title = x.title || ""
        const name = x.name || ""
        const cut = title.lastIndexOf(" — ")
        if (cut > 0 && title.slice(cut + 3) === name) return title.slice(0, cut)
        return title === name ? "" : title
    }

    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    // How each look paints them (the board's snapKit)
    readonly property color selBg: mono ? t.text : classic ? t.selBg : a(t.accent, dk ? 0.24 : 0.12)
    readonly property color selInk: mono ? t.popSolid : (classic || gel || dk) ? "#FFFFFF" : darker(t.accent, 0.25)
    readonly property int itemR: t.popRadius > 0 ? 6 : 0
    readonly property color divider: mono ? t.text : t.divider

    Item {
        id: all
        anchors.fill: parent
        opacity: win.open ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: win.mono ? 0 : 120 } }

        // A click elsewhere while Fill the rest asks: the rest stays empty
        MouseArea {
            anchors.fill: parent
            enabled: win.phase === "fill"
            acceptedButtons: Qt.AllButtons
            onPressed: Shell.closeArrange()
        }

        // ---- where the window would go, on the screen itself ----
        Rectangle {
            id: ghost
            readonly property var b: win.phase === "card" && win.lit ? Arrange.partBox(win.layouts[win.lit.tile], win.lit.part, win.area) : null
            visible: b !== null
            x: b ? b.x + 6 : 0; y: b ? b.y + 6 : 0
            width: b ? b.width - 12 : 0; height: b ? b.height - 12 : 0
            radius: win.classic || win.mono ? 0 : 12
            color: win.mono ? "transparent" : win.classic ? win.a(win.t.selBg, 0.3) : win.a(win.t.accent, win.dk ? 0.22 : 0.18)
            border.width: win.mono ? 4 : 2
            border.color: win.mono ? win.t.text : win.classic ? win.t.selBg : win.a(win.t.accent, 0.8)
            Rectangle {
                id: sizeCard
                x: (ghost.width - width) / 2
                // Low on the part, and never under the card (a small screen's part
                // runs under it): below the card, else above it
                y: {
                    const want = ghost.height > 480 ? ghost.height - 200 - height : ghost.height - 24 - height
                    const top = card.y - ghost.y, bottom = card.y + card.height - ghost.y
                    const across = ghost.x + x < card.x + card.width && ghost.x + x + width > card.x
                    if (!across || want >= bottom + 12 || want + height <= top - 12) return want
                    return bottom + 12 + height <= ghost.height - 8 ? bottom + 12 : Math.max(8, top - 12 - height)
                }
                width: sizeCol.implicitWidth + 28; height: sizeCol.implicitHeight + 16
                radius: win.t.popRadius > 0 ? 8 : 0
                color: win.t.popSolid
                border.width: 1; border.color: win.mono ? win.t.text : win.t.popBorder
                Column {
                    id: sizeCol
                    anchors.centerIn: parent
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        text: win.lit ? Arrange.say(Arrange.partName(win.layouts[win.lit.tile], win.lit.part)) : ""
                        color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
                    }
                    Text {
                        anchors.horizontalCenter: parent.horizontalCenter
                        //: how big the window would be: "960 × 868 points"
                        text: ghost.b ? qsTr("%1 × %2 points").arg(Say.number(ghost.b.width)).arg(Say.number(ghost.b.height)) : ""
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
        }

        // ---- the card ----
        Item {
            id: card
            readonly property int cardW: 332
            width: cardW
            height: content.implicitHeight + 24
            visible: win.phase === "card"
            x: {
                const c = win.box.x + win.box.width / 2
                const want = win.rtl ? c + 21 - cardW : c - 21
                return Math.round(Math.max(6, Math.min(win.width - cardW - 6, want)))
            }
            y: {
                const row = win.w.y !== undefined ? win.w.y + 32 : 0
                const want = Math.max(win.box.y + win.box.height, row) + 5
                return Math.round(Math.max(6, Math.min(win.height - height - 6, want)))
            }
            onXChanged: win.updateInput()
            onYChanged: win.updateInput()
            onHeightChanged: win.updateInput()
            Accessible.role: Accessible.Dialog
            Accessible.name: qsTr("Arrange")
            HoverHandler { id: cardHover }
            Glass { kind: "menu"; anchors.fill: parent }

            FocusScope {
                id: body
                anchors.fill: parent
                focus: true
                Keys.onPressed: (e) => {
                    if (win.phase === "fill") return
                    let k = e.key === Qt.Key_Left ? "left" : e.key === Qt.Key_Right ? "right"
                            : e.key === Qt.Key_Up ? "up" : e.key === Qt.Key_Down ? "down" : ""
                    // (the foot's row is turned round in a language read from the right; the little screens never are)
                    if (Say.rightToLeft && win.at && win.at.foot !== undefined && (k === "left" || k === "right")) k = k === "left" ? "right" : "left"
                    if (k !== "") {
                        win.hot = null
                        win.at = Arrange.move(win.layouts, win.at, k, 3, win.foot.length)
                        e.accepted = true
                    } else if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter || e.key === Qt.Key_Space) {
                        win.activate(win.at)
                        e.accepted = true
                    } else if (e.key === Qt.Key_Escape) {
                        Shell.closeArrange()
                        e.accepted = true
                    }
                }

                Column {
                    id: content
                    x: 12; y: 12
                    width: card.cardW - 24
                    spacing: 10
                    LayoutMirroring.enabled: Say.rightToLeft
                    LayoutMirroring.childrenInherit: true
                    Item {
                        width: parent.width; height: 18
                        Text {
                            anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, parent.width * 0.6); elide: Text.ElideRight
                            text: qsTr("Arrange").toUpperCase()
                            color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold
                            font.letterSpacing: Say.rightToLeft ? 0 : Theme.fs(11.5) * 0.05
                        }
                        Text {
                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, parent.width * 0.4); elide: Text.ElideRight
                            horizontalAlignment: Text.AlignRight
                            text: win.w.name || ""
                            color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    ArrangeTiles {
                        id: tiles
                        LayoutMirroring.enabled: false
                        litLabel: false
                        layoutIds: win.layouts
                        tall: win.tall
                        hot: win.lit
                        here: win.here
                        onEntered: (tile, part) => { win.hot = { tile: tile, part: part }; win.at = win.hot }
                        onExited: (tile, part) => { if (win.hot && win.hot.tile === tile && win.hot.part === part) win.hot = null }
                        onPicked: (tile, part) => win.pick(tile, part)
                    }
                    Rectangle { x: -12; width: card.cardW; height: 1; color: win.divider }
                    Column {
                        width: parent.width
                        spacing: 6
                        // (Back to its own size takes a row of its own)
                        FootButton {
                            visible: footRow.first === 1
                            width: content.width
                            item: footRow.first === 1 ? win.foot[0] : ({})
                            slot: 0
                        }
                        Row {
                            id: footRow
                            width: parent.width
                            spacing: 6
                            readonly property int first: win.foot.length > 0 && win.foot[0].id === "back" ? 1 : 0
                            readonly property int n: win.foot.length - first
                            Repeater {
                                model: footRow.n
                                delegate: FootButton {
                                    required property int index
                                    width: (content.width - 6 * (footRow.n - 1)) / Math.max(1, footRow.n)
                                    item: win.foot[index + footRow.first] || ({})
                                    slot: index + footRow.first
                                }
                            }
                        }
                    }
                }
            }
            // The lit part's name, under its little screen (framed as the tooltips are: an edge
            // and a shadow in every look, so it stands off the card)
            Item {
                id: tip
                visible: win.lit !== null && win.phase === "card"
                readonly property rect r: win.lit ? tiles.tileRect(win.lit.tile) : Qt.rect(0, 0, 0, 0)
                readonly property rect p: win.lit ? tiles.partRect(win.lit.tile, win.lit.part) : Qt.rect(0, 0, 0, 0)
                x: Math.min(card.width - width + 24, content.x + tiles.x + p.x + 12)
                y: content.y + tiles.y + r.y + r.height + 2
                width: tipText.implicitWidth + 18; height: tipText.implicitHeight + 8
                Glass { anchors.fill: parent; kind: "menu"; radius: win.t.popRadius > 0 ? 6 : 0 }
                Text {
                    id: tipText
                    anchors.centerIn: parent
                    text: win.lit ? Arrange.say(Arrange.partName(win.layouts[win.lit.tile], win.lit.part)) : ""
                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }

        // ---- Fill the rest ----
        // The part that's left, outlined
        Shape {
            visible: win.askBox !== null
            x: win.askBox ? win.askBox.x + 8 : 0; y: win.askBox ? win.askBox.y + 8 : 0
            width: win.askBox ? win.askBox.width - 16 : 0; height: win.askBox ? win.askBox.height - 16 : 0
            preferredRendererType: Shape.CurveRenderer
            ShapePath {
                strokeColor: win.mono ? win.t.text : win.classic ? win.t.selBg : win.a(win.t.accent, 0.75)
                strokeWidth: 2
                strokeStyle: ShapePath.DashLine
                dashPattern: [3, 2.5]
                fillColor: win.mono ? "transparent" : win.a(win.classic ? win.t.selBg : win.t.accent, 0.08)
                PathRectangle {
                    x: 1; y: 1
                    width: Math.max(0, (win.askBox ? win.askBox.width - 16 : 0) - 2)
                    height: Math.max(0, (win.askBox ? win.askBox.height - 16 : 0) - 2)
                    radius: win.classic || win.mono ? 0 : 12
                }
            }
        }
        Item {
            id: fillCard
            visible: win.askBox !== null
            width: 380
            height: fillCol.implicitHeight + 26
            x: win.askBox ? Math.round(win.askBox.x + (win.askBox.width - width) / 2) : 0
            y: win.askBox ? Math.round(Math.max(win.askBox.y + 8, win.askBox.y + (win.askBox.height - height) / 2)) : 0
            Accessible.role: Accessible.Dialog
            Accessible.name: qsTr("Fill the rest")
            Glass { kind: "menu"; anchors.fill: parent }
            // (clicks on the card stay on it)
            MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }
            FocusScope {
                id: fillKeys
                anchors.fill: parent
                focus: win.phase === "fill"
                onVisibleChanged: if (visible) forceActiveFocus()
                Keys.onUpPressed: win.chosen = Math.max(0, win.chosen - 1)
                Keys.onDownPressed: win.chosen = Math.min(win.choices.length - 1, win.chosen + 1)
                Keys.onReturnPressed: win.choose(win.chosen)
                Keys.onEnterPressed: win.choose(win.chosen)
                Keys.onEscapePressed: Shell.closeArrange()
                Column {
                    id: fillCol
                    x: 12; y: 14
                    width: fillCard.width - 24
                    spacing: 10
                    LayoutMirroring.enabled: Say.rightToLeft
                    LayoutMirroring.childrenInherit: true
                    Row {
                        x: 4
                        spacing: 10
                        ArrangeTiles {
                            LayoutMirroring.enabled: false
                            labels: false
                            layoutIds: win.fillLayout !== "" ? [win.fillLayout] : []
                            tall: win.tall
                            tileW: 48; tileH: 30; pad: 3; gap: 2
                            hot: win.asking >= 0 ? { tile: 0, part: win.asking } : null
                            here: win.done.length > 0 ? { layout: win.fillLayout, part: win.done[0] } : null
                        }
                        Column {
                            spacing: 2
                            width: fillCol.width - 4 - 58
                            Text {
                                text: qsTr("Fill the rest")
                                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
                            }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap
                                //: %1 is the part's name ("Right third"), written small in English: "Pick a window for the right third"
                                text: qsTr("Pick a window for the %1").arg(Say.language === "en"
                                    ? Arrange.say(Arrange.partName(win.fillLayout, win.asking)).toLowerCase()
                                    : Arrange.say(Arrange.partName(win.fillLayout, win.asking)))
                                color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                            }
                        }
                    }
                    ListView {
                        id: list
                        width: parent.width
                        readonly property int most: win.askBox ? Math.max(1, Math.min(7, Math.floor((win.askBox.height - 16 - 150) / 46))) : 5
                        height: Math.min(win.choices.length, most) * 46 - 2
                        clip: true
                        spacing: 2
                        model: win.choices
                        currentIndex: win.chosen
                        boundsBehavior: Flickable.StopAtBounds
                        Accessible.role: Accessible.List
                        Accessible.name: qsTr("Open windows")
                        delegate: Rectangle {
                            id: row
                            required property var modelData
                            required property int index
                            readonly property bool on: index === win.chosen
                            width: list.width; height: 44
                            radius: win.itemR
                            gradient: win.gel && on && win.t.selGrad && win.t.selGrad.length > 1 ? rowGrad : null
                            Gradient {
                                id: rowGrad
                                GradientStop { position: 0; color: win.t.selGrad && win.t.selGrad.length > 1 ? win.t.selGrad[0] : win.t.accent }
                                GradientStop { position: 1; color: win.t.selGrad && win.t.selGrad.length > 1 ? win.t.selGrad[win.t.selGrad.length - 1] : win.t.accent }
                            }
                            color: on ? (win.gel ? win.t.accent : win.selBg) : rm.containsMouse ? win.t.hover : "transparent"
                            readonly property color ink: on ? win.selInk : win.t.text
                            Accessible.role: Accessible.ListItem
                            Accessible.name: modelData.name || ""
                            Accessible.selected: on
                            AppIcon {
                                id: icon
                                x: 10; anchors.verticalCenter: parent.verticalCenter
                                appId: row.modelData.app || ""; icon: row.modelData.icon || ""; size: 28
                            }
                            Column {
                                anchors.left: icon.right; anchors.leftMargin: 11
                                anchors.right: hint.left; anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                spacing: 1
                                Text {
                                    width: parent.width; elide: Text.ElideRight
                                    text: row.modelData.name || ""
                                    color: row.ink; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                                }
                                Text {
                                    width: parent.width; elide: Text.ElideRight
                                    visible: text !== ""
                                    text: win.subOf(row.modelData)
                                    color: row.ink; opacity: 0.78; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                                }
                            }
                            Text {
                                id: hint
                                anchors.right: parent.right; anchors.rightMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                text: row.on ? qsTr("Enter") : ""
                                color: row.ink; opacity: 0.8; font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            MouseArea {
                                id: rm
                                anchors.fill: parent
                                hoverEnabled: true
                                onEntered: win.chosen = row.index
                                onClicked: win.choose(row.index)
                            }
                        }
                    }
                    Rectangle { x: -12; width: fillCard.width; height: 1; color: win.divider }
                    Item {
                        width: parent.width; height: 28
                        Rectangle {
                            id: notNow
                            anchors.left: parent.left; anchors.leftMargin: 2
                            height: 28; width: nnRow.implicitWidth + 22
                            radius: win.t.popRadius > 0 ? Math.min(win.t.pRadius, 7) : 0
                            color: nm.containsMouse ? Theme.c.hover : Theme.c.sBg
                            border.width: 1; border.color: win.mono ? win.t.text : Theme.c.sBorder
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Not now")
                            Row {
                                id: nnRow
                                anchors.centerIn: parent
                                spacing: 8
                                Text { text: qsTr("Not now"); color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12.5); anchors.verticalCenter: parent.verticalCenter }
                                Text { text: qsTr("Esc"); color: win.t.text; opacity: 0.7; font.family: win.t.font; font.pixelSize: Theme.fs(11); anchors.verticalCenter: parent.verticalCenter }
                            }
                            MouseArea { id: nm; anchors.fill: parent; hoverEnabled: true; onClicked: Shell.closeArrange() }
                        }
                        Row {
                            anchors.right: parent.right; anchors.rightMargin: 2
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 10
                            Row {
                                spacing: 4
                                KeyCap { text: "↑↓"; size: 9.5; anchors.verticalCenter: parent.verticalCenter }
                                Text { text: qsTr("choose"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11.5); anchors.verticalCenter: parent.verticalCenter }
                            }
                            Row {
                                spacing: 4
                                KeyCap { text: qsTr("Enter"); size: 9.5; anchors.verticalCenter: parent.verticalCenter }
                                Text { text: qsTr("place it"); color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11.5); anchors.verticalCenter: parent.verticalCenter }
                            }
                        }
                    }
                }
            }
        }
    }

    // A button of the card's foot: its icon, its words, a chevron for Other screen
    component FootButton: Rectangle {
        id: fb
        property var item: ({})
        property int slot: 0                 // its place in the foot, for the keys
        readonly property bool on: !!win.at && win.at.foot === slot
        height: 30
        radius: win.itemR
        color: on ? win.selBg : fm.containsMouse ? Qt.darker(win.t.hover, win.dk ? 0.8 : 1.06) : win.t.hover
        border.width: win.mono ? 1 : 0; border.color: win.t.text
        readonly property color ink: on ? win.selInk : win.t.text
        Accessible.role: Accessible.Button
        Accessible.name: item.label || ""
        PathIcon {
            id: fi
            x: 8; anchors.verticalCenter: parent.verticalCenter
            size: 15; lineWidth: 2; path: fb.item.d || ""; color: fb.ink
        }
        Text {
            anchors.left: fi.right; anchors.leftMargin: 7
            anchors.right: chev.visible ? chev.left : parent.right; anchors.rightMargin: chev.visible ? 4 : 8
            anchors.verticalCenter: parent.verticalCenter
            elide: Text.ElideRight
            text: fb.item.label || ""
            color: fb.ink; font.family: win.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
        }
        PathIcon {
            id: chev
            visible: fb.item.chevron === true
            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
            size: 12; lineWidth: 2.4; path: "M9 6l6 6-6 6"; color: fb.ink; opacity: 0.7
        }
        MouseArea {
            id: fm
            anchors.fill: parent
            hoverEnabled: true
            onEntered: win.at = { foot: fb.slot }
            onClicked: win.runFoot(fb.item.id)
        }
        HoverTip { target: fb; hovered: fm.containsMouse; text: fb.item.tip || "" }
    }
}
