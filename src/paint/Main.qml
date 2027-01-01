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
    minimumWidth: 860; minimumHeight: 540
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
    property string panelOverride: ""          // "tidy", "save" or "layers" (Layer › Rename) while open
    readonly property string rightMode: panelOverride === "save" ? "save" : panelOverride === "layers" ? "main"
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
        if (panelOverride === "save" || panelOverride === "layers") panelOverride = ""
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
    // The tool chip's and the zoom chip's menus: those commands of the list
    function itemsOf(ids) {
        const all = commands.collect(true)
        return ids.map((id) => id === "" ? { separator: true } : commands.find(all, id)).filter((e) => !!e)
    }
    function chipClicked(chip) {
        const p = chip.mapToItem(frame, 0, chip.height + 4)
        if (tool === "brush" || tool === "pencil" || tool === "spray" || tool === "eraser") {
            blendPopup.visible = false
            brushPopup.visible = !brushPopup.visible
            return
        }
        closePopups()
        if (tool === "shapes") menu.openAt(p.x, p.y, itemsOf(Icons.shapeKinds.map((k) => "shape:" + k.id)))
        else if (selecting) menu.openAt(p.x, p.y, itemsOf(["tool:rect", "tool:lasso", "tool:wand", "tool:samecolour", "", "selectAll", "deselect", "invert"]))
        else if (tool === "filters") menu.openAt(p.x, p.y, itemsOf(["filter:blur", "filter:sharpen", "filter:pixelate", "filter:grain"]))
        else if (tool === "adjust") menu.openAt(p.x, p.y, itemsOf(["adjust:keep", "adjust:reset", "", "adjust:split"]))
    }
    function zoomMenu(chip) {
        const p = chip.mapToItem(frame, 0, -4)
        menu.menuWidth = 200
        menu.openAt(p.x, p.y - 190, itemsOf(["fit", "zoom:50", "actualSize", "zoom:200", "", "zoomIn", "zoomOut"]))
    }

    // ---- the commands: one list for the menu button, the top bar, the tool bar's tips and the keys ----
    CommandList {
        id: commands
        window: root
        appName: qsTr("Paint")
        helpAbout: "app:org.zirah.Paint"
        spelling: true     // Edit › Next Misspelt Word, Check Spelling Here (SpellCheck.qml)
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("tools"),
                { id: "select", title: qsTr("Select"), icon: Icons.rect }, { id: "image", title: qsTr("Image", "Paint's menu for the whole picture: size, turn, flip"), icon: Icons.image },
                { id: "layer", title: qsTr("Layer"), icon: Icons.layers }]
        entries: () => root.commandEntries()
        onTriggered: (id) => root.run(id)
    }
    function tipOf(id) { return commands.tipOf(id) }        // the icon buttons' tips (HoverTip)
    // The keys, once: the list and the shortcuts below read them (the rail's letters are in PaintIcons.js)
    readonly property var keys: ({ new: "Ctrl+N", open: "Ctrl+O", save: "Ctrl+S", saveAs: "Ctrl+Shift+S", undo: "Ctrl+Z", redo: "Ctrl+Shift+Z",
                                   cut: "Ctrl+X", copy: "Ctrl+C", paste: "Ctrl+V", clear: "Del", selectAll: "Ctrl+A", deselect: "Ctrl+Shift+A",
                                   invert: "Ctrl+Shift+I", transform: "Ctrl+T", newLayer: "Ctrl+Shift+N", zoomIn: "Ctrl++", zoomOut: "Ctrl+-",
                                   fit: "Ctrl+0", actualSize: "Ctrl+1", swap: "X", biggerBrush: "]", smallerBrush: "[" })
    readonly property var toolLabels: ({
        brush: qsTr("Brush"), pencil: qsTr("Pencil"), spray: qsTr("Spray"), eraser: qsTr("Eraser"), fill: qsTr("Fill"),
        shapes: qsTr("Shapes"), text: qsTr("Text"), picker: qsTr("Pick a Colour"), rect: qsTr("Select a Rectangle"), lasso: qsTr("Lasso"),
        wand: qsTr("Magic Wand"), samecolour: qsTr("Same Colour"), move: qsTr("Move"), crop: qsTr("Crop"), adjust: qsTr("Adjust"), filters: qsTr("Filters") })
    readonly property var toolMenus: ({ rect: "select", lasso: "select", wand: "select", adjust: "image", filters: "image" })
    function commandEntries() {
        const sel = PaintApp.hasSelection
        const pickFirst = qsTr("Select part of the picture first")
        const painting = ["brush", "pencil", "spray", "eraser", "shapes"].indexOf(tool) >= 0
        const transforming = canvas.transforming
        const cropping = canvas.cropping
        const layer = PaintApp.layers.find((l) => l.current) || null
        const toolEntry = (r) => ({ id: "tool:" + r.id, menu: toolMenus[r.id] || "tools", label: toolLabels[r.id], shortcut: r.key || "",
                                    checked: tool === r.id, words: r.id === "rect" || r.id === "lasso" || r.id === "wand" ? qsTr("select marquee") : "" })
        const list = [
            { id: "new", menu: "file", label: qsTr("New Picture…"), shortcut: keys.new, words: qsTr("blank canvas size") },
            commands.std("open", { shortcut: keys.open }),
            { separator: true, menu: "file" },
            commands.std("save", { shortcut: keys.save }),
            commands.std("saveAs", { shortcut: keys.saveAs, words: qsTr("copy rename png jpeg webp export") }),

            commands.std("undo", { shortcut: keys.undo, enabled: PaintApp.canUndo || transforming, reason: qsTr("Nothing to undo") }),
            commands.std("redo", { shortcut: keys.redo, enabled: PaintApp.canRedo, reason: qsTr("Nothing to redo") }),
            { separator: true, menu: "edit" },
            commands.std("cut", { shortcut: keys.cut, enabled: sel, reason: pickFirst }),
            commands.std("copy", { shortcut: keys.copy, words: qsTr("clipboard the layer") }),
            commands.std("paste", { shortcut: keys.paste }),
            { id: "clear", menu: "edit", label: qsTr("Clear"), shortcut: keys.clear, enabled: sel, reason: pickFirst, words: qsTr("delete erase remove") },
            { id: "fill", menu: "edit", label: qsTr("Fill with the Colour"), enabled: sel, reason: pickFirst, words: qsTr("paint bucket") },
            { separator: true, menu: "edit" },
            { id: "transform", menu: "edit", label: qsTr("Turn or Resize"), shortcut: keys.transform, enabled: !transforming,
              reason: qsTr("Turning or resizing already"), words: qsTr("rotate scale transform") },
            { id: "transformDone", menu: "edit", label: qsTr("Finish Turning or Resizing"), shortcut: "Return", enabled: transforming,
              reason: qsTr("Choose Turn or Resize first"), words: qsTr("done apply") },
            { id: "transformCancel", menu: "edit", label: qsTr("Cancel Turning or Resizing"), shortcut: "Esc", enabled: transforming,
              reason: qsTr("Choose Turn or Resize first") },

            commands.std("zoomIn", { shortcut: keys.zoomIn }),
            commands.std("zoomOut", { shortcut: keys.zoomOut }),
            { separator: true, menu: "view" },
            { id: "fit", menu: "view", label: qsTr("Fit to Window"), shortcut: keys.fit, words: qsTr("zoom whole picture") },
            commands.std("actualSize", { shortcut: keys.actualSize, words: qsTr("zoom 100% real pixels") }),
            { id: "zoom:50", menu: "view", label: qsTr("Zoom to %1%").arg(50) },
            { id: "zoom:200", menu: "view", label: qsTr("Zoom to %1%").arg(200) },
            { separator: true, menu: "view" },
            { id: "adjust:split", menu: "view", label: qsTr("Before and After"), checked: PaintApp.settings["adjust.split"] === true,
              enabled: tool === "adjust", reason: qsTr("Choose Adjust first"), words: qsTr("compare split") }
        ]
        // The tools, as on the rail (selecting in Select, Adjust and Filters in Image)
        for (const r of Icons.rail) {
            if (!r) { list.push({ separator: true, menu: "tools" }); continue }
            list.push(toolEntry(r))
            if (r.id === "wand") list.push({ id: "tool:samecolour", menu: "select", label: toolLabels.samecolour, checked: tool === "samecolour",
                                             words: qsTr("select magic wand everywhere") })
        }
        const shapeNames = { rectangle: qsTr("Rectangle"), ellipse: qsTr("Ellipse"), line: qsTr("Line"), arrow: qsTr("Arrow"), triangle: qsTr("Triangle"), diamond: qsTr("Diamond") }
        const filterNames = { blur: qsTr("Blur"), sharpen: qsTr("Sharpen"), pixelate: qsTr("Pixelate"), grain: qsTr("Grain") }
        const filtering = tool === "filters", adjusting = tool === "adjust"
        list.push(
            { id: "shape", menu: "tools", label: qsTr("Shape"), enabled: tool === "shapes", reason: qsTr("Choose Shapes first"),
              submenu: Icons.shapeKinds.map((k) => ({ id: "shape:" + k.id, label: shapeNames[k.id], checked: PaintApp.settings["shape.kind"] === k.id })) },
            { id: "pickFromPicture", menu: "tools", label: qsTr("Pick a Colour Once"), words: qsTr("eyedropper sample from the picture then back") },
            { id: "swap", menu: "tools", label: qsTr("Swap Colours"), shortcut: keys.swap, words: qsTr("second colour background") },
            { separator: true, menu: "tools" },
            { id: "biggerBrush", menu: "tools", label: qsTr("Bigger Brush"), shortcut: keys.biggerBrush, enabled: painting,
              reason: qsTr("Choose a painting tool first"), words: qsTr("size larger") },
            { id: "smallerBrush", menu: "tools", label: qsTr("Smaller Brush"), shortcut: keys.smallerBrush, enabled: painting,
              reason: qsTr("Choose a painting tool first"), words: qsTr("size") },
            { id: "tidy", menu: "tools", label: qsTr("Tidy Shapes"), checked: rightMode === "tidy", enabled: tool === "brush" || tool === "pencil",
              reason: qsTr("Choose the brush or the pencil first"), words: qsTr("neat straighten recognise") },

            { id: "selectAll", menu: "select", label: qsTr("Select Everything"), shortcut: keys.selectAll, words: qsTr("all") },
            { id: "deselect", menu: "select", label: qsTr("Select Nothing"), shortcut: keys.deselect, enabled: sel, reason: qsTr("Nothing is selected"),
              words: qsTr("deselect none") },
            { id: "invert", menu: "select", label: qsTr("Select Everything Else"), shortcut: keys.invert, words: qsTr("invert inverse") },

            { separator: true, menu: "image" },
            { id: "adjust:keep", menu: "image", label: qsTr("Keep the Adjustments"), enabled: adjusting && PaintApp.adjustPending,
              reason: adjusting ? qsTr("Change something first") : qsTr("Choose Adjust first"), words: qsTr("apply") },
            { id: "adjust:reset", menu: "image", label: qsTr("Back to How It Was"), enabled: adjusting && PaintApp.adjustPending,
              reason: adjusting ? qsTr("Change something first") : qsTr("Choose Adjust first"), words: qsTr("reset undo adjustments") },
            { separator: true, menu: "image" },
            { id: "filter", menu: "image", label: qsTr("Filter"), enabled: filtering, reason: qsTr("Choose Filters first"),
              submenu: ["blur", "sharpen", "pixelate", "grain"].map((k) => ({ id: "filter:" + k, label: filterNames[k], checked: PaintApp.settings["filter.kind"] === k })) },
            { id: "applyFilter", menu: "image", label: qsTr("Apply the Filter"), enabled: filtering, reason: qsTr("Choose Filters first") },
            { id: "cancelFilter", menu: "image", label: qsTr("Cancel the Filter"), enabled: filtering && PaintApp.filterPending,
              reason: filtering ? qsTr("Nothing to cancel") : qsTr("Choose Filters first") },
            { separator: true, menu: "image" },
            { id: "applyCrop", menu: "image", label: qsTr("Apply the Crop"), shortcut: "Return", enabled: cropping,
              reason: tool === "crop" ? qsTr("Drag over the part to keep first") : qsTr("Choose Crop first"), words: qsTr("trim cut") },
            { id: "cancelCrop", menu: "image", label: qsTr("Cancel the Crop"), shortcut: "Esc", enabled: cropping,
              reason: tool === "crop" ? qsTr("Drag over the part to keep first") : qsTr("Choose Crop first") },

            { id: "newLayer", menu: "layer", label: qsTr("New Layer"), shortcut: keys.newLayer, words: qsTr("add") },
            { id: "copyLayer", menu: "layer", label: qsTr("Duplicate Layer"), words: qsTr("copy the layer") },
            { id: "joinDown", menu: "layer", label: qsTr("Join with the Layer Below"), enabled: PaintApp.currentLayer > 0,
              reason: qsTr("It's the bottom layer"), words: qsTr("merge down flatten") },
            { id: "deleteLayer", menu: "layer", label: qsTr("Delete Layer"), enabled: PaintApp.layers.length > 1,
              reason: qsTr("A picture keeps at least one layer"), words: qsTr("remove") },
            { separator: true, menu: "layer" },
            { id: "renameLayer", menu: "layer", label: qsTr("Rename Layer…"), enabled: !!layer, reason: qsTr("There's no layer") },
            { id: "layerVisible", menu: "layer", label: qsTr("Show Layer"), checked: !!layer && layer.visible, enabled: !!layer,
              reason: qsTr("There's no layer"), words: qsTr("hide hidden eye") },
            { id: "layerLocked", menu: "layer", label: qsTr("Lock Layer"), checked: !!layer && layer.locked, enabled: !!layer,
              reason: qsTr("There's no layer"), words: qsTr("unlock protect") },
            { id: "blend", menu: "layer", label: qsTr("Blend Mode…"), enabled: !!layer, reason: qsTr("There's no layer"),
              words: qsTr("multiply screen overlay mix opacity") })
        return list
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
        case "transformDone": canvas.finishTransform(true); break
        case "transformCancel": canvas.finishTransform(false); break
        case "newLayer": PaintApp.addLayer(); break
        case "copyLayer": PaintApp.copyLayer(); break
        case "joinDown": PaintApp.joinDown(); break
        case "deleteLayer": PaintApp.deleteLayer(); break
        case "renameLayer":
            // (the Layers panel shows, whatever is beside the picture now)
            closePopups()
            if (rightMode !== "main") panelOverride = "layers"
            Qt.callLater(layersPanel.renameCurrent)
            break
        case "layerVisible": case "layerLocked": {
            const l = PaintApp.layers.find((x) => x.current)
            if (!l) break
            if (id === "layerVisible") PaintApp.setLayerVisible(l.index, !l.visible)
            else PaintApp.setLayerLocked(l.index, !l.locked)
            break
        }
        case "blend": closePopups(); blendPopup.visible = true; break
        case "swap": PaintApp.swapColours(); break
        case "pickFromPicture": { const back = tool === "picker" ? "" : tool; chooseTool("picker"); pickReturn = back; break }
        case "tidy": toggleTidyPanel(); break
        case "zoomIn": canvas.zoomIn(); break
        case "zoomOut": canvas.zoomOut(); break
        case "fit": canvas.fit(); break
        case "actualSize": canvas.zoomTo(100); break
        case "applyCrop": canvas.applyCrop(); break
        case "cancelCrop": canvas.cancelCrop(); break
        case "applyFilter": PaintApp.applyFilter(); break
        case "cancelFilter": PaintApp.cancelFilter(); break
        case "adjust:keep": PaintApp.keepAdjust(); break
        case "adjust:reset": PaintApp.resetAdjust(); break
        case "adjust:split": PaintApp.set("adjust.split", PaintApp.settings["adjust.split"] !== true); break
        case "escape":
            if (brushPopup.visible || blendPopup.visible) { closePopups(); break }
            if (panelOverride !== "") { panelOverride = ""; afterSave = null; break }
            if (canvas.transforming) { canvas.finishTransform(false); break }
            if (canvas.cropping) { canvas.cancelCrop(); break }
            if (canvas.dropLasso()) break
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
    Key { sequence: root.keys.new; onActivated: root.run("new") }
    Key { sequence: root.keys.open; onActivated: root.run("open") }
    Key { sequence: root.keys.save; onActivated: root.run("save") }
    Key { sequence: root.keys.saveAs; onActivated: root.run("saveAs") }
    Key { sequence: root.keys.undo; onActivated: root.run("undo") }
    Key { sequences: [root.keys.redo, "Ctrl+Y"]; onActivated: root.run("redo") }
    Key { sequence: root.keys.copy; onActivated: root.run("copy") }
    Key { sequence: root.keys.cut; onActivated: root.run("cut") }
    Key { sequence: root.keys.paste; onActivated: root.run("paste") }
    Key { sequence: root.keys.selectAll; onActivated: root.run("selectAll") }
    Key { sequences: [root.keys.deselect, "Ctrl+D"]; onActivated: root.run("deselect") }
    Key { sequence: root.keys.invert; onActivated: root.run("invert") }
    Key { sequences: [root.keys.clear, "Backspace"]; enabled: !root.modal && PaintApp.hasSelection; onActivated: root.run("clear") }
    Key { sequence: root.keys.transform; onActivated: root.run("transform") }
    Key { sequence: root.keys.newLayer; onActivated: root.run("newLayer") }
    Key { sequences: [root.keys.zoomIn, "Ctrl+="]; onActivated: root.run("zoomIn") }
    Key { sequence: root.keys.zoomOut; onActivated: root.run("zoomOut") }
    Key { sequence: root.keys.fit; onActivated: root.run("fit") }
    Key { sequence: root.keys.actualSize; onActivated: root.run("actualSize") }
    Key { sequence: "Escape"; onActivated: root.run("escape") }
    Key { sequence: root.keys.swap; onActivated: root.run("swap") }
    Key { sequence: root.keys.biggerBrush; onActivated: root.run("biggerBrush") }
    Key { sequence: root.keys.smallerBrush; onActivated: root.run("smallerBrush") }
    Repeater {
        model: Icons.rail.filter((r) => r && r.key)
        delegate: Item {
            id: keyItem
            required property var modelData
            Shortcut { sequence: keyItem.modelData.key; enabled: !root.modal; onActivated: root.run("tool:" + keyItem.modelData.id) }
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
            commands: commands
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
                    onChosen: (id) => root.run("tool:" + id)
                    onSwapClicked: root.run("swap")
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
                            onPickFromPicture: root.run("pickFromPicture")
                        }
                        LayersPanel {
                            id: layersPanel
                            width: parent.width
                            onAction: (id) => root.run(id)
                            height: parent.height - colourPanel.height - 14
                            onBlendClicked: { root.closePopups(); blendPopup.visible = true }
                        }
                    }
                    TidyPanel { visible: root.rightMode === "tidy"; width: parent.width }
                    SelectPanel {
                        visible: root.rightMode === "select"
                        width: parent.width
                        tool: root.tool
                        onChosen: (id) => root.run("tool:" + id)
                    }
                    AdjustPanel { visible: root.rightMode === "adjust"; width: parent.width; onAction: (id) => root.run(id) }
                    FiltersPanel { visible: root.rightMode === "filters"; width: parent.width; onAction: (id) => root.run(id) }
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
                            HoverTip { target: knob; hovered: knobHover.hovered && !knobMouse.pressed; text: qsTr("Before and after") }
                        }
                        MouseArea {
                            id: knobMouse
                            x: splitView.lineX - 16; y: knob.y - 200; width: 32; height: 428
                            cursorShape: Qt.SplitHCursor
                            HoverHandler { id: knobHover }      // (passive: the picture keeps the pointer's place)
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
