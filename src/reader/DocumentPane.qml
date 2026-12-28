import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Reader
import "Icons.js" as Icons

// One open document (a tab): a PDF with its pages, or a Markdown file as a
// reading view, and what you're doing in it: zoom, the current page, the
// text selection, the chosen annotation, search results.
Item {
    id: dp
    required property var win
    property string path: ""
    property string kind: "pdf"            // pdf, image, images, combine, markdown, folder (one document of its files), book (EPUB)
    property var sources: []
    property string suggestedPath: ""

    visible: win.pane === dp            // only the chosen document shows
    readonly property bool isPdf: kind !== "markdown" && kind !== "book"
    readonly property bool isBook: kind === "book"
    // A book: its reading view (BookView), and where to open it (a mark from the library)
    readonly property var bookView: bookLoader.item
    readonly property var book: bookLoader.item ? bookLoader.item.doc : null
    property var startAt: null
    readonly property bool ready: isBook ? (book !== null && book.status === "ok") : isPdf ? doc.status === "ok" : (mdLoader.item !== null && mdLoader.item.view.error === "")
    readonly property string title: isBook ? (book && book.title !== "" ? book.title : PdfApp.fileName(path)) : isPdf ? doc.name : PdfApp.fileName(path)
    readonly property bool modified: isPdf && doc.modified
    readonly property var md: mdLoader.item ? mdLoader.item.view : null
    readonly property var headings: md ? md.headings : []
    readonly property alias doc: pdf
    // All the pages (Pages), while they show: the pages chosen there, and what's done to them
    readonly property var grid: gridLoader.item
    readonly property var t: Theme.t
    readonly property color deskColor: win.deskColor

    // ---- view state ------------------------------------------------------------------
    property real zoom: (PdfApp.testOptions.zoom || PdfApp.zoom) / 100
    property bool fitWidth: false
    readonly property real fitZoom: {
        let w = 0
        for (let i = 0; i < Math.min(sizes.length, 50); ++i) w = Math.max(w, sizes[i].w)
        return w > 0 ? Math.max(0.25, (width - 44) / w) : 1
    }
    readonly property real effectiveZoom: isPdf ? (fitWidth ? Math.min(4, fitZoom) : zoom) : zoom
    readonly property int zoomPercent: Math.round(effectiveZoom * 100)
    property int currentPage: 0
    property bool jumping: false
    property var sizes: doc.layoutRevision >= 0 ? doc.pageSizes() : []
    readonly property real dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1

    // Text selection: { sp, si, ep, ei } (pages and word numbers), or null
    property var selection: null
    readonly property bool hasSelection: isPdf ? selection !== null : (md !== null && md.hasSelection)
    property string selectedAnnot: ""
    readonly property var selectedSpec: selectedAnnot !== "" && doc.revision >= 0 ? doc.annotation(selectedAnnot) : null

    // Search
    property string findText: ""
    property var matches: []
    property var matchesByPage: ({})
    property int matchIndex: -1
    property int findToken: -1
    property bool findDone: true
    readonly property int matchCount: isPdf ? matches.length : (md ? md.matchCount : 0)
    readonly property int currentMatch: isPdf ? matchIndex : (md ? md.matchIndex : -1)

    function pageSizeAt(i) { return sizes[i] || { w: 612, h: 792 } }
    function thumbSource(i) {
        const s = pageSizeAt(i)
        const scale = Math.round(Math.max(0.2, 104 / s.w) * dpr * 20) / 20
        const rev = doc.revision >= 0 ? doc.pageRevision(i) : 0
        const night = BookLibrary.look.pdfNight === true || BookLibrary.look.pdfNight === "true"
        return (night ? "image://pagenight/" : "image://page/") + doc.docId + "/" + i + "/" + rev + "/" + Math.round(scale * 1000)
    }

    // ---- moving around -----------------------------------------------------------------
    function goToPage(i, top) {
        if (!isPdf || i < 0 || i >= doc.pageCount) return
        if (win.mode === "pages") win.mode = "view"
        jumping = true
        currentPage = i
        if (viewLoader.item) viewLoader.item.goTo(i, top || 0)
        Qt.callLater(() => jumping = false)
    }
    function goToOutline(entry) {
        if (isPdf) goToPage(entry.page, entry.top)
        else if (mdLoader.item) mdLoader.item.scrollTo(entry.y - 12)
    }
    function zoomTo(z) {
        if (isBook) { BookLibrary.setLook("size", 18); return }
        fitWidth = false
        zoom = Math.max(0.5, Math.min(4, z))
    }
    function zoomBy(factor) {
        if (isBook) { if (bookView) bookView.textBigger(factor > 1 ? 1 : -1); return }
        zoomTo(effectiveZoom * factor)
    }
    function setFitWidth() { fitWidth = true }
    function scrollPage(dir) {
        if (isBook) { if (bookView) bookView.turn(dir); return }
        if (isPdf && viewLoader.item) viewLoader.item.scrollBy(0, dir * (viewLoader.item.height - 40))
        else if (mdLoader.item) mdLoader.item.scrollBy(dir * (mdLoader.item.height - 40))
    }
    function scrollLines(dir) {
        if (isBook) { if (bookView && bookView.scroll) bookView.scroller.flick.contentY = Math.max(0, bookView.scroller.flick.contentY + dir * 60); return }
        if (isPdf && viewLoader.item) viewLoader.item.scrollBy(0, dir * 60)
        else if (mdLoader.item) mdLoader.item.scrollBy(dir * 60)
    }
    function scrollToEnd(end) {
        if (isBook) { if (bookView && book.totalPages > 0) { const at = book.pageAt(end ? book.totalPages - 1 : 0); bookView.goTo(at.chapter, at.page, true) } return }
        if (isPdf) goToPage(end ? doc.pageCount - 1 : 0, 0)
        else if (mdLoader.item) mdLoader.item.scrollTo(end ? 1e9 : 0)
    }

    // ---- selection and markup ----------------------------------------------------------------
    function ordered(s) {
        if (!s) return null
        if (s.sp < s.ep || (s.sp === s.ep && s.si <= s.ei)) return s
        return { sp: s.ep, si: s.ei, ep: s.sp, ei: s.si }
    }
    function selectionRectsFor(page) {
        const s = ordered(selection)
        if (!s || page < s.sp || page > s.ep) return []
        return doc.selectionRects(page, page === s.sp ? s.si : 0, page === s.ep ? s.ei : -1)
    }
    function selectedText() {
        if (!isPdf) return ""
        const s = ordered(selection)
        return s ? doc.selectionText(s.sp, s.si, s.ep, s.ei) : ""
    }
    function copySelection() {
        if (isBook) { if (bookView) bookView.copy(); return }
        if (!isPdf) { if (md) md.copy(); return }
        const text = selectedText()
        if (text !== "") { Clipboard.copy(text); win.note(qsTr("Copied")) }
    }
    function selectAll() {
        if (isBook) return
        if (!isPdf) { if (md) md.selectAll(); return }
        const n = doc.wordCount(currentPage)
        selection = n > 0 ? { sp: currentPage, si: 0, ep: currentPage, ei: n - 1 } : null
        if (n === 0) win.toast(qsTr("This page has no text to select. It may be a scan or a picture."))
    }
    function addAnnotation(page, spec) {
        const s = Object.assign({}, spec)
        if (s.color === undefined) s.color = Icons.usesFill(s.type) ? win.fillColor : win.inkColor
        if (s.width === undefined) s.width = win.penWidth
        const id = doc.addAnnotation(page, s)
        if (id !== "" && spec.type !== "redact") selectedAnnot = id
        return id
    }
    function markSelection(type) {
        const s = ordered(selection)
        if (!s) return
        const color = type === "highlight" ? win.fillColor : win.inkColor
        const id = doc.markText(s.sp, s.si, s.ep, s.ei, type, color)
        selection = null
        if (id !== "") selectedAnnot = id
    }
    function redactSelection() {
        const s = ordered(selection)
        if (!s) return
        for (let p = s.sp; p <= s.ep; ++p) {
            const rects = doc.selectionRects(p, p === s.sp ? s.si : 0, p === s.ep ? s.ei : -1)
            for (let i = 0; i < rects.length; ++i) {
                const r = rects[i]
                const padX = 1.5 / pageSizeAt(p).w, padY = 1.5 / pageSizeAt(p).h
                doc.addAnnotation(p, { type: "redact", x: r.x - padX, y: r.y - padY, w: r.w + 2 * padX, h: r.h + 2 * padY })
            }
        }
        selection = null
    }
    function selectAnnotation(id, scroll) {
        selectedAnnot = id
        if (!scroll || id === "") return
        const a = doc.annotation(id)
        if (a.page === undefined) return
        if (win.mode === "pages") win.mode = "view"
        if (viewLoader.item) viewLoader.item.reveal(a.page, a)
    }
    function deleteSelectedAnnotation() {
        if (selectedAnnot === "") return false
        const id = selectedAnnot
        selectedAnnot = ""
        doc.removeAnnotation(id)
        return true
    }

    // ---- search --------------------------------------------------------------------------------
    function runFind(text, matchCase) {
        findText = text
        if (!isPdf) {
            if (mdLoader.item) {
                const y = md.find(text, false, matchCase, true)
                if (y >= 0) mdLoader.item.reveal(y)
            }
            return
        }
        matches = []
        matchesByPage = ({})
        matchIndex = -1
        findDone = text === ""
        findToken = doc.find(text, matchCase, false)
    }
    function findNext(backward, matchCase) {
        if (!isPdf) {
            if (!md) return
            const y = md.find(findText, backward, matchCase, false)
            if (y >= 0) mdLoader.item.reveal(y)
            return
        }
        if (matches.length === 0) return
        matchIndex = (matchIndex + (backward ? -1 : 1) + matches.length) % matches.length
        revealMatch()
    }
    function revealMatch() {
        const m = matches[matchIndex]
        if (!m) return
        if (win.mode === "pages") win.mode = "view"
        currentPage = m.page
        if (viewLoader.item) viewLoader.item.reveal(m.page, m)
    }
    function clearFind() {
        findText = ""
        if (isPdf) { doc.stopFind(); matches = []; matchesByPage = ({}); matchIndex = -1 }
        else if (md) md.clearFind()
    }
    Connections {
        target: pdf
        function onFound(token, list, done) {
            if (token !== dp.findToken) return
            const all = dp.matches.slice()
            const byPage = Object.assign({}, dp.matchesByPage)
            for (let i = 0; i < list.length; ++i) {
                const m = Object.assign({ i: all.length }, list[i])
                all.push(m)
                byPage[m.page] = (byPage[m.page] || []).concat([m])
            }
            dp.matches = all
            dp.matchesByPage = byPage
            dp.findDone = done
            if (dp.matchIndex < 0 && all.length > 0) {
                // The first hit on or after the page you're on
                let first = 0
                for (let k = 0; k < all.length; ++k) if (all[k].page >= dp.currentPage) { first = k; break }
                if (done || all[all.length - 1].page >= dp.currentPage) {
                    dp.matchIndex = first
                    dp.revealMatch()
                }
            }
        }
        function onLayoutChanged() {
            if (dp.findText !== "") dp.runFind(dp.findText, false)
            dp.selection = null
        }
    }

    // ---- the document ----------------------------------------------------------------------------
    PdfDocument { id: pdf }

    Component.onCompleted: {
        if (kind === "markdown" || kind === "book") return
        if (kind === "combine") pdf.loadCombination(sources, suggestedPath)
        else if (kind === "images") pdf.loadImages(sources, suggestedPath)
        else if (kind === "folder") pdf.loadFolder(path)
        else pdf.load(path)
        if (pdf.status === "ok") {
            checkFit()
            if (PdfApp.testOptions.demo && !win.demoDone) { win.demoDone = true; Qt.callLater(win.addDemoMarkup, dp) }
        }
    }
    // Pages wider than the window start fitted to it
    property bool fitChecked: false
    function checkFit() {
        if (fitChecked || width < 100 || !isPdf || sizes.length === 0) return
        fitChecked = true
        if (PdfApp.testOptions.zoom) return
        if (sizes[0].w * zoom > width - 44) fitWidth = true
    }
    onWidthChanged: checkFit()
    onSizesChanged: checkFit()

    // Pages, continuous
    Loader {
        id: viewLoader
        anchors.fill: parent
        active: dp.isPdf && pdf.status === "ok"
        visible: dp.win.mode !== "pages"
        sourceComponent: PageView { pane: dp; win: dp.win }
    }
    // Pages as a grid, to reorder and change
    Loader {
        id: gridLoader
        anchors.fill: parent
        active: dp.isPdf && pdf.status === "ok" && dp.win.mode === "pages" && dp.visible
        sourceComponent: PagesGrid { pane: dp; win: dp.win }
    }
    // Markdown
    Loader {
        id: mdLoader
        anchors.fill: parent
        active: !dp.isPdf && !dp.isBook
        sourceComponent: MarkdownPane { pane: dp; win: dp.win; source: dp.path }
    }
    // A book (EPUB), read through the safe book reader
    Loader {
        id: bookLoader
        anchors.fill: parent
        active: dp.isBook
        sourceComponent: BookView { pane: dp; win: dp.win; path: dp.path; startAt: dp.startAt }
    }

    // Reading the text of pages that are pictures (Make Text Searchable)
    Glass {
        kind: "menu"
        visible: dp.isPdf && pdf.reading >= 0
        anchors.top: parent.top; anchors.topMargin: 10
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(460, parent.width - 24)
        height: 52
        z: 6
        Text {
            x: 14; y: 9
            text: qsTr("Reading the text on the pages…")
            color: dp.t.text; font.family: dp.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        }
        Rectangle {
            x: 14; y: 32
            width: parent.width - 28 - stopReading.width - 12; height: 6; radius: 3
            color: Theme.c.tOff
            Rectangle { width: parent.width * Math.max(0.03, pdf.reading); height: parent.height; radius: 3; color: Theme.c.accent }
        }
        FButton {
            id: stopReading
            anchors.right: parent.right; anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Stop")
            onClicked: pdf.cancelReading()
        }
    }
    Connections {
        target: pdf
        function onReadDone(error) { if (error !== "") dp.win.toast(error); else if (pdf.canUndo && pdf.undoLabel === qsTr("Make Text Searchable")) dp.win.note(qsTr("The pages’ text can be found and copied now")) }
    }

    // A folder opened as one document: when its files change, say so, with Refresh
    Glass {
        id: folderNews
        kind: "menu"
        visible: dp.isPdf && pdf.folderNews !== "" && pdf.status === "ok"
        anchors.top: parent.top; anchors.topMargin: 10
        anchors.horizontalCenter: parent.horizontalCenter
        width: Math.min(560, parent.width - 24)
        height: 44
        z: 5
        PathIcon {
            x: 14; anchors.verticalCenter: parent.verticalCenter
            size: 16; lineWidth: Icons.stroke(size)
            path: Icons.refresh
            color: dp.t.accent
        }
        Text {
            x: 40; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 40 - refresh.width - 24
            elide: Text.ElideRight
            text: pdf.folderNews
            color: dp.t.text; font.family: dp.t.font; font.pixelSize: Theme.fs(12)
        }
        FButton {
            id: refresh
            anchors.right: parent.right; anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Refresh")
            primary: true
            onClicked: {
                const go = () => { if (!pdf.refreshFolder()) dp.win.toast(pdf.error); else dp.win.note(qsTr("Read the folder again")) }
                if (!pdf.modified || pdf.untitled && !pdf.canUndo) { go(); return }
                dp.win.ask(qsTr("Read “%1” again?").arg(PdfApp.fileName(pdf.folder)),
                                   qsTr("The pages are made again from the files, so the marks and changes you made here are lost. Save first to keep them."),
                                   qsTr("Refresh"), go, { danger: false })
            }
        }
    }

    // Password
    Rectangle {
        anchors.fill: parent
        visible: dp.isPdf && (pdf.status === "password" || pdf.status === "error")
        color: dp.deskColor
        Glass {
            kind: "menu"
            anchors.centerIn: parent
            width: Math.min(400, parent.width - 40)
            height: lockCol.implicitHeight + 40
            Column {
                id: lockCol
                x: 20; y: 20
                width: parent.width - 40
                spacing: 10
                PathIcon {
                    size: 28; lineWidth: Icons.stroke(size)
                    path: pdf.status === "password" ? Icons.lock : Icons.doc
                    color: dp.t.text
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    text: pdf.status === "password" ? qsTr("“%1” is protected with a password.").arg(pdf.name) : pdf.error
                    color: dp.t.text; font.family: dp.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    visible: pdf.status === "password"
                    wrapMode: Text.Wrap
                    text: qsTr("Type its password to open it.")
                    color: dp.t.muted; font.family: dp.t.font; font.pixelSize: Theme.fs(13)
                }
                Field {
                    id: pw
                    visible: pdf.status === "password"
                    width: parent.width
                    placeholder: qsTr("Password")
                    input.echoMode: TextInput.Password
                    warn: wrong.visible
                    onAccepted: unlockButton.clicked()
                    onEdited: wrong.visible = false
                }
                Text {
                    id: wrong
                    visible: false
                    text: qsTr("That password isn't right.")
                    color: dp.t.danger; font.family: dp.t.font; font.pixelSize: Theme.fs(12)
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    FButton { text: qsTr("Close"); onClicked: dp.win.closeTab(dp.win.indexOfPane(dp)) }
                    FButton {
                        id: unlockButton
                        visible: pdf.status === "password"
                        text: qsTr("Open")
                        primary: true
                        onClicked: if (!pdf.unlock(pw.text)) { wrong.visible = true; pw.input.selectAll() }
                    }
                }
            }
        }
    }
}
