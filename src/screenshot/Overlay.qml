import QtQuick
import QtQuick.Window
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Screenshot

// One screen's capture overlay: a full-screen layer surface in the overlay
// layer, namespace "zirah-capture-hidden-overlay", so the capture plugin
// leaves it out of every picture and recording.
//
// Like the shell's panels it is mapped once at the screen's size and stays
// mapped: between captures it is transparent, takes one pixel of input and no
// keyboard. (Mapping a layer surface on Wayfire 0.9 passes through a 0x0
// configure, and a window that appears or grows that way can keep stale
// pixels with the software renderer.)
//
// During a capture it shows the screen as it was frozen when the bar opened,
// dimmed around what will be taken, with the selection, its handles and size,
// the magnifier, the window under the pointer, the bar and the hint. The
// screen Wayfire reports in use gets the bar and the keyboard.
Window {
    id: win
    required property var modelData            // this screen (Qt.application.screens)
    screen: modelData
    property bool permanentLayer: true         // the app's idle check skips it
    readonly property string output: modelData.name
    readonly property int gx: modelData.virtualX
    readonly property int gy: modelData.virtualY
    width: modelData.width
    height: modelData.height
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    title: qsTr("Screenshot")

    readonly property var t: Theme.t
    readonly property string phase: ScreenshotApp.phase
    readonly property bool on: phase !== "" && phase !== "finishing"
    readonly property bool picking: phase === "pick"
    readonly property bool isBar: ScreenshotApp.barOutput === output
    readonly property string mode: ScreenshotApp.mode
    readonly property string what: mode === "record" ? ScreenshotApp.recordWhat : mode
    readonly property bool areaLike: what === "area" || what === "text" || what === "scrolling"
    readonly property real dpr: ScreenshotApp.generation >= 0 ? ScreenshotApp.outputInfo(output).scale || 1 : 1

    // The selection, in this window's coordinates
    readonly property bool hasSel: ScreenshotApp.selectionOutput === output && ScreenshotApp.selection.width > 0
    readonly property rect sel: hasSel ? Qt.rect(ScreenshotApp.selection.x - gx, ScreenshotApp.selection.y - gy,
                                                 ScreenshotApp.selection.width, ScreenshotApp.selection.height)
                                       : Qt.rect(0, 0, 0, 0)
    // The window under the pointer (Window mode), in this window's coordinates
    readonly property var hovered: {
        const id = ScreenshotApp.hoverView
        for (const v of ScreenshotApp.views) if (v.id === id) return v
        return null
    }
    readonly property rect hoverRect: hovered ? Qt.rect(hovered.x - gx, hovered.y - gy, hovered.w, hovered.h) : Qt.rect(0, 0, 0, 0)
    readonly property bool hoverHere: hovered !== null && hoverRect.x < width && hoverRect.y < height
                                      && hoverRect.x + hoverRect.width > 0 && hoverRect.y + hoverRect.height > 0

    // The pointer
    property real mx: -1
    property real my: -1
    property bool ctrlDown: false
    readonly property bool overUi: barHover.hovered || pillHover.hovered || cardHover.hovered || panelHover.hovered
    readonly property bool pointerHere: pointer.containsMouse && !overUi && mx >= 0

    // ---- The layer surface ----------------------------------------------------
    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorBottom | Layer.AnchorLeft | Layer.AnchorRight,
                    -1, Layer.KeyboardNone, "zirah-capture-hidden-overlay")
        updateInput()
        visible = true
        ScreenshotApp.paintWhole(win)
    }
    // Another program wants a picture at once: the card asking the person (AskCard.qml)
    readonly property bool asking: askCard.shown
    function updateInput() {
        let rects = []
        let keyboard = Layer.KeyboardNone
        if (asking) {
            rects = [Qt.rect(0, 0, width, height)]
            keyboard = Layer.KeyboardExclusive
        } else if (phase === "pick") {
            rects = [Qt.rect(0, 0, width, height)]
            if (isBar) keyboard = Layer.KeyboardExclusive
        } else if (phase === "scrolling") {
            // The area itself lets the pointer through, so the wheel reaches the app below
            if (hasSel) {
                rects = [Qt.rect(0, 0, width, sel.y), Qt.rect(0, sel.y + sel.height, width, height - sel.y - sel.height),
                         Qt.rect(0, sel.y, sel.x, sel.height), Qt.rect(sel.x + sel.width, sel.y, width - sel.x - sel.width, sel.height)]
                if (scrollPanel.visible) rects.push(Qt.rect(scrollPanel.screenX, scrollPanel.y, scrollPanel.width, scrollPanel.height))
            } else {
                rects = [Qt.rect(0, 0, width, height)]
            }
            if (isBar) keyboard = Layer.KeyboardExclusive
        } else if (phase === "countdown") {
            // Only the card: the person may open the menu they want in the picture
            if (isBar) rects = [Qt.rect(countdown.x, countdown.y, countdown.width, countdown.height)]
        } else if (phase === "flash") {
            // No pointer, but the keyboard: Wayland hands the clipboard only to a
            // program the person used, and the focus counts
            if (isBar) keyboard = Layer.KeyboardExclusive
        }
        Layer.setInputRects(win, rects)
        Layer.setKeyboard(win, keyboard)
    }
    onPhaseChanged: {
        updateInput()
        if (on) {
            repaint.kick()
            if (isBar) keys.forceActiveFocus()
        }
        if (phase === "flash" && isBar) flashAnim.restart()
        if (!picking) bar.closeMenus()
        ctrlDown = false
    }
    onIsBarChanged: updateInput()
    onSelChanged: if (phase === "scrolling") updateInput()
    onWidthChanged: updateInput()
    onHeightChanged: updateInput()
    onActiveChanged: {
        if (active && asking) askCard.takeFocus()
        else if (active && on && isBar) keys.forceActiveFocus()
    }
    onAskingChanged: {
        updateInput()
        repaint.kick()
    }

    Repainter { id: repaint }

    // ---- What it shows ----------------------------------------------------------
    Item {
        id: scene
        anchors.fill: parent
        opacity: win.on ? 1 : 0

        // The picture of the screen and what is drawn on it, in the screen's own
        // terms: never turned round for Urdu, Pashto or Arabic (src/language), so a
        // place here is the place on the screen that is taken, magnified, read out
        // and picked. (The bar, the cards and the hint are turned as usual.)
        Item {
            id: onScreen
            anchors.fill: parent
            property bool upright: true

            // The screen as it was
            Image {
                id: frozen
                anchors.fill: parent
                visible: win.picking
                source: win.picking ? "image://shot/frozen/" + win.output + "?" + ScreenshotApp.generation : ""
                cache: false
                asynchronous: false
                smooth: true
                fillMode: Image.Stretch
            }

            // Dimmed around what will be taken
            Shade {
                anchors.fill: parent
                visible: (win.picking && win.what !== "colour") || win.phase === "scrolling"
                hole: {
                    if (win.phase === "scrolling" || (win.picking && win.areaLike)) return win.sel
                    if (win.what === "window" && win.hoverHere) return win.hoverRect
                    if (win.what === "screen" && ScreenshotApp.hoverOutput === win.output) return Qt.rect(0, 0, win.width, win.height)
                    return Qt.rect(0, 0, 0, 0)
                }
            }

            // The selection: a white line just outside it (so it covers nothing
            // that will be taken), handles, and its size
            Item {
                id: selection
                visible: win.hasSel && win.areaLike && (win.picking || win.phase === "countdown" || win.phase === "scrolling")
                x: win.sel.x; y: win.sel.y
                width: win.sel.width; height: win.sel.height
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: -(2 + Look.selRingWidth)
                    color: "transparent"
                    border.width: Look.selRingWidth
                    border.color: Look.selRing
                }
                Rectangle {
                    anchors.fill: parent
                    anchors.margins: -2
                    color: "transparent"
                    border.width: 2
                    border.color: Look.selInk
                }
                Repeater {
                    model: win.picking ? [[0, 0], [0.5, 0], [1, 0], [0, 0.5], [1, 0.5], [0, 1], [0.5, 1], [1, 1]] : []
                    delegate: Rectangle {
                        required property var modelData
                        x: Math.round(modelData[0] * selection.width - 5.5 + (modelData[0] - 0.5) * 2)
                        y: Math.round(modelData[1] * selection.height - 5.5 + (modelData[1] - 0.5) * 2)
                        width: 11; height: 11
                        radius: Look.roundHandles ? 5.5 : 0
                        color: "#FFFFFF"
                        border.width: 2
                        border.color: Look.handleBorder
                    }
                }
            }
            Pill {
                visible: selection.visible && win.picking
                x: Math.max(0, Math.min(win.sel.x, win.width - width))
                y: win.sel.y >= 32 ? win.sel.y - 30 : win.sel.y + 8
                bold: true
                text: win.sel.width + " × " + win.sel.height
            }

            // Window: the window under the pointer, outlined and named
            Rectangle {
                visible: Look.mono && win.picking && win.what === "window" && win.hoverHere
                x: win.hoverRect.x - 5; y: win.hoverRect.y - 5
                width: win.hoverRect.width + 10; height: win.hoverRect.height + 10
                color: "transparent"
                border.width: 6
                border.color: Look.hiRing
            }
            Rectangle {
                visible: win.picking && win.what === "window" && win.hoverHere
                x: win.hoverRect.x - 4; y: win.hoverRect.y - 4
                width: win.hoverRect.width + 8; height: win.hoverRect.height + 8
                radius: Look.hiR
                color: "transparent"
                border.width: 4
                border.color: Look.hi
            }
            Pill {
                visible: win.picking && win.what === "window" && win.hoverHere
                x: Math.max(4, Math.min(win.hoverRect.x + win.hoverRect.width / 2 - width / 2, win.width - width - 4))
                y: win.hoverRect.y - 29 >= 4 ? win.hoverRect.y - 29 : Math.max(4, win.hoverRect.y + 8)
                padding: 10
                bold: true
                text: win.hovered ? win.hovered.name + " · " + win.hovered.w + " × " + win.hovered.h : ""
            }

            // Screen: the whole screen outlined
            Rectangle {
                visible: Look.mono && win.picking && win.what === "screen" && ScreenshotApp.hoverOutput === win.output
                anchors.fill: parent
                color: "transparent"
                border.width: 5
                border.color: Look.hiRing
            }
            Rectangle {
                visible: win.picking && win.what === "screen" && ScreenshotApp.hoverOutput === win.output
                anchors.fill: parent
                color: "transparent"
                border.width: 4
                border.color: Look.hi
            }
            Pill {
                visible: win.picking && win.what === "screen" && ScreenshotApp.hoverOutput === win.output
                anchors.horizontalCenter: parent.horizontalCenter
                y: 48
                padding: 10
                bold: true
                text: (win.modelData.model ? win.modelData.model : qsTr("This screen")) + " · " + win.width + " × " + win.height
            }

            // The magnifier at the pointer (Colour: at the aim, which arrow keys move)
            Item {
                id: aimLayer
                readonly property bool colour: win.what === "colour"
                readonly property bool shown: win.picking && (colour ? ScreenshotApp.aimOutput === win.output && (win.pointerHere || keys.aimedByKey)
                                                                     : win.areaLike && win.pointerHere)
                readonly property real ax: colour ? (ScreenshotApp.aim.x + 0.5) / win.dpr : win.mx
                readonly property real ay: colour ? (ScreenshotApp.aim.y + 0.5) / win.dpr : win.my
                visible: shown
                anchors.fill: parent

                Shape {
                    x: Math.round(aimLayer.ax) - 14; y: Math.round(aimLayer.ay) - 14
                    width: 28; height: 28
                    ShapePath {
                        strokeColor: "#FFFFFF"; strokeWidth: 3.5; fillColor: "transparent"
                        PathSvg { path: "M14 2v9 M14 17v9 M2 14h9 M17 14h9" }
                    }
                    ShapePath {
                        strokeColor: "#0F172A"; strokeWidth: 1.5; fillColor: "transparent"
                        PathSvg { path: "M14 2v9 M14 17v9 M2 14h9 M17 14h9" }
                    }
                }
                Item {
                    id: loupeBox
                    readonly property int side: aimLayer.colour ? 154 : 117
                    readonly property int offX: aimLayer.colour ? 17 : 14
                    readonly property int offY: aimLayer.colour ? 19 : 14
                    readonly property int below: 12 + 24
                    // Beside and below the pointer, or the other side near an edge
                    x: aimLayer.ax + offX + side > win.width - 4 ? aimLayer.ax - offX - side : aimLayer.ax + offX
                    y: aimLayer.ay + offY + side + below > win.height - 4 ? aimLayer.ay - offY - side - below : aimLayer.ay + offY
                    width: side; height: side
                    // Shadow and the dark hairline around the white rim
                    Rectangle {
                        anchors.fill: parent; anchors.margins: -4
                        anchors.topMargin: -1; anchors.bottomMargin: -9
                        radius: Look.roundLoupe ? width / 2 : 0
                        color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.18)
                        visible: !Look.square
                    }
                    Rectangle {
                        anchors.fill: parent; anchors.margins: -1
                        radius: Look.roundLoupe ? width / 2 : 0
                        color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.5)
                    }
                    Rectangle {
                        anchors.fill: parent
                        radius: Look.roundLoupe ? width / 2 : 0
                        color: "#FFFFFF"
                    }
                    Loupe {
                        id: loupe
                        anchors.fill: parent
                        anchors.margins: 3
                        source: "frozen/" + win.output
                        generation: ScreenshotApp.generation
                        cells: aimLayer.colour ? 11 : 9
                        round: Look.roundLoupe
                        ring: Look.loupeRing
                        pixel: Qt.point(Math.floor(aimLayer.ax * win.dpr), Math.floor(aimLayer.ay * win.dpr))
                        dimColor: Look.shade
                        dimRect: !aimLayer.colour && win.hasSel
                                 ? Qt.rect(Math.round(win.sel.x * win.dpr), Math.round(win.sel.y * win.dpr),
                                           Math.round(win.sel.width * win.dpr), Math.round(win.sel.height * win.dpr))
                                 : Qt.rect(0, 0, 0, 0)
                    }
                    Pill {
                        x: 0
                        y: parent.height + 12
                        height: aimLayer.colour ? 24 : 22
                        code: aimLayer.colour
                        showSwatch: aimLayer.colour
                        swatch: loupe.colour
                        padding: 8
                        text: aimLayer.colour ? loupe.hex : "x " + Math.round(aimLayer.ax) + " · y " + Math.round(aimLayer.ay)
                    }
                }
            }

            // Scrolling: the hint inside the area
            Pill {
                id: scrollHint
                visible: win.phase === "scrolling" && win.hasSel
                x: win.sel.x + win.sel.width / 2 - width / 2
                y: win.sel.y + win.sel.height - 48
                height: 28
                radius: Look.pillR
                padding: 14
                fontSize: 12.5
                text: ScreenshotApp.message !== "" ? ScreenshotApp.message : qsTr("Scroll with the wheel, or press Space · Enter when you’re done")
            }
        }

        // Scrolling: the panel beside the area
        ScrollPanel {
            id: scrollPanel
            visible: win.phase === "scrolling" && win.hasSel
            height: Math.min(660, win.height - 120)
            y: Math.max(46, Math.min(60, win.height - height - 20))
            // Beside it on the screen (the area is in the screen's terms, this panel in
            // the turned ones for Urdu, Pashto or Arabic)
            readonly property real screenX: {
                if (win.sel.x + win.sel.width + 30 + width <= win.width - 10) return win.sel.x + win.sel.width + 30
                if (win.sel.x - 30 - width >= 10) return win.sel.x - 30 - width
                return win.width - width - 20
            }
            x: Say.rightToLeft ? win.width - screenX - width : screenX
            HoverHandler { id: panelHover }
            onXChanged: win.updateInput()
            onYChanged: win.updateInput()
            onVisibleChanged: win.updateInput()
        }

        // Colour: the copied colour, top right
        ColourCard {
            visible: win.picking && win.isBar && win.what === "colour" && ScreenshotApp.purpose === "" && ScreenshotApp.picked.hex !== undefined
            x: win.width - width - 20
            y: 46
            HoverHandler { id: cardHover }
        }

        // The bar and the hint under it, near the bottom (at the top when the
        // selection is down there)
        readonly property int bottomGap: Math.round(Math.min(146, win.height * 0.16))
        readonly property real lowBarY: win.height - bottomGap - 26 - 12 - bar.height
        readonly property bool barAtTop: win.hasSel && win.sel.y + win.sel.height > lowBarY - 8
                                         && win.sel.x < bar.x + bar.width && win.sel.x + win.sel.width > bar.x
        CaptureBar {
            id: bar
            visible: win.picking && win.isBar && ScreenshotApp.showBar
            x: Math.round((win.width - width) / 2)
            y: scene.barAtTop ? 46 : scene.lowBarY
            menusBelow: scene.barAtTop
            ctrl: win.ctrlDown
            HoverHandler { id: barHover }
        }
        Pill {
            id: hint
            visible: win.picking && win.isBar
            x: Math.round((win.width - width) / 2)
            y: bar.visible ? bar.y + bar.height + 12 : win.height - scene.bottomGap - 26
            height: 26
            radius: Look.pillR
            padding: 12
            text: ScreenshotApp.message !== "" ? ScreenshotApp.message : win.hintText()
            HoverHandler { id: pillHover }
        }

        // The timer
        Countdown {
            id: countdown
            visible: win.phase === "countdown" && win.isBar
            x: Math.round((win.width - width) / 2)
            y: Math.round((win.height - height) / 2)
            onXChanged: win.updateInput()
            onYChanged: win.updateInput()
        }

        // The flash when a shortcut takes a picture straight away
        Rectangle {
            id: flash
            anchors.fill: parent
            color: Look.mono && !Look.night ? "#000000" : "#FFFFFF"
            opacity: 0
            NumberAnimation on opacity { id: flashAnim; running: false; from: Theme.reduceMotion ? 0 : 0.45; to: 0; duration: Theme.durSlow; easing.type: Easing.OutQuad }
        }
    }

    function hintText() {
        if (ScreenshotApp.purpose === "pickColour") return qsTr("Click to pick a colour · arrow keys move one pixel · Esc cancels")
        if (mode === "record") {
            if (what === "window") return qsTr("Click the window to record · Tab picks the next one · Esc cancels")
            if (what === "screen") return qsTr("Click the screen to record · Enter records this one · Esc cancels")
            return qsTr("Drag over what to record · Enter starts recording · Esc cancels")
        }
        switch (mode) {
        case "window": return qsTr("Click a window · Tab picks the next one · Enter takes it · Esc cancels")
        case "screen": return qsTr("Click a screen · Enter takes this one · Esc cancels")
        case "scrolling": return qsTr("Drag over the part that scrolls · Enter starts · Esc cancels")
        case "text": return qsTr("Drag over the words · Enter copies them · Esc cancels")
        case "colour": return qsTr("Click to copy the colour · arrow keys move one pixel · Esc stops")
        default: return qsTr("Drag to select · arrow keys move it · Shift + arrows resize · Enter takes it · Esc cancels")
        }
    }

    // ---- The pointer -------------------------------------------------------------
    MouseArea {
        id: pointer
        anchors.fill: parent
        z: -1
        // (in the screen's terms, as what it draws is: onScreen)
        property bool upright: true
        enabled: win.picking
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton
        // The overlay draws its own crosshair there, so the pointer itself goes
        readonly property bool hidePointer: win.picking && (win.areaLike || win.what === "colour") && !win.overUi
        onHidePointerChanged: ScreenshotApp.setPointerHidden(pointer, hidePointer)
        Component.onCompleted: ScreenshotApp.setPointerHidden(pointer, hidePointer)

        property string drag: ""          // new, move, or a handle 0..7
        property point from
        property rect start

        function clampX(v) { return Math.max(0, Math.min(win.width, v)) }
        function clampY(v) { return Math.max(0, Math.min(win.height, v)) }
        function setLocal(x, y, w, h) {
            ScreenshotApp.setSelection(Qt.rect(win.gx + x, win.gy + y, w, h), win.output)
        }
        function handleAt(x, y) {
            if (!win.hasSel) return -1
            const s = win.sel
            const pts = [[s.x, s.y], [s.x + s.width / 2, s.y], [s.x + s.width, s.y], [s.x, s.y + s.height / 2],
                         [s.x + s.width, s.y + s.height / 2], [s.x, s.y + s.height], [s.x + s.width / 2, s.y + s.height],
                         [s.x + s.width, s.y + s.height]]
            for (let i = 0; i < pts.length; ++i)
                if (Math.abs(x - pts[i][0]) <= 9 && Math.abs(y - pts[i][1]) <= 9) return i
            return -1
        }
        function windowAt(x, y) {
            const px = win.gx + x, py = win.gy + y
            for (const v of ScreenshotApp.views)
                if (px >= v.x && px < v.x + v.w && py >= v.y && py < v.y + v.h) return v.id
            return -1
        }
        function track(x, y) {
            win.mx = x
            win.my = y
            if (win.what === "colour") ScreenshotApp.setAim(win.output, Qt.point(x * win.dpr, y * win.dpr))
            else if (win.what === "window") ScreenshotApp.hoverView = windowAt(x, y)
            else if (win.what === "screen") ScreenshotApp.hoverOutput = win.output
            keys.aimedByKey = false
        }

        onEntered: if (win.what === "screen") ScreenshotApp.hoverOutput = win.output
        onPositionChanged: (m) => {
            track(m.x, m.y)
            if (!pressed || !win.areaLike) return
            const x = clampX(m.x), y = clampY(m.y)
            if (drag === "new") {
                setLocal(Math.min(from.x, x), Math.min(from.y, y), Math.abs(x - from.x), Math.abs(y - from.y))
            } else if (drag === "move") {
                const nx = Math.max(0, Math.min(win.width - start.width, start.x + m.x - from.x))
                const ny = Math.max(0, Math.min(win.height - start.height, start.y + m.y - from.y))
                setLocal(nx, ny, start.width, start.height)
            } else if (drag !== "") {
                const h = parseInt(drag)
                let x1 = start.x, y1 = start.y, x2 = start.x + start.width, y2 = start.y + start.height
                if (h === 0 || h === 3 || h === 5) x1 = x
                if (h === 2 || h === 4 || h === 7) x2 = x
                if (h === 0 || h === 1 || h === 2) y1 = y
                if (h === 5 || h === 6 || h === 7) y2 = y
                setLocal(Math.min(x1, x2), Math.min(y1, y2), Math.abs(x2 - x1), Math.abs(y2 - y1))
            }
        }
        onPressed: (m) => {
            bar.closeMenus()
            track(m.x, m.y)
            win.ctrlDown = (m.modifiers & Qt.ControlModifier) !== 0
            if (!win.areaLike) { drag = ""; return }
            from = Qt.point(clampX(m.x), clampY(m.y))
            start = win.sel
            const h = handleAt(m.x, m.y)
            if (h >= 0) drag = String(h)
            else if (win.hasSel && m.x >= win.sel.x && m.x <= win.sel.x + win.sel.width && m.y >= win.sel.y && m.y <= win.sel.y + win.sel.height)
                drag = "move"
            else {
                drag = "new"
                ScreenshotApp.clearSelection()
            }
        }
        onReleased: (m) => {
            // A click without a drag leaves no area
            if (drag === "new" && (!win.hasSel || win.sel.width < 3 || win.sel.height < 3)) ScreenshotApp.clearSelection()
            drag = ""
        }
        onClicked: (m) => {
            const ctrl = (m.modifiers & Qt.ControlModifier) !== 0
            if (win.what === "window") { const id = windowAt(m.x, m.y); if (id >= 0) ScreenshotApp.takeWindow(id, ctrl) }
            else if (win.what === "screen") ScreenshotApp.takeScreen(win.output, ctrl)
            else if (win.what === "colour") ScreenshotApp.pickColourAt(win.output, Qt.point(m.x * win.dpr, m.y * win.dpr))
        }
        onDoubleClicked: (m) => {
            if (win.areaLike && win.hasSel && m.x >= win.sel.x && m.x <= win.sel.x + win.sel.width
                && m.y >= win.sel.y && m.y <= win.sel.y + win.sel.height)
                ScreenshotApp.take((m.modifiers & Qt.ControlModifier) !== 0)
        }
    }

    // ---- The keyboard (on the screen with the bar) -----------------------------------
    Item {
        id: keys
        focus: true
        // (the arrow keys move the area and the aim the way they point, in every language)
        property bool upright: true
        property bool aimedByKey: false
        Keys.onReleased: (e) => { if (e.key === Qt.Key_Control) win.ctrlDown = false }
        Keys.onPressed: (e) => {
            const ctrl = (e.modifiers & Qt.ControlModifier) !== 0
            const shift = (e.modifiers & Qt.ShiftModifier) !== 0
            if (e.key === Qt.Key_Control) { win.ctrlDown = true; return }
            e.accepted = true
            if (e.key === Qt.Key_Escape) {
                if (bar.menuOpen) bar.closeMenus()
                else ScreenshotApp.cancel()
                return
            }
            if (win.phase === "scrolling") {
                if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) ScreenshotApp.finishScrolling()
                else if (e.key === Qt.Key_Space || e.key === Qt.Key_PageDown) ScreenshotApp.scrollStep()
                return
            }
            if (!win.picking) return
            const dx = e.key === Qt.Key_Left ? -1 : e.key === Qt.Key_Right ? 1 : 0
            const dy = e.key === Qt.Key_Up ? -1 : e.key === Qt.Key_Down ? 1 : 0
            if (e.key === Qt.Key_Return || e.key === Qt.Key_Enter) {
                if (win.what === "colour") ScreenshotApp.pickAtAim()
                else ScreenshotApp.take(ctrl)
            } else if (dx !== 0 || dy !== 0) {
                if (win.what === "colour") { aimedByKey = true; ScreenshotApp.moveAim(dx, dy) }
                else if (win.areaLike) ScreenshotApp.nudgeSelection(dx * (ctrl ? 10 : 1), dy * (ctrl ? 10 : 1), shift)
            } else if (e.key === Qt.Key_Tab || e.key === Qt.Key_Backtab) {
                if (win.what === "window") ScreenshotApp.nextView(e.key === Qt.Key_Backtab || shift ? -1 : 1)
            } else {
                e.accepted = false
            }
        }
    }

    // Over everything else in the overlay
    AskCard {
        id: askCard
        anchors.fill: parent
        output: win.output
    }
}
