import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Reader
import "Icons.js" as Icons

// A book open in Zirah Reader (the board ReaderBook): two pages side by side
// when the window is wide, one page, or one long column per chapter; the bar
// at the bottom marks every chapter and how far you are; Look sets the
// paper, the type, its size, the lines and margins. Words can be chosen and
// highlighted in five colours with notes, searched, and bookmarked; where you
// were is kept. All of it lives beside the book (bookdocument.h): the book
// file never changes. The book itself is laid out and drawn by the safe book
// reader (src/reader/book): this view only shows its pictures and words.
Item {
    id: view
    required property var pane
    required property var win
    property string path: ""
    property var startAt: null                 // {chapter, char}: open there (a mark from the library)
    readonly property alias doc: book
    readonly property alias scroller: scroller
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool square: c.square
    readonly property bool flat: mono || t.style === "unix" || t.style === "gray"
    readonly property real dpr: Screen.devicePixelRatio > 0 ? Screen.devicePixelRatio : 1

    BookDocument { id: book }

    // ---- Look -----------------------------------------------------------------------------
    readonly property var look: BookLibrary.look
    // Paper, Sepia, Grey and Night from the design; "theme" follows the desktop's light or dark
    readonly property string paperName: look.paper === "theme" ? (t.dark ? "night" : "paper") : look.paper
    readonly property bool night: paperName === "night"
    readonly property var papers: ({
        paper: { bg: "#FFFFFF", ink: "#1F2328", muted: "#6B7280", rule: "#E5E7EB", link: "#1D4ED8" },
        sepia: { bg: "#F6EEDC", ink: "#3A2E1F", muted: "#8A7355", rule: "#E6D8BB", link: "#8A4B12" },
        grey: { bg: "#E8E9EC", ink: "#1E2125", muted: "#5F6670", rule: "#CDD0D6", link: "#1D4ED8" },
        night: { bg: "#17181C", ink: "#DAD6CD", muted: "#8E8A82", rule: "#2C2D33", link: "#93C5FD" }
    })
    readonly property var paper: mono ? (night ? { bg: "#000000", ink: "#FFFFFF", muted: "#FFFFFF", rule: "#FFFFFF", link: "#FFFFFF" }
                                           : { bg: "#FFFFFF", ink: "#000000", muted: "#000000", rule: "#000000", link: "#000000" })
                                  : (papers[paperName] || papers.paper)
    readonly property bool paperEdge: mono || flat
    readonly property bool scroll: look.layout === "scroll"
    readonly property bool spread: !scroll && look.layout !== "one" && pagesArea.width >= 900
    readonly property real typeSize: Number(look.size) || 18

    // ---- letters with no font on this computer --------------------------------------------
    // The safe reader draws them as boxes and says how much of the book they
    // are (bookdoc.cpp, "missing"). A book that is mostly boxes gets a note
    // instead of its pages, and pages that are mostly boxes never count as
    // read (no place kept, no progress, never "Done").
    readonly property var missing: book.missing
    readonly property real missingShare: missing && missing.share !== undefined ? missing.share : 0
    readonly property bool missingCjk: !!(missing && missing.cjk)
    readonly property bool unreadable: missingShare >= 0.3
    property bool showAnyway: false
    property string fontsError: ""
    function chapterUnreadable(ch) { return !!(missing && missing.chapters && missing.chapters[ch] >= 0.5) }
    function languageName(code) {
        const c = String(code || "").toLowerCase()
        return c.startsWith("ja") ? qsTr("Japanese") : c.startsWith("ko") ? qsTr("Korean") : c.startsWith("zh") ? qsTr("Chinese") : ""
    }
    function openFonts() { fontsError = PdfApp.openLanguages() }

    // The page's measures, in the units the reader lays out in (pixels here)
    readonly property real marginX: Math.round(({ small: 28, medium: 48, large: 76 })[look.margins] * (spread ? 0.9 : 1) || 48)
    readonly property real marginTop: scroll ? 28 : 58
    readonly property real marginBottom: scroll ? 28 : 52
    readonly property real paperW: Math.floor(spread ? pagesArea.width / 2 : Math.min(pagesArea.width, scroll ? 760 : 700))
    readonly property real paperH: Math.floor(pagesArea.height)
    readonly property int textW: Math.max(160, Math.round(paperW - 2 * marginX))
    readonly property int textH: Math.max(160, Math.round(paperH - marginTop - marginBottom))

    function css() {
        const fonts = look.bookFonts !== true && look.bookFonts !== "true"
        const lines = Number(look.lines) || 1.5
        const justify = look.justify === true || look.justify === "true"
        let s = "@page { margin: 0 !important; } html, body { margin: 0 !important; padding: 0 !important; background: transparent !important; } "
        s += "body { text-align: " + (justify ? "justify" : "left") + "; } p { line-height: " + lines + " !important; } "
        if (fonts) {
            const face = look.font === "book" ? "" : String(look.font)
            if (face !== "") s += "body, p, div, span, li, td, blockquote, h1, h2, h3, h4, h5, h6, a, em, i, b, strong { font-family: '" + face + "', serif !important; } "
            s += "* { color: " + paper.ink + " !important; background-color: transparent !important; } a, a * { color: " + paper.link + " !important; } "
        } else {
            // The book's own colours win, but a book that names none reads in the paper's ink
            s += "body { color: " + paper.ink + "; } "
        }
        return s
    }
    readonly property string layoutKey: [textW, textH, typeSize, css(), look.bookFonts, scroll, book.status].join("|")
    onLayoutKeyChanged: relayout.restart()
    Timer {
        id: relayout
        interval: 180
        onTriggered: {
            if (book.status !== "ok" || view.width < 200 || view.height < 200) return
            view.keepPlace()
            // The book's own stylesheet always counts (its layout); "Use the book's own
            // fonts and colours" decides whether Zirah's type and paper colours win (css())
            book.layout(view.textW, view.textH, view.typeSize, view.css(), true, view.scroll)
        }
    }

    // ---- where you are --------------------------------------------------------------------
    property int chapter: 0
    property int page: 0                       // the left (or only) page
    property var place: null                   // {chapter, char}: kept through a new layout
    property bool placed: false                // the first layout found where you were
    readonly property int step: spread ? 2 : 1
    // The chapter you're in (a spread can end one and begin the next)
    readonly property int placeChapter: place ? place.chapter : chapter
    readonly property int global: book.layoutRevision >= 0 ? book.globalPage(chapter, page) : 0
    readonly property real progress: book.totalPages > 0 ? Math.min(1, (global + step) / book.totalPages) : 0
    readonly property int chapterPages: book.layoutRevision >= 0 && chapter < book.pageCounts.length ? book.pageCounts[chapter] : 0

    function firstChar(ch, pg) {
        const w = book.words(ch, pg)
        return w.length > 0 ? w[0].c : 0
    }
    // Where you are is a place in the words (place), not a page: a new layout,
    // or two pages shown from an even page, never moves it
    function keepPlace() {
        if (!placed || book.layoutRevision <= 0) return
        if (!place) place = { chapter: chapter, char: firstChar(chapter, page) }
    }
    // Show the spread (or page) holding page pg of chapter ch
    function show(ch, pg) {
        let g = book.globalPage(Math.max(0, ch), Math.max(0, pg))
        if (spread) g -= g % 2
        const at = book.pageAt(g)
        chapter = at.chapter
        page = at.page
    }
    function goTo(ch, pg, remember) {
        if (book.totalPages <= 0) return
        if (remember && place) book.rememberBefore(place.chapter, place.char)
        show(ch, pg)
        place = { chapter: Math.max(0, ch), char: firstChar(Math.max(0, ch), Math.max(0, pg)) }
        // (The column's list fills in after a new layout: position it on the next turn)
        if (scroll) { const c = place.chapter; Qt.callLater(() => scroller.showChapter(c, 0)) }
        saveWhere()
    }
    function goToPlace(ch, chr, remember, quiet) {
        if (book.totalPages <= 0) return
        if (remember && place) book.rememberBefore(place.chapter, place.char)
        show(ch, book.locate(ch, chr))
        place = { chapter: ch, char: chr }
        if (scroll) Qt.callLater(() => scroller.showChar(ch, chr))
        if (!quiet) saveWhere()
    }
    function turn(dir) {
        if (book.totalPages <= 0) return
        if (scroll) { scroller.flick.contentY = Math.max(0, Math.min(scroller.flick.contentHeight - scroller.flick.height,
                                                                       scroller.flick.contentY + dir * (scroller.flick.height - 60))); return }
        const g = Math.max(0, Math.min(book.totalPages - 1, global + dir * step))
        if (g === global) return
        const at = book.pageAt(g)
        chapter = at.chapter
        page = at.page
        place = { chapter: chapter, char: firstChar(chapter, page) }
        turned += 1
        clearSelection()
        saveWhere()
    }
    function saveWhere() {
        if (!placed || book.status !== "ok" || !place) return
        // Boxes aren't reading: not the place, not progress, never "Done"
        if (unreadable || chapterUnreadable(place.chapter)) return
        book.setWhere(place.chapter, place.char, progress, book.locate(place.chapter, place.char))
    }
    Connections {
        target: book
        function onLayoutChanged() {
            if (!view.placed) {
                // The first layout: where you were, said for a few seconds
                const w = book.where
                view.placed = true
                if (view.startAt) {
                    view.goToPlace(view.startAt.chapter, view.startAt.char || 0, false)
                } else if (w.chapter !== undefined) {
                    view.goToPlace(w.chapter, w.char || 0, false, true)
                    if (view.global > 0) backPill.show(qsTr("Back where you were: page %1, %2").arg(view.global + 1).arg(view.when(w.when)), qsTr("Start of chapter"),
                                                       () => view.goTo(view.chapter, 0, true))
                } else {
                    view.goTo(0, 0, false)
                }
            } else if (view.place) {
                view.goToPlace(view.place.chapter, view.place.char, false, true)
            } else {
                view.goTo(view.chapter, Math.min(view.page, Math.max(0, book.pageCounts[view.chapter] - 1)), false)
            }
            if (view.pendingFind !== "") { view.runSearch(view.pendingFind); view.pendingFind = "" }
        }
        function onSearchFinished(hits, more) {
            view.hits = hits
            view.hitsMore = more
            view.hitIndex = -1
            if (hits.length > 0) view.showHit(view.firstHitFromHere())
        }
    }
    function when(iso) {
        if (!iso) return ""
        const d = new Date(iso)
        const now = new Date()
        const days = Math.round((new Date(now.getFullYear(), now.getMonth(), now.getDate()) - new Date(d.getFullYear(), d.getMonth(), d.getDate())) / 86400000)
        const time = Qt.formatTime(d, "HH:mm")
        if (days === 0) return qsTr("today at %1").arg(time)
        if (days === 1) return qsTr("yesterday at %1").arg(time)
        if (days < 7) return Qt.formatDate(d, "dddd") + " " + time
        return Qt.formatDate(d, "d MMM")
    }

    // ---- reading time (only while someone reads: the window in front, pages turning) ------------
    property int turned: 0
    property int lastTurned: 0
    property real lastActive: Date.now()
    onTurnedChanged: lastActive = Date.now()
    Timer {
        interval: 30000
        repeat: true
        running: book.status === "ok" && view.visible && view.win.active && !view.unreadable
        onTriggered: {
            if (Date.now() - view.lastActive > 180000) return
            book.addReading(30, view.turned - view.lastTurned)
            view.lastTurned = view.turned
        }
    }

    // ---- choosing words -----------------------------------------------------------------------
    property var selection: null               // {chapter, page, from, to, text, words: [i, j]}
    property var selPoint: Qt.point(0, 0)
    function clearSelection() { selection = null; selBar.visible = false }
    function wordAt(words, x, y, nearest) {
        let best = -1, bestD = 1e9
        for (let i = 0; i < words.length; ++i) {
            const w = words[i]
            if (x >= w.x - 1 && x <= w.x + w.w + 1 && y >= w.y - 1 && y <= w.y + w.h + 1) return i
            if (!nearest) continue
            const dy = y < w.y ? w.y - y : (y > w.y + w.h ? y - w.y - w.h : 0)
            const dx = x < w.x ? w.x - x : (x > w.x + w.w ? x - w.x - w.w : 0)
            const d = dy * 4 + dx
            if (d < bestD) { bestD = d; best = i }
        }
        return best
    }
    property point pressPoint: Qt.point(0, 0)
    function dragged(m) { return false }
    function select(ch, pg, words, i, j, done, at) {
        if (i < 0 || j < 0) return
        const text = words.slice(i, j + 1).map((w) => w.t).join(" ")
        selection = { chapter: ch, page: pg, from: words[i].c, to: words[j].c + words[j].n, text: text, words: [i, j] }
        if (done) {
            selPoint = at
            selBar.openAt(at)
        }
    }
    function selectionRects(ch, pg, words) {
        const s = selection
        if (!s || s.chapter !== ch || s.page !== pg) return []
        return lineRects(words, s.from, s.to)
    }
    // Word boxes from character `from` to `to`, joined along each line
    function lineRects(words, from, to) {
        const out = []
        let cur = null
        for (let i = 0; i < words.length; ++i) {
            const w = words[i]
            if (w.c + w.n <= from || w.c >= to) continue
            if (cur && cur.l === w.l) {
                const right = Math.max(cur.x + cur.w, w.x + w.w)
                cur.y = Math.min(cur.y, w.y); cur.h = Math.max(cur.h, w.h)
                cur.w = right - cur.x
            } else {
                if (cur) out.push(cur)
                cur = { x: w.x, y: w.y, w: w.w, h: w.h, l: w.l }
            }
        }
        if (cur) out.push(cur)
        return out
    }

    // ---- highlights and notes -------------------------------------------------------------------
    readonly property var hlHex: ({ yellow: "#FACC15", green: "#4ADE80", blue: "#60A5FA", pink: "#F472B6", purple: "#A78BFA" })
    readonly property var colours: ["yellow", "green", "blue", "pink", "purple"]
    function hlColour(name) { return hlHex[name] || hlHex.yellow }
    // A highlight colour's name, in words (its tip, the screen reader's)
    function colourWord(name) {
        return ({ yellow: qsTr("Yellow"), green: qsTr("Green"), blue: qsTr("Blue"), pink: qsTr("Pink"), purple: qsTr("Purple") })[name] || name
    }
    property int marksRevision: 0
    Connections { target: book; function onMarksChanged() { view.marksRevision++ } }
    function highlightRects(ch, pg, words) {
        if (marksRevision < 0 || words.length === 0) return []
        const first = words[0].c, last = words[words.length - 1].c + words[words.length - 1].n
        const out = []
        for (const m of book.highlights) {
            if (m.chapter !== ch) continue
            const from = Number(m.char), to = from + Number(m.length)
            if (to <= first || from >= last) continue
            for (const r of lineRects(words, from, to)) out.push(Object.assign(r, { colour: m.colour, id: m.id }))
        }
        return out
    }
    function addHighlight(colour, note) {
        const s = selection
        if (!s) return ""
        const id = book.addHighlight(s.chapter, s.from, s.to - s.from, s.text, colour, note || "")
        clearSelection()
        return id
    }
    function markById(id) { return book.highlights.find((m) => m.id === id) }
    function openMark(id, at) {
        clearSelection()
        markBar.markId = id
        markBar.openAt(at)
    }
    function bookmarkedOn(ch, pg) {
        if (marksRevision < 0) return false
        const pages = book.pageCounts
        if (ch >= pages.length) return false
        const from = firstChar(ch, pg)
        const nextPage = pg + 1 < pages[ch] ? firstChar(ch, pg + 1) : 1e15
        return book.bookmarks.some((b) => b.chapter === ch && b.char >= from && b.char < nextPage)
    }
    readonly property bool bookmarkedHere: book.layoutRevision >= 0 && marksRevision >= 0 && (bookmarkedOn(chapter, page) || (spread && bookmarkedOn(book.pageAt(global + 1).chapter, book.pageAt(global + 1).page)))
    function toggleBookmark() {
        const from = firstChar(chapter, page)
        const mine = book.bookmarks.filter((b) => b.chapter === chapter && b.char >= from && b.char < firstChar(chapter, Math.min(page + step, chapterPages - 1)) + (page + step >= chapterPages ? 1e15 : 0))
        if (mine.length > 0) { for (const b of mine) book.removeBookmark(b.id); win.note(qsTr("Bookmark removed")); return }
        book.addBookmark(chapter, from, book.chapterTitle(chapter) + " · " + qsTr("page %1").arg(global + 1))
        win.note(qsTr("Bookmarked"))
    }

    // ---- links --------------------------------------------------------------------------------------
    function followLinkAt(ch, pg, x, y) {
        const links = book.links(ch, pg)
        for (const l of links) {
            if (x < l.x || x > l.x + l.w || y < l.y || y > l.y + l.h) continue
            if (l.uri !== undefined) win.followLink({ kind: "url", url: l.uri })
            else { goTo(l.chapter, l.page, true); backPill.show(qsTr("Followed a link"), qsTr("Back"), () => view.goBack()) }
            return true
        }
        return false
    }
    function goBack() {
        const b = book.before
        if (b.chapter === undefined) return
        book.forgetBefore()
        goToPlace(b.chapter, b.char || 0, false)
    }
    function tapped(item, x) {
        // The outer third of a page turns it
        if (scroll) return
        if (spread) { if (item.leftPage && x < item.width / 3) turn(-1); else if (!item.leftPage && x > item.width * 2 / 3) turn(1) }
        else if (x < item.width / 3) turn(-1)
        else if (x > item.width * 2 / 3) turn(1)
    }

    // ---- search -------------------------------------------------------------------------------------
    property var hits: []
    property bool hitsMore: false
    property int hitIndex: -1
    property string findText: ""
    property string pendingFind: ""
    function runSearch(text) {
        findText = text
        hits = []
        hitIndex = -1
        if (text.trim() === "") return
        if (book.layoutRevision <= 0) { pendingFind = text; return }
        book.search(text)
    }
    function firstHitFromHere() {
        for (let i = 0; i < hits.length; ++i)
            if (hits[i].chapter > chapter || (hits[i].chapter === chapter && hits[i].page >= page)) return i
        return 0
    }
    function showHit(i) {
        if (hits.length === 0) return
        hitIndex = (i + hits.length) % hits.length
        const h = hits[hitIndex]
        goTo(h.chapter, h.page, false)
        if (scroll) Qt.callLater(() => scroller.showChar(h.chapter, h.char))
    }
    function hitRects(ch, pg) {
        const out = []
        for (let i = 0; i < hits.length; ++i) {
            const h = hits[i]
            if (h.chapter !== ch || h.page !== pg) continue
            for (const b of h.boxes) out.push({ x: b.x, y: b.y, w: b.w, h: b.h, current: i === hitIndex })
        }
        return out
    }

    // ---- the side panel (Main shows it): contents, bookmarks, notes, search ---------------------
    property string side: ""
    function openSide(what) { side = side === what ? "" : what }
    // Look: the paper, the type, its size, the lines and margins
    function toggleLook() { if (lookPop.visible) lookPop.close(); else lookPop.open() }

    // ---- what the window asks of a book --------------------------------------------------------
    function copy() {
        if (!selection) return
        Clipboard.copy(selection.text)
        win.note(qsTr("Copied"))
        clearSelection()
    }
    // Escape: the topmost of Look, a note, the chosen words' bar, then the side panel
    function closeTop() {
        if (lookPop.visible) { lookPop.close(); return }
        if (noteEditor.visible) { noteEditor.visible = false; return }
        if (markBar.visible) { markBar.visible = false; return }
        if (selection) { clearSelection(); return }
        side = ""
    }
    function textBigger(d) { BookLibrary.setLook("size", Math.max(12, Math.min(36, typeSize + d))) }

    Component.onCompleted: {
        if (path !== "") {
            book.open(path)
            BookLibrary.noteOpened(path)
        }
    }

    // ---- the bar along the top ---------------------------------------------------------------------
    Item {
        id: header
        width: parent.width
        height: 50
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: view.c.divider }
        Rectangle {
            id: back
            x: 10; anchors.verticalCenter: parent.verticalCenter
            width: backRow.width + 14; height: 28
            radius: view.c.itemRadius
            color: backMouse.containsMouse ? view.c.hover : "transparent"
            Row {
                id: backRow
                anchors.centerIn: parent
                spacing: 2
                PathIcon { lineWidth: Icons.stroke(size); anchors.verticalCenter: parent.verticalCenter; size: 14; path: Icons.leftArrow; color: view.c.accent }
                Text { text: qsTr("Library"); color: view.c.accent; font.family: view.t.font; font.pixelSize: Theme.fs(12) }
            }
            MouseArea { id: backMouse; anchors.fill: parent; hoverEnabled: true; onClicked: view.win.showLibraryNow() }
            HoverTip { target: backMouse; hovered: backMouse.containsMouse; command: "library"; text: qsTr("Library") }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Library")
        }
        // The title, or the search field
        Column {
            visible: view.side !== "search"
            anchors.centerIn: parent
            width: Math.min(parent.width - 2 * tools.width - 60, 460)
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: book.title
                elide: Text.ElideRight
                color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                text: [book.author, book.chapterCount > 0 ? qsTr("Chapter %1 of %2").arg(view.placeChapter + 1).arg(book.chapterCount) : ""].filter((s) => s !== "").join(" · ")
                elide: Text.ElideRight
                color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(10.5)
            }
        }
        Rectangle {
            id: findBox
            visible: view.side === "search"
            anchors.verticalCenter: parent.verticalCenter
            x: back.x + back.width + 16
            width: Math.min(340, parent.width - x - tools.width - 24)
            height: 30
            radius: view.c.fieldRadius
            color: view.c.fieldBg
            border.width: 1
            border.color: findInput.activeFocus ? view.c.accent : view.c.fieldBorder
            PathIcon { lineWidth: Icons.stroke(size); x: 9; anchors.verticalCenter: parent.verticalCenter; size: 14; path: Icons.search; color: view.c.muted }
            TextInput {
                id: findInput
                x: 30; width: parent.width - x - counter.width - 64
                anchors.verticalCenter: parent.verticalCenter
                clip: true
                color: view.c.fieldText; selectionColor: view.c.accent
                font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
                onAccepted: view.runSearch(text)
                Keys.onEscapePressed: view.side = ""
                Accessible.role: Accessible.EditableText
                Accessible.name: qsTr("Search in the book")
            }
            Text {
                id: counter
                anchors.right: arrows.left; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                text: book.searching ? qsTr("Searching…") : view.hits.length > 0 ? qsTr("%1 of %2").arg(view.hitIndex + 1).arg(view.hits.length + (view.hitsMore ? "+" : ""))
                                                       : (view.findText !== "" ? qsTr("Not found") : "")
                color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11)
            }
            Row {
                id: arrows
                anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                ToolButton { icon: Icons.up; tip: qsTr("Previous"); iconSize: 14; width: 24; height: 24; enabled: view.hits.length > 0; onClicked: view.showHit(view.hitIndex - 1) }
                ToolButton { icon: Icons.down; tip: qsTr("Next"); iconSize: 14; width: 24; height: 24; enabled: view.hits.length > 0; onClicked: view.showHit(view.hitIndex + 1) }
            }
            onVisibleChanged: if (visible) { findInput.forceActiveFocus(); findInput.selectAll() }
        }
        Row {
            id: tools
            anchors.right: parent.right; anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            // (the window's commands: its Book menu; the tips are theirs)
            ToolButton { command: "bookContents"; icon: Icons.contents; tip: qsTr("Contents"); on: view.side === "contents" || view.side === "bookmarks"; onClicked: view.win.run(command) }
            ToolButton {
                command: "find"; icon: Icons.search; tip: qsTr("Search in the book"); on: view.side === "search"
                onClicked: { if (view.side === "search") view.side = ""; else view.win.run(command) }
            }
            ToolButton {
                command: "bookmark"; icon: Icons.bookmark; tip: view.bookmarkedHere ? qsTr("Remove the bookmark") : qsTr("Bookmark this page")
                on: view.bookmarkedHere; onClicked: view.win.run(command)
            }
            ToolButton { command: "bookNotes"; icon: Icons.highlighter; tip: qsTr("Highlights and notes"); on: view.side === "notes"; onClicked: view.win.run(command) }
            ToolButton { id: lookButton; property bool upright: true; command: "bookLook"; icon: Icons.aa; tip: qsTr("Look"); on: lookPop.visible; onClicked: view.win.run(command) }
            ToolButton { id: moreButton; icon: Icons.dots; tip: qsTr("More"); onClicked: view.win.bookMenu(moreButton) }
        }
    }

    // ---- the pages ----------------------------------------------------------------------------------
    Item {
        id: pagesArea
        anchors.top: header.bottom; anchors.topMargin: view.scroll ? 0 : 14
        anchors.bottom: footer.top; anchors.bottomMargin: view.scroll ? 0 : 10
        x: view.scroll ? 0 : 22
        width: parent.width - 2 * x
        clip: view.scroll

        // Not open (yet), or not a book that can be read here
        Column {
            anchors.centerIn: parent
            visible: book.status !== "ok" || book.layoutRevision === 0
            width: Math.min(420, parent.width - 40)
            spacing: 10
            FxIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 56; iconId: "book" }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: book.status === "opening" || book.status === "" || (book.status === "ok" && book.layoutRevision === 0) ? qsTr("Opening the book…")
                    : book.status === "drm" ? qsTr("“%1” is locked by the shop that sold it").arg(book.title)
                    : book.error
                color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                visible: book.status === "drm"
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Zirah Reader opens books without DRM only. It won’t try to unlock this one, and it never talks to a book shop.")
                color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }

        // A book mostly in letters with no font here: a note instead of its pages
        Column {
            id: noFonts
            anchors.centerIn: parent
            visible: book.status === "ok" && book.layoutRevision > 0 && view.unreadable && !view.showAnyway
            width: Math.min(460, parent.width - 40)
            spacing: 12
            readonly property string lang: view.languageName(book.meta.language)
            // What the pages would show: boxes where the letters should be
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                Repeater {
                    model: 3
                    Rectangle {
                        width: 34; height: 42
                        radius: view.square ? 0 : 3
                        color: "transparent"
                        border.width: 2.5
                        border.color: view.mono ? view.t.text : view.c.muted
                    }
                }
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: !view.missingCjk ? qsTr("This book’s letters have no font on this computer")
                    : noFonts.lang !== "" ? qsTr("This book is in %1").arg(noFonts.lang)
                    : qsTr("This book is in Chinese, Japanese or Korean")
                color: view.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: view.missingCjk
                      ? qsTr("Its letters need the fonts for Chinese, Japanese and Korean, which aren’t on this computer yet, so its pages would show only boxes. Get them in Control Panel › Language & Region, then open the book again.")
                      : qsTr("Most of its text is in a script no font on this computer has, so its pages would show only boxes.")
                color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Until then these pages don’t count as read.")
                color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 8
                PushButton { text: qsTr("Show the pages anyway"); fontSize: 12; onClicked: view.showAnyway = true }
                PushButton { visible: view.missingCjk; text: qsTr("Open Language & Region"); primary: true; fontSize: 12; onClicked: view.openFonts() }
            }
            Text {
                width: parent.width
                visible: view.fontsError !== ""
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: view.fontsError
                color: view.c.bad; font.family: view.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }

        // Pages, one or two
        Item {
            visible: !view.scroll && book.status === "ok" && book.layoutRevision > 0 && !noFonts.visible
            anchors.horizontalCenter: parent.horizontalCenter
            width: view.spread ? 2 * view.paperW : view.paperW
            height: view.paperH
            BookPage {
                reader: view
                width: view.paperW; height: view.paperH
                chapter: view.chapter; page: view.page
                leftPage: true
            }
            BookPage {
                reader: view
                readonly property var at: view.spread && book.layoutRevision >= 0 ? book.pageAt(view.global + 1) : ({ chapter: -1, page: -1 })
                visible: view.spread
                x: view.paperW
                width: view.paperW; height: view.paperH
                chapter: view.spread && view.global + 1 < book.totalPages ? at.chapter : -1
                page: view.spread && view.global + 1 < book.totalPages ? at.page : -1
                leftPage: false
            }
        }

        // One long column per chapter
        BookScroll {
            id: scroller
            reader: view
            anchors.fill: parent
            visible: view.scroll && book.status === "ok" && book.layoutRevision > 0 && !noFonts.visible
        }

        // Some letters drawn as boxes: said once, along the bottom
        Glass {
            id: boxesBar
            kind: "menu"
            property bool closed: false
            visible: book.status === "ok" && book.layoutRevision > 0 && view.missingShare > 0 && !noFonts.visible && !closed
            z: 25
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 8
            width: Math.min(parent.width - 24, boxesRow.implicitWidth + 24); height: 36
            radius: view.square ? 0 : 18
            Row {
                id: boxesRow
                anchors.centerIn: parent
                spacing: 10
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 10; height: 13; color: "transparent"
                    border.width: 1.5; border.color: view.t.text
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: view.missingCjk ? (view.unreadable ? qsTr("This book’s letters show as boxes: they need the fonts for Chinese, Japanese and Korean.")
                                                             : qsTr("Some letters show as boxes: they need the fonts for Chinese, Japanese and Korean."))
                                          : (view.unreadable ? qsTr("This book’s letters show as boxes: no font on this computer has them.")
                                                             : qsTr("Some letters show as boxes: no font on this computer has them."))
                    color: view.t.text; font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
                Rectangle {
                    visible: view.missingCjk
                    anchors.verticalCenter: parent.verticalCenter
                    width: fontsLink.implicitWidth + 16; height: 24
                    radius: view.square ? 0 : 12
                    color: view.mono ? view.t.text : Qt.rgba(view.c.accent.r, view.c.accent.g, view.c.accent.b, 0.14)
                    Text { id: fontsLink; anchors.centerIn: parent; text: qsTr("Language & Region…"); color: view.mono ? view.t.popSolid : view.c.accent; font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: view.openFonts() }
                    Accessible.role: Accessible.Button
                    Accessible.name: fontsLink.text
                }
                Item {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 14; height: 14
                    PathIcon { anchors.fill: parent; size: 14; lineWidth: Icons.stroke(size); path: Icons.close; color: view.t.text }
                    MouseArea { id: boxesClose; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; onClicked: boxesBar.closed = true }
                    HoverTip { target: boxesClose; hovered: boxesClose.containsMouse; text: qsTr("Close") }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Close")
                }
            }
        }

        // Turning by wheel
        WheelHandler {
            enabled: !view.scroll
            acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
            property real sum: 0
            onWheel: (e) => {
                sum += e.angleDelta.y + e.angleDelta.x
                if (Math.abs(sum) >= 120) { view.turn(sum > 0 ? -1 : 1); sum = 0 }
            }
        }
    }

    // ---- the bar along the bottom: the chapter, the book with every chapter marked, time left --------
    Item {
        id: footer
        anchors.bottom: parent.bottom
        width: parent.width
        height: 36
        visible: book.status === "ok" && book.layoutRevision > 0 && !noFonts.visible   // no "50%" over a note
        readonly property int pps: Math.max(1, Math.round(book.secondsPerPage))
        Text {
            id: chapterLabel
            x: 16; anchors.verticalCenter: parent.verticalCenter
            width: Math.min(220, parent.width * 0.25)
            elide: Text.ElideRight
            text: book.layoutRevision >= 0 ? qsTr("Chapter %1 · %2").arg(view.placeChapter + 1).arg(book.chapterTitle(view.placeChapter)) : ""
            color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(10.5)
        }
        Text {
            id: leftLabel
            anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
            readonly property int minutes: Math.round(Math.max(0, view.chapterPages - view.page - view.step) * footer.pps / 60)
            text: (view.width > 700 ? (minutes <= 0 ? qsTr("Last page of the chapter") : qsTr("%1 min left in chapter").arg(minutes)) + " · " : "")
                  + Math.round(view.progress * 100) + "%"
            color: view.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(10.5)
        }
        Item {
            id: track
            anchors.left: chapterLabel.right; anchors.leftMargin: 18
            anchors.right: leftLabel.left; anchors.rightMargin: 18
            height: parent.height
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width; height: 4
                radius: view.square ? 0 : 2
                color: view.mono ? view.c.bg : Qt.rgba(0.5, 0.5, 0.55, 0.22)
                border.width: view.mono ? 1 : 0
                border.color: view.c.text
                Rectangle {
                    width: parent.width * view.progress; height: parent.height
                    radius: parent.radius
                    color: view.mono ? view.c.text : view.c.accent
                }
            }
            // A tick where each chapter starts
            Repeater {
                model: book.layoutRevision > 0 ? book.chapterCount - 1 : 0
                delegate: Rectangle {
                    required property int index
                    x: track.width * book.globalPage(index + 1, 0) / Math.max(1, book.totalPages)
                    anchors.verticalCenter: parent.verticalCenter
                    width: 1; height: 10
                    color: view.c.muted
                    opacity: 0.6
                }
            }
            Rectangle {
                x: track.width * view.progress - width / 2
                anchors.verticalCenter: parent.verticalCenter
                width: 12; height: 12; radius: view.square ? 0 : 6
                color: view.mono ? view.c.text : view.c.accent
                border.width: 2; border.color: view.c.bg
            }
            MouseArea {
                id: trackMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: (m) => view.goTo(book.pageAt(Math.floor(m.x / track.width * book.totalPages)).chapter,
                                            book.pageAt(Math.floor(m.x / track.width * book.totalPages)).page, true)
                Accessible.role: Accessible.Slider
                Accessible.name: qsTr("Where you are in the book")
            }
            HoverTip { target: track; hovered: trackMouse.containsMouse; text: qsTr("Where you are in the book") }
        }
    }

    // ---- "Back where you were" ------------------------------------------------------------------------
    Glass {
        id: backPill
        kind: "menu"
        visible: false
        z: 30
        anchors.horizontalCenter: parent.horizontalCenter
        y: header.height + 8
        width: pillRow.width + 20; height: 34
        radius: view.square ? 0 : 17
        property var action: null
        function show(text, button, act) { pillText.text = text; pillButton.text = button; action = act; visible = true; pillTimer.restart() }
        Timer { id: pillTimer; interval: 7000; onTriggered: backPill.visible = false }
        Row {
            id: pillRow
            anchors.centerIn: parent
            spacing: 10
            PathIcon { lineWidth: Icons.stroke(size); anchors.verticalCenter: parent.verticalCenter; size: 14; path: Icons.bookmark; color: view.c.accent }
            Text { id: pillText; anchors.verticalCenter: parent.verticalCenter; color: view.t.text; font.family: view.t.font; font.pixelSize: Theme.fs(12) }
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: pillButton.implicitWidth + 16; height: 24
                radius: view.square ? 0 : 12
                color: view.mono ? view.t.text : Qt.rgba(view.c.accent.r, view.c.accent.g, view.c.accent.b, 0.14)
                Text { id: pillButton; anchors.centerIn: parent; color: view.mono ? view.t.popSolid : view.c.accent; font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                MouseArea { anchors.fill: parent; onClicked: { backPill.visible = false; if (backPill.action) backPill.action() } }
                Accessible.role: Accessible.Button
                Accessible.name: pillButton.text
            }
        }
    }

    // ---- chosen words: five colours, a note, copy, find ---------------------------------------------
    component Swatch: Rectangle {
        id: swatch
        property string colourName: "yellow"
        property bool current: false
        signal picked()
        width: 22; height: 22; radius: view.square ? 0 : 11
        color: view.mono ? "#FFFFFF" : view.hlColour(colourName)
        border.width: current ? 2 : (view.mono ? 1 : 0)
        border.color: view.mono ? "#000000" : view.t.text
        Text { visible: view.mono; anchors.centerIn: parent; text: "Ab"; font.pixelSize: 9; font.underline: true; color: "#000000" }
        MouseArea { id: swatchMouse; anchors.fill: parent; hoverEnabled: true; onClicked: parent.picked() }
        HoverTip { target: swatch; hovered: swatchMouse.containsMouse; text: view.colourWord(swatch.colourName) }
        Accessible.role: Accessible.Button
        Accessible.name: view.colourWord(colourName)
    }
    component BarButton: Rectangle {
        id: barButton
        property string icon: ""
        property string label: ""
        property string command: ""      // the window's command it is: its tip names the keys
        signal clicked()
        width: bbRow.width + 14; height: 28
        radius: view.c.itemRadius
        color: bbMouse.containsMouse ? view.t.hover : "transparent"
        Row {
            id: bbRow
            anchors.centerIn: parent
            spacing: 4
            PathIcon { lineWidth: Icons.stroke(size); anchors.verticalCenter: parent.verticalCenter; size: 14; path: parent.parent.icon; color: view.t.text }
            Text { anchors.verticalCenter: parent.verticalCenter; text: parent.parent.label; color: view.t.text; font.family: view.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        MouseArea { id: bbMouse; anchors.fill: parent; hoverEnabled: true; onClicked: parent.clicked() }
        HoverTip { target: barButton; hovered: bbMouse.containsMouse && barButton.command !== ""; command: barButton.command; text: barButton.label }
        Accessible.role: Accessible.Button
        Accessible.name: label
    }
    Glass {
        id: selBar
        kind: "menu"
        visible: false
        z: 40
        width: selRow.width + 16; height: 40
        function openAt(p) {
            x = Math.max(8, Math.min(view.width - width - 8, p.x - width / 2))
            y = Math.max(header.height + 4, p.y - height - 16)
            visible = true
        }
        Row {
            id: selRow
            anchors.centerIn: parent
            spacing: 6
            Repeater {
                model: view.colours
                delegate: Swatch { required property var modelData; anchors.verticalCenter: parent.verticalCenter; colourName: modelData; onPicked: view.addHighlight(modelData, "") }
            }
            Rectangle { width: 1; height: 22; anchors.verticalCenter: parent.verticalCenter; color: view.t.divider }
            BarButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.note; label: qsTr("Note"); onClicked: noteEditor.start("", view.selection ? view.selection.text : "") }
            BarButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.copy; label: qsTr("Copy"); command: "copy"; onClicked: view.copy() }
            BarButton {
                anchors.verticalCenter: parent.verticalCenter; icon: Icons.search; label: qsTr("Find")
                onClicked: { const t = view.selection ? view.selection.text : ""; view.clearSelection(); view.side = "search"; findInput.text = t; view.runSearch(t) }
            }
        }
    }
    // A highlight chosen: its colour, its note, copy, remove
    Glass {
        id: markBar
        kind: "menu"
        visible: false
        z: 40
        property string markId: ""
        readonly property var mark: markId !== "" && view.marksRevision >= 0 ? view.markById(markId) : null
        width: markRow.width + 16; height: 40
        function openAt(p) {
            x = Math.max(8, Math.min(view.width - width - 8, p.x - width / 2))
            y = Math.max(header.height + 4, p.y - height - 16)
            visible = true
        }
        Row {
            id: markRow
            anchors.centerIn: parent
            spacing: 6
            Repeater {
                model: view.colours
                delegate: Swatch {
                    required property var modelData
                    anchors.verticalCenter: parent.verticalCenter
                    colourName: modelData
                    current: markBar.mark !== null && markBar.mark !== undefined && markBar.mark.colour === modelData
                    onPicked: { book.setHighlightColour(markBar.markId, modelData); markBar.visible = false }
                }
            }
            Rectangle { width: 1; height: 22; anchors.verticalCenter: parent.verticalCenter; color: view.t.divider }
            BarButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.note; label: markBar.mark && markBar.mark.note ? qsTr("Edit note") : qsTr("Note")
                        onClicked: { markBar.visible = false; noteEditor.start(markBar.markId, markBar.mark ? markBar.mark.quote : "") } }
            BarButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.copy; label: qsTr("Copy")
                        onClicked: { if (markBar.mark) Clipboard.copy(markBar.mark.quote); markBar.visible = false; view.win.note(qsTr("Copied")) } }
            BarButton { anchors.verticalCenter: parent.verticalCenter; icon: Icons.trash; label: qsTr("Remove")
                        onClicked: { book.removeHighlight(markBar.markId); markBar.visible = false } }
        }
    }
    // A note: the words it's about, what you write, kept with your copy on this computer
    Glass {
        id: noteEditor
        kind: "menu"
        visible: false
        z: 41
        width: 320; height: noteCol.height + 24
        property string markId: ""
        property string quote: ""
        property var sel: null
        function start(id, q) {
            markId = id
            quote = q
            sel = view.selection
            const m = id !== "" ? view.markById(id) : null
            noteText.text = m ? (m.note || "") : ""
            selBar.visible = false
            const p = view.selPoint
            x = Math.max(8, Math.min(view.width - width - 8, (id !== "" ? markBar.x : p.x - width / 2)))
            y = Math.max(header.height + 4, Math.min(view.height - height - 8, (id !== "" ? markBar.y + 44 : p.y + 12)))
            visible = true
            noteText.forceActiveFocus()
        }
        function save() {
            if (markId !== "") book.setNote(markId, noteText.text)
            else if (sel) { view.selection = sel; view.addHighlight("green", noteText.text) }
            visible = false
        }
        Column {
            id: noteCol
            x: 12; y: 12
            width: parent.width - 24
            spacing: 8
            Row {
                width: parent.width
                spacing: 8
                Rectangle { width: 3; height: quoteText.height; color: view.mono ? view.t.text : view.hlHex.green }
                Text {
                    id: quoteText
                    width: parent.width - 11
                    text: "“" + noteEditor.quote + "”"
                    wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
                    color: view.t.muted; font.family: view.t.font; font.pixelSize: Theme.fs(11.5); font.italic: true
                }
            }
            Rectangle {
                width: parent.width; height: 74
                radius: view.c.fieldRadius
                color: view.c.fieldBg
                border.width: 1; border.color: noteText.activeFocus ? view.c.accent : view.c.fieldBorder
                TextEdit {
                    id: noteText
                    anchors.fill: parent; anchors.margins: 8
                    wrapMode: TextEdit.Wrap
                    color: view.c.fieldText; selectionColor: view.c.accent
                    font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
                    Keys.onEscapePressed: noteEditor.visible = false
                    Accessible.role: Accessible.EditableText
                    Accessible.name: qsTr("Note")
                }
            }
            Item {
                width: parent.width; height: 30
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - buttons.width - 8
                    text: qsTr("Kept with your copy, on this computer")
                    wrapMode: Text.Wrap
                    color: view.t.muted; font.family: view.t.font; font.pixelSize: Theme.fs(10)
                }
                Row {
                    id: buttons
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    PushButton { text: qsTr("Cancel"); fontSize: 12; onClicked: noteEditor.visible = false }
                    PushButton { text: qsTr("Save"); primary: true; fontSize: 12; onClicked: noteEditor.save() }
                }
            }
        }
    }

    // ---- Look ------------------------------------------------------------------------------------------
    BookLook {
        id: lookPop
        reader: view
        z: 45
        x: parent.width - width - 10
        y: header.height + 4
    }

    // Tests (--view book-…): what the board's steps show, once the book is laid out
    property string pendingTest: ""
    Connections { target: book; function onLayoutChanged() { if (view.pendingTest !== "") { const k = view.pendingTest; view.pendingTest = ""; Qt.callLater(() => view.test(k)) } } }
    function test(kind) {
        if (book.layoutRevision <= 0) { pendingTest = kind; return }
        if (kind === "look") lookPop.open()
        else if (kind === "contents") side = "contents"
        else if (kind === "notes") side = "notes"
        else if (kind === "search") { side = "search"; findInput.text = "lighthouse"; runSearch("lighthouse") }
        else if (kind === "highlight") {
            const w = book.words(chapter, page + (spread ? 1 : 0))
            if (w.length > 40) {
                const pg = spread ? book.pageAt(global + 1) : { chapter: chapter, page: page }
                select(pg.chapter, pg.page, w, 30, 33, true, Qt.point(view.width * (spread ? 0.72 : 0.5), view.height * 0.6))
            }
        }
    }
}
