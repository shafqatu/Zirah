import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Paint
import "PaintIcons.js" as Icons

// Paint: the window from the design, drawn as USB Maker draws its window: the
// theme's backdrop with floating panels. The tools on the left; the tool's
// bar, the picture and the status line in the middle; colour and layers on
// the right, or the panel of what's being done (tidy shapes, selecting,
// adjusting, filters, saving).
Window {
    id: root
    readonly property var demo: PaintApp.demo
    readonly property bool demoMode: demo.step !== undefined
    width: demoMode ? 1068 : 1200
    height: demoMode ? 742 : 800
    minimumWidth: 860; minimumHeight: 560
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("%1 — Paint").arg(PaintApp.title)

    // The desktop's look, live (or the one --screenshot asks for)
    Binding { target: Theme; property: "name"; value: root.demoMode ? root.demo.theme : Appearance.theme }
    Binding { target: Theme; property: "night"; value: root.demoMode ? root.demo.dark === true : Appearance.dark }
    Binding { target: Theme; property: "level"; value: root.demoMode ? "Basic" : Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            if (root.demoMode) return ""
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: root.demoMode ? "" : Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: root.demoMode ? true : Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: root.demoMode ? "" : Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: root.demoMode ? "" : Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: root.demoMode ? 1.0 : Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    property alias canvas: canvas

    // ---- tools --------------------------------------------------------------------------------
    readonly property string tool: PaintApp.settings.tool || "brush"
    readonly property bool selecting: tool === "rect" || tool === "lasso" || tool === "wand" || tool === "samecolour"
    property string panelOverride: ""          // "tidy" or "save" while open
    readonly property string rightMode: panelOverride === "save" ? "save"
                                      : selecting ? "select" : tool === "adjust" ? "adjust" : tool === "filters" ? "filters"
                                      : panelOverride === "tidy" ? "tidy" : "main"
    property string pickReturn: ""             // the tool to go back to after picking a colour
    readonly property bool modal: newSheet.visible || openSheet.visible || confirm.visible || textEntry.visible

    function chooseTool(id) {
        if (id === tool) { canvas.forceActiveFocus(); return }
        closePopups()
        if (tool === "adjust") PaintApp.endAdjust()
        if (tool === "filters") PaintApp.cancelFilter()
        if (panelOverride === "tidy" && id !== "brush" && id !== "pencil") panelOverride = ""
        if (panelOverride === "save") panelOverride = ""
        if (id !== "picker") pickReturn = ""
        if (id === "wand" || id === "samecolour") PaintApp.set("select.touching", id === "wand")
        PaintApp.set("tool", id)
        if (id === "adjust") PaintApp.startAdjust()
        if (id === "filters") PaintApp.startFilters()
        canvas.forceActiveFocus()
    }
    function toggleTidyPanel() {
        closePopups()
        panelOverride = panelOverride === "tidy" ? "" : "tidy"
    }
    function closePopups() {
        brushPopup.visible = false
        blendPopup.visible = false
    }
    function chipClicked(chip) {
        const p = chip.mapToItem(frame, 0, chip.height + 4)
        if (tool === "brush" || tool === "pencil" || tool === "spray" || tool === "eraser") {
            blendPopup.visible = false
            brushPopup.visible = !brushPopup.visible
            return
        }
        closePopups()
        if (tool === "shapes") {
            const names = { rectangle: qsTr("Rectangle"), ellipse: qsTr("Ellipse"), line: qsTr("Line"), arrow: qsTr("Arrow"), triangle: qsTr("Triangle"), diamond: qsTr("Diamond") }
            menu.openAt(p.x, p.y, Icons.shapeKinds.map((k) => ({ id: "shape:" + k.id, label: names[k.id], checked: PaintApp.settings["shape.kind"] === k.id })))
        } else if (selecting) {
            menu.openAt(p.x, p.y, [
                { id: "tool:rect", label: qsTr("Rectangle"), checked: tool === "rect" },
                { id: "tool:lasso", label: qsTr("Lasso"), checked: tool === "lasso" },
                { id: "tool:wand", label: qsTr("Magic wand"), checked: tool === "wand" },
                { id: "tool:samecolour", label: qsTr("Same colour"), checked: tool === "samecolour" },
                { separator: true },
                { id: "selectAll", label: qsTr("Select everything"), shortcut: "Ctrl+A" },
                { id: "deselect", label: qsTr("Select nothing"), shortcut: "Ctrl+Shift+A", enabled: PaintApp.hasSelection },
                { id: "invert", label: qsTr("Everything else"), shortcut: "Ctrl+Shift+I" }
            ])
        } else if (tool === "filters") {
            const f = PaintApp.settings["filter.kind"]
            menu.openAt(p.x, p.y, [
                { id: "filter:blur", label: qsTr("Blur"), checked: f === "blur" }, { id: "filter:sharpen", label: qsTr("Sharpen"), checked: f === "sharpen" },
                { id: "filter:pixelate", label: qsTr("Pixelate"), checked: f === "pixelate" }, { id: "filter:grain", label: qsTr("Grain"), checked: f === "grain" }
            ])
        } else if (tool === "adjust") {
            menu.openAt(p.x, p.y, [
                { id: "adjust:keep", label: qsTr("Keep it"), enabled: PaintApp.adjustPending },
                { id: "adjust:reset", label: qsTr("Back to how it was"), enabled: PaintApp.adjustPending },
                { separator: true },
                { id: "adjust:split", label: qsTr("Before and after"), checked: PaintApp.settings["adjust.split"] === true }
            ])
        }
    }
    function zoomMenu(chip) {
        const p = chip.mapToItem(frame, 0, -4)
        menu.menuWidth = 180
        menu.openAt(p.x, p.y - 190, [
            { id: "fit", label: qsTr("Fit the window"), shortcut: "Ctrl+0" },
            { id: "zoom:50", label: "50%" }, { id: "zoom:100", label: "100%", shortcut: "Ctrl+1" }, { id: "zoom:200", label: "200%" },
            { separator: true },
            { id: "zoomIn", label: qsTr("Zoom in"), shortcut: "Ctrl++" }, { id: "zoomOut", label: qsTr("Zoom out"), shortcut: "Ctrl+−" }
        ])
    }

    // ---- files ------------------------------------------------------------------------------------
    property var afterSave: null
    function whenSaved(then) {
        // Unsaved changes first: save, don't, or stay
        if (!PaintApp.modified) { then(); return }
        confirm.ask(qsTr("Save changes to “%1”?").arg(PaintApp.title), qsTr("If you don't save, your changes are lost."), qsTr("Save"),
                    () => { afterSave = then; run("save") },
                    { danger: false, alt: qsTr("Don't Save"), onAlt: then })
    }
    function openSaving() {
        closePopups()
        panelOverride = "save"
        Qt.callLater(savePanel.reset)
    }
    function saveAs(name, kind) {
        const info = PaintApp.saveInfo(name, kind)
        const write = () => {
            const r = PaintApp.save(name, kind)
            if (!r.ok) return
            panelOverride = ""
            const f = afterSave
            afterSave = null
            if (f) f()
        }
        const replace = () => {
            if (info.exists && !info.same)
                confirm.ask(qsTr("Replace “%1”?").arg(info.fileName), qsTr("A picture with that name is already in %1. Saving replaces it.").arg(info.folder),
                            qsTr("Replace"), write)
            else write()
        }
        if (info.joins) {
            const kinds = { png: "PNG", jpeg: "JPEG", webp: "WebP" }
            confirm.ask(qsTr("Join the layers?"),
                        qsTr("A %1 file holds one picture, so the %2 layers are joined in it. They stay apart here; save as a Paint picture (.ora) to keep them in a file.")
                            .arg(kinds[kind]).arg(PaintApp.layers.length),
                        qsTr("Join and Save"), replace, { danger: false })
            return
        }
        replace()
    }
    function openPaths(paths) {
        if (!paths || paths.length === 0) return
        whenSaved(() => {
            if (PaintApp.openPath(paths[0]) && paths.length > 1) PaintApp.addAsLayers(paths.slice(1))
            canvas.fit()
        })
    }
    property bool closing: false
    onClosing: (close) => {
        if (closing || !PaintApp.modified || demoMode) return
        close.accepted = false
        whenSaved(() => { closing = true; root.close() })
    }
    Connections {
        target: PaintApp
        function onOpenRequested(paths) { root.openPaths(paths) }
        function onRaiseRequested() { root.raise(); root.requestActivate() }
        function onToast(title, text) { root.showToast(title, text, false) }
    }

    // ---- actions --------------------------------------------------------------------------------------
    function run(id) {
        switch (id) {
        case "new": closePopups(); whenSaved(() => newSheet.open()); break
        case "open": closePopups(); whenSaved(() => openSheet.open()); break
        case "save": if (!PaintApp.saveAgain()) openSaving(); else { const f = afterSave; afterSave = null; if (f) f() } break
        case "saveAs": openSaving(); break
        case "undo": PaintApp.undo(); break
        case "redo": PaintApp.redo(); break
        case "copy": PaintApp.copy(); break
        case "cut": PaintApp.cut(); break
        case "paste": PaintApp.paste(canvas.visibleCentre()); break
        case "selectAll": PaintApp.selectAll(); break
        case "deselect": PaintApp.deselect(); break
        case "invert": PaintApp.invertSelection(); break
        case "fill": PaintApp.fillSelection(); break
        case "clear": PaintApp.clearSelection(); break
        case "transform": canvas.startTransform(); break
        case "newLayer": PaintApp.addLayer(); break
        case "swap": PaintApp.swapColours(); break
        case "zoomIn": canvas.zoomIn(); break
        case "zoomOut": canvas.zoomOut(); break
        case "fit": canvas.fit(); break
        case "adjust:keep": PaintApp.keepAdjust(); break
        case "adjust:reset": PaintApp.resetAdjust(); break
        case "adjust:split": PaintApp.set("adjust.split", PaintApp.settings["adjust.split"] !== true); break
        case "escape":
            if (brushPopup.visible || blendPopup.visible) { closePopups(); break }
            if (panelOverride !== "") { panelOverride = ""; afterSave = null; break }
            if (canvas.transforming) { canvas.finishTransform(false); break }
            if (canvas.cropping) { canvas.cancelCrop(); break }
            if (PaintApp.hasSelection) PaintApp.deselect()
            break
        case "biggerBrush": case "smallerBrush": {
            const t = tool === "shapes" ? "shapes" : tool
            if (["brush", "pencil", "spray", "eraser", "shapes"].indexOf(t) < 0) break
            const v = PaintApp.toolValue(t, "size")
            PaintApp.setToolValue(t, "size", id === "biggerBrush" ? Math.min(200, Math.max(v + 1, Math.round(v * 1.2))) : Math.max(1, Math.min(v - 1, Math.round(v / 1.2))))
            break
        }
        default:
            if (id.startsWith("shape:")) PaintApp.set("shape.kind", id.slice(6))
            else if (id.startsWith("tool:")) chooseTool(id.slice(5))
            else if (id.startsWith("filter:")) PaintApp.setFilter(id.slice(7))
            else if (id.startsWith("zoom:")) canvas.zoomTo(parseInt(id.slice(5)))
        }
    }

    // ---- messages ------------------------------------------------------------------------------------------
    property string toastTitle: ""
    property string toastText: ""
    property bool toastShape: false
    function showToast(title, text, shape) {
        toastTitle = title
        toastText = text
        toastShape = shape
        toastTimer.restart()
    }
    Timer { id: toastTimer; interval: 5000; onTriggered: root.toastTitle = "" }
    function tidiedName(name) {
        switch (name) {
        case "circle": return qsTr("Tidied into a circle.")
        case "ellipse": return qsTr("Tidied into an ellipse.")
        case "square": return qsTr("Tidied into a square.")
        case "rectangle": return qsTr("Tidied into a rectangle.")
        case "triangle": return qsTr("Tidied into a triangle.")
        case "diamond": return qsTr("Tidied into a diamond.")
        case "arrow": return qsTr("Tidied into an arrow.")
        case "line": return qsTr("Tidied into a line.")
        }
        return qsTr("Tidied.")
    }

    // ---- keys ---------------------------------------------------------------------------------------------------
    component Key: Shortcut { enabled: !root.modal }
    Key { sequence: StandardKey.New; onActivated: root.run("new") }
    Key { sequence: StandardKey.Open; onActivated: root.run("open") }
    Key { sequence: StandardKey.Save; onActivated: root.run("save") }
    Key { sequence: "Ctrl+Shift+S"; onActivated: root.run("saveAs") }
    Key { sequences: [StandardKey.Undo]; onActivated: root.run("undo") }
    Key { sequences: ["Ctrl+Shift+Z", "Ctrl+Y"]; onActivated: root.run("redo") }
    Key { sequences: [StandardKey.Copy]; onActivated: root.run("copy") }
    Key { sequences: [StandardKey.Cut]; onActivated: root.run("cut") }
    Key { sequences: [StandardKey.Paste]; onActivated: root.run("paste") }
    Key { sequence: StandardKey.SelectAll; onActivated: root.run("selectAll") }
    Key { sequences: ["Ctrl+Shift+A", "Ctrl+D"]; onActivated: root.run("deselect") }
    Key { sequence: "Ctrl+Shift+I"; onActivated: root.run("invert") }
    Key { sequences: [StandardKey.Delete, "Backspace"]; enabled: !root.modal && PaintApp.hasSelection; onActivated: root.run("clear") }
    Key { sequence: "Ctrl+T"; onActivated: root.run("transform") }
    Key { sequence: "Ctrl+Shift+N"; onActivated: root.run("newLayer") }
    Key { sequences: ["Ctrl+=", "Ctrl++", StandardKey.ZoomIn]; onActivated: root.run("zoomIn") }
    Key { sequences: ["Ctrl+-", StandardKey.ZoomOut]; onActivated: root.run("zoomOut") }
    Key { sequence: "Ctrl+0"; onActivated: root.run("fit") }
    Key { sequence: "Ctrl+1"; onActivated: canvas.zoomTo(100) }
    Key { sequence: "Escape"; onActivated: root.run("escape") }
    Key { sequence: "X"; onActivated: root.run("swap") }
    Key { sequence: "]"; onActivated: root.run("biggerBrush") }
    Key { sequence: "["; onActivated: root.run("smallerBrush") }
    Repeater {
        model: Icons.rail.filter((r) => r && r.key)
        delegate: Item {
            id: keyItem
            required property var modelData
            Shortcut { sequence: keyItem.modelData.key; enabled: !root.modal; onActivated: root.chooseTool(keyItem.modelData.id) }
        }
    }

    // ---- the window --------------------------------------------------------------------------------------------
    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: root.t.panelGap
        WindowBackdrop { anchors.fill: parent; radius: root.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: PaintApp.modified && !root.demoMode ? qsTr("%1 — Edited").arg(PaintApp.title) : qsTr("%1 — Paint").arg(PaintApp.title)
            clear: true
            active: root.active || root.demoMode
            maximized: root.maximized
            radius: root.radius
            onCloseClicked: root.close()
            onMinimizeClicked: WindowControl.minimize(root)
            onMaximizeClicked: WindowControl.toggleMaximize(root)
            onDragStarted: WindowControl.startMove(root)
        }

        Item {
            id: panels
            x: frame.gap; y: titleBar.height + (root.t.titleClear ? 0 : frame.gap)
            width: parent.width - 2 * frame.gap; height: parent.height - y - frame.gap

            // The tools
            Panel {
                id: railPanel
                kind: "side"
                width: 52; height: parent.height
                ToolRail {
                    anchors.fill: parent
                    tool: root.tool
                    onChosen: (id) => root.chooseTool(id)
                    onColourClicked: { if (root.panelOverride === "tidy") root.panelOverride = ""; root.closePopups() }
                }
            }

            // Colour and layers, or what's being done
            Panel {
                id: rightPanel
                kind: "side"
                anchors.right: parent.right
                width: 250; height: parent.height
                Item {
                    anchors.fill: parent; anchors.margins: 14
                    Column {
                        visible: root.rightMode === "main"
                        anchors.fill: parent
                        spacing: 14
                        ColourPanel {
                            id: colourPanel
                            width: parent.width
                            onPickFromPicture: { const back = root.tool === "picker" ? "" : root.tool; root.chooseTool("picker"); root.pickReturn = back }
                        }
                        LayersPanel {
                            width: parent.width
                            height: parent.height - colourPanel.height - 14
                            onBlendClicked: { root.closePopups(); blendPopup.visible = true }
                        }
                    }
                    TidyPanel { visible: root.rightMode === "tidy"; width: parent.width }
                    SelectPanel {
                        visible: root.rightMode === "select"
                        width: parent.width
                        tool: root.tool
                        onChosen: (id) => root.chooseTool(id)
                    }
                    AdjustPanel { visible: root.rightMode === "adjust"; width: parent.width }
                    FiltersPanel { visible: root.rightMode === "filters"; width: parent.width }
                    SavePanel {
                        id: savePanel
                        visible: root.rightMode === "save"
                        width: parent.width
                        onSaveClicked: (name, kind) => root.saveAs(name, kind)
                        onCancelClicked: { root.panelOverride = ""; root.afterSave = null }
                    }
                }
            }

            // The picture
            Panel {
                id: middle
                anchors.left: railPanel.right; anchors.leftMargin: frame.gap
                anchors.right: rightPanel.left; anchors.rightMargin: frame.gap
                height: parent.height

                OptionBar {
                    id: optionBar
                    width: parent.width
                    win: root
                }
                Rectangle {
                    id: area
                    anchors.top: optionBar.bottom; anchors.bottom: status.top
                    width: parent.width
                    color: Tokens.around
                    clip: true

                    PaintCanvas {
                        id: canvas
                        anchors.fill: parent
                        tool: root.tool
                        focus: true
                        monoLook: Tokens.mono
                        squareLook: Tokens.square
                        inkColour: Tokens.ink
                        split: root.tool === "adjust" && PaintApp.settings["adjust.split"] === true && PaintApp.adjustPending && PaintApp.settings["adjust.preview"] === true
                        onTextRequested: (docPos, itemPos) => textEntry.start(docPos, itemPos)
                        onColourPicked: (c) => {
                            PaintApp.setColour(c)
                            if (root.pickReturn !== "") { const back = root.pickReturn; root.pickReturn = ""; PaintApp.useColour(c); root.chooseTool(back) }
                        }
                        onBlocked: (why) => root.showToast(why === "locked" ? qsTr("“%1” is locked.").arg(PaintApp.currentLayerName)
                                                                           : why === "hidden" ? qsTr("“%1” is hidden.").arg(PaintApp.currentLayerName) : qsTr("There's no layer to paint on."),
                                                           why === "locked" ? qsTr("Unlock it in Layers to paint on it.") : why === "hidden" ? qsTr("Show it in Layers to paint on it.") : "", false)
                        onTidied: (name) => root.showToast(root.tidiedName(name), qsTr("Ctrl+Z for the rough one"), true)
                        onMessage: (text) => root.showToast(text, "", false)
                        onTouched: root.closePopups()
                    }

                    // Before and after: the line to drag, and the two names
                    Item {
                        id: splitView
                        anchors.fill: parent
                        visible: canvas.split
                        readonly property rect pic: canvas.pictureRect
                        readonly property real lineX: pic.x + pic.width * canvas.splitAt
                        Rectangle {
                            x: splitView.lineX - 1; y: Math.max(0, splitView.pic.y)
                            width: 2; height: Math.min(area.height, splitView.pic.y + splitView.pic.height) - y
                            color: "#FFFFFF"
                            Rectangle { anchors.fill: parent; anchors.margins: -2; z: -1; color: Qt.rgba(0, 0, 0, 0.18); radius: 2 }
                        }
                        Rectangle {
                            id: knob
                            x: splitView.lineX - 14
                            y: Math.max(0, splitView.pic.y) + (Math.min(area.height, splitView.pic.y + splitView.pic.height) - Math.max(0, splitView.pic.y)) / 2 - 14
                            width: 28; height: 28; radius: Tokens.round ? 14 : 0
                            color: "#FFFFFF"
                            border.width: Tokens.mono ? 1 : 0; border.color: "#000000"
                            PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.2; path: Icons.split; color: "#0F172A" }
                            Accessible.role: Accessible.Slider
                            Accessible.name: qsTr("Before and after")
                        }
                        MouseArea {
                            x: splitView.lineX - 16; y: knob.y - 200; width: 32; height: 428
                            cursorShape: Qt.SplitHCursor
                            onPositionChanged: (e) => { if (pressed) canvas.splitAt = (mapToItem(area, e.x, e.y).x - splitView.pic.x) / Math.max(1, splitView.pic.width) }
                        }
                        Repeater {
                            model: [{ label: qsTr("Before"), left: true }, { label: qsTr("After"), left: false }]
                            delegate: Rectangle {
                                required property var modelData
                                x: modelData.left ? Math.max(8, splitView.pic.x + 12) : Math.min(area.width - 8, splitView.pic.x + splitView.pic.width - 12) - width
                                y: Math.max(8, splitView.pic.y + 12)
                                width: label.implicitWidth + 18; height: label.implicitHeight + 6
                                radius: Tokens.pillR
                                color: Tokens.mono ? "#000000" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.7)
                                Text { id: label; anchors.centerIn: parent; text: parent.modelData.label; color: "#FFFFFF"; font.family: Tokens.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                            }
                        }
                    }

                    // What to do with the selection
                    SelectionBar {
                        id: selectionBar
                        readonly property rect sel: canvas.selectionRect
                        visible: PaintApp.hasSelection && root.selecting && !canvas.transforming
                        highlightFirst: root.demoMode
                        x: Math.max(8, Math.min(area.width - width - 8, sel.x + sel.width / 2 - width / 2))
                        y: sel.y + sel.height + 12 + height <= area.height - 8 ? sel.y + sel.height + 12 : Math.max(8, Math.min(area.height - height - 8, sel.y + sel.height - height - 12))
                        onAction: (id) => root.run(id)
                    }

                    TextEntry { id: textEntry; canvas: canvas; onDone: canvas.forceActiveFocus() }

                    // A note on the picture: tidied shapes, saving, a locked layer
                    Item {
                        id: toast
                        visible: root.toastTitle !== ""
                        readonly property rect pic: canvas.pictureRect
                        width: Math.min(toastRow.implicitWidth + 24, area.width - 24)
                        height: 30
                        x: Math.round(Math.max(12, Math.min(area.width - width - 12, pic.x + pic.width / 2 - width / 2)))
                        y: Math.round(Math.min(area.height, pic.y + pic.height) - 14 - height)
                        Accessible.role: Accessible.AlertMessage
                        Accessible.name: root.toastTitle + " " + root.toastText
                        Repeater {
                            model: Tokens.square ? 0 : 3
                            delegate: Rectangle {
                                required property int index
                                x: -index; y: 2 + index * 2
                                width: toast.width + 2 * index; height: toast.height + index
                                radius: Tokens.pillR + index
                                color: Qt.rgba(0, 0, 0, Tokens.dark ? 0.14 : 0.06)
                            }
                        }
                        Rectangle { visible: Tokens.square; x: 3; y: 3; width: parent.width; height: parent.height; color: Tokens.mono ? Tokens.ink : Qt.rgba(0, 0, 0, 0.35) }
                        Rectangle { anchors.fill: parent; radius: Tokens.pillR; color: Tokens.pop; border.width: 1; border.color: Tokens.popBorder }
                        Row {
                            id: toastRow
                            anchors.centerIn: parent
                            spacing: 8
                            PathIcon { visible: root.toastShape; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.2; path: Icons.circle; color: Tokens.okInk }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: root.toastTitle; color: Tokens.popText; font.family: Tokens.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { anchors.verticalCenter: parent.verticalCenter; visible: text !== ""; text: root.toastText; color: Tokens.popMuted; font.family: Tokens.font; font.pixelSize: Theme.fs(12.5) }
                        }
                        MouseArea { anchors.fill: parent; onClicked: { root.toastTitle = ""; if (root.toastShape) root.toggleTidyPanel() } }
                    }

                    BrushPopup {
                        id: brushPopup
                        visible: false
                        x: 12; y: 6
                        tool: ["brush", "pencil", "spray", "eraser"].indexOf(root.tool) >= 0 ? root.tool : "brush"
                        onClosed: visible = false
                    }
                    BlendPopup {
                        id: blendPopup
                        visible: false
                        x: area.width - width - 10
                        y: Math.max(8, Math.min(150, area.height - height - 10))
                        onClosed: visible = false
                    }
                    NewSheet { id: newSheet; anchors.fill: parent; onMade: canvas.fit(); onClosed: canvas.forceActiveFocus() }
                    OpenSheet { id: openSheet; anchors.fill: parent; onChosen: (path) => { PaintApp.openPath(path); canvas.fit() }; onClosed: canvas.forceActiveFocus() }
                }
                StatusBar {
                    id: status
                    anchors.bottom: parent.bottom
                    width: parent.width
                    canvas: canvas
                    onZoomClicked: (chip) => root.zoomMenu(chip)
                }
            }
        }

        // Pictures dropped on the window open in it
        DropArea {
            anchors.fill: parent
            keys: ["text/uri-list"]
            onDropped: (drop) => {
                if (!drop.hasUrls) return
                drop.accept(Qt.CopyAction)
                const paths = drop.urls.map((u) => PaintApp.localPath(u.toString())).filter((p) => PaintApp.isPicture(p))
                if (paths.length === 0) return
                root.openPaths(paths)
            }
        }

        // Outline for the rounded themes (the compositor draws the classic ones)
        Rectangle {
            anchors.fill: parent
            z: 120
            visible: root.t.appDrawsOutline && !root.maximized
            radius: root.radius
            color: "transparent"
            border.width: 1
            border.color: root.t.winOutline
        }

        ContextMenu {
            id: menu
            menuWidth: 220
            onChosen: (id) => root.run(id)
            onClosed: { canvas.forceActiveFocus(); menuWidth = 220 }
        }
        ConfirmDialog { id: confirm; onClosed: canvas.forceActiveFocus() }
    }

    // A tool kept from last time that only makes sense while working on something
    Component.onCompleted: {
        if (!demoMode && (tool === "adjust" || tool === "filters" || tool === "picker")) PaintApp.set("tool", "brush")
        if (demoMode) demoTimer.start()
        canvas.forceActiveFocus()
    }

    // --screenshot: the design's steps, set up as the boards show them
    Timer {
        id: demoTimer
        interval: 250
        onTriggered: {
            const step = root.demo.step
            canvas.fit()
            switch (step) {
            case "Painting":
            case "Brushes":
            case "Layers":
                canvas.pretendTablet()
                canvas.showPointerAt(624, 84)
                if (step === "Brushes") brushPopup.visible = true
                if (step === "Layers") blendPopup.visible = true
                break
            case "Tidy shapes":
                root.panelOverride = "tidy"
                canvas.drawStroke(PaintApp.demoStroke(), true)
                canvas.showPointerAt(200, 92)
                break
            case "Selections":
                canvas.showPointerAt(300, 120)
                break
            case "Adjust":
                PaintApp.startAdjust()
                PaintApp.setAdjust("brightness", 8)
                PaintApp.setAdjust("contrast", 8)
                PaintApp.setAdjust("saturation", 45)
                canvas.splitAt = 0.5
                canvas.showPointerAt(120, 290)
                break
            case "Filters":
                PaintApp.startFilters()
                canvas.showPointerAt(120, 290)
                break
            default:
                if (root.tool === "adjust") PaintApp.startAdjust()
                if (root.tool === "filters") PaintApp.startFilters()
                canvas.showPointerAt(120, 290)
                break
            case "New and save":
                canvas.pretendTablet()
                newSheet.open()
                root.panelOverride = "save"
                savePanel.reset(true)
                canvas.showPointerAt(120, 290)
                break
            }
        }
    }
}
