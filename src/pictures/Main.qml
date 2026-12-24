import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Pictures
import Zirah.Print
import "PicIcons.js" as Icons

// Zirah Pictures' window (boards PicturesView and PicturesEdit), drawn as USB
// Maker draws its window: the theme's backdrop with floating panels. The
// picture's stage (or the folder's grid, or Compare) with the film strip under
// it, and Info or the Edit panel on the right.
Window {
    id: root
    readonly property var demo: PicturesApp.demo
    readonly property bool demoMode: demo.step !== undefined
    readonly property string step: demoMode ? demo.step : ""
    width: demoMode ? 1068 : 1180
    height: demoMode ? 742 : 800
    minimumWidth: 720; minimumHeight: 480
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: (PicturesApp.name !== "" ? PicturesApp.name + " — " : "") + qsTr("Zirah Pictures")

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
    readonly property var ed: PicturesApp.editor

    // ---- what's shown ----
    property string mode: "picture"              // picture | folder | compare | found (by what's in them)
    property bool infoOpen: PicturesApp.settings.showInfo === true
    readonly property bool editing: ed.active
    property bool slideshow: false
    property var comparePaths: []
    property var picked: []
    property int thumbRev: 0
    readonly property bool hasPicture: PicturesApp.path !== ""
    readonly property bool modal: printSheet.visible || formatsSheet.visible || renameSheet.visible || batchSheet.visible || confirm.visible || moreMenu.visible
    // The editor or a sheet closing leaves the keyboard in its now hidden text field, which
    // would take the viewer's keys (E as a letter, arrows as cursor moves): give it back
    // (The window's content is a focus scope: asking it for focus would hand it straight back
    // to the hidden field, so the hidden items let go of it themselves.)
    function takeKeysBack() {
        for (let i = 0; i < 8; ++i) {
            const f = root.activeFocusItem
            if (!f || f.visible) return
            f.focus = false
        }
    }
    onModalChanged: if (!modal) Qt.callLater(takeKeysBack)
    onEditingChanged: if (!editing) Qt.callLater(takeKeysBack)

    Connections {
        target: PicturesApp
        function onOpenRequested(paths) { PicturesApp.open(paths[0]); root.mode = "picture"; root.raise(); root.requestActivate() }
        function onRaiseRequested() { root.raise(); root.requestActivate() }
        function onToast(title, text, action) { toast.show(title, text, action) }
        function onPictureChanged(path) { root.thumbRev++; if (path === PicturesApp.path) stage.view.reload() }
    }
    Connections {
        target: root.ed
        function onMessage(title, text) { toast.show(title, text, "") }
        function onFinished() { root.thumbRev++ }
    }

    function toggleInfo() { PicturesApp.set("showInfo", !infoOpen) }
    function startEdit() { if (hasPicture && !editing) { mode = "picture"; ed.start(PicturesApp.path) } }
    function startCompare(list) {
        let l = list && list.length >= 2 ? list : [PicturesApp.path, PicturesApp.neighbour(1)].filter((p) => p !== "")
        if (l.length < 2) return
        comparePaths = l.slice(0, 4)
        picked = []
        mode = "compare"
    }
    // Full screen and back. Leaving full screen, Qt on Wayland keeps the screen's size for the
    // window, so the size from before (or maximized) is put back once the desktop has answered
    property size windowedSize: Qt.size(0, 0)
    property bool wasMaximized: false
    function enterFull() {
        if (visibility !== Window.FullScreen) { windowedSize = Qt.size(width, height); wasMaximized = visibility === Window.Maximized }
        showFullScreen()
    }
    function leaveFull() {
        if (wasMaximized) { showMaximized(); return }
        showNormal()
        restoreSize.restart()
    }
    Timer {
        id: restoreSize
        interval: 150
        onTriggered: if (root.visibility === Window.Windowed && root.windowedSize.width > 0) { root.width = root.windowedSize.width; root.height = root.windowedSize.height }
    }
    function startSlideshow() {
        if (!hasPicture) return
        slideshow = true
        if (!demoMode) root.enterFull()
        slides.start()
    }
    function endSlideshow() {
        slideshow = false
        if (!demoMode) root.leaveFull()
    }
    function trashCurrent() {
        const e = PicturesApp.trash()
        if (e !== "") toast.show(qsTr("Not moved"), e, "")
    }
    // ---- the commands: one list for the menu card (F10), the top bar, search and More ----
    CommandList {
        id: commands
        window: root
        appName: qsTr("Pictures")
        helpAbout: "app:org.zirah.Pictures"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go"),
                { id: "image", title: qsTr("Image"), icon: Icons.ic.image }]
        entries: () => root.commandEntries()
        onTriggered: (id) => root.run(id)
    }
    // A tool bar button's tip: its command's name and keys (asked only while the tip shows)
    function tipOf(id) { return commands.tipOf(id) }
    // The keys, once: the list and the shortcuts below read them
    readonly property var keys: ({ find: "Ctrl+F", next: "Right", previous: "Left", first: "Home", last: "End", zoomIn: "+", zoomOut: "-",
                                   fit: "F", actualSize: "1", info: "I", edit: "E", grid: "G", compare: "C", slideshow: "F5",
                                   fullScreen: "F11", turnLeft: "[", turnRight: "]", trash: "Del", rename: "F2", copy: "Ctrl+C",
                                   path: "Ctrl+Shift+C", print: "Ctrl+P", previousFrame: ",", nextFrame: ".", nextPage: "PgDown",
                                   previousPage: "PgUp", back: "Esc", undo: "Ctrl+Z", redo: "Ctrl+Shift+Z", doneEdit: "Return",
                                   cancelEdit: "Esc", beforeAfter: "\\", endSlideshow: "Esc", pauseSlideshow: "Space" })
    // What the Edit tools and Mark up's tools are called (the Edit panel's own lists)
    function commandEntries() {
        const pv = stage.view
        const open = qsTr("Open a picture first")
        const leave = qsTr("Leave the editor first")
        const onlyEditing = qsTr("Only while editing")
        const viewing = hasPicture && !editing
        const why = editing ? leave : open
        const many = PicturesApp.folder.count > 1
        const markUp = editing && ed.tool === "Mark up"
        const busy = qsTr("Saving…")
        const apps = viewing ? PicturesApp.openWithApps() : []
        const info = PicturesApp.info
        const located = infoOpen && info.ok === true && info.hasLocation === true
        const noPlace = infoOpen ? qsTr("This picture says nothing about where it was taken") : qsTr("Show Info first (I)")
        const sorts = [{ id: "taken", t: qsTr("Date Taken") }, { id: "name", t: qsTr("Name") }, { id: "size", t: qsTr("Size") }, { id: "kind", t: qsTr("Kind") }]
        const effects = [{ id: "pan", t: qsTr("Slow Pan and Fade") }, { id: "fade", t: qsTr("Fade") }, { id: "none", t: qsTr("Straight Cut") }]
        const settings = PicturesApp.settings
        const interval = settings.slideInterval || 5
        const effect = settings.slideEffect || "pan"
        const list = [
            // File
            { id: "openPicturesFolder", menu: "file", label: qsTr("Show My Pictures Folder"), enabled: !editing, reason: leave, words: qsTr("open browse") },
            { separator: true, menu: "file" },
            { id: "with", menu: "file", label: qsTr("Open With"), enabled: apps.length > 0,
              reason: viewing ? qsTr("No other app opens this kind") : why, words: qsTr("app program"),
              submenu: apps.map((a) => ({ id: "app:" + a.id, label: a.name })) },
            { id: "files", menu: "file", label: qsTr("Show in Files"), enabled: viewing, reason: why, words: qsTr("folder reveal") },
            { id: "versions", menu: "file", label: qsTr("Older Versions…"), enabled: viewing, reason: why, words: qsTr("history backup restore") },
            { separator: true, menu: "file" },
            { id: "rename", menu: "file", label: qsTr("Rename…"), shortcut: keys.rename, enabled: viewing, reason: why, words: qsTr("name") },
            { id: "convert", menu: "file", label: qsTr("Convert the Picked Ones…"), enabled: picked.length > 0 && !editing,
              reason: editing ? leave : qsTr("Pick pictures in the folder first (Ctrl-click)"), words: qsTr("format jpeg png webp many") },
            { id: "saveFrame", menu: "file", label: qsTr("Save This Frame…"), enabled: viewing && pv.animated,
              reason: viewing ? qsTr("Only for moving pictures") : why, words: qsTr("gif still png") },
            { separator: true, menu: "file" },
            { id: "saveCopy", menu: "file", label: qsTr("Save a Copy"), enabled: editing && !ed.busy, reason: editing ? busy : onlyEditing,
              words: qsTr("export keep") },
            { id: "replaceOriginal", menu: "file", label: qsTr("Replace the Original"), enabled: editing && ed.canReplace && !ed.busy,
              reason: !editing ? onlyEditing : ed.busy ? busy : qsTr("This kind can't be replaced: save a copy"), words: qsTr("overwrite save") },
            { separator: true, menu: "file" },
            { id: "wallpaper", menu: "file", label: qsTr("Set as Wallpaper"), enabled: viewing, reason: why, words: qsTr("background desktop") },
            commands.std("print", { shortcut: keys.print, enabled: !editing && (hasPicture || picked.length > 0), reason: why }),
            { separator: true, menu: "file" },
            { id: "trash", menu: "file", label: qsTr("Move to Trash"), shortcut: keys.trash, enabled: viewing, reason: why, words: qsTr("delete remove") },
            // Edit
            commands.std("undo", { label: !editing && PicturesApp.lastTrashed !== "" ? qsTr("Undo Move to Trash") : qsTr("Undo"), shortcut: keys.undo,
                                   enabled: editing ? (markUp || ed.canUndo) : PicturesApp.lastTrashed !== "", reason: qsTr("Nothing to undo") }),
            commands.std("redo", { shortcut: keys.redo, enabled: editing && (markUp || ed.canRedo), reason: editing ? qsTr("Nothing to redo") : onlyEditing }),
            { separator: true, menu: "edit" },
            { id: "copy", menu: "edit", label: qsTr("Copy Picture"), shortcut: keys.copy, enabled: viewing, reason: why, words: qsTr("clipboard") },
            { id: "path", menu: "edit", label: qsTr("Copy Path"), shortcut: keys.path, enabled: viewing, reason: why, words: qsTr("clipboard file name location") },
            { separator: true, menu: "edit" },
            { id: "pickNone", menu: "edit", label: qsTr("Pick None"), enabled: picked.length > 0, reason: qsTr("Nothing is picked"), words: qsTr("deselect clear") },
            { separator: true, menu: "edit" },
            { id: "find", menu: "edit", label: qsTr("Find by What’s in It"), shortcut: keys.find, checked: mode === "found", enabled: !editing,
              reason: leave, words: qsTr("search look for things people places") },
            { id: "similar", menu: "edit", label: qsTr("Find Similar"), enabled: viewing, reason: why, words: qsTr("search alike same") },
            // View
            { id: "info", menu: "view", label: qsTr("Info"), shortcut: keys.info, checked: infoOpen, enabled: !editing, reason: leave,
              words: qsTr("details camera exif") },
            { id: "grid", menu: "view", label: qsTr("All in the Folder"), shortcut: keys.grid, checked: mode === "folder", enabled: !editing, reason: leave,
              words: qsTr("grid thumbnails tiles") },
            { separator: true, menu: "view" },
            commands.std("zoomIn", { shortcut: keys.zoomIn, enabled: hasPicture || editing, reason: open }),
            commands.std("zoomOut", { shortcut: keys.zoomOut, enabled: hasPicture || editing, reason: open }),
            { id: "fit", menu: "view", label: qsTr("Fit to Window"), shortcut: keys.fit, enabled: hasPicture || editing, reason: open,
              checked: editing ? editStage.fitted : pv.fitted, words: qsTr("zoom whole") },
            commands.std("actualSize", { shortcut: keys.actualSize, enabled: hasPicture || editing, reason: open }),
            { separator: true, menu: "view" },
            commands.std("fullScreen", { shortcut: keys.fullScreen, checked: visibility === Window.FullScreen }),
            { id: "slideshow", menu: "view", label: qsTr("Slideshow"), shortcut: keys.slideshow, enabled: viewing && !slideshow,
              reason: slideshow ? qsTr("The slideshow is on") : why, words: qsTr("present play show") },
            { id: "slideOptions", menu: "view", label: qsTr("Slideshow Options"), words: qsTr("shuffle repeat effect seconds"),
              submenu: [{ id: "slideShuffle", label: qsTr("Shuffle"), checked: settings.slideShuffle === true },
                        { id: "slideRepeat", label: qsTr("Repeat"), checked: settings.slideRepeat !== false },
                        { separator: true }]
                       .concat([3, 5, 8, 15, 30].map((n) => ({ id: "slideEvery:" + n, label: qsTr("Every %1 s").arg(n), checked: interval === n })))
                       .concat([{ separator: true }], effects.map((e) => ({ id: "slideEffect:" + e.id, label: e.t, checked: effect === e.id }))) },
            { id: "pauseSlideshow", menu: "view", label: slides.running ? qsTr("Pause the Slideshow") : qsTr("Play the Slideshow"),
              shortcut: keys.pauseSlideshow, enabled: slideshow, reason: qsTr("Start a slideshow first") },
            { id: "endSlideshow", menu: "view", label: qsTr("End the Slideshow"), shortcut: keys.endSlideshow, enabled: slideshow,
              reason: qsTr("Start a slideshow first") },
            { separator: true, menu: "view" },
            { id: "sortBy", menu: "view", label: qsTr("Sort By"), words: qsTr("order arrange"),
              submenu: sorts.map((o) => ({ id: "sort:" + o.id, checked: PicturesApp.folder.sortBy === o.id,
                                           label: o.t + (PicturesApp.folder.sortBy === o.id ? (PicturesApp.folder.descending ? " ↓" : " ↑") : "") })) },
            { id: "smallerTiles", menu: "view", label: qsTr("Smaller Tiles"), enabled: mode === "folder" && !editing,
              reason: qsTr("Show all in the folder first (G)"), words: qsTr("thumbnails zoom") },
            { id: "biggerTiles", menu: "view", label: qsTr("Bigger Tiles"), enabled: mode === "folder" && !editing,
              reason: qsTr("Show all in the folder first (G)"), words: qsTr("thumbnails zoom") },
            // Go
            { id: "next", menu: "go", label: qsTr("Next Picture"), shortcut: keys.next, enabled: (many && !editing) || slideshow,
              reason: editing ? leave : qsTr("Only one picture here"), words: qsTr("forward") },
            { id: "previous", menu: "go", label: qsTr("Previous Picture"), shortcut: keys.previous, enabled: (many && !editing) || slideshow,
              reason: editing ? leave : qsTr("Only one picture here"), words: qsTr("back") },
            { id: "first", menu: "go", label: qsTr("First Picture"), shortcut: keys.first, enabled: many && !editing,
              reason: editing ? leave : qsTr("Only one picture here"), words: qsTr("start beginning") },
            { id: "last", menu: "go", label: qsTr("Last Picture"), shortcut: keys.last, enabled: many && !editing,
              reason: editing ? leave : qsTr("Only one picture here"), words: qsTr("end") },
            { separator: true, menu: "go" },
            { id: "nextPage", menu: "go", label: qsTr("Next Page"), shortcut: keys.nextPage, enabled: viewing && pv.pages > 1 && pv.page < pv.pages - 1,
              reason: viewing ? qsTr("Only for pictures with pages (TIFF, icons)") : why },
            { id: "previousPage", menu: "go", label: qsTr("Previous Page"), shortcut: keys.previousPage, enabled: viewing && pv.pages > 1 && pv.page > 0,
              reason: viewing ? qsTr("Only for pictures with pages (TIFF, icons)") : why },
            { separator: true, menu: "go" },
            { id: "playFrames", menu: "go", label: pv.playing ? qsTr("Pause the Moving Picture") : qsTr("Play the Moving Picture"),
              enabled: viewing && pv.animated, reason: viewing ? qsTr("Only for moving pictures") : why, words: qsTr("gif animation") },
            { id: "nextFrame", menu: "go", label: qsTr("Next Frame", "of an animated picture (GIF)"), shortcut: keys.nextFrame, enabled: viewing && pv.animated,
              reason: viewing ? qsTr("Only for moving pictures") : why, words: qsTr("gif animation step") },
            { id: "previousFrame", menu: "go", label: qsTr("Previous Frame", "of an animated picture (GIF)"), shortcut: keys.previousFrame, enabled: viewing && pv.animated,
              reason: viewing ? qsTr("Only for moving pictures") : why, words: qsTr("gif animation step") },
            { id: "frameSpeed", menu: "go", label: qsTr("Speed"), enabled: viewing && pv.animated, reason: viewing ? qsTr("Only for moving pictures") : why,
              words: qsTr("gif animation slow fast"),
              submenu: [{ v: 0.5, t: "½×" }, { v: 1, t: "1×" }, { v: 2, t: "2×" }].map((o) => ({ id: "speed:" + o.v, label: o.t, checked: Math.abs(pv.speed - o.v) < 0.01 })) },
            { separator: true, menu: "go" },
            { id: "back", menu: "go", label: qsTr("Back to the Picture"), shortcut: keys.back, enabled: mode !== "picture" && !editing,
              reason: editing ? leave : qsTr("The picture is shown"), words: qsTr("return close") },
            // Image
            { id: "edit", menu: "image", label: qsTr("Edit"), shortcut: keys.edit, enabled: PicturesApp.canEdit && !editing,
              reason: editing ? qsTr("Editing already") : open, words: qsTr("adjust crop retouch mark up resize") },
            { separator: true, menu: "image" },
            { id: "turnLeft", menu: "image", label: qsTr("Turn Left"), shortcut: keys.turnLeft, enabled: hasPicture || editing, reason: open,
              words: qsTr("rotate") },
            { id: "turnRight", menu: "image", label: qsTr("Turn Right"), shortcut: keys.turnRight, enabled: editing || (hasPicture && PicturesApp.canTurn),
              reason: hasPicture ? qsTr("This kind can't be turned without Edit") : open, words: qsTr("rotate") },
            { id: "flipAcross", menu: "image", label: qsTr("Flip Across"), enabled: editing || (hasPicture && PicturesApp.canTurn),
              reason: hasPicture ? qsTr("This kind can't be flipped without Edit") : open, words: qsTr("mirror horizontal") },
            { id: "flipUpsideDown", menu: "image", label: qsTr("Flip Upside Down"), enabled: editing, reason: onlyEditing, words: qsTr("mirror vertical") },
            { separator: true, menu: "image" },
            { id: "compare", menu: "image", label: qsTr("Compare"), shortcut: keys.compare, checked: mode === "compare",
              enabled: !editing && ((hasPicture && many) || picked.length >= 2), reason: editing ? leave : qsTr("Pick two to four pictures first"),
              words: qsTr("side by side choose best") },
            { id: "keepAll", menu: "image", label: qsTr("Keep All"), enabled: mode === "compare", reason: qsTr("Compare first (C)") },
            { id: "keepChosen", menu: "image", label: qsTr("Keep the Chosen One, the Rest to Trash"), enabled: mode === "compare",
              reason: qsTr("Compare first (C)"), words: qsTr("delete others") },
            { separator: true, menu: "image" },
            { id: "showOnMap", menu: "image", label: qsTr("Show on a Map"), enabled: viewing && located, reason: viewing ? noPlace : why,
              words: qsTr("location gps where") },
            { id: "removeLocation", menu: "image", label: qsTr("Remove Location"), enabled: viewing && located, reason: viewing ? noPlace : why,
              words: qsTr("gps privacy") },
            { id: "removeAllDetails", menu: "image", label: qsTr("Remove All Details…"), enabled: viewing && infoOpen && info.ok === true,
              reason: viewing ? qsTr("Show Info first (I)") : why, words: qsTr("exif metadata privacy camera") },
            { separator: true, menu: "image" },
            { id: "revert", menu: "image", label: qsTr("Revert to Original"), enabled: ed.hasBackup && (hasPicture || editing),
              reason: qsTr("This picture wasn't edited before"), words: qsTr("undo edits backup") },
            { id: "resetAll", menu: "image", label: qsTr("Reset All"), enabled: editing && ed.modified, reason: editing ? qsTr("Nothing changed yet") : onlyEditing,
              words: qsTr("start over") },
            { separator: true, menu: "image" },
            { id: "editTool", menu: "image", label: qsTr("Edit Tool"), enabled: editing, reason: onlyEditing,
              submenu: editPanel.toolList.map((t) => ({ id: "editTool:" + t.id, label: t.t, checked: ed.tool === t.id })) },
            { id: "markupTool", menu: "image", label: qsTr("Mark-Up Tool"), enabled: markUp, reason: qsTr("Only while marking up"),
              words: qsTr("arrow box pen text blur"),
              submenu: editPanel.markToolList.map((t) => ({ id: "markTool:" + t.id, label: t.t, checked: editPanel.drawCanvasTool === t.id })) },
            { id: "autoEnhance", menu: "image", label: qsTr("Auto-Enhance"), enabled: editing, reason: onlyEditing, words: qsTr("improve fix magic") },
            { id: "pickGrey", menu: "image", label: qsTr("Pick Grey"), checked: editPanel.pickingGrey, enabled: editing && ed.tool === "Adjust",
              reason: editing ? qsTr("Open Adjust first") : onlyEditing, words: qsTr("white balance colour") },
            { id: "levelHorizon", menu: "image", label: qsTr("Level the Horizon"), enabled: editing, reason: onlyEditing, words: qsTr("straighten") },
            { id: "undoCrop", menu: "image", label: qsTr("Undo the Crop"), enabled: editing && ed.recipe.crop !== undefined,
              reason: editing ? qsTr("Nothing is cropped") : onlyEditing, words: qsTr("uncrop") },
            { id: "beforeAfter", menu: "image", label: qsTr("Before and After"), shortcut: keys.beforeAfter, checked: editStage.showBefore,
              enabled: editing, reason: onlyEditing, words: qsTr("compare original") },
            { id: "openInPaint", menu: "image", label: qsTr("Open in Paint"), enabled: hasPicture, reason: open, words: qsTr("layers painting draw") },
            { separator: true, menu: "image" },
            { id: "cancelEdit", menu: "image", label: qsTr("Cancel Editing"), shortcut: keys.cancelEdit, enabled: editing, reason: onlyEditing,
              words: qsTr("leave discard") },
            { id: "doneEdit", menu: "image", label: qsTr("Done Editing"), shortcut: keys.doneEdit, enabled: editing && !ed.busy,
              reason: editing ? busy : onlyEditing, words: qsTr("keep finish save") },
            // Help
            { id: "formats", menu: "help", label: qsTr("What Zirah Pictures Opens…"), words: qsTr("formats kinds raw heic") }
        ]
        return list
    }
    function run(id) {
        const pv = stage.view
        switch (id) {
        case "openPicturesFolder": PicturesApp.open(PicturesApp.picturesFolder); mode = "picture"; break
        case "info": toggleInfo(); break
        case "edit": startEdit(); break
        case "grid": mode = mode === "folder" ? "picture" : "folder"; break
        case "find": mode = mode === "found" ? "picture" : "found"; if (mode === "found") foundPane.enter(); else Qt.callLater(takeKeysBack); break
        case "compare": if (mode === "compare") mode = "picture"; else startCompare(picked); break
        case "slideshow": startSlideshow(); break
        case "pauseSlideshow": slides.running = !slides.running; slides.poke(); break
        case "endSlideshow": slides.ended(); break
        case "slideShuffle": PicturesApp.set("slideShuffle", PicturesApp.settings.slideShuffle !== true); break
        case "slideRepeat": PicturesApp.set("slideRepeat", PicturesApp.settings.slideRepeat === false); break
        case "turnLeft": case "turnRight": case "flipAcross": {
            if (editing) { if (id === "flipAcross") ed.flip(true); else ed.turn(id === "turnLeft" ? -1 : 1); break }
            const e = PicturesApp.turn(id === "turnLeft" ? "left" : id === "turnRight" ? "right" : "across")
            if (e !== "") toast.show(id === "flipAcross" ? qsTr("Not flipped") : qsTr("Not turned"), e, "")
            break
        }
        case "flipUpsideDown": ed.flip(false); break
        case "saveFrame": {
            const e = PicturesApp.saveFrame(pv.currentImage(), pv.frame)
            if (e !== "") toast.show(qsTr("Not saved"), e, "")
            break
        }
        case "files": PicturesApp.showInFiles(); break
        case "similar": Found.findSimilar(PicturesApp.path); break
        case "versions": PicturesApp.olderVersions(); break
        case "copy": PicturesApp.copyPicture(pv.currentImage()); break
        case "path": PicturesApp.copyPath(); break
        case "rename": renameSheet.open(); break
        case "convert": batchSheet.open(picked); break
        case "wallpaper": { const e = PicturesApp.setWallpaper(); if (e !== "") toast.show(qsTr("Not set"), e, ""); break }
        case "print": openPrint(mode === "folder" && picked.length > 0 ? picked : [PicturesApp.path]); break
        case "formats": formatsSheet.open(); break
        case "trash": trashCurrent(); break
        case "undo":
            if (!editing) { if (PicturesApp.lastTrashed !== "") PicturesApp.undoTrash() }
            else editStage.undo()
            break
        case "redo": if (editing) editStage.redo(); break
        case "pickNone": picked = []; break
        case "zoomIn": if (editing) editStage.zoomIn(); else pv.zoomIn(); break
        case "zoomOut": if (editing) editStage.zoomOut(); else pv.zoomOut(); break
        case "fit": if (editing) editStage.fit(); else pv.fit(); break
        case "actualSize": if (editing) editStage.realSize(); else pv.realSize(Qt.point(-1, -1)); break
        case "fullScreen": if (visibility === Window.FullScreen) leaveFull(); else enterFull(); break
        case "smallerTiles": folderGrid.tile = Math.max(96, folderGrid.tile - 30); break
        case "biggerTiles": folderGrid.tile = Math.min(300, folderGrid.tile + 30); break
        case "next": if (slideshow) { slides.go(1); slides.poke() } else PicturesApp.next(); break
        case "previous": if (slideshow) { slides.go(-1); slides.poke() } else PicturesApp.previous(); break
        case "first": PicturesApp.first(); break
        case "last": PicturesApp.last(); break
        case "nextPage": if (pv.pages > 1) pv.page = Math.min(pv.pages - 1, pv.page + 1); break
        case "previousPage": if (pv.pages > 1) pv.page = Math.max(0, pv.page - 1); break
        case "playFrames": pv.playing = !pv.playing; break
        case "nextFrame": pv.stepFrame(1); break
        case "previousFrame": pv.stepFrame(-1); break
        case "back":
            if (mode === "found") { foundPane.closed() }
            else mode = "picture"
            break
        case "keepAll": comparePane.keepAll(); break
        case "keepChosen": comparePane.keepChosen(comparePane.paths[comparePane.chosen], comparePane.paths.filter((p, i) => i !== comparePane.chosen)); break
        case "showOnMap": { const e = PicturesApp.showOnMap(); if (e !== "") toast.show(qsTr("The map didn't open"), e, ""); break }
        case "removeLocation": { const e = PicturesApp.removeLocation(false); if (e !== "") toast.show(qsTr("Not removed"), e, ""); break }
        case "removeAllDetails":
            confirm.ask(qsTr("Remove all details?"), qsTr("Camera, times, location and the camera's notes are taken out of “%1”. The picture itself stays as it is.").arg(PicturesApp.name),
                        qsTr("Remove All"), () => { const e = PicturesApp.removeAllDetails(false); if (e !== "") toast.show(qsTr("Not removed"), e, "") },
                        { danger: true, alt: qsTr("In a Copy"), onAlt: () => PicturesApp.removeAllDetails(true) })
            break
        case "revert":
            if (editing) {
                if (ed.hasBackup) confirm.ask(qsTr("Back to the original?"), qsTr("The picture as it was before you first edited it replaces this one."), qsTr("Revert"), () => ed.revertToOriginal(""), { danger: true })
                else ed.resetAll()
            } else {
                const e = ed.revertToOriginal(PicturesApp.path); if (e !== "") toast.show(qsTr("Not reverted"), e, "")
            }
            break
        case "resetAll": ed.resetAll(); break
        case "autoEnhance": ed.autoEnhance(100); break
        case "pickGrey": editPanel.pickingGrey = !editPanel.pickingGrey; break
        case "levelHorizon": ed.levelHorizon(); break
        case "undoCrop": editPanel.undoCrop(); break
        case "beforeAfter": editStage.showBefore = !editStage.showBefore; break
        case "openInPaint": { const e = PicturesApp.openInPaint(); if (e !== "") toast.show(qsTr("Not opened"), e, ""); break }
        case "cancelEdit":
            if (ed.modified) confirm.ask(qsTr("Leave without saving?"), qsTr("Your changes to “%1” are lost.").arg(PicturesApp.name), qsTr("Leave"), () => ed.cancel(), { danger: true })
            else ed.cancel()
            break
        case "doneEdit": ed.done(); break
        case "saveCopy": editPanel.saveCopy(); break
        case "replaceOriginal": editPanel.replaceOriginal(); break
        default:
            if (id.startsWith("app:")) { const e = PicturesApp.openWith(id.slice(4)); if (e !== "") toast.show(qsTr("Not opened"), e, "") }
            else if (id.startsWith("sort:")) PicturesApp.setSort(id.slice(5))
            else if (id.startsWith("speed:")) pv.speed = Number(id.slice(6))
            else if (id.startsWith("slideEvery:")) PicturesApp.set("slideInterval", Number(id.slice(11)))
            else if (id.startsWith("slideEffect:")) PicturesApp.set("slideEffect", id.slice(12))
            else if (id.startsWith("editTool:")) { editPanel.pickingGrey = false; ed.tool = id.slice(9) }
            else if (id.startsWith("markTool:")) editPanel.drawCanvasTool = id.slice(9)
        }
    }
    function openPrint(list) {
        printSheet.paths = list && list.length ? list : [PicturesApp.path]
        printSheet.layout = PicturesApp.settings.printLayout || "fit"
        printSheet.open({ title: printSheet.paths.length > 1 ? qsTr("%n pictures", "", printSheet.paths.length) : PicturesApp.name,
                          remakes: true, finalDiffers: true, showLayout: false, extra: picturesOnPage,
                          papers: ["A4", "Letter", "A5", "Photo10x15", "Photo13x18"],
                          paper: PicturesApp.settings.printPaper || "A4" })
    }
    // More: the commands the tool bar has no room for (from the same list); first those
    // folded away while the window is narrow
    readonly property var moreIds: ["with", "files", "versions", "similar", "", "copy", "path", "rename", "",
                                    "turnRight", "flipAcross", "revert", "", "wallpaper", "print", "formats", "", "trash"]
    function openMore(anchor) {
        const all = commands.collect(true).entries
        const ids = stage.foldedCommands.length > 0 ? stage.foldedCommands.concat([""], moreIds) : moreIds
        const items = ids.map((id) => {
            if (id === "") return { separator: true }
            const e = all.find((x) => x && x.id === id)
            return e ? { id: e.id, label: e.label, shortcut: e.shortcut, enabled: e.enabled, checked: e.checked, submenu: e.submenu,
                         danger: id === "trash" } : null
        }).filter((e) => e !== null)
        const p = anchor.mapToItem(frame, anchor.width, anchor.height + 6)
        moreMenu.menuWidth = 250
        moreMenu.openAt(p.x - 250, p.y, items)
    }

    // ---- keys ----
    component Key: Shortcut { enabled: !root.modal && !root.slideshow && !root.editing && root.mode !== "found" }
    Key { sequences: [StandardKey.Find, "S"]; onActivated: root.run("find") }
    Key { sequence: root.keys.next; onActivated: root.run("next") }
    // (in the folder's grid Space picks the tile, FolderGrid's own key)
    Key { sequence: "Space"; enabled: !root.modal && !root.slideshow && !root.editing && root.mode !== "found" && root.mode !== "folder"; onActivated: root.run("next") }
    Key { sequences: [root.keys.previous, "Backspace"]; onActivated: root.run("previous") }
    Key { sequence: root.keys.first; onActivated: root.run("first") }
    Key { sequence: root.keys.last; onActivated: root.run("last") }
    Key { sequences: [root.keys.zoomIn, "=", StandardKey.ZoomIn]; onActivated: root.run("zoomIn") }
    Key { sequences: [root.keys.zoomOut, StandardKey.ZoomOut]; onActivated: root.run("zoomOut") }
    Key { sequences: [root.keys.fit, "0"]; onActivated: root.run("fit") }
    Key { sequence: root.keys.actualSize; onActivated: root.run("actualSize") }
    Key { sequence: root.keys.info; onActivated: root.run("info") }
    Key { sequence: root.keys.edit; onActivated: root.run("edit") }
    Key { sequence: root.keys.grid; onActivated: root.run("grid") }
    Key { sequence: root.keys.compare; onActivated: root.run("compare") }
    Key { sequences: [root.keys.slideshow, "Ctrl+L"]; onActivated: root.run("slideshow") }
    Key { sequence: root.keys.fullScreen; onActivated: root.run("fullScreen") }
    Key { sequence: root.keys.turnLeft; onActivated: root.run("turnLeft") }
    Key { sequence: root.keys.turnRight; onActivated: root.run("turnRight") }
    Key { sequences: [StandardKey.Delete]; onActivated: root.run("trash") }
    Key { sequence: root.keys.rename; onActivated: root.run("rename") }
    Key { sequences: [StandardKey.Copy]; onActivated: root.run("copy") }
    Key { sequence: root.keys.path; onActivated: root.run("path") }
    Key { sequences: [StandardKey.Print]; onActivated: root.run("print") }
    Key { sequence: root.keys.previousFrame; onActivated: root.run("previousFrame") }
    Key { sequence: root.keys.nextFrame; onActivated: root.run("nextFrame") }
    Key { sequence: root.keys.nextPage; onActivated: root.run("nextPage") }
    Key { sequence: root.keys.previousPage; onActivated: root.run("previousPage") }
    Key { sequence: "Escape"; onActivated: { if (root.mode !== "picture") root.run("back"); else if (root.visibility === Window.FullScreen) root.run("fullScreen") } }
    Key { sequences: [StandardKey.Undo]; onActivated: root.run("undo") }
    // In the editor (Ctrl+Z steps the recipe back; in Mark up, the marks, as Edit › Undo does;
    // Esc is Cancel Editing, which asks first when something changed)
    component EditKey: Shortcut { enabled: root.editing && !root.modal }
    EditKey { sequences: [StandardKey.Undo]; onActivated: root.run("undo") }
    EditKey { sequences: [root.keys.redo, "Ctrl+Y"]; onActivated: root.run("redo") }
    EditKey { sequence: "Escape"; onActivated: root.run("cancelEdit") }
    EditKey { sequences: [root.keys.doneEdit, "Enter"]; onActivated: root.run("doneEdit") }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: root.t.panelGap
        WindowBackdrop { anchors.fill: parent; radius: root.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: root.editing ? qsTr("%1 — editing").arg(PicturesApp.name)
                 : root.mode === "folder" ? PicturesApp.folder.folderName + " — " + qsTr("Zirah Pictures")
                 : root.title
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
            readonly property bool sideOpen: root.editing || (root.infoOpen && root.mode === "picture" && root.hasPicture)
            readonly property real sideW: root.editing ? 318 : 292

            // The stage, and the strip under it
            Item {
                id: left
                width: parent.width - (panels.sideOpen ? panels.sideW + frame.gap : 0)
                height: parent.height
                Panel {
                    id: stagePanel
                    kind: "content"
                    width: parent.width
                    height: parent.height - (strip.visible ? strip.height + frame.gap : 0)
                    Rectangle { anchors.fill: parent; color: Tokens.stage; radius: Tokens.square ? 0 : Math.max(0, Theme.t.panelRadius - 1) }
                    Stage {
                        id: stage
                        anchors.fill: parent
                        visible: !root.editing && root.mode === "picture" && root.hasPicture
                        infoOn: root.infoOpen
                        compareOn: root.mode === "compare"
                        gridOn: root.mode === "folder"
                        menuOpen: moreMenu.visible
                        demo: root.demoMode
                        onAction: (id) => root.run(id)
                        onMoreClicked: (anchor) => root.openMore(anchor)
                    }
                    FolderGrid {
                        id: folderGrid
                        anchors.fill: parent
                        visible: !root.editing && root.mode === "folder"
                        picked: root.picked
                        thumbRev: root.thumbRev
                        focus: visible
                        onOpened: (i) => { PicturesApp.go(i); root.mode = "picture" }
                        onPickToggled: (p) => { const l = root.picked.slice(); const k = l.indexOf(p); if (k >= 0) l.splice(k, 1); else l.push(p); root.picked = l }
                        onPickRange: (a, b) => { const l = []; for (let k = Math.min(a, b); k <= Math.max(a, b); ++k) l.push(PicturesApp.folder.pathAt(k)); root.picked = l }
                        onAction: (id) => root.run(id)
                    }
                    // The folder's tool bar, over the grid
                    PillBar {
                        visible: !root.editing && root.mode === "folder"
                        anchors.horizontalCenter: parent.horizontalCenter; y: 12
                        PillButton { path: Icons.ic.grid; label: qsTr("Back to the picture (G)"); command: "grid"; on: true; onClicked: root.run(command) }
                        PillButton { path: Icons.ic.find; label: qsTr("Find by what’s in it (Ctrl+F)"); command: "find"; onClicked: root.run(command) }
                        PillButton { path: Icons.ic.compare; label: qsTr("Compare the picked ones"); command: "compare"; enabled: root.picked.length >= 2; onClicked: root.run(command) }
                        PillButton { path: Icons.ic.play; label: qsTr("Slideshow (F5)"); command: "slideshow"; onClicked: root.run(command) }
                        PillSep {}
                        PillButton { path: Icons.ic.export; label: qsTr("Convert the picked ones…"); command: "convert"; enabled: root.picked.length > 0; onClicked: root.run(command) }
                    }
                    // Found by what's in them, and the albums that make themselves
                    FoundPane {
                        id: foundPane
                        anchors.fill: parent
                        visible: !root.editing && root.mode === "found"
                        onOpened: (title, paths, path) => { PicturesApp.openList(title, paths, path); root.mode = "picture"; Qt.callLater(root.takeKeysBack) }
                        onClosed: { root.mode = "picture"; Qt.callLater(root.takeKeysBack) }
                    }
                    ComparePane {
                        id: comparePane
                        anchors.fill: parent
                        visible: !root.editing && root.mode === "compare"
                        paths: root.comparePaths
                        onKeepAll: root.mode = "picture"
                        onKeepChosen: (keep, others) => {
                            for (const p of others) { PicturesApp.open(p); PicturesApp.trash() }
                            PicturesApp.open(keep)
                            root.mode = "picture"
                        }
                    }
                    PillBar {
                        visible: !root.editing && root.mode === "compare"
                        anchors.horizontalCenter: parent.horizontalCenter; y: 12
                        PillButton { path: Icons.ic.compare; text: qsTr("Compare"); label: qsTr("Back to one picture (C)"); command: "compare"; on: true; onClicked: root.run(command) }
                    }
                    EditStage {
                        id: editStage
                        anchors.fill: parent
                        visible: root.editing
                        panel: editPanel
                        onAction: (id) => root.run(id)
                    }
                    EmptyState {
                        anchors.centerIn: parent
                        visible: !root.hasPicture && !root.editing && root.mode !== "found"
                        onOpenPictures: root.run("openPicturesFolder")
                        onFindPictures: root.run("find")
                    }
                    Toast {
                        id: toast
                        anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 46
                        onActionClicked: (a) => { if (a === "undo") PicturesApp.undoTrash() }
                    }
                }
                Panel {
                    id: strip
                    kind: "side"
                    visible: !root.editing && root.mode !== "folder" && root.mode !== "found" && PicturesApp.folder.count > 1
                    anchors.bottom: parent.bottom
                    width: parent.width; height: 80
                    FilmStrip {
                        anchors.fill: parent
                        picked: root.mode === "compare" ? root.comparePaths : root.picked
                        thumbRev: root.thumbRev
                        onPickToggled: (p) => {
                            const l = (root.mode === "compare" ? root.comparePaths : root.picked).slice()
                            if (l.length === 0) l.push(PicturesApp.path)
                            const k = l.indexOf(p); if (k >= 0) l.splice(k, 1); else l.push(p)
                            if (root.mode === "compare") root.comparePaths = l.slice(0, 4); else root.picked = l
                        }
                    }
                }
            }

            // Info or the Edit panel
            Panel {
                kind: "side"
                visible: panels.sideOpen
                anchors.right: parent.right
                width: panels.sideW; height: parent.height
                InfoPanel {
                    anchors.fill: parent
                    visible: !root.editing
                    onAction: (id) => root.run(id)
                }
                EditPanel {
                    id: editPanel
                    anchors.fill: parent
                    visible: root.editing
                    onDoneClicked: root.run("doneEdit")
                    onCancelClicked: root.run("cancelEdit")
                    onRevertClicked: root.run("revert")
                    onAction: (id) => root.run(id)
                }
            }
        }

        Slideshow {
            id: slides
            anchors.fill: parent
            visible: root.slideshow
            demo: root.demoMode
            onEnded: root.endSlideshow()
        }

        ContextMenu { id: moreMenu; onChosen: (id) => root.run(id) }
        // Print (Ctrl+P): Zirah's one print sheet, with Pictures' own ways to lay pictures on the page
        PrintOverlay {
            id: printSheet
            anchors.fill: parent
            property var paths: []
            property string layout: PicturesApp.settings.printLayout || "fit"
            property bool edge: false
            property var lastOptions: ({})
            onLayoutChanged: if (visible) printSheet.sheet.askDocument()
            onEdgeChanged: if (visible) printSheet.sheet.askDocument()
            onWantDocument: (o, forPrint) => {
                const opts = Object.assign({}, o, { layout: printSheet.layout, edge: printSheet.edge })
                printSheet.lastOptions = opts
                printSheet.sheet.making = !forPrint
                PicturesApp.makePrintPdf(printSheet.paths, opts, forPrint)
            }
            onDone: (r) => {
                if (r.printed) { PicturesApp.printed(printSheet.lastOptions); toast.show(qsTr("Sent to the printer"), r.printerLabel || "", "") }
                else if (r.saved) toast.show(qsTr("Saved as PDF"), r.saved, "")
            }
            Connections {
                target: PicturesApp
                function onPrintPdfReady(path, full, error) {
                    if (!printSheet.visible) return
                    if (error !== "") { printSheet.sheet.error = error; printSheet.sheet.making = false; printSheet.sheet.sending = false; return }
                    printSheet.deliver(path, full)
                }
            }
        }
        // Pictures' own part of the print sheet: how the pictures sit on the page
        Component {
            id: picturesOnPage
            Column {
                spacing: 6
                PrintCaption { text: qsTr("On the page") }
                Grid {
                    columns: 3; spacing: 6
                    Repeater {
                        model: [{ id: "fill", t: qsTr("Fill the page"), d: "M2 2h30v42H2z" }, { id: "fit", t: qsTr("Fit, with margins"), d: "M4 12h26v19H4z" },
                                { id: "real", t: qsTr("15 cm across"), d: "M7 6h20v15H7z" }, { id: "two", t: qsTr("Two on a page"), d: "M3 3h28v19H3z M3 24h28v19H3z" },
                                { id: "four", t: qsTr("Four on a page"), d: "M3 4h13v10H3z M18 4h13v10H18z M3 16h13v10H3z M18 16h13v10H18z" },
                                { id: "contact", t: qsTr("Contact sheet"), d: "M3 3h8v6H3z M13 3h8v6h-8z M23 3h8v6h-8z M3 11h8v6H3z M13 11h8v6h-8z M23 11h8v6h-8z M3 19h8v6H3z M13 19h8v6h-8z M23 19h8v6h-8z" }]
                        delegate: PrintTile {
                            required property var modelData
                            width: 116; height: 58
                            label: modelData.t; fontSize: 10.5
                            d: "M0 0h34v46H0z " + modelData.d
                            box: Qt.size(34, 46); drawn: Qt.size(20, 27)
                            on: printSheet.layout === modelData.id
                            onClicked: printSheet.layout = modelData.id
                        }
                    }
                }
                Row {
                    spacing: 8
                    Toggle { anchors.verticalCenter: parent.verticalCenter; checked: printSheet.edge; name: qsTr("Edge to edge"); onToggled: (on) => printSheet.edge = on }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Edge to edge, when the picture fills the page"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
        }
        FormatsSheet { id: formatsSheet; anchors.fill: parent }
        RenameSheet { id: renameSheet; anchors.fill: parent }
        BatchSheet { id: batchSheet; anchors.fill: parent }
        ConfirmDialog { id: confirm; anchors.fill: parent }

        // Pictures dropped on the window
        DropArea {
            anchors.fill: parent
            onDropped: (d) => { if (d.hasUrls) { PicturesApp.open(d.urls[0].toString()); root.mode = "picture" } }
        }
    }

    // ---- the design's steps, for --screenshot ----
    Component.onCompleted: if (demoMode) Qt.callLater(setUpDemo)
    function setUpDemo() {
        const s = step
        if (s === "Folder") mode = "folder"
        else if (s.startsWith("Found")) { mode = "found"; foundPane.enter(); if (s.length > 6) foundPane.find(s.slice(6)) }   // ("Found", "Found:a red car")
        else if (s === "Info") PicturesApp.set("showInfo", true)
        else if (s === "Compare") startCompare([PicturesApp.path, PicturesApp.neighbour(1)])
        else if (s === "Slideshow") startSlideshow()
        else if (s === "More") Qt.callLater(() => openMore(stage.moreButton))
        else if (s === "Print") root.openPrint([PicturesApp.path])
        else if (s === "Formats") formatsSheet.open()
        else if (s === "Many at once") { mode = "folder"; picked = PicturesApp.folder.count > 0 ? [0, 1, 2, 3, 4, 5].map((k) => PicturesApp.folder.pathAt(k)).filter((p) => p !== "") : []; batchSheet.open(picked) }
        else if (["Adjust", "Crop", "Looks", "Retouch", "Mark up", "Resize", "Export"].indexOf(s) >= 0) {
            ed.start(PicturesApp.path)
            demoEdit.tool = s
            demoEdit.start()
        }
    }
    Timer {
        id: demoEdit
        property string tool: ""
        interval: 900
        onTriggered: {
            root.ed.tool = tool
            if (tool === "Adjust") root.ed.setMany({ exposure: 0.3, contrast: 12, highlights: -40, shadows: 35, blacks: -8, warmth: 8, vibrance: 20 })
            if (tool === "Looks") root.ed.setLook("harbour")
            if (tool === "Crop") root.ed.setMany({ straighten: 2.4, crop: { x: 0.06, y: 0.07, w: 0.87, h: 0.87 } })
            if (tool === "Resize") root.ed.setResizeLongest(2048)
            if (tool === "Export") editPanel.exportSet("kind", "webp")
        }
    }
}
