import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Notes
import Zirah.Print

// Zirah Notes: one text file per window, like a classic Notepad, in the
// design's Notes window (title bar with window buttons and pinstripes). As
// USB Maker draws its window: the page floats on the theme's backdrop as a
// panel, with the menu bar, find bar and status bar inside it. Wayfire adds
// the theme's outline, shadow and resize margin around it.
//
// Markdown files (.md) also show as a page: the text and the page side by
// side (Edit / Both / View at the menu row's right), the headings at the
// left, a Format menu. A folder opens as one book: its chapters in
// SUMMARY.md's order on one page, the text of the chapter in view beside it.
Window {
    id: win
    property string startPath: ""
    property string recoveryId: ""
    width: 780; height: 560
    minimumWidth: 420; minimumHeight: 280
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("%1 — Notes").arg(bookMode ? book.title : doc.name)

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
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property bool editorModified: editor.textDocument.modified
    readonly property bool modified: editorModified || otherChaptersModified
    readonly property bool modal: confirm.visible || fileDialog.visible || printOverlay.visible
    readonly property real lineHeight: 1.5
    property bool closing: false
    property string banner: ""            // "recovered", or the disk state
    property string lastNeedle: ""

    // ---- Markdown ------------------------------------------------------------
    readonly property bool isMarkdown: bookMode || NotesApp.isMarkdown(doc.path)
    // Spell check: written words (a note, Markdown, plain text), not a program's code
    readonly property bool prose: {
        const name = (doc.path || "").split("/").pop().toLowerCase()
        return isMarkdown || name === "" || name.indexOf(".") < 0 || /\.(txt|text|me|org|rst|tex|eml|log)$/.test(name)
    }
    readonly property string mode: isMarkdown ? NotesApp.mdMode : "edit"
    readonly property bool showEditor: mode !== "view"
    readonly property bool showPage: isMarkdown && mode !== "edit"
    readonly property bool showSide: isMarkdown && NotesApp.outline && page.width >= 520
    readonly property bool darkPage: Qt.color(t.cText).hslLightness > 0.5
    property var sessionSites: []         // "Load Pictures": for this window only
    property bool sitesDismissed: false
    property bool syncing: false          // the text and the page scroll each other: not back again
    property real splitRatio: 0.5

    // ---- a folder as one book ------------------------------------------------
    property bool bookMode: false
    property var book: ({})               // NotesApp.readBook(): { folder, summary, title, chapters, notListed }
    property int chapter: -1              // the chapter in the editor (index into book.chapters)
    property var chapterState: ({})       // path → { doc, text, modified, loaded, cursor, y }
    property bool otherChaptersModified: false
    property bool switching: false
    readonly property int pageChapter: showPage && bookMode ? preview.chapterAt(pflick.contentY + 40) : chapter

    TextDocument { id: mainDoc }
    property TextDocument doc: mainDoc
    Component { id: chapterDocComponent; TextDocument {} }
    Connections {
        target: win.doc
        function onDiskStateChanged() {
            if (win.doc.diskState === "changed" && !win.editorModified) win.reloadKeepingPlace()
            else win.banner = win.doc.diskState
        }
    }

    Component.onCompleted: {
        if (recoveryId) {
            const r = doc.restoreStash(recoveryId)
            if (r.ok) { setText(r.text, true); banner = "recovered"; refreshPage(); return }
        }
        // A book, or Markdown: room for the text and the page side by side
        if (startPath && (NotesApp.isFolder(startPath) || NotesApp.isMarkdown(startPath)) && width < 1000)
            width = Math.max(width, Math.min(1120, Screen.desktopAvailableWidth - 80))
        if (startPath && NotesApp.isFolder(startPath) && openBook(startPath)) return
        if (startPath && openPath(startPath)) return
        doc.reset()
        setText("", false)
    }

    // ---- the document ------------------------------------------------------
    function setText(text, keepModified) {
        editor.text = text
        doc.prepare(editor.textDocument, lineHeight)
        editor.cursorPosition = 0
        flick.contentX = 0; flick.contentY = 0
        // Recovered text: unsaved again, and copied aside again
        if (keepModified) { editor.textDocument.modified = true; doc.stash(text) }
    }
    function openPath(path) {
        if (bookMode) leaveBook()
        const r = doc.load(path)
        if (!r.ok) { toast(r.error); return false }
        setText(r.text, false)
        banner = ""
        sitesDismissed = false
        if (r.isNew) note(qsTr("New file"))
        refreshPage()
        pflick.contentY = 0
        return true
    }
    function reloadKeepingPlace() {
        const pos = editor.cursorPosition, y = flick.contentY
        const r = doc.load(doc.path)
        if (!r.ok) { banner = doc.diskState; return }
        setText(r.text, false)
        editor.cursorPosition = Math.min(pos, editor.length)
        flick.contentY = Math.min(y, Math.max(0, flick.contentHeight - flick.height))
        banner = ""
        note(qsTr("Updated with changes from another program"))
        refreshPage()
    }
    // Ask about unsaved changes, then carry on.
    function confirmDiscard(then) {
        if (!modified) { then(); return }
        if (bookMode) {
            const names = changedChapters()
            confirm.ask(qsTr("Save changes to “%1”?").arg(book.title),
                        names.length === 1 ? qsTr("“%1” has changes. If you don't save, they will be lost.").arg(names[0])
                                           : qsTr("%1 chapters have changes. If you don't save, they will be lost.").arg(names.length),
                        qsTr("Save"), () => save(then),
                        { danger: false, alt: qsTr("Don't Save"),
                          onAlt: () => { discardBookChanges(); then() } })
            return
        }
        confirm.ask(qsTr("Save changes to “%1”?").arg(doc.name),
                    qsTr("If you don't save, your changes will be lost."),
                    qsTr("Save"), () => save(then),
                    { danger: false, alt: qsTr("Don't Save"),
                      onAlt: () => { doc.discardStash(); editor.textDocument.modified = false; then() } })
    }
    function save(then) {
        if (bookMode) { saveBook(then, false); return }
        if (!doc.path) { saveAs(then); return }
        if (doc.readOnly && doc.exists) {
            toast(qsTr("“%1” is read-only. Save your changes as a copy.").arg(doc.name))
            saveAs(then)
            return
        }
        writeTo("", false, then)
    }
    function saveAs(then) {
        if (bookMode) return
        const folder = doc.path ? NotesApp.folderOf(doc.path) : NotesApp.lastFolder
        const name = doc.path ? doc.name : NotesApp.suggestedName(editor.text)
        fileDialog.openIn("save", folder, name, (path) => writeTo(path, false, then))
    }
    function writeTo(path, overwriteNewer, then) {
        const r = doc.save(editor.text, path, overwriteNewer)
        if (r.newer) {
            confirm.ask(qsTr("“%1” changed since you opened it").arg(doc.name),
                        qsTr("Another program saved a newer version. Save yours over it?"),
                        qsTr("Save Mine"), () => writeTo(path, true, then))
            return
        }
        if (!r.ok) { toast(r.error); return }
        editor.textDocument.modified = false
        doc.discardStash()
        banner = ""
        note(r.note || qsTr("Saved"))
        refreshPage()
        if (then) then()
    }
    function newDocument() {
        confirmDiscard(() => {
            if (bookMode) leaveBook()
            doc.discardStash(); doc.reset(); setText("", false); banner = ""
            refreshPage()
        })
    }
    function openDialog() {
        confirmDiscard(() => {
            const folder = bookMode ? book.folder : (doc.exists ? NotesApp.folderOf(doc.path) : NotesApp.lastFolder)
            fileDialog.openIn("open", folder, "", (path) => { doc.discardStash(); openPath(path) })
        })
    }
    function openFolderDialog() {
        confirmDiscard(() => {
            const folder = bookMode ? NotesApp.folderOf(book.folder) : (doc.exists ? NotesApp.folderOf(doc.path) : NotesApp.lastFolder)
            fileDialog.openIn("folder", folder, "", (path) => openBook(path))
        })
    }
    onEditorModifiedChanged: if (!editorModified && !switching) doc.discardStash()
    onClosing: (close) => {
        if (!closing && modified) {
            close.accepted = false
            confirmDiscard(() => { closing = true; win.close() })
            return
        }
        doc.discardStash()   // NotesApp frees the closed window
        for (const p in chapterState) chapterState[p].doc.discardStash()
    }
    // Unsaved text is copied aside as you type, so a crash loses nothing.
    Timer { id: stashTimer; interval: 1500; onTriggered: if (win.editorModified) doc.stash(editor.text) }

    // ---- the book ----------------------------------------------------------------
    function openBook(folder) {
        const r = NotesApp.readBook(folder)
        if (!r.ok) { toast(r.error); return false }
        if (bookMode) leaveBook()
        else { mainDoc.discardStash(); mainDoc.reset(); editor.textDocument.modified = false }
        book = r
        bookMode = true
        chapter = -1
        chapterState = ({})
        banner = ""
        sitesDismissed = false
        let first = -1
        for (let i = 0; i < r.chapters.length && first < 0; i++) if (r.chapters[i].path) first = i
        if (first < 0 || !showChapter(first, false)) { switching = true; setText("", false); switching = false }
        refreshPage()
        pflick.contentY = 0
        if (r.chapters.length === 0) note(qsTr("No Markdown files in this folder yet"))
        return true
    }
    function leaveBook() {
        for (const p in chapterState) { chapterState[p].doc.discardStash(); chapterState[p].doc.destroy() }
        chapterState = ({})
        doc = mainDoc
        bookMode = false
        book = ({})
        chapter = -1
        otherChaptersModified = false
    }
    function reloadBook() {
        stashCurrentChapter()
        const current = chapter >= 0 ? book.chapters[chapter].path : ""
        const r = NotesApp.readBook(book.folder)
        if (!r.ok) { toast(r.error); return }
        book = r
        let at = -1
        for (let i = 0; i < r.chapters.length; i++) if (current && r.chapters[i].path === current) at = i
        chapter = at
        if (at < 0) {
            for (let i = 0; i < r.chapters.length && chapter < 0; i++) if (r.chapters[i].path) showChapter(i, false)
        }
        refreshPage()
    }
    function stateOf(path) { return chapterState[path] }
    function stashCurrentChapter() {
        if (!bookMode || chapter < 0) return
        const s = chapterState[book.chapters[chapter].path]
        if (!s) return
        s.modified = editor.textDocument.modified
        s.text = editor.text
        s.cursor = editor.cursorPosition
        s.y = flick.contentY
    }
    // Show a chapter's text in the editor (each keeps its own unsaved text)
    function showChapter(i, scrollPage) {
        const c = book.chapters[i]
        if (!c || !c.path) return false
        if (i === chapter) { if (scrollPage) pflick.contentY = clampPage(preview.chapterTop(i)); return true }
        let s = chapterState[c.path]
        if (!s) {
            s = { doc: chapterDocComponent.createObject(win), text: "", modified: false, loaded: false, cursor: 0, y: 0 }
            chapterState[c.path] = s
        }
        if (!s.loaded) {
            const r = s.doc.load(c.path)
            if (!r.ok) { toast(r.error); return false }
            s.text = r.text
            s.loaded = true
        }
        stashCurrentChapter()
        switching = true
        syncing = true
        chapter = i
        doc = s.doc
        setText(s.text, false)
        if (s.modified) editor.textDocument.modified = true
        editor.cursorPosition = Math.min(s.cursor, editor.length)
        flick.contentY = s.y
        syncing = false
        switching = false
        banner = s.doc.diskState === "gone" ? "gone" : ""
        updateOtherModified()
        if (scrollPage) pflick.contentY = clampPage(preview.chapterTop(i))
        return true
    }
    function updateOtherModified() {
        let any = false
        for (const p in chapterState)
            if (chapter < 0 || p !== book.chapters[chapter].path) any = any || chapterState[p].modified
        otherChaptersModified = any
    }
    function changedChapters() {
        stashCurrentChapter()
        const out = []
        for (const p in chapterState) if (chapterState[p].modified) out.push(chapterState[p].doc.name)
        return out
    }
    function discardBookChanges() {
        for (const p in chapterState) {
            const s = chapterState[p]
            s.doc.discardStash()
            if (s.modified) s.loaded = false      // read again from its file when shown
            s.modified = false
        }
        editor.textDocument.modified = false
        otherChaptersModified = false
    }
    // Ctrl+S in a book: every changed chapter to its own file
    function saveBook(then, overwrite) {
        stashCurrentChapter()
        const newer = [], failed = []
        let saved = 0
        for (const p in chapterState) {
            const s = chapterState[p]
            if (!s.modified) continue
            const r = s.doc.save(s.text, "", overwrite)
            if (r.newer) { newer.push(s.doc.name); continue }
            if (!r.ok) { failed.push(r.error); continue }
            s.modified = false
            s.doc.discardStash()
            saved++
        }
        const cur = chapter >= 0 ? chapterState[book.chapters[chapter].path] : null
        if (cur && !cur.modified) editor.textDocument.modified = false
        updateOtherModified()
        if (newer.length > 0) {
            confirm.ask(newer.length === 1 ? qsTr("“%1” changed since you opened it").arg(newer[0])
                                           : qsTr("%1 chapters changed since you opened them").arg(newer.length),
                        qsTr("Another program saved newer versions. Save yours over them?"),
                        qsTr("Save Mine"), () => saveBook(then, true))
            return
        }
        if (failed.length > 0) { toast(failed[0]); return }
        note(saved === 1 ? qsTr("Saved 1 chapter") : saved > 1 ? qsTr("Saved %1 chapters").arg(saved) : qsTr("Saved"))
        refreshPage()
        if (then) then()
    }
    function makeSummary() {
        const r = NotesApp.makeSummary(book.folder)
        if (!r.ok) { toast(r.error); return }
        reloadBook()
        note(qsTr("Made SUMMARY.md: the chapters' order is kept there"))
    }
    function addToContents(path) {
        const r = NotesApp.addToSummary(book.summary, path)
        if (!r.ok) { toast(r.error); return }
        reloadBook()
        note(qsTr("Added to SUMMARY.md"))
    }
    // Dragging a chapter in the contents: SUMMARY.md is written in the new order
    function moveChapter(fromRow, toRow) {
        const rows = sideRows
        const from = rows[fromRow].entry
        let before = -1
        for (let k = toRow; k >= 0 && k < rows.length; k++) if (rows[k].kind === "chapter" && rows[k].entry >= 0) { before = rows[k].entry; break }
        if (from === undefined || from < 0 || before === from) return
        const r = NotesApp.moveInSummary(book.summary, from, before)
        if (!r.ok) { toast(r.error); return }
        reloadBook()
        note(qsTr("New order saved in SUMMARY.md"))
    }

    // ---- the page -----------------------------------------------------------------
    function pageChapters() {
        if (!bookMode) return [{ path: doc.path, text: editor.text, title: doc.name }]
        stashCurrentChapter()
        const list = []
        const chapters = book.chapters || []
        for (let i = 0; i < chapters.length; i++) {
            const c = chapters[i]
            if (!c.path && c.part !== undefined) { list.push({ part: c.part }); continue }
            const e = { path: c.path || "", title: c.title, number: c.number || "", draft: !!c.draft }
            const s = c.path ? chapterState[c.path] : null
            if (s && (s.modified || i === chapter)) e.text = s.text
            list.push(e)
        }
        return list
    }
    function refreshPage() {
        pageTimer.stop()
        if (!isMarkdown) { if (preview.chapters.length > 0) preview.chapters = []; return }
        preview.chapters = pageChapters()
    }
    Timer { id: pageTimer; interval: win.bookMode ? 500 : 300; onTriggered: win.refreshPage() }
    function clampPage(y) { return Math.max(0, Math.min(y, pflick.contentHeight - pflick.height)) }
    function clampText(y) { return Math.max(0, Math.min(y, flick.contentHeight - flick.height)) }
    // The text scrolled: the page follows
    function syncFromText() {
        if (syncing || !showPage || !showEditor || switching) return
        const ci = bookMode ? chapter : 0
        if (ci < 0) return
        const line = mainDoc.lineAtY(editor.textDocument, flick.contentY - editor.topPadding + 2)
        const y = line < 0.3 ? preview.chapterTop(ci) : preview.yForLine(ci, line) - 18
        syncing = true
        pflick.contentY = clampPage(y)
        syncing = false
    }
    function pageResized() {
        const was = syncing
        syncing = true
        pflick.contentHeight = preview.contentHeight
        if (pflick.contentY > Math.max(0, pflick.contentHeight - pflick.height)) pflick.contentY = Math.max(0, pflick.contentHeight - pflick.height)
        syncing = was
        if (was) return
        if (editor.activeFocus) Qt.callLater(syncFromText)
        else Qt.callLater(syncFromPage)
    }
    // The page scrolled: the text follows, in a book the chapter in view too
    function syncFromPage() {
        if (syncing || !showPage || !showEditor) return
        const r = preview.lineForY(pflick.contentY + 18)
        if (r.chapter < 0) return
        if (bookMode && r.chapter !== chapter) {
            if (book.chapters[r.chapter] && book.chapters[r.chapter].path) { followTimer.chapterIndex = r.chapter; followTimer.restart() }
            return
        }
        syncing = true
        flick.contentY = clampText(mainDoc.yOfLine(editor.textDocument, r.line) + editor.topPadding - 2)
        syncing = false
    }
    Timer {
        id: followTimer
        property int chapterIndex: -1
        interval: 220
        onTriggered: {
            if (chapterIndex < 0 || chapterIndex === win.chapter) return
            win.syncing = true
            win.showChapter(chapterIndex, false)
            win.syncing = false
            win.syncFromPage()
        }
    }
    function cycleMode(step) {
        if (!isMarkdown) return
        const modes = ["edit", "both", "view"]
        NotesApp.mdMode = modes[(modes.indexOf(NotesApp.mdMode) + step + 3) % 3]
    }
    onShowEditorChanged: Qt.callLater(() => { if (showEditor) editor.forceActiveFocus(); else preview.forceActiveFocus() })
    onShowPageChanged: if (showPage) { refreshPage(); Qt.callLater(syncFromText) }
    onIsMarkdownChanged: refreshPage()

    // The rows at the left: a book's contents with the headings of the chapter in view,
    // or the note's headings
    readonly property var sideRows: {
        const rows = []
        const heads = preview.headings
        if (!bookMode) {
            for (const h of heads) if (h.level <= 2) rows.push({ kind: "heading", title: h.title, level: h.level, y: h.y, line: h.line, chapter: 0 })
            return rows
        }
        const chapters = book.chapters || []
        for (let i = 0; i < chapters.length; i++) {
            const c = chapters[i]
            if (!c.path && c.part !== undefined) { rows.push({ kind: "part", title: c.part, index: i }); continue }
            rows.push({ kind: "chapter", title: c.title, number: c.number || "", level: c.level || 0, draft: !!c.draft,
                        index: i, entry: c.entry === undefined ? -1 : c.entry, path: c.path || "" })
            if (i === pageChapter)
                for (const h of heads)
                    if (h.chapter === i && h.level >= 1 && h.level <= 2)
                        rows.push({ kind: "heading", title: h.title, level: h.level, y: h.y, line: h.line, chapter: i, inBook: true })
        }
        if (book.summary && (book.notListed || []).length > 0) {
            rows.push({ kind: "unlistedHead", title: qsTr("Not in the contents") })
            for (const n of book.notListed) rows.push({ kind: "unlisted", title: n.title, path: n.path, relative: n.relative })
        }
        return rows
    }
    function goHeading(row) {
        if (showPage) pflick.contentY = clampPage(row.y - 10)
        if (showEditor && row.line >= 0) {
            if (bookMode && row.chapter !== chapter) showChapter(row.chapter, false)
            editor.cursorPosition = mainDoc.positionOfLine(editor.textDocument, row.line + 1)
            syncing = true
            flick.contentY = clampText(mainDoc.yOfLine(editor.textDocument, row.line) + editor.topPadding - 8)
            syncing = false
            if (!showPage) editor.forceActiveFocus()
        }
    }
    function goChapter(row) {
        if (row.path) showChapter(row.index, true)
        else pflick.contentY = clampPage(preview.chapterTop(row.index))
    }

    // A checkbox ticked on the page: the text changes ("[ ]" ↔ "[x]")
    function toggleTask(ci, index, checked) {
        if (bookMode && ci !== chapter && !showChapter(ci, false)) return
        if (doc.readOnly && doc.exists) { toast(qsTr("“%1” is read-only.").arg(doc.name)); return }
        const box = mainDoc.taskBox(editor.text, index)
        if (box.start < 0) return
        mainDoc.replaceSelection(editor.textDocument, box.start, box.end, checked ? "[x]" : "[ ]")
        refreshPage()
    }

    // ---- Format (Markdown) -----------------------------------------------------------
    function replaceRange(start, end, text, selStart, selEnd) {
        mainDoc.replaceSelection(editor.textDocument, start, end, text)
        editor.select(selStart, selEnd)
        editor.forceActiveFocus()
    }
    function wrapInline(mark) {
        const s = editor.selectionStart, e = editor.selectionEnd, m = mark.length
        const sel = editor.getText(s, e)
        if (sel.length >= 2 * m && sel.startsWith(mark) && sel.endsWith(mark)) { replaceRange(s, e, sel.slice(m, sel.length - m), s, e - 2 * m); return }
        if (editor.getText(Math.max(0, s - m), s) === mark && editor.getText(e, e + m) === mark) { replaceRange(s - m, e + m, sel, s - m, e - m); return }
        if (sel === "") { replaceRange(s, e, mark + mark, s + m, s + m); return }
        replaceRange(s, e, mark + sel + mark, s + m, e + m)
    }
    function insertLink() {
        const s = editor.selectionStart, e = editor.selectionEnd
        const sel = editor.getText(s, e)
        if (/^https?:\/\/\S+$/.test(sel)) { replaceRange(s, e, "[](" + sel + ")", s + 1, s + 1); return }
        const text = "[" + sel + "](https://)"
        replaceRange(s, e, text, s + sel.length + 3, s + sel.length + 11)
    }
    // The selected lines (whole): { start, end, lines }
    function selectedLines() {
        const s = editor.selectionStart, e = editor.selectionEnd
        const before = editor.getText(Math.max(0, s - 4000), s)
        const start = s - (before.length - (before.lastIndexOf("\n") + 1))
        let end = e
        const after = editor.getText(e, Math.min(editor.length, e + 4000))
        const nl = after.indexOf("\n")
        end = nl < 0 ? e + after.length : e + nl
        if (e > s && editor.getText(e - 1, e) === "\n") end = e - 1
        return { start: start, end: end, lines: editor.getText(start, end).split("\n") }
    }
    function setHeading(level) {
        const r = selectedLines()
        const lines = r.lines.map(l => {
            const m = /^ {0,3}(#{1,6})\s+/.exec(l)
            const body = m ? l.slice(m[0].length) : l
            if (level === 0 || (m && m[1].length === level && r.lines.length === 1)) return body
            return "#".repeat(level) + " " + body
        })
        const text = lines.join("\n")
        replaceRange(r.start, r.end, text, r.start + text.length, r.start + text.length)
    }
    function toggleLinePrefix(kind) {
        const r = selectedLines()
        const re = { bullet: /^(\s*)[-*+]\s+(?!\[[ xX]\])/, number: /^(\s*)\d{1,9}[.)]\s+/, task: /^(\s*)[-*+]\s+\[[ xX]\]\s+/, quote: /^(\s*)>\s?/ }[kind]
        const all = r.lines.every(l => l.trim() === "" || re.test(l))
        const any = /^(\s*)(?:[-*+]\s+(?:\[[ xX]\]\s+)?|\d{1,9}[.)]\s+)/
        let n = 0
        const lines = r.lines.map(l => {
            if (all) return l.replace(re, "$1")
            if (l.trim() === "") return l
            const indent = /^\s*/.exec(l)[0]
            const body = kind === "quote" ? l.slice(indent.length) : l.slice(indent.length).replace(any, "")
            n++
            const mark = kind === "bullet" ? "- " : kind === "number" ? n + ". " : kind === "task" ? "- [ ] " : "> "
            return indent + mark + body
        })
        const text = lines.join("\n")
        replaceRange(r.start, r.end, text, r.start + text.length, r.start + text.length)
    }
    function insertBlock(text, selectFrom, selectLength) {
        const s = editor.selectionStart, e = editor.selectionEnd
        const before = editor.getText(Math.max(0, s - 2), s)
        const lead = s === 0 || before.endsWith("\n\n") ? "" : before.endsWith("\n") ? "\n" : "\n\n"
        const body = lead + text + "\n"
        const at = s + lead.length + (selectFrom >= 0 ? selectFrom : text.length + 1)
        replaceRange(s, e, body, at, at + (selectLength || 0))
    }
    function codeBlock() {
        const r = selectedLines()
        if (editor.selectionStart === editor.selectionEnd && r.lines.length === 1 && r.lines[0].trim() === "") {
            insertBlock("```\n\n```", 4, 0)
            return
        }
        const text = "```\n" + r.lines.join("\n") + "\n```"
        replaceRange(r.start, r.end, text, r.start + 4, r.start + text.length - 4)
    }
    function insertPicture() {
        const folder = doc.path ? NotesApp.folderOf(doc.path) : NotesApp.lastFolder
        fileDialog.openIn("picture", folder, "", (path) => {
            const base = doc.path ? NotesApp.folderOf(doc.path) + "/" : ""
            let rel = base && path.startsWith(base) ? path.slice(base.length) : path
            if (/[\s()<>]/.test(rel)) rel = "<" + rel + ">"
            const name = path.slice(path.lastIndexOf("/") + 1).replace(/\.[^.]+$/, "").replace(/[-_]+/g, " ")
            const text = "![" + name + "](" + rel + ")"
            const s = editor.selectionStart
            replaceRange(s, editor.selectionEnd, text, s + 2, s + 2 + name.length)
        })
    }
    // Enter in a list: the next item; Enter on an empty item ends the list
    function continueList() {
        if (!isMarkdown || editor.selectionStart !== editor.selectionEnd) return false
        const pos = editor.cursorPosition
        const before = editor.getText(Math.max(0, pos - 2000), pos)
        const line = before.slice(before.lastIndexOf("\n") + 1)
        const m = /^(\s*(?:>\s?)*)([-*+]|(\d{1,9})([.)]))(\s+)(\[[ xX]\]\s+)?/.exec(line)
        if (!m) return false
        const rest = editor.getText(pos, Math.min(editor.length, pos + 1))
        if (line.length === m[0].length && rest !== "" && rest !== "\n") return false
        if (line.length === m[0].length) {
            // An empty item: the list ends here, with a blank line after it
            // (so what's typed next is a paragraph of its own, not more of the item)
            mainDoc.replaceSelection(editor.textDocument, pos - line.length, pos, "\n")
            editor.cursorPosition = pos - line.length + 1
            return true
        }
        const marker = m[3] !== undefined ? (parseInt(m[3]) + 1) + m[4] : m[2]
        const next = "\n" + m[1] + marker + (m[5].length > 4 ? " " : m[5]) + (m[6] ? "[ ] " : "")
        editor.insert(pos, next)
        editor.cursorPosition = pos + next.length
        return true
    }
    // Tab on a list item: one level in (Shift+Tab: out)
    function indentListItem(outward) {
        if (!isMarkdown || editor.getText(editor.selectionStart, editor.selectionEnd).indexOf("\n") >= 0) return false
        const r = selectedLines()
        const line = r.lines[0]
        const m = /^(\s*)([-*+]|\d{1,9}[.)])\s+/.exec(line)
        if (!m) return false
        const width = m[0].length - m[1].length
        const pos = editor.cursorPosition
        if (outward) {
            const strip = Math.min(m[1].length, width)
            if (strip === 0) return true
            mainDoc.replaceSelection(editor.textDocument, r.start, r.start + strip, "")
            editor.cursorPosition = Math.max(r.start, pos - strip)
        } else {
            mainDoc.replaceSelection(editor.textDocument, r.start, r.start, " ".repeat(width))
            editor.cursorPosition = pos + width
        }
        return true
    }

    // ---- export ------------------------------------------------------------------------
    function exportAs(kind) {
        refreshPage()
        const base = bookMode ? book.title : (doc.path ? doc.name : NotesApp.suggestedName(editor.text))
        const folder = bookMode ? book.folder : (doc.path ? NotesApp.folderOf(doc.path) : NotesApp.lastFolder)
        fileDialog.openIn("save", folder, NotesApp.withSuffix(base, kind), (path) => {
            const title = bookMode ? book.title : (doc.name || qsTr("Untitled")).replace(/\.[^.]+$/, "")
            const r = kind === "pdf" ? preview.exportPdf(path, title, "A4", false) : preview.exportHtml(path, title)
            if (!r.ok) { toast(r.error); return }
            note(qsTr("Exported “%1”").arg(path.slice(path.lastIndexOf("/") + 1)))
        })
    }

    // ---- editing helpers -----------------------------------------------------
    function insertText(text) {
        if (editor.selectedText !== "") editor.remove(editor.selectionStart, editor.selectionEnd)
        editor.insert(editor.cursorPosition, text)
    }
    function zoomBy(step) { NotesApp.zoom = Math.max(50, Math.min(300, NotesApp.zoom + step)) }
    function ensureVisible(r) {
        const maxX = Math.max(0, flick.contentWidth - flick.width)
        const maxY = Math.max(0, flick.contentHeight - flick.height)
        if (r.x < flick.contentX + 18) flick.contentX = Math.max(0, r.x - 18)
        else if (r.x + r.width > flick.contentX + flick.width - 18) flick.contentX = Math.min(maxX, r.x + r.width - flick.width + 18)
        if (r.y < flick.contentY) flick.contentY = Math.max(0, r.y - 4)
        else if (r.y + r.height > flick.contentY + flick.height) flick.contentY = Math.min(maxY, r.y + r.height - flick.height + 16)
    }

    // Find: in the text; in a book or in View, on the page (the whole book)
    readonly property bool findOnPage: showPage && (bookMode || !showEditor)
    function findStep(backward) {
        const needle = findBar.needle || lastNeedle
        if (!needle) { findBar.show("find", oneLineSelection()); return }
        lastNeedle = needle
        if (findOnPage) { pageFind(needle, backward, false); return }
        const r = doc.find(editor.textDocument, needle, backward ? editor.selectionStart : editor.selectionEnd, backward, findBar.matchCase)
        if (r.start < 0) { findBar.info = qsTr("Not found"); return }
        editor.select(r.start, r.end)
        updateMatchInfo(needle)
    }
    function findAsYouType() {
        const needle = findBar.needle
        if (!needle) { findBar.info = ""; preview.clearFind(); return }
        lastNeedle = needle
        if (findOnPage) { pageFind(needle, false, true); return }
        const r = doc.find(editor.textDocument, needle, editor.selectionStart, false, findBar.matchCase)
        if (r.start < 0) { findBar.info = qsTr("Not found"); editor.deselect(); return }
        editor.select(r.start, r.end)
        updateMatchInfo(needle)
    }
    function pageFind(needle, backward, fromStart) {
        const y = preview.find(needle, backward, findBar.matchCase, fromStart)
        if (y < 0) { findBar.info = qsTr("Not found"); return }
        if (y < pflick.contentY + 20 || y > pflick.contentY + pflick.height - 40) pflick.contentY = clampPage(y - pflick.height / 3)
        findBar.info = qsTr("%1 of %2").arg(preview.matchIndex + 1).arg(preview.matchCount)
    }
    function updateMatchInfo(needle) {
        const m = doc.matchInfo(editor.textDocument, needle, editor.selectionStart, findBar.matchCase)
        findBar.info = m.total === 0 ? qsTr("Not found")
                     : (m.index > 0 ? qsTr("%1 of %2").arg(m.index).arg(m.total) : qsTr("%1 found").arg(m.total))
    }
    function replaceOne() {
        const needle = findBar.needle
        if (!needle) return
        const sel = editor.selectedText
        const same = findBar.matchCase ? sel === needle : Say.fold(sel) === Say.fold(needle)
        if (same) {
            const start = editor.selectionStart
            doc.replaceSelection(editor.textDocument, start, editor.selectionEnd, findBar.replacement)
            editor.cursorPosition = start + findBar.replacement.length
        }
        findStep(false)
    }
    function replaceAll() {
        const n = doc.replaceAll(editor.textDocument, findBar.needle, findBar.replacement, findBar.matchCase)
        findBar.info = n === 0 ? qsTr("Not found") : (n === 1 ? qsTr("Replaced 1") : qsTr("Replaced %1").arg(n))
    }
    // The selection, if it's one line: the natural thing to look for
    function oneLineSelection() {
        const sel = preview.activeFocus ? preview.selectedText() : editor.selectedText
        return /[\n\u2029]/.test(sel) ? "" : sel
    }
    function closeFind() { findBar.mode = ""; preview.clearFind(); if (showEditor) editor.forceActiveFocus(); else preview.forceActiveFocus() }

    // ---- menus -----------------------------------------------------------------
    // One list (CommandList.qml): the menu bar here, search, the top bar's menus and
    // the check (make check-commands) all read it. No menu button: the bar is the menus.
    CommandList {
        id: commands
        window: win
        appName: qsTr("Notes")
        helpAbout: "app:org.zirah.Notes"
        spelling: true     // Edit › Next Misspelt Word, Check Spelling Here (SpellCheck.qml)
        menus: {
            const list = [commands.stdMenu("file"), commands.stdMenu("edit")]
            if (win.isMarkdown) list.push(commands.stdMenu("format"))
            list.push(commands.stdMenu("view"))
            return list
        }
        entries: () => {
            const inMenu = (menu, list) => list.map(e => Object.assign({ menu: menu }, e))
            return inMenu("file", win.fileEntries()).concat(inMenu("edit", win.editEntries(true)),
                                                            win.isMarkdown ? inMenu("format", win.formatEntries()) : [],
                                                            inMenu("view", win.viewEntries()))
        }
        onTriggered: (id) => win.run(id)
    }
    // A button's tip: its command's name and keys (HoverTip asks the window)
    function tipOf(id) { return commands.tipOf(id) }
    function fileEntries() {
        const list = [
            { id: "new", label: qsTr("New"), shortcut: "Ctrl+N" },
            { id: "newWindow", label: qsTr("New Window"), shortcut: "Ctrl+Shift+N" },
            { id: "open", label: qsTr("Open…"), shortcut: "Ctrl+O" },
            { id: "openFolder", label: qsTr("Open Folder as a Book…"), shortcut: "Ctrl+Shift+O" },
            { separator: true },
            { id: "save", label: bookMode ? qsTr("Save All Chapters") : qsTr("Save"), shortcut: "Ctrl+S" },
            { id: "saveAs", label: qsTr("Save As…"), shortcut: "Ctrl+Shift+S", enabled: !bookMode },
            { separator: true },
            { id: "showInFiles", label: qsTr("Show in Files"), enabled: bookMode || doc.exists },
            { id: "olderVersions", label: qsTr("Older Versions…"), enabled: doc.exists } ]
        if (bookMode && !book.summary) list.push({ id: "makeSummary", label: qsTr("Make SUMMARY.md") })
        if (isMarkdown) list.push({ separator: true },
            { id: "exportPdf", label: qsTr("Export as PDF…") },
            { id: "exportHtml", label: qsTr("Export as Web Page…") })
        list.push({ separator: true },
            { id: "print", label: qsTr("Print…"), shortcut: "Ctrl+P" },
            { separator: true },
            { id: "close", label: qsTr("Close"), shortcut: "Ctrl+W" })
        return list
    }
    // spelling: the spelling entries for a right-click on a marked word (SpellCheck.entriesAt)
    function editEntries(full, spelling) {
        const hasSel = editor.selectedText !== ""
        const list = (spelling && spelling.length > 0 ? spelling.concat([{ separator: true }]) : []).concat([
            { id: "undo", label: qsTr("Undo"), shortcut: "Ctrl+Z", enabled: editor.canUndo },
            { id: "redo", label: qsTr("Redo"), shortcut: "Ctrl+Shift+Z", enabled: editor.canRedo },
            { separator: true },
            { id: "cut", label: qsTr("Cut"), shortcut: "Ctrl+X", enabled: hasSel },
            { id: "copy", label: qsTr("Copy"), shortcut: "Ctrl+C", enabled: hasSel || preview.hasSelection },
            { id: "paste", label: qsTr("Paste"), shortcut: "Ctrl+V", enabled: editor.canPaste },
            { id: "delete", label: qsTr("Delete"), shortcut: "Del", enabled: hasSel },
            { separator: true } ])
        if (full) list.push(
            { id: "find", label: bookMode && showPage ? qsTr("Find in the Book…") : qsTr("Find…"), shortcut: "Ctrl+F" },
            { id: "findNext", label: qsTr("Find Next"), shortcut: "F3", enabled: (findBar.needle || lastNeedle) !== "" },
            { id: "findPrevious", label: qsTr("Find Previous"), shortcut: "Shift+F3", enabled: (findBar.needle || lastNeedle) !== "" },
            { id: "replace", label: qsTr("Replace…"), shortcut: "Ctrl+H" },
            { id: "goto", label: qsTr("Go to Line…"), shortcut: "Ctrl+G" },
            { separator: true })
        list.push({ id: "selectAll", label: qsTr("Select All"), shortcut: "Ctrl+A" })
        // (Edit's spelling part, F7 among it, comes from the command list: spelling: true)
        if (full) list.push({ id: "timeDate", label: qsTr("Time and Date"), shortcut: "F5" })
        // A selected word: Zirah Dictionary's card (right-click only)
        const word = !full && hasSel ? NotesApp.lookUpWord(editor.selectedText) : ""
        if (word !== "") list.push({ separator: true }, { id: "lookUp", label: qsTr("Look Up “%1”").arg(word) })
        // Voice typing and read aloud (Zirah.Ui's SpellCheck does them)
        if (!full) list.push({ separator: true }, ...notesSpell.speechEntries())
        if (!full) list.push({ separator: true }, notesSpell.languagesEntry())
        return list
    }
    function pageEntries() {
        const sel = preview.selectedText()
        const list = [
            { id: "pageCopy", label: qsTr("Copy"), shortcut: "Ctrl+C", enabled: preview.hasSelection },
            { id: "pageSelectAll", label: bookMode ? qsTr("Select This Chapter") : qsTr("Select All"), shortcut: "Ctrl+A" } ]
        const word = sel !== "" ? NotesApp.lookUpWord(sel) : ""
        if (word !== "") list.push({ separator: true }, { id: "pageLookUp", label: qsTr("Look Up “%1”").arg(word) })
        if (!showEditor) list.push({ separator: true }, { id: "modeBoth", label: qsTr("Show the Text") })
        return list
    }
    function formatEntries() {
        const can = showEditor && !editor.readOnly
        return [
            { id: "bold", label: qsTr("Bold"), shortcut: "Ctrl+B", enabled: can },
            { id: "italic", label: qsTr("Italic"), shortcut: "Ctrl+I", enabled: can },
            { id: "strike", label: qsTr("Strikethrough"), enabled: can },
            { id: "inlineCode", label: qsTr("Code"), enabled: can },
            { id: "link", label: qsTr("Link"), shortcut: "Ctrl+K", enabled: can },
            { separator: true },
            { id: "h1", label: qsTr("Heading 1"), shortcut: "Ctrl+1", enabled: can },
            { id: "h2", label: qsTr("Heading 2"), shortcut: "Ctrl+2", enabled: can },
            { id: "h3", label: qsTr("Heading 3"), shortcut: "Ctrl+3", enabled: can },
            { id: "h0", label: qsTr("Plain Text"), enabled: can },
            { separator: true },
            { id: "bullets", label: qsTr("Bulleted List"), enabled: can },
            { id: "numbers", label: qsTr("Numbered List"), enabled: can },
            { id: "tasks", label: qsTr("Checklist"), enabled: can },
            { id: "quote", label: qsTr("Quote"), enabled: can },
            { id: "codeBlock", label: qsTr("Code Block"), enabled: can },
            { separator: true },
            { id: "picture", label: qsTr("Picture…"), enabled: can },
            { id: "table", label: qsTr("Table"), enabled: can },
            { id: "diagram", label: qsTr("Diagram (Mermaid)"), enabled: can },
            { id: "rule", label: qsTr("Line Across"), enabled: can } ]
    }
    function viewEntries() {
        const list = [
            { id: "zoomIn", label: qsTr("Zoom In"), shortcut: "Ctrl++" },
            { id: "zoomOut", label: qsTr("Zoom Out"), shortcut: "Ctrl+−" },
            { id: "zoomReset", label: qsTr("Actual Size"), shortcut: "Ctrl+0" },
            { separator: true } ]
        if (isMarkdown) list.push(
            { id: "modeEdit", label: qsTr("Text Only"), checked: mode === "edit" },
            { id: "modeBoth", label: qsTr("Text and Page"), checked: mode === "both", shortcut: "Ctrl+E" },
            { id: "modeView", label: qsTr("Page Only"), checked: mode === "view" },
            { id: "outline", label: bookMode ? qsTr("Contents") : qsTr("Outline"), checked: NotesApp.outline },
            { separator: true })
        list.push(
            { id: "wrap", label: qsTr("Word Wrap"), checked: NotesApp.wrap },
            { id: "mono", label: qsTr("Monospaced Font"), checked: NotesApp.monospace },
            { id: "status", label: qsTr("Status Bar"), checked: NotesApp.statusBar })
        return list
    }
    function run(id) {
        switch (id) {
        case "new": newDocument(); break
        case "newWindow": NotesApp.newWindow(); break
        case "open": openDialog(); break
        case "openFolder": openFolderDialog(); break
        case "save": save(null); break
        case "saveAs": saveAs(null); break
        case "showInFiles": NotesApp.showInFiles(bookMode ? book.folder : doc.path); break
        case "olderVersions": NotesApp.olderVersions(doc.path); break
        case "makeSummary": makeSummary(); break
        case "exportPdf": exportAs("pdf"); break
        case "exportHtml": exportAs("html"); break
        case "print":
            if (isMarkdown) refreshPage()
            printOverlay.open({ title: bookMode ? book.title : (doc.name || qsTr("Untitled")), remakes: true })
            break
        case "close": win.close(); break
        case "undo": editor.undo(); break
        case "redo": editor.redo(); break
        case "cut": editor.cut(); break
        case "copy": if (preview.activeFocus || (!showEditor && preview.hasSelection)) preview.copy(); else editor.copy(); break
        case "paste": editor.paste(); break
        case "delete": editor.remove(editor.selectionStart, editor.selectionEnd); break
        case "find": findBar.show("find", win.oneLineSelection()); break
        case "findNext": findStep(false); break
        case "findPrevious": findStep(true); break
        case "replace": if (!showEditor) NotesApp.mdMode = "both"; findBar.show("replace", win.oneLineSelection()); break
        case "goto": if (!showEditor) NotesApp.mdMode = "both"; findBar.lines = doc.lineCount(editor.textDocument); findBar.show("goto"); break
        case "selectAll": if (preview.activeFocus) preview.selectAll(); else editor.selectAll(); break
        case "lookUp": NotesApp.lookUp(editor.selectedText); break
        case "pageCopy": preview.copy(); break
        case "pageSelectAll": preview.selectAll(); break
        case "pageLookUp": NotesApp.lookUp(preview.selectedText()); break
        case "timeDate": insertText(NotesApp.timeDate()); break
        case "zoomIn": zoomBy(10); break
        case "zoomOut": zoomBy(-10); break
        case "zoomReset": NotesApp.zoom = 100; break
        case "wrap": NotesApp.wrap = !NotesApp.wrap; break
        case "mono": NotesApp.monospace = !NotesApp.monospace; break
        case "status": NotesApp.statusBar = !NotesApp.statusBar; break
        case "modeEdit": NotesApp.mdMode = "edit"; break
        case "modeBoth": NotesApp.mdMode = "both"; break
        case "modeView": NotesApp.mdMode = "view"; break
        case "outline": NotesApp.outline = !NotesApp.outline; break
        case "bold": wrapInline("**"); break
        case "italic": wrapInline("*"); break
        case "strike": wrapInline("~~"); break
        case "inlineCode": wrapInline("`"); break
        case "link": insertLink(); break
        case "h1": setHeading(1); break
        case "h2": setHeading(2); break
        case "h3": setHeading(3); break
        case "h0": setHeading(0); break
        case "bullets": toggleLinePrefix("bullet"); break
        case "numbers": toggleLinePrefix("number"); break
        case "tasks": toggleLinePrefix("task"); break
        case "quote": toggleLinePrefix("quote"); break
        case "codeBlock": codeBlock(); break
        case "picture": insertPicture(); break
        case "table": insertBlock(qsTr("| Column | Column |") + "\n| --- | --- |\n|  |  |", 2, 6); break
        case "diagram": insertBlock("```mermaid\nflowchart LR\n  A[" + qsTr("Start", "noun") + "] --> B[" + qsTr("Finish") + "]\n```", 11, 0); break
        case "rule": insertBlock("---", -1, 0); break
        }
    }

    // A cell of the status bar
    component Cell: Item {
        property alias text: label.text
        // At most this wide (a book's long folder), its words cut short in the middle
        property real most: 260
        property bool wanted: true
        // false while the footer is short of room (statusBar.cellsShown)
        property bool shown: true
        // Its width when it shows, measured apart (an elided Text's implicitWidth can follow its width)
        readonly property real natural: Math.min(Math.ceil(words.advanceWidth) + 1, most) + 24
        TextMetrics { id: words; text: label.text; font: label.font }
        visible: wanted && shown
        width: visible ? natural : 0; height: parent ? parent.height : 0
        Rectangle { x: 0; y: 7; width: 1; height: parent.height - 14; color: Theme.c.divider }
        Text {
            id: label
            anchors.centerIn: parent
            width: parent.natural - 24
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideMiddle
            color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    // A small button on the menu row and in the bars; its tip is its command's
    // name and keys when it runs one of the list's (`command`), else `tip`
    component BarButton: Rectangle {
        id: bb
        property string icon: ""
        property string tip: ""
        property string command: ""
        property bool on: false
        property color ink: Theme.c.text        // (the title bar's, on it)
        signal clicked()
        width: 28; height: 26
        radius: win.t.appRadius > 0 ? 6 : 0
        color: on ? Theme.c.segBg : (bbm.containsMouse ? Theme.c.hover : "transparent")
        Accessible.role: Accessible.Button
        Accessible.name: tip
        PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 1.9; path: bb.icon; color: bb.ink }
        MouseArea { id: bbm; anchors.fill: parent; hoverEnabled: true; onClicked: bb.clicked() }
        HoverTip { target: bb; hovered: bbm.containsMouse; command: bb.command; text: bb.tip }
    }

    // Keyboard shortcuts (copy, paste, undo and select all are the editor's own)
    component Key: Shortcut { enabled: !win.modal }
    component MdKey: Shortcut { enabled: !win.modal && win.isMarkdown && win.showEditor && editor.activeFocus }
    Key { sequence: "Ctrl+N"; onActivated: win.run("new") }
    Key { sequence: "Ctrl+Shift+N"; onActivated: win.run("newWindow") }
    Key { sequence: StandardKey.Open; onActivated: win.run("open") }
    Key { sequence: "Ctrl+Shift+O"; onActivated: win.run("openFolder") }
    Key { sequence: StandardKey.Save; onActivated: win.run("save") }
    Key { sequence: "Ctrl+Shift+S"; onActivated: win.run("saveAs") }
    Key { sequence: "Ctrl+W"; onActivated: win.run("close") }
    Key { sequence: StandardKey.Print; onActivated: win.run("print") }
    Key { sequence: "Ctrl+Y"; onActivated: win.run("redo") }
    Key { sequence: StandardKey.Find; onActivated: win.run("find") }
    Key { sequence: "F3"; onActivated: win.run("findNext") }
    Key { sequence: "Shift+F3"; onActivated: win.run("findPrevious") }
    Key { sequence: "Ctrl+H"; onActivated: win.run("replace") }
    Key { sequence: "Ctrl+G"; onActivated: win.run("goto") }
    Key { sequence: "F5"; onActivated: win.run("timeDate") }
    Key { sequences: ["Ctrl+=", "Ctrl++", StandardKey.ZoomIn]; onActivated: win.run("zoomIn") }
    Key { sequences: ["Ctrl+-", StandardKey.ZoomOut]; onActivated: win.run("zoomOut") }
    Key { sequence: "Ctrl+0"; onActivated: win.run("zoomReset") }
    // (F10 is the title bar's: the whole card, with its search)
    Key { sequence: "Alt+F"; onActivated: titleBar.showMenu("file") }
    Key { sequence: "Alt+E"; onActivated: titleBar.showMenu("edit") }
    Key { sequence: "Alt+O"; enabled: !win.modal && win.isMarkdown; onActivated: titleBar.showMenu("format") }
    Key { sequence: "Alt+V"; onActivated: titleBar.showMenu("view") }
    Key { sequence: "Ctrl+E"; enabled: !win.modal && win.isMarkdown; onActivated: win.cycleMode(1) }
    Key { sequence: "Ctrl+Shift+E"; enabled: !win.modal && win.isMarkdown; onActivated: win.cycleMode(-1) }
    MdKey { sequence: "Ctrl+B"; onActivated: win.run("bold") }
    MdKey { sequence: "Ctrl+I"; onActivated: win.run("italic") }
    MdKey { sequence: "Ctrl+K"; onActivated: win.run("link") }
    MdKey { sequence: "Ctrl+1"; onActivated: win.run("h1") }
    MdKey { sequence: "Ctrl+2"; onActivated: win.run("h2") }
    MdKey { sequence: "Ctrl+3"; onActivated: win.run("h3") }

    // ---- messages ----------------------------------------------------------------
    property string message: ""
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }
    property string noteText: ""
    function note(text) { noteText = text; noteTimer.restart() }
    Timer { id: noteTimer; interval: 4000; onTriggered: win.noteText = "" }

    // ---- window ----------------------------------------------------------------
    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            readonly property string name: win.bookMode ? win.book.title : win.doc.name
            title: win.modified ? qsTr("%1 — Edited").arg(name) : name
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
            // Its menus as words in the slim row, as every app's (0.9.7), with Window and Help
            commands: commands
            // Markdown: the headings at the left, and Edit / Both / View
            Row {
                anchors.verticalCenter: parent.verticalCenter
                width: visible ? implicitWidth : 0
                spacing: 6
                visible: win.isMarkdown
                BarButton {
                    anchors.verticalCenter: parent.verticalCenter
                    height: titleBar.controlHeight
                    ink: titleBar.ink
                    icon: "M4 5h16 M4 5v14h16V5 M9 5v14 M5.5 9h2 M5.5 12h2"
                    tip: win.bookMode ? (NotesApp.outline ? qsTr("Hide the contents") : qsTr("Show the contents"))
                                      : (NotesApp.outline ? qsTr("Hide the outline") : qsTr("Show the outline"))
                    on: NotesApp.outline
                    onClicked: NotesApp.outline = !NotesApp.outline
                }
                Segmented {
                    anchors.verticalCenter: parent.verticalCenter
                    itemHeight: titleBar.controlHeight - 4
                    options: [{ label: qsTr("Edit"), value: "edit", command: "modeEdit" }, { label: qsTr("Both"), value: "both", command: "modeBoth" },
                              { label: qsTr("View"), value: "view", command: "modeView" }]
                    current: NotesApp.mdMode
                    onPicked: (v) => NotesApp.mdMode = v
                }
            }
        }

        // The page and its status, on one floating panel
        Panel {
            id: sheet
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: parent.width - 2 * frame.gap; height: parent.height - y - frame.gap

            FindBar {
                id: findBar
                anchors.top: parent.top
                width: parent.width
                onFindNext: win.findStep(false)
                onFindPrevious: win.findStep(true)
                onReplaceOne: win.replaceOne()
                onReplaceAll: win.replaceAll()
                onGoToLine: (line) => { editor.cursorPosition = doc.positionOfLine(editor.textDocument, line); win.closeFind() }
                onCloseRequested: win.closeFind()
                onNeedleEdited: win.findAsYouType()
            }

            // Things to know about the file, with what you can do about them
            Rectangle {
                id: bannerBar
                anchors.top: findBar.bottom
                width: parent.width
                readonly property bool shown: win.banner === "recovered" || win.banner === "gone"
                                              || (win.banner === "changed" && win.editorModified)
                visible: shown
                height: shown ? 38 : 0
                color: win.t.cSelBg
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: win.t.toolBorder }
                Accessible.role: Accessible.AlertMessage
                Accessible.name: bannerText.text
                Text {
                    id: bannerText
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - bannerButtons.width - 40
                    elide: Text.ElideRight
                    text: win.banner === "recovered" ? qsTr("Notes kept your unsaved changes from last time. Save them, or close to let them go.")
                        : win.banner === "gone" ? qsTr("“%1” was deleted or moved. Save to keep this text.").arg(doc.name)
                        : qsTr("Another program changed “%1”.").arg(doc.name)
                    color: win.t.cSelText; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                }
                Row {
                    id: bannerButtons
                    anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    FButton {
                        visible: win.banner === "changed"
                        text: qsTr("Reload"); padding: 10
                        onClicked: { editor.textDocument.modified = false; win.reloadKeepingPlace() }
                    }
                    FButton {
                        visible: win.banner === "changed"
                        text: qsTr("Keep Mine"); padding: 10
                        onClicked: { doc.acceptDiskVersion(); win.banner = "" }
                    }
                    FButton {
                        visible: win.banner !== "changed"
                        text: qsTr("OK"); padding: 10
                        onClicked: win.banner = ""
                    }
                }
            }

            // Pictures on the internet: loaded only from the sites you allow
            Rectangle {
                id: sitesBar
                anchors.top: bannerBar.bottom
                width: parent.width
                readonly property var sites: preview.blockedSites
                readonly property bool shown: win.showPage && sites.length > 0 && !win.sitesDismissed
                visible: shown
                height: shown ? 40 : 0
                color: Theme.c.segBg
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Theme.c.divider }
                Accessible.role: Accessible.AlertMessage
                Accessible.name: sitesText.text
                PathIcon {
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    size: 18; lineWidth: 1.8; color: Theme.c.muted
                    path: "M4 6h16v12H4z M7 15l3.5-4 3 3 2-2 2.5 3 M15.5 9.5a1 1 0 1 1-2 0a1 1 0 1 1 2 0"
                }
                Text {
                    id: sitesText
                    x: 42; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - sitesButtons.width - 60
                    elide: Text.ElideRight
                    text: sitesBar.sites.length === 1
                          ? qsTr("Pictures from %1 aren't loaded. Loading them tells that site you're reading this.").arg(sitesBar.sites[0])
                          : qsTr("Pictures from %1 and %2 other sites aren't loaded.").arg(sitesBar.sites[0]).arg(sitesBar.sites.length - 1)
                    color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                }
                Row {
                    id: sitesButtons
                    anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    FButton {
                        text: qsTr("Load Them")
                        padding: 10
                        onClicked: win.sessionSites = win.sessionSites.concat(sitesBar.sites)
                    }
                    FButton {
                        text: sitesBar.sites.length === 1 ? qsTr("Always for This Site") : qsTr("Always for These Sites")
                        padding: 10
                        onClicked: { for (const h of sitesBar.sites) NotesApp.allowSite(h) }
                    }
                    BarButton {
                        anchors.verticalCenter: parent.verticalCenter
                        icon: "M7 7l10 10 M17 7L7 17"
                        tip: qsTr("Not now")
                        onClicked: win.sitesDismissed = true
                    }
                }
            }

            // The page
            Item {
                id: page
                anchors.top: sitesBar.bottom
                anchors.bottom: statusBar.visible ? statusBar.top : parent.bottom
                anchors.bottomMargin: statusBar.visible ? 0 : win.t.panelRadius / 2
                width: parent.width
                clip: true
                readonly property real sideWidth: win.showSide ? Math.round(Math.min(Theme.fs(13) * 17, width * 0.3)) : 0
                readonly property real rest: width - sideWidth

                // ---- the contents / outline -------------------------------------------
                Item {
                    id: side
                    visible: win.showSide
                    width: page.sideWidth; height: parent.height
                    property int dragFrom: -1
                    property int dropAt: -2
                    Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.c.divider }

                    Text {
                        id: sideTitle
                        x: 14; y: 12
                        width: parent.width - 28
                        elide: Text.ElideRight
                        text: win.bookMode ? win.book.title : qsTr("Outline")
                        color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Text {
                        x: 14; anchors.top: sideTitle.bottom; anchors.topMargin: 10
                        width: parent.width - 28
                        visible: win.sideRows.length === 0
                        wrapMode: Text.Wrap
                        text: win.bookMode ? qsTr("No chapters yet. Markdown files you put in this folder show here.")
                                           : qsTr("Headings you write (# Title) show here.")
                        color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Flickable {
                        id: sideFlick
                        anchors.top: sideTitle.bottom; anchors.topMargin: 8
                        anchors.bottom: sideFoot.top
                        width: parent.width - 1
                        clip: true
                        contentHeight: sideColumn.height + 8
                        boundsBehavior: Flickable.StopAtBounds
                        Column {
                            id: sideColumn
                            width: sideFlick.width
                            Repeater {
                                id: sideRepeater
                                model: win.sideRows
                                delegate: Rectangle {
                                    id: rowItem
                                    required property var modelData
                                    required property int index
                                    readonly property bool isChapter: modelData.kind === "chapter"
                                    readonly property bool here: isChapter && win.bookMode && modelData.index === win.pageChapter
                                    readonly property bool canDrag: isChapter && !!win.book.summary && modelData.entry >= 0
                                    width: sideColumn.width
                                    height: modelData.kind === "part" || modelData.kind === "unlistedHead" ? 30 : (modelData.kind === "unlisted" ? 44 : 28)
                                    color: here ? Theme.c.segBg : (rowMouse.containsMouse && modelData.kind !== "part" && modelData.kind !== "unlistedHead" ? Theme.c.hover : "transparent")
                                    Accessible.role: Accessible.ListItem
                                    Accessible.name: modelData.title
                                    // Where a dragged chapter would go
                                    Rectangle {
                                        visible: side.dropAt === rowItem.index && side.dragFrom >= 0
                                        width: parent.width - 16; x: 8; height: 2
                                        color: Theme.c.accent
                                    }
                                    Text {
                                        id: rowLabel
                                        readonly property real indent: rowItem.modelData.kind === "heading"
                                                                       ? (rowItem.modelData.inBook ? 22 : 0) + Math.max(0, rowItem.modelData.level - (rowItem.modelData.inBook ? 1 : 0)) * 12
                                                                       : (rowItem.modelData.level || 0) * 12
                                        x: 14 + indent
                                        anchors.verticalCenter: parent.verticalCenter
                                        anchors.verticalCenterOffset: rowItem.modelData.kind === "unlisted" ? -7 : (rowItem.modelData.kind === "part" || rowItem.modelData.kind === "unlistedHead" ? 3 : 0)
                                        width: parent.width - x - (addButton.visible ? addButton.width + 14 : 10)
                                        elide: Text.ElideRight
                                        text: rowItem.isChapter && rowItem.modelData.number !== "" ? rowItem.modelData.number + "  " + rowItem.modelData.title : rowItem.modelData.title
                                        color: rowItem.modelData.kind === "part" || rowItem.modelData.kind === "unlistedHead" || (rowItem.isChapter && rowItem.modelData.draft) || rowItem.modelData.kind === "heading"
                                               ? Theme.c.muted : Theme.c.text
                                        font.family: win.t.font
                                        font.pixelSize: rowItem.modelData.kind === "part" || rowItem.modelData.kind === "unlistedHead" ? Theme.fs(11) : Theme.fs(12.5)
                                        font.weight: rowItem.here || rowItem.modelData.kind === "part" || rowItem.modelData.kind === "unlistedHead" || (!win.bookMode && rowItem.modelData.level === 0) ? Font.DemiBold : Font.Normal
                                        font.capitalization: rowItem.modelData.kind === "part" || rowItem.modelData.kind === "unlistedHead" ? Font.AllUppercase : Font.MixedCase
                                        font.italic: rowItem.isChapter && rowItem.modelData.draft
                                    }
                                    Text {
                                        visible: rowItem.modelData.kind === "unlisted"
                                        x: rowLabel.x; anchors.top: rowLabel.bottom; anchors.topMargin: 1
                                        width: rowLabel.width
                                        elide: Text.ElideMiddle
                                        text: rowItem.modelData.relative || ""
                                        color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11)
                                    }
                                    MouseArea {
                                        id: rowMouse
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        enabled: rowItem.modelData.kind !== "part" && rowItem.modelData.kind !== "unlistedHead"
                                        cursorShape: rowItem.canDrag && side.dragFrom >= 0 ? Qt.ClosedHandCursor : Qt.PointingHandCursor
                                        property real pressY: 0
                                        onPressed: (e) => { pressY = e.y; side.dragFrom = -1; side.dropAt = -2 }
                                        onPositionChanged: (e) => {
                                            if (!pressed || !rowItem.canDrag) return
                                            if (side.dragFrom < 0 && Math.abs(e.y - pressY) < 6) return
                                            side.dragFrom = rowItem.index
                                            const p = mapToItem(sideColumn, e.x, e.y)
                                            const target = sideColumn.childAt(10, p.y)
                                            side.dropAt = target && target.index !== undefined ? target.index : (p.y > sideColumn.height ? win.sideRows.length : -2)
                                        }
                                        onReleased: {
                                            if (side.dragFrom >= 0) {
                                                const from = side.dragFrom, to = side.dropAt
                                                side.dragFrom = -1; side.dropAt = -2
                                                if (to !== -2 && to !== from) win.moveChapter(from, to)
                                                return
                                            }
                                            const r = rowItem.modelData
                                            if (r.kind === "heading") win.goHeading(r)
                                            else if (r.kind === "chapter") win.goChapter(r)
                                            else if (r.kind === "unlisted") NotesApp.newWindow(r.path)
                                        }
                                        onCanceled: { side.dragFrom = -1; side.dropAt = -2 }
                                    }
                                    FButton {
                                        id: addButton
                                        visible: rowItem.modelData.kind === "unlisted"
                                        anchors.right: parent.right; anchors.rightMargin: 8
                                        anchors.verticalCenter: parent.verticalCenter
                                        text: qsTr("Add"); padding: 8
                                        onClicked: win.addToContents(rowItem.modelData.path)
                                    }
                                }
                            }
                        }
                    }
                    ScrollBar { flickable: sideFlick; anchors.right: parent.right; anchors.rightMargin: 1; anchors.top: sideFlick.top; anchors.bottom: sideFlick.bottom }
                    // A book without SUMMARY.md: its order can be kept in one
                    Item {
                        id: sideFoot
                        anchors.bottom: parent.bottom
                        width: parent.width - 1
                        height: makeSummaryButton.visible ? makeSummaryButton.height + 20 : 0
                        FButton {
                            id: makeSummaryButton
                            visible: win.bookMode && !win.book.summary && (win.book.chapters || []).length > 0
                            anchors.centerIn: parent
                            text: qsTr("Make SUMMARY.md")
                            onClicked: win.makeSummary()
                        }
                    }
                }

                // ---- the text --------------------------------------------------------------
                Item {
                    id: editPane
                    x: page.sideWidth
                    visible: win.showEditor
                    width: !win.showEditor ? 0 : (win.showPage ? Math.round(page.rest * win.splitRatio) : page.rest)
                    height: parent.height
                    clip: true

                    Flickable {
                        id: flick
                        anchors.fill: parent
                        // Scrolled by the wheel handler below, so dragging selects text.
                        interactive: false
                        contentWidth: editor.width
                        contentHeight: editor.height
                        boundsBehavior: Flickable.StopAtBounds
                        onContentYChanged: win.syncFromText()

                        TextEdit {
                            id: editor
                            width: NotesApp.wrap ? flick.width : Math.max(flick.width, implicitWidth)
                            height: Math.max(flick.height, implicitHeight)
                            leftPadding: 18; rightPadding: 18; topPadding: 16; bottomPadding: 16
                            focus: true
                            readOnly: win.bookMode && win.chapter < 0
                            textFormat: TextEdit.PlainText
                            wrapMode: NotesApp.wrap ? TextEdit.Wrap : TextEdit.NoWrap
                            selectByMouse: true
                            persistentSelection: true
                            readonly property bool strongSelection: win.t.appRadius === 0 || win.t.style === "gel"
                            color: win.t.cText
                            selectionColor: strongSelection ? win.t.cSelBg
                                          : Qt.rgba(Qt.color(win.t.accent).r, Qt.color(win.t.accent).g, Qt.color(win.t.accent).b, 0.28)
                            selectedTextColor: strongSelection ? win.t.cSelText : win.t.cText
                            font.family: NotesApp.monospace ? win.t.monoFont : win.t.font
                            font.pixelSize: Math.round(14 * NotesApp.zoom / 100 * Theme.textScale)
                            tabStopDistance: metrics.averageCharacterWidth * 4
                            Accessible.name: doc.name
                            onCursorRectangleChanged: win.ensureVisible(cursorRectangle)
                            onTextChanged: {
                                if (win.editorModified) stashTimer.restart()
                                if (win.isMarkdown && !win.switching) pageTimer.restart()
                            }
                            Keys.onReturnPressed: (e) => { e.accepted = win.continueList() }
                            Keys.onEnterPressed: (e) => { e.accepted = win.continueList() }
                            Keys.onTabPressed: (e) => { e.accepted = win.indentListItem(false) }
                            Keys.onBacktabPressed: (e) => { e.accepted = win.indentListItem(true) }
                            FontMetrics { id: metrics; font: editor.font }
                            // Spell check everywhere: the wavy lines and F7; the menu is Notes' own
                            SpellCheck {
                                id: notesSpell
                                ownMenu: false
                                active: win.prose
                                field: "notes/text"
                                place: qsTr("Notes’ text")
                                app: "Notes"
                                // Shift+F10 and the Menu key: Notes' menu, at the cursor
                                menuKeys: true
                                onMenuWanted: (x, y) => {
                                    const p = notesSpell.mapToItem(frame, x, y)
                                    menu.openAt(p.x, p.y + 4, win.editEntries(false, notesSpell.entriesAt(editor.cursorPosition)), true)
                                }
                            }
                        }
                    }
                    // Markdown's marks in their colours
                    MdHighlighter {
                        document: editor.textDocument
                        active: win.isMarkdown
                        headingColor: Theme.c.accent
                        markColor: win.t.cMuted
                        codeColor: win.darkPage ? "#F2B66D" : "#A1530B"
                        linkColor: Theme.c.accent
                        quoteColor: win.t.cMuted
                    }

                    // Wheel and touchpad scrolling; Ctrl + wheel zooms
                    WheelHandler {
                        target: null
                        // Qt on Wayland reports every wheel as a touchpad's
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                        onWheel: (e) => {
                            if (e.modifiers & Qt.ControlModifier) {
                                if (e.angleDelta.y > 0) win.zoomBy(10)
                                else if (e.angleDelta.y < 0) win.zoomBy(-10)
                                return
                            }
                            const step = metrics.height * win.lineHeight * 3
                            let dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * step
                            let dx = e.pixelDelta.x !== 0 ? e.pixelDelta.x : e.angleDelta.x / 120 * step
                            if ((e.modifiers & Qt.ShiftModifier) && dx === 0) { dx = dy; dy = 0 }
                            flick.contentY = Math.max(0, Math.min(flick.contentHeight - flick.height, flick.contentY - dy))
                            flick.contentX = Math.max(0, Math.min(flick.contentWidth - flick.width, flick.contentX - dx))
                        }
                    }

                    // Right click: the Edit menu's basics
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton
                        cursorShape: Qt.IBeamCursor
                        onPressed: (e) => {
                            editor.forceActiveFocus()
                            // On a marked word: its suggestions first, and the cursor there
                            const at = mapToItem(editor, e.x, e.y)
                            const pos = editor.positionAt(at.x, at.y)
                            const spelling = notesSpell.entriesAt(pos)
                            if (spelling.length > 0 && !(editor.selectedText !== "" && pos >= editor.selectionStart && pos <= editor.selectionEnd)) editor.cursorPosition = pos
                            const p = mapToItem(frame, e.x, e.y)
                            menu.openAt(p.x, p.y, win.editEntries(false, spelling))
                        }
                    }

                    ScrollBar {
                        flickable: flick
                        anchors.right: parent.right; anchors.top: parent.top
                        anchors.bottom: parent.bottom; anchors.bottomMargin: hbar.visible ? hbar.height : 0
                    }
                    ScrollBar {
                        id: hbar
                        flickable: flick
                        horizontal: true
                        anchors.left: parent.left; anchors.bottom: parent.bottom
                        anchors.right: parent.right; anchors.rightMargin: 12
                    }
                }

                // Between the text and the page; drag to share the room differently
                Rectangle {
                    id: splitLine
                    visible: win.showEditor && win.showPage
                    x: editPane.x + editPane.width; width: 1; height: parent.height
                    color: Theme.c.divider
                    MouseArea {
                        x: -4; width: 9; height: parent.height
                        cursorShape: Qt.SplitHCursor
                        onPositionChanged: (e) => {
                            if (!pressed) return
                            const p = mapToItem(page, e.x, e.y)
                            win.splitRatio = Math.max(0.25, Math.min(0.75, (p.x - page.sideWidth) / page.rest))
                        }
                        onDoubleClicked: win.splitRatio = 0.5
                    }
                }

                // ---- the page ------------------------------------------------------------------
                Item {
                    id: pagePane
                    visible: win.showPage
                    x: win.showEditor ? splitLine.x + 1 : page.sideWidth
                    width: win.showPage ? page.width - x : 0
                    height: parent.height
                    clip: true

                    Flickable {
                        id: pflick
                        anchors.fill: parent
                        interactive: false
                        // Set by the page itself (onLayoutChanged below), not bound
                        contentHeight: 0
                        boundsBehavior: Flickable.StopAtBounds
                        onContentYChanged: win.syncFromPage()

                        MdPreview {
                            id: preview
                            y: pflick.contentY
                            width: win.showPage ? pflick.width : 480    // hidden: laid out only for its headings
                            height: pflick.height
                            contentY: pflick.contentY
                            book: win.bookMode
                            loadPictures: win.showPage
                            activeFocusOnTab: true
                            zoom: Math.round(NotesApp.zoom * Theme.textScale)
                            fontFamily: win.t.font
                            monoFamily: win.t.monoFont
                            textColor: win.t.cText
                            mutedColor: win.t.cMuted
                            linkColor: Theme.c.accent
                            accentColor: Theme.c.accent
                            codeBackground: Theme.c.segBg
                            ruleColor: Theme.c.divider
                            selectionColor: editor.selectionColor
                            selectedTextColor: editor.selectedTextColor
                            allowedSites: NotesApp.allowedSites.concat(win.sessionSites)
                            Accessible.role: Accessible.Document
                            Accessible.name: win.bookMode ? win.book.title : doc.name
                            onLinkActivated: (link) => NotesApp.openLink(link)
                            onJumpRequested: (y) => pflick.contentY = win.clampPage(y)
                            onTaskToggled: (ci, index, checked) => win.toggleTask(ci, index, checked)
                            onPictureActivated: (path) => NotesApp.openPicture(path)
                            // The page grew or shrank (typing, pictures arriving): the Flickable
                            // keeps its place inside the new height by itself, which isn't the
                            // person scrolling the page, so the text doesn't follow it; the
                            // side being typed in leads
                            onLayoutChanged: win.pageResized()
                            Keys.onPressed: (e) => {
                                const line = Theme.fs(15) * 1.6
                                if (e.matches(StandardKey.Copy)) preview.copy()
                                else if (e.matches(StandardKey.SelectAll)) preview.selectAll()
                                else if (e.key === Qt.Key_Down) pflick.contentY = win.clampPage(pflick.contentY + line * 2)
                                else if (e.key === Qt.Key_Up) pflick.contentY = win.clampPage(pflick.contentY - line * 2)
                                else if (e.key === Qt.Key_PageDown || e.key === Qt.Key_Space) pflick.contentY = win.clampPage(pflick.contentY + pflick.height - 40)
                                else if (e.key === Qt.Key_PageUp) pflick.contentY = win.clampPage(pflick.contentY - pflick.height + 40)
                                else if (e.key === Qt.Key_Home) pflick.contentY = 0
                                else if (e.key === Qt.Key_End) pflick.contentY = win.clampPage(pflick.contentHeight)
                                else { e.accepted = false; return }
                                e.accepted = true
                            }
                        }
                    }
                    WheelHandler {
                        target: null
                        // Qt on Wayland reports every wheel as a touchpad's
                        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                        onWheel: (e) => {
                            if (e.modifiers & Qt.ControlModifier) {
                                if (e.angleDelta.y > 0) win.zoomBy(10)
                                else if (e.angleDelta.y < 0) win.zoomBy(-10)
                                return
                            }
                            const step = Theme.fs(15) * 1.6 * 3
                            const dy = e.pixelDelta.y !== 0 ? e.pixelDelta.y : e.angleDelta.y / 120 * step
                            pflick.contentY = win.clampPage(pflick.contentY - dy)
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        acceptedButtons: Qt.RightButton
                        onPressed: (e) => {
                            preview.forceActiveFocus()
                            const p = mapToItem(frame, e.x, e.y)
                            menu.openAt(p.x, p.y, win.pageEntries())
                        }
                    }
                    ScrollBar {
                        flickable: pflick
                        anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom
                    }
                }
            }

            // Status bar, along the bottom of the panel (as Files' status line)
            Rectangle {
                id: statusBar
                visible: NotesApp.statusBar
                anchors.bottom: parent.bottom
                width: parent.width; height: Theme.footerHeight   // (every app's footer)
                color: "transparent"
                Rectangle { width: parent.width; height: 1; color: Theme.c.divider }
                // (editor.length: also recount when text changes before the cursor)
                readonly property point lc: editor.length >= 0 ? doc.lineColumn(editor.textDocument, editor.cursorPosition) : Qt.point(1, 1)

                // What's beside the words when the window is narrow: the cells by
                // rank (line and column, spelling, Markdown, zoom, then the file's
                // letters and line endings) while they fit, the words keeping 90
                readonly property real cellRoom: width - 14 - 90 - 6 - 20
                readonly property int cellsShown: {
                    const all = [lineCell, spellCell, kindCell, zoomCell, codeCell, endsCell]
                    let used = 0, n = 0
                    for (const k of all) {
                        const w = k.wanted ? k.natural : 0
                        if (used + w > cellRoom) break
                        used += w; ++n
                    }
                    return n
                }
                Text {
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    width: Math.max(0, parent.width - cells.width - 40)
                    elide: Text.ElideRight
                    text: win.noteText !== "" ? win.noteText
                        : (doc.readOnly && doc.exists ? qsTr("Read-only")
                        : (!doc.exists && doc.path ? qsTr("New file") : (doc.exists ? NotesApp.displayPath(doc.path) : "")))
                    color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
                Row {
                    id: cells
                    anchors.right: parent.right; anchors.rightMargin: 6
                    height: parent.height
                    Cell {
                        id: kindCell
                        shown: statusBar.cellsShown > 2
                        wanted: win.isMarkdown
                        text: win.bookMode ? qsTr("Book: %1").arg(NotesApp.displayPath(win.book.folder || "")) : qsTr("Markdown")
                    }
                    // Spell check: how many words to look at (a click is F7), and
                    // letters none of the person's lists is for ("Cyrillic not checked")
                    Item {
                        id: spellCell
                        readonly property bool wanted: win.showEditor && notesSpell.checking && (notesSpell.count > 0 || notesSpell.uncheckedNote !== "")
                        readonly property real natural: spellChip.width + 16
                        visible: wanted && 1 < statusBar.cellsShown
                        width: visible ? natural : 0; height: parent.height
                        Rectangle {
                            id: spellChip
                            anchors.centerIn: parent
                            width: spellText.implicitWidth + 16; height: 20
                            radius: Theme.c.square ? 0 : 10
                            // (red only with words to look at: "Nothing to look at · Cyrillic not checked" is plain)
                            readonly property color hue: notesSpell.count > 0 ? Theme.c.bad : Theme.c.text
                            color: Theme.c.mono ? "#FFFFFF" : Qt.rgba(Qt.color(hue).r, Qt.color(hue).g, Qt.color(hue).b, win.t.dark ? 0.14 : (notesSpell.count > 0 ? 0.08 : 0.06))
                            border.width: Theme.c.mono ? 1 : 0
                            border.color: Theme.c.text
                            Text {
                                id: spellText
                                anchors.centerIn: parent
                                text: notesSpell.count === 0 ? qsTr("Nothing to look at · %1").arg(notesSpell.uncheckedNote)
                                    : notesSpell.uncheckedNote !== "" ? qsTr("%n to look at · F7 · %1", "", notesSpell.count).arg(notesSpell.uncheckedNote)
                                    : qsTr("%n to look at · F7", "", notesSpell.count)
                                color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            MouseArea { anchors.fill: parent; onClicked: { editor.forceActiveFocus(); notesSpell.choose("spell:next") } }
                            Accessible.role: Accessible.Button
                            Accessible.name: spellText.text
                        }
                    }
                    Cell { id: lineCell; shown: statusBar.cellsShown > 0; wanted: win.showEditor; text: qsTr("Ln %1, Col %2").arg(statusBar.lc.y).arg(statusBar.lc.x) }
                    Cell { id: zoomCell; shown: statusBar.cellsShown > 3; text: NotesApp.zoom + "%" }
                    Cell { id: endsCell; shown: statusBar.cellsShown > 5; wanted: win.showEditor; text: doc.crlf ? qsTr("Windows (CRLF)") : qsTr("Unix (LF)") }
                    Cell { id: codeCell; shown: statusBar.cellsShown > 4; wanted: win.showEditor; text: doc.encoding }
                }
            }
        }

        // Errors and the like
        Glass {
            kind: "menu"
            visible: win.message !== ""
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: sheet.bottom; anchors.bottomMargin: (statusBar.visible ? statusBar.height : 0) + 14
            width: Math.min(messageText.implicitWidth + 32, frame.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, frame.width - 72)
                wrapMode: Text.Wrap
                text: win.message
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: win.message
        }

        // Files dropped on the window open in it; a folder opens as a book
        DropArea {
            anchors.fill: parent
            keys: ["text/uri-list"]
            onDropped: (drop) => {
                if (!drop.hasUrls || drop.urls.length === 0) return
                const url = drop.urls[0].toString()
                drop.accept(Qt.CopyAction)
                if (NotesApp.isFolder(url)) win.confirmDiscard(() => win.openBook(decodeURIComponent(url.replace(/^file:\/\//, ""))))
                else win.confirmDiscard(() => { doc.discardStash(); win.openPath(url) })
            }
        }

        // Outline for the rounded themes (the compositor draws the classic ones)
        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }

        ContextMenu {
            id: menu
            menuWidth: 250
            onChosen: (id) => { if (!notesSpell.choose(id) && !commands.runSpelling(id)) win.run(id) }
            onClosed: if (!findBar.visible && !fileDialog.visible) { if (preview.activeFocus || !win.showEditor) preview.forceActiveFocus(); else editor.forceActiveFocus() }
        }
        FileDialog { id: fileDialog; onClosed: if (win.showEditor) editor.forceActiveFocus(); else preview.forceActiveFocus() }
        ConfirmDialog { id: confirm; onClosed: if (!fileDialog.visible && win.showEditor) editor.forceActiveFocus() }
        // Print (Ctrl+P): Zirah's one print sheet; the text is laid out again for each paper.
        // Markdown prints as its page.
        PrintOverlay {
            id: printOverlay
            anchors.fill: parent
            onWantDocument: (o, forPrint) => {
                const title = win.bookMode ? win.book.title : (doc.name || qsTr("Untitled"))
                if (win.isMarkdown) {
                    const path = NotesApp.workFile()
                    const r = path ? preview.exportPdf(path, title, o.paper || "A4", !!o.landscape) : { ok: false }
                    printOverlay.deliver(r.ok ? path : "", forPrint)
                    return
                }
                printOverlay.deliver(NotesApp.printPdf(editor.text, o, title), forPrint)
            }
            onDone: (r) => editor.forceActiveFocus()
        }
    }
}
