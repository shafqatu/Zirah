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
    readonly property bool modal: printSheet.visible || formatsSheet.visible || renameSheet.visible || batchSheet.visible || confirm.visible || moreMenu.visible || withMenu.visible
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
    function run(id) {
        switch (id) {
        case "info": toggleInfo(); break
        case "edit": startEdit(); break
        case "grid": mode = mode === "folder" ? "picture" : "folder"; break
        case "find": mode = mode === "found" ? "picture" : "found"; if (mode === "found") foundPane.enter(); else Qt.callLater(takeKeysBack); break
        case "compare": if (mode === "compare") mode = "picture"; else startCompare(picked); break
        case "slideshow": startSlideshow(); break
        case "turnLeft": case "turnRight": {
            const e = PicturesApp.turn(id === "turnLeft" ? "left" : "right")
            if (e !== "") toast.show(qsTr("Not turned"), e, "")
            break
        }
        case "saveFrame": {
            const e = PicturesApp.saveFrame(stage.view.currentImage(), stage.view.frame)
            if (e !== "") toast.show(qsTr("Not saved"), e, "")
            break
        }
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
    function moreAction(id) {
        switch (id) {
        case "with": { const p = moreMenu.mapToItem(frame, moreMenu.width, 0); withMenu.openAt(p.x - 6, moreMenu.y + 4, PicturesApp.openWithApps().map((a) => ({ id: "app:" + a.id, label: a.name }))); break }
        case "files": PicturesApp.showInFiles(); break
        case "similar": Found.findSimilar(PicturesApp.path); break
        case "versions": PicturesApp.olderVersions(); break
        case "copy": PicturesApp.copyPicture(stage.view.currentImage()); break
        case "path": PicturesApp.copyPath(); break
        case "rename": renameSheet.open(); break
        case "wallpaper": { const e = PicturesApp.setWallpaper(); if (e !== "") toast.show(qsTr("Not set"), e, ""); break }
        case "print": root.openPrint([PicturesApp.path]); break
        case "formats": formatsSheet.open(); break
        case "trash": trashCurrent(); break
        case "turnRight": run("turnRight"); break
        case "flipAcross": { const e = PicturesApp.turn("across"); if (e !== "") toast.show(qsTr("Not flipped"), e, ""); break }
        case "revert": { const e = ed.revertToOriginal(PicturesApp.path); if (e !== "") toast.show(qsTr("Not reverted"), e, ""); break }
        }
    }
    function openMore(anchor) {
        const p = anchor.mapToItem(frame, anchor.width, anchor.height + 6)
        moreMenu.menuWidth = 250
        moreMenu.openAt(p.x - 250, p.y, [
            { id: "with", label: qsTr("Open with") + "  ›" },
            { id: "files", label: qsTr("Show in Files") },
            { id: "versions", label: qsTr("Older Versions…") },
            { id: "similar", label: qsTr("Find similar") },
            { separator: true },
            { id: "copy", label: qsTr("Copy the picture"), shortcut: "Ctrl+C" },
            { id: "path", label: qsTr("Copy its path"), shortcut: "Ctrl+Shift+C" },
            { id: "rename", label: qsTr("Rename…"), shortcut: "F2" },
            { separator: true },
            { id: "turnRight", label: qsTr("Turn right"), shortcut: "]", enabled: PicturesApp.canTurn },
            { id: "flipAcross", label: qsTr("Flip across"), enabled: PicturesApp.canTurn },
            { id: "revert", label: qsTr("Revert to original"), enabled: ed.hasBackup },
            { separator: true },
            { id: "wallpaper", label: qsTr("Set as wallpaper") },
            { id: "print", label: qsTr("Print…"), shortcut: "Ctrl+P" },
            { id: "formats", label: qsTr("What Zirah Pictures opens…") },
            { separator: true },
            { id: "trash", label: qsTr("Move to Trash"), shortcut: "Delete", danger: true }
        ])
    }

    // ---- keys ----
    component Key: Shortcut { enabled: !root.modal && !root.slideshow && !root.editing && root.mode !== "found" }
    Key { sequences: [StandardKey.Find, "S"]; onActivated: root.run("find") }
    Key { sequences: ["Right", "Space"]; onActivated: PicturesApp.next() }
    Key { sequences: ["Left", "Backspace"]; onActivated: PicturesApp.previous() }
    Key { sequence: "Home"; onActivated: PicturesApp.first() }
    Key { sequence: "End"; onActivated: PicturesApp.last() }
    Key { sequences: ["+", "=", StandardKey.ZoomIn]; onActivated: stage.view.zoomIn() }
    Key { sequences: ["-", StandardKey.ZoomOut]; onActivated: stage.view.zoomOut() }
    Key { sequences: ["F", "0"]; onActivated: stage.view.fit() }
    Key { sequence: "1"; onActivated: stage.view.realSize(Qt.point(-1, -1)) }
    Key { sequence: "I"; onActivated: root.toggleInfo() }
    Key { sequence: "E"; onActivated: root.startEdit() }
    Key { sequence: "G"; onActivated: root.run("grid") }
    Key { sequence: "C"; onActivated: root.run("compare") }
    Key { sequences: ["F5", "Ctrl+L"]; onActivated: root.startSlideshow() }
    Key { sequence: "F11"; onActivated: root.visibility === Window.FullScreen ? root.leaveFull() : root.enterFull() }
    Key { sequence: "["; onActivated: root.run("turnLeft") }
    Key { sequence: "]"; onActivated: root.run("turnRight") }
    Key { sequences: [StandardKey.Delete]; onActivated: root.trashCurrent() }
    Key { sequence: "F2"; onActivated: renameSheet.open() }
    Key { sequences: [StandardKey.Copy]; onActivated: PicturesApp.copyPicture(stage.view.currentImage()) }
    Key { sequence: "Ctrl+Shift+C"; onActivated: PicturesApp.copyPath() }
    Key { sequences: [StandardKey.Print]; onActivated: root.openPrint([PicturesApp.path]) }
    Key { sequence: ","; onActivated: stage.view.stepFrame(-1) }
    Key { sequence: "."; onActivated: stage.view.stepFrame(1) }
    Key { sequence: "PgDown"; onActivated: if (stage.view.pages > 1) stage.view.page = Math.min(stage.view.pages - 1, stage.view.page + 1) }
    Key { sequence: "PgUp"; onActivated: if (stage.view.pages > 1) stage.view.page = Math.max(0, stage.view.page - 1) }
    Key { sequence: "Escape"; onActivated: { if (root.mode !== "picture") root.mode = "picture"; else if (root.visibility === Window.FullScreen) root.leaveFull() } }
    Key { sequences: [StandardKey.Undo]; onActivated: if (PicturesApp.lastTrashed !== "") PicturesApp.undoTrash() }
    // In the editor
    component EditKey: Shortcut { enabled: root.editing && !root.modal }
    EditKey { sequences: [StandardKey.Undo]; onActivated: root.ed.undo() }
    EditKey { sequences: ["Ctrl+Shift+Z", "Ctrl+Y"]; onActivated: root.ed.redo() }
    EditKey { sequence: "Escape"; onActivated: root.ed.cancel() }
    EditKey { sequences: ["Return", "Enter"]; onActivated: root.ed.done() }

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
                        menuOpen: moreMenu.visible || withMenu.visible
                        demo: root.demoMode
                        onAction: (id) => root.run(id)
                        onMoreClicked: (anchor) => root.openMore(anchor)
                    }
                    FolderGrid {
                        anchors.fill: parent
                        visible: !root.editing && root.mode === "folder"
                        picked: root.picked
                        thumbRev: root.thumbRev
                        focus: visible
                        onOpened: (i) => { PicturesApp.go(i); root.mode = "picture" }
                        onPickToggled: (p) => { const l = root.picked.slice(); const k = l.indexOf(p); if (k >= 0) l.splice(k, 1); else l.push(p); root.picked = l }
                        onPickRange: (a, b) => { const l = []; for (let k = Math.min(a, b); k <= Math.max(a, b); ++k) l.push(PicturesApp.folder.pathAt(k)); root.picked = l }
                        onComparePicked: root.startCompare(root.picked)
                        onConvertPicked: batchSheet.open(root.picked)
                        onPrintPicked: root.openPrint(root.picked)
                    }
                    // The folder's tool bar, over the grid
                    PillBar {
                        visible: !root.editing && root.mode === "folder"
                        anchors.horizontalCenter: parent.horizontalCenter; y: 12
                        PillButton { path: Icons.ic.grid; label: qsTr("Back to the picture (G)"); on: true; onClicked: root.mode = "picture" }
                        PillButton { path: Icons.ic.find; label: qsTr("Find by what’s in it (Ctrl+F)"); onClicked: root.run("find") }
                        PillButton { path: Icons.ic.compare; label: qsTr("Compare the picked ones"); enabled: root.picked.length >= 2; onClicked: root.startCompare(root.picked) }
                        PillButton { path: Icons.ic.play; label: qsTr("Slideshow (F5)"); onClicked: root.startSlideshow() }
                        PillSep {}
                        PillButton { path: Icons.ic.export; label: qsTr("Convert the picked ones…"); enabled: root.picked.length > 0; onClicked: batchSheet.open(root.picked) }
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
                        PillButton { path: Icons.ic.compare; text: qsTr("Compare"); label: qsTr("Back to one picture (C)"); on: true; onClicked: root.mode = "picture" }
                    }
                    EditStage {
                        anchors.fill: parent
                        visible: root.editing
                        panel: editPanel
                    }
                    EmptyState {
                        anchors.centerIn: parent
                        visible: !root.hasPicture && !root.editing && root.mode !== "found"
                        onOpenPictures: PicturesApp.open(PicturesApp.picturesFolder)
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
                    onRenameClicked: renameSheet.open()
                    onRemoveLocation: (copy) => { const e = PicturesApp.removeLocation(copy); if (e !== "") toast.show(qsTr("Not removed"), e, "") }
                    onRemoveAll: confirm.ask(qsTr("Remove all details?"), qsTr("Camera, times, location and the camera's notes are taken out of “%1”. The picture itself stays as it is.").arg(PicturesApp.name),
                                             qsTr("Remove All"), () => { const e = PicturesApp.removeAllDetails(false); if (e !== "") toast.show(qsTr("Not removed"), e, "") },
                                             { danger: true, alt: qsTr("In a Copy"), onAlt: () => PicturesApp.removeAllDetails(true) })
                }
                EditPanel {
                    id: editPanel
                    anchors.fill: parent
                    visible: root.editing
                    onDoneClicked: root.ed.done()
                    onCancelClicked: {
                        if (root.ed.modified) confirm.ask(qsTr("Leave without saving?"), qsTr("Your changes to “%1” are lost.").arg(PicturesApp.name), qsTr("Leave"), () => root.ed.cancel(), { danger: true })
                        else root.ed.cancel()
                    }
                    onRevertClicked: {
                        if (root.ed.hasBackup) confirm.ask(qsTr("Back to the original?"), qsTr("The picture as it was before you first edited it replaces this one."), qsTr("Revert"), () => root.ed.revertToOriginal(""), { danger: true })
                        else root.ed.resetAll()
                    }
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

        ContextMenu { id: moreMenu; onChosen: (id) => root.moreAction(id) }
        ContextMenu { id: withMenu; onChosen: (id) => { const e = PicturesApp.openWith(id.slice(4)); if (e !== "") toast.show(qsTr("Not opened"), e, "") } }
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
