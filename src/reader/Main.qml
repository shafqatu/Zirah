import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Reader
import Zirah.Print
import "Icons.js" as Icons

// Zirah Reader: the window from the design, drawn as USB Maker draws its window:
// the theme's backdrop with floating panels. The page thumbnails on the left;
// in the middle the labelled toolbar, the tool rail, the pages, and the open
// documents as tabs along the bottom with the status line; the inspector on
// the right.
Window {
    id: root
    width: 1240; height: 820
    minimumWidth: 720; minimumHeight: 480
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: libraryShown ? qsTr("Library — Zirah Reader") : pane ? qsTr("%1 — Zirah Reader").arg(pane.title) : "Zirah Reader"

    // The desktop's look, live
    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    // The wallpaper: on the Basic level the window's backdrop shows a softened copy (WindowBackdrop)
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v         // the theme's own drawing: no picture
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property alias frame: frame
    readonly property alias chooser: chooser
    // The desk the pages lie on
    readonly property color deskColor: t.style === "mono" ? t.cBg : Qt.darker(t.style === "glass" ? t.toolBg : t.sideSolid, 1.1)

    // ---- documents ---------------------------------------------------------------------
    property var paneList: []
    property int current: -1
    readonly property int tabCount: paneList.length
    readonly property var pane: current >= 0 && current < paneList.length ? paneList[current] : null
    function paneAt(i, count) { return i < paneList.length ? paneList[i] : null }
    function indexOfPane(p) { return paneList.indexOf(p) }
    onCurrentChanged: { if (pane && !pane.isPdf) { mode = "view"; tool = "select" } }

    // ---- the library (books, and the documents you open) ---------------------------------
    // Zirah Reader opens on its library; documents open as tabs over it, and
    // the Library button (or the book's "‹ Library") comes back to it. The
    // toolbar stays over the library, so Open, Combine, Scan and Convert are
    // there with nothing open; Library again (nothing open) shows the start
    // panel with Open, Combine and Scan
    property bool showLibrary: true
    readonly property bool libraryShown: mode !== "scan" && showLibrary
    // The document the toolbar and its menus act on: none while the library covers it
    readonly property var shownPane: libraryShown ? null : pane
    property string libraryFilter: "all"
    property string selectedBook: ""
    readonly property bool bookShown: !libraryShown && pane !== null && pane.isBook
    readonly property var bookView: bookShown ? pane.bookView : null
    function showLibraryNow() { showLibrary = true; findOpen = false }
    function pickBook(b) {
        if (b.locked) { lockedSheet.start(b); return }
        selectedBook = selectedBook === b.path ? "" : b.path
    }
    function openBook(b) {
        if (b.locked) { lockedSheet.start(b); return }
        openFiles([b.path])
    }
    function openBookAt(path, chapter, chr) {
        const open = paneList.findIndex((p) => p.path === path && p.isBook)
        if (open >= 0) {
            current = open
            showLibrary = false
            if (paneList[open].bookView) paneList[open].bookView.goToPlace(chapter, chr, true)
            return
        }
        addPane({ path: path, kind: "book", startAt: { chapter: chapter, char: chr } })
        showLibrary = false
    }
    function addBooksDialog() {
        chooser.openIn("open", PdfApp.lastFolder, { title: qsTr("Add Books to the Library"), action: qsTr("Add"), filter: "books", multiple: true },
                       (paths) => BookLibrary.addBooks(paths))
    }
    function addFolderDialog() {
        chooser.openIn("open", PdfApp.lastFolder, { title: qsTr("Add a Folder to the Library"), action: qsTr("Add Folder"), filter: "folders", multiple: false },
                       (paths) => { if (paths.length) BookLibrary.addFolder(paths[0]) })
    }
    function removeBook(b) {
        confirm.ask(qsTr("Remove “%1” from the library?").arg(b.title),
                    qsTr("The file moves to the Trash, where Files can put it back. Your highlights and notes stay until the Trash is emptied."),
                    qsTr("Move to Trash"), () => {
                        const err = BookLibrary.removeBook(b.path)
                        if (err !== "") toast(err)
                        else { selectedBook = ""; note(qsTr("Moved to the Trash")) }
                    })
    }
    function exportBookNotes() {
        const v = bookView
        if (!v) return
        const folder = PdfApp.folderOf(v.path)
        chooser.openIn("save", folder, { title: qsTr("Export Highlights and Notes"), action: qsTr("Export"),
                                         name: PdfApp.freeName(folder, v.doc.title.replace(/[\\/:]/g, " ") + " — notes.md") }, (path) => {
            const err = v.doc.exportMarkdown(path)
            if (err !== "") { toast(err); return }
            openFiles([path])
            note(qsTr("Exported as Markdown"))
        })
    }
    function exportNotesOf(b) {
        // The book opens, and its notes are exported from there
        openBook(b)
        exportWhenOpen.tries = 0
        exportWhenOpen.restart()
    }
    Timer {
        id: exportWhenOpen
        interval: 400; repeat: true
        property int tries: 0
        onTriggered: {
            if (root.bookView && root.bookView.doc.layoutRevision > 0) { stop(); root.exportBookNotes() }
            else if (++tries > 30) stop()
        }
    }
    function bookMenu(item) {
        const v = bookView
        if (!v) return
        const p = item.mapToItem(frame, item.width, item.height + 2)
        menu.menuWidth = 250
        menu.openAt(p.x - 250, p.y, [
            { id: "bookExport", label: qsTr("Export Highlights and Notes…") },
            { id: "bookFinished", label: v.doc.finished ? qsTr("Mark as Not Finished") : qsTr("Mark as Finished") },
            { separator: true },
            { id: "bookShow", label: qsTr("Show in Files") },
            { id: "close", label: qsTr("Close the Book"), shortcut: "Ctrl+W" }
        ])
    }
    function fileName(p) { return PdfApp.fileName(p) }
    // "yesterday, 22:40", "Thursday", "28 Nov"
    function whenShort(ms) {
        if (!ms) return ""
        const d = new Date(ms), now = new Date()
        const days = Math.round((new Date(now.getFullYear(), now.getMonth(), now.getDate()) - new Date(d.getFullYear(), d.getMonth(), d.getDate())) / 86400000)
        if (days === 0) return qsTr("today, %1").arg(Qt.formatTime(d, "HH:mm"))
        if (days === 1) return qsTr("yesterday, %1").arg(Qt.formatTime(d, "HH:mm"))
        if (days < 7) return Qt.formatDate(d, "dddd")
        return Qt.formatDate(d, "d MMM")
    }

    Component { id: paneComponent; DocumentPane { win: root } }

    function addPane(props) {
        const p = paneComponent.createObject(stack, props)
        p.anchors.fill = stack
        paneList = paneList.concat([p])
        current = paneList.length - 1
        showLibrary = false             // a new document (Combine, pictures) shows over the library
        return p
    }
    function openFiles(paths) {
        for (let i = 0; i < paths.length; ++i) {
            const path = PdfApp.localPath(paths[i])
            const kind = PdfApp.kindOf(path)
            if (kind === "") { toast(qsTr("Zirah Reader opens books (EPUB), PDFs, Markdown files, pictures and folders of them. “%1” isn't one of those.").arg(PdfApp.fileName(path))); continue }
            showLibrary = false
            const open = paneList.findIndex((p) => p.path === path && p.kind !== "combine" && p.kind !== "images")
            if (open >= 0 && kind !== "image") { current = open; continue }
            if (kind === "pdf" || kind === "markdown") BookLibrary.noteOpened(path)
            addPane({ path: path, kind: kind === "markdown" ? "markdown" : kind === "folder" ? "folder" : kind === "book" ? "book" : "pdf" })
        }
    }
    function openNew(kind, sources, suggestedPath) {
        const p = addPane({ kind: kind, sources: sources, suggestedPath: suggestedPath, path: "" })
        if (p.doc.status === "ok") note(kind === "combine" ? qsTr("Combined. Save to keep it.") : qsTr("Made a PDF. Save to keep it."))
    }
    function closeTab(i, then) {
        const p = paneList[i]
        if (!p) return
        const drop = () => {
            const list = paneList.slice()
            list.splice(i, 1)
            if (current >= list.length) current = list.length - 1
            else if (current > i) current = current - 1
            paneList = list
            if (list.length === 0) showLibrary = true      // the last one closed: back to the library
            p.destroy()
            if (then) then()
        }
        if (!p.modified) { drop(); return }
        current = i
        confirm.ask(qsTr("Save changes to “%1”?").arg(p.title),
                    qsTr("If you don't save, your changes will be lost."),
                    qsTr("Save"), () => save(drop),
                    { danger: false, alt: qsTr("Don't Save"), onAlt: drop })
    }
    property bool closing: false
    onClosing: (close) => {
        if (closing) return
        const dirty = paneList.findIndex((p) => p.modified)
        if (dirty < 0) return
        close.accepted = false
        closeTab(dirty, () => { closing = paneList.every((p) => !p.modified); root.close() })
    }
    Connections {
        target: PdfApp
        function onOpenRequested(files) {
            root.openFiles(files)
            root.raise()
            root.requestActivate()
        }
    }

    // ---- tools and style -------------------------------------------------------------------
    property string mode: "view"            // view, pages, sign, scan
    // Scanning (the scan view): what is chosen, and where the pages go
    readonly property var scan: scanState
    readonly property bool phoneAvailable: true
    readonly property alias phone: phoneLink
    property var phoneAgain: ({})
    // Pages from a phone (scan with your phone): each photo becomes a page
    PhoneLink {
        id: phoneLink
        // A retaken page says which page it replaces just after it arrives
        onPageArrived: (path, n) => Qt.callLater(() => ScanSession.addPhonePhoto(path, n, root.phoneAgain[n] || 0))
        onPageRetaken: (n, replaces) => { const m = root.phoneAgain; m[n] = replaces; root.phoneAgain = m }
        onPageRefused: (n, why) => root.toast(why)
        onClosed: (why) => { if (why === "time") root.note(qsTr("The phone’s code ran out. Pick Phone again for a new one.")) }
    }
    readonly property alias menuControl: menu
    QtObject {
        id: scanState
        property string source: "glass"       // glass, feeder, both, phone
        property string colours: "colour"     // colour, grey, bw
        property int dpi: 300
        property string paper: "find"         // find, a4, letter, glass
        property bool separate: false
        property bool skipBlank: true
        property string stage: "glass"        // glass, feeder, table, into
        property int picked: -1
        property int rescanRow: -1
        property string dest: "new"           // new, into
        property string name: ""
        property string folder: ""
        property string where: "after"        // after, before, instead
        property int wherePage: 1
        property bool lookedAt: false
        // The page index the scanned pages go before
        function insertAt() { return where === "after" ? wherePage : wherePage - 1 }
    }
    property string tool: "select"
    property int fillSwatch: 0
    property int inkSwatch: 5
    property real penWidth: 2
    property string stampPath: ""
    readonly property string fillColor: Icons.swatches[fillSwatch].fill
    readonly property string inkColor: Icons.swatches[inkSwatch].ink
    readonly property string textColor: inkColor
    property bool findOpen: false
    readonly property bool inspectorShown: PdfApp.showInspector && width >= 760 && pane !== null
    readonly property bool modal: chooser.visible || confirm.visible || finalizeSheet.visible || combineSheet.visible || straightenSheet.visible || printOverlay.visible
                                  || signatureSheet.visible || editor.visible || menu.visible || lockedSheet.visible || welcomeCard.visible
    // Typing in a field: the page keys (Space, arrows) are its, not the pages'
    readonly property bool typing: activeFocusItem !== null && activeFocusItem.cursorPosition !== undefined

    function toolName(id) {
        const names = { select: qsTr("Select"), ink: qsTr("Draw"), rect: qsTr("Rectangle"), oval: qsTr("Oval"), line: qsTr("Line"),
                        arrow: qsTr("Arrow"), note: qsTr("Note"), text: qsTr("Text box"), highlight: qsTr("Highlight"),
                        underline: qsTr("Underline"), strike: qsTr("Strikethrough"), redact: qsTr("Redact"), stamp: qsTr("Signature") }
        return names[id] || ""
    }
    function chooseTool(id) {
        if (!pane || !pane.isPdf) return
        if (mode === "pages") mode = "view"
        // With text chosen, the text tools act on it at once
        if (pane.selection && (Icons.markupTool(id) || id === "redact")) {
            if (id === "redact") pane.redactSelection()
            else pane.markSelection(id)
            return
        }
        if (id === "stamp" && stampPath === "") {
            const sigs = PdfApp.signatures
            if (sigs.length === 0) { signatureSheet.start(); return }
            stampPath = sigs[sigs.length - 1].path
        }
        tool = id
        if (id !== "select") pane.selection = null
        focusPages()
    }
    function pickSwatch(i, kind) {
        const spec = pane ? pane.selectedSpec : null
        const k = spec ? spec.type : kind
        if (Icons.usesFill(k)) fillSwatch = i; else inkSwatch = i
        if (spec) pane.doc.setAnnotationColor(spec.id, Icons.usesFill(k) ? Icons.swatches[i].fill : Icons.swatches[i].ink)
    }
    function placeSignature(page, p, w, h) {
        if (stampPath === "" || !PdfApp.exists(stampPath)) {
            const sigs = PdfApp.signatures
            if (sigs.length === 0) { signatureSheet.start(); return }
            stampPath = sigs[sigs.length - 1].path
        }
        const size = pane.pageSizeAt(page)
        const width = w || Math.min(0.4, 160 / size.w)
        const id = pane.doc.addStamp(page, stampPath, p.x, p.y, width)
        if (id === "") { toast(qsTr("The signature couldn't be placed.")); return }
        if (h) {
            const a = pane.doc.annotation(id)
            if (a.h > h) {
                const f = h / a.h
                pane.doc.setAnnotationRect(id, p.x - a.w * f / 2, p.y - h / 2, a.w * f, h)
            }
        }
        pane.selectedAnnot = id
        tool = "select"
    }
    function confirmRemoveSignature(path) {
        confirm.ask(qsTr("Delete this signature?"), qsTr("It's removed from this computer. Documents you already signed keep it."),
                    qsTr("Delete"), () => { if (stampPath === path) stampPath = ""; PdfApp.removeSignature(path) })
    }

    // ---- files ------------------------------------------------------------------------------
    function openDialog() {
        const folder = pane && pane.path ? PdfApp.folderOf(pane.path) : PdfApp.lastFolder
        chooser.openIn("open", folder, { multiple: true }, (paths) => openFiles(paths))
    }
    function save(then) {
        const p = pane
        if (!p || !p.ready) return
        if (!p.isPdf) { exportMarkdown(); return }
        if (p.doc.untitled || p.doc.path === "") { saveAs(then); return }
        const r = p.doc.save("")
        if (!r.ok) { toast(r.error); saveAs(then); return }
        note(qsTr("Saved"))
        if (then) then()
    }
    function printDocument() {
        const p = pane
        const path = p.doc.printCopy()
        if (path === "") { toast(qsTr("The pages couldn’t be got ready to print.")); return }
        printOverlay.open({ title: p.doc.name || qsTr("Document"), document: path, currentPage: p.currentPage })
    }
    function saveAs(then) {
        const p = pane
        if (!p || !p.isPdf || !p.ready) return
        const folder = p.doc.path !== "" ? PdfApp.folderOf(p.doc.path) : PdfApp.lastFolder
        chooser.openIn("save", folder, { name: p.doc.name }, (path) => {
            const r = p.doc.save(path)
            if (!r.ok) { toast(r.error); return }
            note(qsTr("Saved"))
            if (then) then()
        })
    }
    function exportMarkdown() {
        const p = pane
        if (!p || p.isPdf || !p.md) return
        const folder = PdfApp.folderOf(p.path)
        chooser.openIn("save", folder, { title: qsTr("Export as PDF"), action: qsTr("Export"), name: PdfApp.freeName(folder, PdfApp.baseName(p.path) + ".pdf") }, (path) => {
            const r = p.md.exportPdf(path)
            if (!r.ok) { toast(r.error); return }
            openFiles([path])
            note(qsTr("Exported as PDF"))
        })
    }
    function picturesToPdf() {
        chooser.openIn("pick", PdfApp.lastFolder, { title: qsTr("Make a PDF from Pictures"), action: qsTr("Make PDF"), filter: "images", multiple: true }, (paths) => {
            const folder = PdfApp.folderOf(paths[0])
            openNew("images", paths, PdfApp.join(folder, PdfApp.freeName(folder, paths.length === 1 ? PdfApp.baseName(paths[0]) + ".pdf" : qsTr("Pictures.pdf"))))
        })
    }
    function followLink(link) {
        if (!link) return
        if (link.kind === "page") { pane.goToPage(link.page, link.top); return }
        if (link.kind === "file") {
            if (PdfApp.kindOf(link.url) !== "" && PdfApp.exists(link.url)) openFiles([link.url])
            else toast(qsTr("“%1” can't be opened here.").arg(PdfApp.fileName(link.url)))
            return
        }
        confirm.ask(qsTr("Open this link?"), link.url, qsTr("Open in Browser"), () => {
            const err = PdfApp.openUrl(link.url)
            if (err !== "") toast(err)
        }, { danger: false })
    }

    // ---- actions --------------------------------------------------------------------------------
    property var menuContext: null
    property var pickCallback: null
    function run(id) {
        const p = pane
        const pdf = p !== null && p.isPdf && p.ready
        switch (id) {
        case "open": openDialog(); break
        case "save": save(null); break
        case "print": if (pdf) printDocument(); break
        case "saveAs": if (pdf) saveAs(null); else exportMarkdown(); break
        case "versions": if (p && p.path !== "") { const why = PdfApp.olderVersions(p.path); if (why !== "") toast(why) } break
        case "close": if (current >= 0) closeTab(current); break
        case "undo": if (pdf && p.doc.canUndo) { p.selectedAnnot = ""; p.doc.undo(); note(qsTr("Undone")) } break
        case "redo": if (pdf && p.doc.canRedo) { p.selectedAnnot = ""; p.doc.redo() } break
        case "rotate": if (pdf) { const r = p.doc.rotatePages([p.currentPage], 90); if (!r.ok) toast(r.error) } break
        case "rotateLeft": if (pdf) p.doc.rotatePages([p.currentPage], -90); break
        case "straighten": if (pdf) straighten(p.currentPage); break
        case "pages": if (pdf) mode = mode === "pages" ? "view" : "pages"; break
        case "scan": if (mode === "scan") leaveScan(); else enterScan(); break
        case "combine": combineSheet.start(); break
        case "sign": if (pdf) { mode = mode === "sign" ? "view" : "sign"; tool = "select" } break
        case "find":
            if (p && p.isBook) { if (bookView) bookView.side = "search"; break }
            findOpen = true; findBar.show(p && p.isPdf ? p.selectedText().split("\n")[0].slice(0, 80) : ""); break
        case "library": showLibrary = !libraryShown; break
        case "pdfNight": BookLibrary.setLook("pdfNight", !(BookLibrary.look.pdfNight === true || BookLibrary.look.pdfNight === "true")); break
        case "bookExport": exportBookNotes(); break
        case "bookFinished": if (bookView) bookView.doc.setFinished(!bookView.doc.finished); break
        case "bookShow": if (bookView) PdfApp.showInFiles(bookView.path); break
        case "finalize": if (pdf) finalizeSheet.start(); break
        case "inspector": PdfApp.showInspector = !PdfApp.showInspector; break
        case "newSignature": signatureSheet.start(); break
        case "exportPdf": exportMarkdown(); break
        case "pictures": picturesToPdf(); break
        case "readText":
            if (!pdf) break
            if (p.doc.pagesWithoutText() === 0) { note(qsTr("Every page already has its text")); break }
            p.doc.makeSearchable()
            break
        case "applyRedactions":
            if (!pdf) break
            confirm.ask(qsTr("Apply redactions?"),
                        qsTr("Each page with a marked area becomes a picture of itself, with the marked parts blacked out and its text gone. Undo works until you close the document; save to keep the result."),
                        qsTr("Apply Redactions"), () => { const r = p.doc.applyRedactions(); if (!r.ok) toast(r.error); else note(qsTr("Redactions applied")) })
            break
        case "copy": if (p) p.copySelection(); break
        case "selectAll": if (p) p.selectAll(); break
        case "delete": if (pdf) p.deleteSelectedAnnotation(); break
        case "zoomIn": if (p) p.zoomBy(1.25); break
        case "zoomOut": if (p) p.zoomBy(1 / 1.25); break
        case "actualSize": if (p) p.zoomTo(1); break
        case "fitWidth": if (p && p.isPdf) p.setFitWidth(); break
        case "escape":
            if (findOpen) { closeFind(); break }
            if (bookView) { bookView.closeTop(); break }
            if (p && p.isPdf) { p.selection = null; p.selectedAnnot = "" }
            if (tool !== "select") tool = "select"
            else if (mode === "pages") mode = "view"
            break
        case "nextTab": if (tabCount > 1) { current = (current + 1) % tabCount; showLibrary = false } break
        case "previousTab": if (tabCount > 1) { current = (current - 1 + tabCount) % tabCount; showLibrary = false } break
        // From the page's menu
        case "highlight": case "underline": case "strike": if (pdf) p.markSelection(id); break
        case "redactSelection": if (pdf) p.redactSelection(); break
        case "noteHere": if (menuContext) openEditor({ mode: "new", type: "note", page: menuContext.page, x: menuContext.x, y: menuContext.y, at: menuContext.at }); break
        case "textHere": if (menuContext) openEditor({ mode: "new", type: "text", page: menuContext.page, x: menuContext.x, y: menuContext.y, at: menuContext.at }); break
        case "editComment": if (menuContext && menuContext.annot) openEditor({ mode: "edit", id: menuContext.annot.id, type: menuContext.annot.type, page: menuContext.page, at: menuContext.at }); break
        case "selectPage": if (menuContext) { const n = p.doc.wordCount(menuContext.page); p.selection = n > 0 ? { sp: menuContext.page, si: 0, ep: menuContext.page, ei: n - 1 } : null } break
        case "rotatePage": if (menuContext) p.doc.rotatePages([menuContext.page], 90); break
        case "straightenPage": if (menuContext) straighten(menuContext.page); break
        case "deletePage":
            if (!menuContext) break
            if (p.doc.pageCount < 2) { toast(qsTr("A PDF needs at least one page.")); break }
            { const page = menuContext.page
              confirm.ask(qsTr("Delete page %1?").arg(page + 1), qsTr("You can undo this until you close the document."), qsTr("Delete Page"), () => p.doc.deletePages([page])) }
            break
        default:
            if (id.startsWith("pick:") && pickCallback) { const f = pickCallback; pickCallback = null; f(parseInt(id.slice(5))) }
        }
    }
    function closeFind() {
        findOpen = false
        if (pane) pane.clearFind()
        focusPages()
    }
    function findStep(backward) {
        if (!pane) return
        if (!findOpen) { run("find"); return }
        if (pane.findText !== findBar.field.text) pane.runFind(findBar.field.text, findBar.matchCase)
        else pane.findNext(backward, findBar.matchCase)
    }
    function focusPages() { frame.forceActiveFocus() }
    // ---- scanning ------------------------------------------------------------------------------
    function enterScan() {
        mode = "scan"
        findOpen = false
        if (scan.name === "") {
            const path = ScanSession.suggestedPath()
            scan.name = PdfApp.fileName(path)
            scan.folder = PdfApp.folderOf(path)
        }
        if (pane && pane.isPdf && pane.ready) { scan.wherePage = Math.max(1, pane.currentPage + 1); scan.dest = ScanSession.count > 0 ? scan.dest : "new" }
        scan.stage = scan.source === "glass" ? "glass" : scan.source === "phone" ? "phone" : "feeder"
        if (scan.source === "phone" && phoneLink.state === "") phoneLink.start()
        if (!Scanner.listed && Scanner.state === "") Scanner.list()
        else lookAtGlass()
    }
    function leaveScan() {
        if (ScanSession.count === 0) { phoneLink.stop(); mode = "view"; return }
        confirm.ask(qsTr("Leave the scan?"), ScanSession.count === 1 ? qsTr("The scanned page stays here until you save it or close Zirah Reader.") : qsTr("The %1 scanned pages stay here until you save them or close Zirah Reader.").arg(ScanSession.count),
                    qsTr("Leave"), () => { phoneLink.stop(); mode = "view" }, { danger: false })
    }
    function lookAtGlass() {
        if (mode === "scan" && scan.stage === "glass" && scan.source === "glass" && Scanner.device !== "" && Scanner.state === "" && !scan.lookedAt) {
            scan.lookedAt = true
            Scanner.runPreview()
        }
    }
    function pickSource(id) {
        if (id !== "phone" && phoneLink.state !== "") phoneLink.stop()
        scan.source = id
        scan.stage = id === "glass" ? "glass" : id === "phone" ? "phone" : "feeder"
        if (id === "phone" && phoneLink.state === "") phoneLink.start()
        lookAtGlass()
    }
    function startScan() {
        Scanner.scan({ source: scan.source, colours: scan.colours, dpi: scan.dpi, paper: scan.separate ? "glass" : scan.paper,
                       separate: scan.separate, skipBlank: scan.skipBlank, replaceRow: scan.rescanRow })
    }
    function scanAgain(row) {
        scan.rescanRow = row
        scan.stage = scan.source === "glass" ? "glass" : "feeder"
        note(qsTr("Put page %1 back, then Scan").arg(row + 1))
    }
    function pickScanFolder() {
        chooser.openIn("save", scan.folder, { name: scan.name, title: qsTr("Save the Scan"), action: qsTr("Choose") }, (path) => {
            scan.folder = PdfApp.folderOf(path)
            scan.name = PdfApp.fileName(path)
        })
    }
    function finishScan() { ScanSession.make() }
    function pagesText(n) { return n === 1 ? qsTr("1 page") : qsTr("%1 pages").arg(n) }
    Connections {
        target: ScanSession
        function onMade(path, error) {
            if (path === "") { if (error !== "") toast(error); return }
            if (root.scan.dest === "into" && root.pane && root.pane.isPdf && root.pane.ready) {
                const doc = root.pane.doc
                const at = Math.max(0, Math.min(doc.pageCount, root.scan.insertAt()))
                const n = ScanSession.count
                let r = doc.insertFiles([path], at)
                if (r.ok && root.scan.where === "instead") r = doc.deletePages([at + n])
                if (!r.ok) { toast(r.error); return }
                note(n === 1 ? qsTr("1 scanned page put in") : qsTr("%1 scanned pages put in").arg(n))
            } else {
                let name = root.scan.name.trim()
                if (name === "") name = PdfApp.fileName(ScanSession.suggestedPath())
                if (!name.toLowerCase().endsWith(".pdf")) name += ".pdf"
                const target = PdfApp.join(root.scan.folder, name)
                const err = ScanSession.saveCopy(path, target)
                if (err !== "") { toast(err); return }
                root.openFiles([target])
                note(qsTr("Saved in %1").arg(PdfApp.displayPath(root.scan.folder)))
                root.scan.name = ""
            }
            phoneLink.stop()
            ScanSession.clear()
            root.scan.rescanRow = -1
            root.scan.picked = -1
            root.mode = "view"
        }
    }
    Connections {
        target: Scanner
        function onOpened() { root.lookAtGlass() }
        function onScanned(pages) {
            if (root.scan.rescanRow >= 0) { root.scan.rescanRow = -1; root.scan.stage = "table"; return }
            if (pages === 0 && Scanner.error === "") root.toast(qsTr("Nothing came in."))
            // Ready for the next page: look at the glass again
            if (root.scan.stage === "glass") { root.scan.lookedAt = false; root.lookAtGlass() }
        }
    }
    // Ask before something that can't be undone (for the panes)
    function ask(title, text, action, go, options) { confirm.ask(title, text, action, go, options) }
    // Straighten a page (the sheet opens set to the angle measured from its lines)
    function straighten(page) { straightenSheet.start(page) }
    function openEditor(req) { editor.open(req) }
    function chooseFromList(x, y, w, choices, currentIndex, callback) {
        pickCallback = callback
        menu.menuWidth = w
        menu.openAt(x, y, choices.map((c, i) => ({ id: "pick:" + i, label: c, checked: i === currentIndex })))
    }
    function openConvertMenu(item) {
        const p = item.mapToItem(frame, 0, item.height + 2)
        menu.menuWidth = 260
        menu.openAt(p.x, p.y, [
            { id: "exportPdf", label: qsTr("Export Markdown as PDF…"), enabled: shownPane !== null && !shownPane.isPdf && shownPane.ready },
            { id: "pictures", label: qsTr("Make a PDF from Pictures…") },
            { id: "readText", label: qsTr("Make Text Searchable"), enabled: shownPane !== null && shownPane.isPdf && shownPane.ready && shownPane.doc.reading < 0 },
            { separator: true },
            { id: "saveAs", label: qsTr("Save a Copy As…"), enabled: shownPane !== null && shownPane.isPdf && shownPane.ready },
            { id: "versions", label: qsTr("Older Versions…"), enabled: shownPane !== null && shownPane.path !== "" },
            { id: "print", label: qsTr("Print…"), shortcut: "Ctrl+P", enabled: shownPane !== null && shownPane.isPdf && shownPane.ready }
        ])
    }
    function pageMenu(x, y, page, p, annot) {
        menuContext = { page: page, x: p.x, y: p.y, at: Qt.point(x, y), annot: annot }
        const sel = pane.selection !== null
        const list = []
        if (annot) {
            list.push({ id: "editComment", label: annot.type === "text" ? qsTr("Edit Text…") : qsTr("Edit Comment…") })
            list.push({ id: "delete", label: qsTr("Delete %1").arg(annot.label), danger: true })
            list.push({ separator: true })
        }
        if (sel) {
            list.push({ id: "copy", label: qsTr("Copy"), shortcut: "Ctrl+C" })
            list.push({ id: "highlight", label: qsTr("Highlight") })
            list.push({ id: "underline", label: qsTr("Underline") })
            list.push({ id: "strike", label: qsTr("Strikethrough") })
            list.push({ id: "redactSelection", label: qsTr("Mark for Redaction") })
            list.push({ separator: true })
        }
        list.push({ id: "noteHere", label: qsTr("Add Note Here") })
        list.push({ id: "textHere", label: qsTr("Add Text Here") })
        list.push({ id: "selectPage", label: qsTr("Select Text on This Page") })
        list.push({ separator: true })
        list.push({ id: "rotatePage", label: qsTr("Rotate Page") })
        list.push({ id: "straightenPage", label: qsTr("Straighten Page…"), shortcut: "Ctrl+Shift+L" })
        list.push({ id: "deletePage", label: qsTr("Delete Page…"), enabled: pane.doc.pageCount > 1 })
        menu.menuWidth = 240
        menu.openAt(x, y, list)
    }
    function markdownMenu(x, y) {
        menu.menuWidth = 230
        menu.openAt(x, y, [
            { id: "copy", label: qsTr("Copy"), shortcut: "Ctrl+C", enabled: pane !== null && pane.hasSelection },
            { id: "selectAll", label: qsTr("Select All"), shortcut: "Ctrl+A" },
            { separator: true },
            { id: "exportPdf", label: qsTr("Export as PDF…") }
        ])
    }

    // For tests (--demo): markup of each kind on the first page, so the
    // pages, the inspector and the comments list have something to show.
    property bool demoDone: false
    function addDemoMarkup(p) {
        const doc = p.doc
        const lines = doc.selectionRects(0, 0, -1)
        const lineWords = (i) => {
            const r = lines[Math.min(i, lines.length - 1)]
            return [doc.nearestWord(0, 0, r.y + r.h / 2), doc.nearestWord(0, 1, r.y + r.h / 2)]
        }
        if (lines.length > 4) {
            const a = lineWords(3)
            const id = doc.markText(0, a[0], 0, a[1], "highlight", Icons.swatches[0].fill)
            doc.setAnnotationContents(id, qsTr("Check the total against the quote before signing."))
            const b = lineWords(Math.min(7, lines.length - 1))
            doc.markText(0, b[0], 0, b[1], "underline", Icons.swatches[2].ink)
            const r = lines[Math.min(5, lines.length - 1)]
            doc.addAnnotation(0, { type: "redact", x: r.x, y: r.y - 0.002, w: r.w, h: r.h + 0.004 })
        }
        doc.addAnnotation(0, { type: "note", x: 0.9, y: 0.12, color: Icons.swatches[0].fill, contents: qsTr("Note on section 3: price includes delivery.") })
        doc.addAnnotation(0, { type: "ink", color: "#1E3A8A", width: 2, paths: [[0.12, 0.6, 0.16, 0.56, 0.2, 0.62, 0.25, 0.57, 0.3, 0.61, 0.36, 0.58]] })
        doc.addAnnotation(0, { type: "rect", color: "#DC2626", width: 2, x: 0.55, y: 0.54, w: 0.3, h: 0.1 })
    }

    // Test switches (--view, --tool, --find)
    Timer {
        interval: 700
        running: Object.keys(PdfApp.testOptions).length > 0
        onTriggered: {
            const o = PdfApp.testOptions
            if (o.tool) root.chooseTool(o.tool)
            if (o.find) { root.findOpen = true; findBar.show(o.find) }
            if (o.page > 1 && root.pane && root.pane.isPdf) root.pane.goToPage(o.page - 1)
            switch (o.view || "") {
            case "pages": root.mode = "pages"; break
            case "sign": root.mode = "sign"; break
            case "finalize": finalizeSheet.start(); break
            case "signature": signatureSheet.start(); break
            case "combine": combineSheet.start(); break
            case "open": root.openDialog(); break
            case "straighten": if (root.pane && root.pane.isPdf) root.straighten(0); break
            case "scan": root.enterScan(); break
            case "library": root.showLibrary = true; break
            case "library-reading": root.showLibrary = true; root.libraryFilter = "reading"; break
            case "library-info": { root.showLibrary = true; const b = BookLibrary.books.find((x) => x.started && !x.locked); if (b) root.selectedBook = b.path; break }
            case "library-marks": root.showLibrary = true; root.libraryFilter = "marks"; break
            case "locked": { root.showLibrary = true; const b = BookLibrary.books.find((x) => x.locked); if (b) lockedSheet.start(b); break }
            case "welcome": welcomeCard.open(); break
            case "pdf-night": BookLibrary.setLook("pdfNight", true); break
            case "book-look": if (root.pane && root.pane.bookView) root.pane.bookView.test("look"); break
            case "book-contents": if (root.pane && root.pane.bookView) root.pane.bookView.test("contents"); break
            case "book-notes": if (root.pane && root.pane.bookView) root.pane.bookView.test("notes"); break
            case "book-search": if (root.pane && root.pane.bookView) root.pane.bookView.test("search"); break
            case "book-highlight": if (root.pane && root.pane.bookView) root.pane.bookView.test("highlight"); break
            case "scan-feeder": root.pickSource("feeder"); root.enterScan(); break
            case "scan-table": ScanSession.addDemoPages(6); root.enterScan(); root.scan.stage = "table"; root.scan.picked = 2; break
            case "scan-phone": root.pickSource("phone"); root.enterScan(); break
            case "scan-into": ScanSession.addDemoPages(3); root.enterScan(); root.scan.dest = "into"; root.scan.wherePage = 1; root.scan.stage = "into"; break
            case "select": if (root.pane) { const n = root.pane.doc.wordCount(0); root.pane.selection = { sp: 0, si: 0, ep: 0, ei: Math.min(n - 1, 12) } } break
            case "note": if (root.pane && root.pane.isPdf) { const c = root.pane.doc.comments(); if (c.length) root.openEditor({ mode: "edit", id: c[0].id, type: c[0].type, page: 0, at: Qt.point(420, 300) }) } break
            }
        }
    }

    Component.onCompleted: {
        openFiles(PdfApp.startFiles)
        // The first start after Zirah PDF became Zirah Reader (zirah-migrate noted what came over)
        if (BookLibrary.welcomePending && PdfApp.startFiles.length === 0 && Object.keys(PdfApp.testOptions).length === 0) Qt.callLater(() => welcomeCard.open())
    }
    // --screenshot FILE (tests): a picture of the window once it has settled
    Timer {
        interval: 2600
        running: PdfApp.testOptions.screenshot !== undefined
        onTriggered: frame.grabToImage((r) => { r.saveToFile(PdfApp.testOptions.screenshot); Qt.quit() })
    }

    // ---- messages ---------------------------------------------------------------------------------
    property string message: ""
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: root.message = "" }
    property string noteText: ""
    function note(text) { noteText = text; noteTimer.restart() }
    Timer { id: noteTimer; interval: 3000; onTriggered: root.noteText = "" }

    // ---- keys -------------------------------------------------------------------------------------
    component Key: Shortcut { enabled: !root.modal && !root.typing }
    Key { sequence: StandardKey.Open; onActivated: root.run("open") }
    Key { sequence: StandardKey.Save; onActivated: root.run("save") }
    Key { sequence: "Ctrl+Shift+S"; onActivated: root.run("saveAs") }
    Key { sequence: StandardKey.Print; onActivated: root.run("print") }
    Key { sequence: "Ctrl+W"; onActivated: root.run("close") }
    Key { sequences: [StandardKey.Undo]; onActivated: root.run("undo") }
    Key { sequences: ["Ctrl+Shift+Z", "Ctrl+Y"]; onActivated: root.run("redo") }
    Key { sequence: StandardKey.Find; onActivated: root.run("find") }
    Key { sequence: "F3"; onActivated: root.findStep(false) }
    Key { sequence: "Shift+F3"; onActivated: root.findStep(true) }
    Key { sequences: [StandardKey.Copy]; onActivated: root.run("copy") }
    Key { sequence: StandardKey.SelectAll; onActivated: root.run("selectAll") }
    Key { sequences: [StandardKey.Delete, "Backspace"]; onActivated: root.run("delete") }
    Key { sequence: "Escape"; onActivated: root.run("escape") }
    Key { sequences: ["Ctrl+=", "Ctrl++", StandardKey.ZoomIn]; onActivated: root.run("zoomIn") }
    Key { sequences: ["Ctrl+-", StandardKey.ZoomOut]; onActivated: root.run("zoomOut") }
    Key { sequence: "Ctrl+0"; onActivated: root.run("actualSize") }
    Key { sequence: "Ctrl+Shift+L"; onActivated: root.run("straighten") }
    Key { sequence: "Ctrl+9"; onActivated: root.run("fitWidth") }
    Key { sequence: "Ctrl+Tab"; onActivated: root.run("nextTab") }
    Key { sequence: "Ctrl+Shift+Tab"; onActivated: root.run("previousTab") }
    Key { sequence: "PgDown"; onActivated: if (root.pane) root.pane.scrollPage(1) }
    Key { sequence: "PgUp"; onActivated: if (root.pane) root.pane.scrollPage(-1) }
    Key { sequence: "Space"; onActivated: if (root.pane) root.pane.scrollPage(1) }
    Key { sequence: "Down"; onActivated: if (root.pane) root.pane.scrollLines(1) }
    Key { sequence: "Up"; onActivated: if (root.pane) root.pane.scrollLines(-1) }
    Key { sequence: "Home"; onActivated: if (root.pane) root.pane.scrollToEnd(false) }
    // A book's pages turn with the arrows (and Space, Page Up and Page Down above)
    Key { sequence: "Left"; enabled: root.bookShown && !root.modal && !root.typing; onActivated: root.pane.scrollPage(-1) }
    Key { sequence: "Right"; enabled: root.bookShown && !root.modal && !root.typing; onActivated: root.pane.scrollPage(1) }
    Key { sequence: "Ctrl+L"; onActivated: root.run("library") }
    Key { sequence: "End"; onActivated: if (root.pane) root.pane.scrollToEnd(true) }

    // ---- window ----------------------------------------------------------------------------------------
    Item {
        id: frame
        anchors.fill: parent
        focus: true

        readonly property real gap: root.t.panelGap
        WindowBackdrop { anchors.fill: parent; radius: root.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: root.libraryShown ? qsTr("Library — Zirah Reader") : root.pane ? (root.pane.modified ? qsTr("%1 — Edited").arg(root.pane.title) : root.pane.title) : "Zirah Reader"
            clear: true
            active: root.active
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

            // The library's shelves (left), a book's contents, notes or search (left),
            // a book's details (right)
            Panel {
                id: librarySide
                kind: "side"
                visible: root.libraryShown && frame.width >= 700
                width: visible ? librarySideItem.implicitWidth : 0
                height: parent.height
                LibrarySide { id: librarySideItem; win: root; anchors.fill: parent }
            }
            Panel {
                id: bookSide
                kind: "side"
                visible: root.bookShown && root.bookView !== null && root.bookView.side !== "" && frame.width >= 760
                width: visible ? 262 : 0
                height: parent.height
                Loader { anchors.fill: parent; active: bookSide.visible; sourceComponent: BookSide { win: root } }
            }
            Panel {
                id: bookInfo
                kind: "side"
                visible: root.libraryShown && root.selectedBook !== "" && frame.width >= 980
                anchors.right: parent.right
                width: visible ? 264 : 0
                height: parent.height
                Loader { anchors.fill: parent; active: bookInfo.visible; sourceComponent: BookInfo { win: root } }
            }
            readonly property real leftW: [librarySide, bookSide, sidePanel].reduce((w, p) => p.visible ? p.width : w, 0)
            readonly property real rightW: [bookInfo, inspectorPanel].reduce((w, p) => p.visible ? p.width : w, 0)

            // Page thumbnails, or the contents
            Panel {
                id: sidePanel
                kind: "side"
                visible: root.mode === "scan" || (!root.libraryShown && root.pane !== null && !root.pane.isBook && root.pane.ready && root.mode !== "pages" && frame.width >= 840)
                width: visible ? (root.mode === "scan" ? 150 : side.implicitWidth + 2) : 0
                height: parent.height
                Thumbnails {
                    id: side
                    win: root
                    anchors.fill: parent
                    visible: root.mode !== "scan"
                }
                Loader {
                    anchors.fill: parent
                    active: root.mode === "scan"
                    sourceComponent: ScanColumn { win: root }
                }
            }

            // The inspector
            Panel {
                id: inspectorPanel
                kind: "side"
                visible: root.mode === "scan" || (root.inspectorShown && !root.libraryShown && !root.bookShown)
                anchors.right: parent.right
                width: visible ? (root.mode === "scan" ? 268 : inspector.implicitWidth + 2) : 0
                height: parent.height
                Inspector {
                    id: inspector
                    win: root
                    anchors.fill: parent
                    visible: root.mode !== "scan"
                }
                Loader {
                    anchors.fill: parent
                    active: root.mode === "scan"
                    sourceComponent: ScanSettings { win: root }
                }
            }

            // The document: toolbar, tools, pages, tabs
            Panel {
                id: docPanel
                x: panels.leftW > 0 ? panels.leftW + frame.gap : 0
                width: parent.width - x - (panels.rightW > 0 ? panels.rightW + frame.gap : 0)
                height: parent.height

                Toolbar {
                    id: toolbar
                    win: root
                    width: parent.width
                    visible: !root.bookShown
                    height: visible ? implicitHeight : 0
                }

                Item {
                    id: body
                    anchors.top: toolbar.bottom
                    anchors.bottom: tabs.top
                    width: parent.width

                    ToolRail {
                        id: rail
                        win: root
                        visible: !root.libraryShown && root.pane !== null && root.pane.isPdf && root.pane.ready && root.mode !== "pages" && root.mode !== "scan"
                        width: visible ? implicitWidth : 0
                        height: parent.height
                    }
                    Item {
                        id: content
                        anchors.left: rail.right
                        anchors.right: parent.right
                        height: parent.height
                        clip: true

                        FindBar {
                            id: findBar
                            win: root
                            visible: root.findOpen && root.pane !== null
                            width: parent.width
                            height: visible ? 44 : 0
                            onCloseRequested: root.closeFind()
                        }
                        Item {
                            id: stack
                            anchors.top: findBar.bottom
                            anchors.bottom: parent.bottom
                            width: parent.width
                            visible: root.mode !== "scan" && !root.libraryShown
                        }
                        // The library
                        Loader {
                            anchors.fill: parent
                            z: 15
                            active: root.libraryShown
                            sourceComponent: LibraryView { win: root }
                        }

                        // Scanning
                        Loader {
                            anchors.fill: parent
                            z: 20
                            active: root.mode === "scan"
                            sourceComponent: ScanStage { win: root }
                        }

                        // Nothing open yet
                        Item {
                            anchors.fill: parent
                            visible: root.paneList.length === 0 && root.mode !== "scan" && !root.libraryShown
                            Column {
                                anchors.centerIn: parent
                                width: Math.min(380, parent.width - 40)
                                spacing: 12
                                Item {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    width: 64; height: 64
                                    FxIcon { id: emptyMark; anchors.fill: parent; size: 64; iconId: "pdf" }
                                    IconTile { visible: !emptyMark.available; anchors.fill: parent; size: 64; path: Icons.doc; fg: "#DC2626"; bg: "#FEE2E2" }
                                }
                                Text {
                                    width: parent.width
                                    horizontalAlignment: Text.AlignHCenter
                                    text: qsTr("Open a PDF or a Markdown file")
                                    color: root.c.text; font.family: root.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
                                    Accessible.role: Accessible.Heading
                                }
                                Text {
                                    width: parent.width
                                    horizontalAlignment: Text.AlignHCenter
                                    wrapMode: Text.Wrap
                                    text: qsTr("Or drop files here. Pictures become PDFs, and several PDFs can be combined into one.")
                                    color: root.c.muted; font.family: root.t.font; font.pixelSize: Theme.fs(13)
                                    lineHeight: 1.2
                                }
                                Item { width: 1; height: 2 }
                                Row {
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    spacing: 8
                                    PushButton { text: qsTr("Open…"); primary: true; onClicked: root.run("open") }
                                    PushButton { text: qsTr("Combine…"); onClicked: root.run("combine") }
                                    PushButton { text: qsTr("Scan…"); onClicked: root.run("scan") }
                                }
                            }
                        }
                    }
                }

                DocTabs {
                    id: tabs
                    win: root
                    anchors.bottom: parent.bottom
                    width: parent.width
                    // A book on its own reads without the strip; the library shows it
                    // only when documents are open, to go back to them
                    visible: root.tabCount > 0 && !(root.bookShown && root.tabCount <= 1)
                    height: visible ? implicitHeight : 0
                }
            }
        }

        // Errors and the like
        Glass {
            kind: "menu"
            z: 90
            visible: root.message !== ""
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: frame.gap + tabs.height + 14
            width: Math.min(messageText.implicitWidth + 32, frame.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, frame.width - 72)
                wrapMode: Text.Wrap
                text: root.message
                color: root.t.text; font.family: root.t.font; font.pixelSize: Theme.fs(13)
            }
            MouseArea { anchors.fill: parent; onClicked: root.message = "" }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: root.message
        }

        // Files dropped on the window open in it
        DropArea {
            anchors.fill: parent
            keys: ["text/uri-list"]
            onDropped: (drop) => {
                if (!drop.hasUrls) return
                drop.accept(Qt.CopyAction)
                root.openFiles(drop.urls.map((u) => u.toString()))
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

        AnnotationEditor { id: editor; win: root }
        FinalizeSheet { id: finalizeSheet; win: root; onClosed: root.focusPages() }
        CombineSheet { id: combineSheet; win: root; onClosed: root.focusPages() }
        SignatureSheet { id: signatureSheet; win: root; onClosed: root.focusPages() }
        StraightenSheet { id: straightenSheet; win: root; onClosed: root.focusPages() }
        ContextMenu {
            id: menu
            menuWidth: 240
            onChosen: (id) => root.run(id)
            onClosed: { root.focusPages(); menuWidth = 240 }
        }
        FileChooser { id: chooser; onClosed: if (!finalizeSheet.visible && !combineSheet.visible) root.focusPages() }
        LockedSheet { id: lockedSheet; onClosed: root.focusPages() }
        WelcomeCard { id: welcomeCard; win: root; onClosed: root.focusPages() }
        ConfirmDialog { id: confirm; onClosed: root.focusPages() }
        // Print (Ctrl+P): Zirah's one print sheet, with the document as it is now
        PrintOverlay {
            id: printOverlay
            anchors.fill: parent
            onDone: (r) => {
                if (r.printed) root.toast(qsTr("Sent to %1").arg(r.printerLabel || r.printer))
                else if (r.saved) root.toast(qsTr("Saved as “%1”").arg(r.saved))
                root.focusPages()
            }
        }
    }
}
