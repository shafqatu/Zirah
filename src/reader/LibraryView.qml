import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Reader
import "Icons.js" as Icons

// The library (the board ReaderLibrary): every book in Documents › Books as a
// cover, with the one you're reading on top. Drop books on it to add them;
// a book locked by its shop says why it can't be opened. Recent, PDFs and
// Markdown list documents; Highlights & notes lists everything you marked.
Item {
    id: lib
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property string filter: win.libraryFilter
    property string query: ""
    readonly property bool listMode: win.libraryList     // (the window's: View › Books as a List)
    readonly property var all: BookLibrary.books
    readonly property bool booksFilter: ["all", "reading", "new", "finished"].indexOf(filter) >= 0 || filter.startsWith("folder:")
    readonly property var shown: {
        const q = query.trim().toLowerCase()
        let list = all
        if (filter === "reading") list = list.filter((b) => b.started && !b.finished && !b.locked)
        else if (filter === "new") list = list.filter((b) => !b.started && !b.locked)
        else if (filter === "finished") list = list.filter((b) => b.finished)
        else if (filter.startsWith("folder:")) { const f = filter.slice(7); list = list.filter((b) => b.path.startsWith(f + "/")) }
        if (q !== "") list = list.filter((b) => b.title.toLowerCase().indexOf(q) >= 0 || (b.author || "").toLowerCase().indexOf(q) >= 0)
        return list
    }
    readonly property var current: all.find((b) => b.started && !b.finished && !b.locked && b.lastRead > 0)
    readonly property bool showHero: (filter === "all" || filter === "reading") && current !== undefined && query === ""
    readonly property int pdfCount: all.filter((b) => b.kind === "pdf").length

    function title() {
        if (filter.startsWith("folder:")) return win.fileName(filter.slice(7))
        return ({ all: qsTr("All books"), reading: qsTr("Reading now"), new: qsTr("Not started"), finished: qsTr("Finished"),
                  marks: qsTr("Highlights & notes"), recent: qsTr("Recent"), pdfs: qsTr("PDFs"), markdown: qsTr("Markdown") })[filter] || ""
    }
    // English plurals (Zirah has no translations yet, so %n would read "book(s)")
    function n(count, one, many) { return (count === 1 ? one : many).arg(count) }
    function subtitle() {
        if (filter === "all") return n(all.length, qsTr("%1 book in Documents › Books"), qsTr("%1 books in Documents › Books"))
                                     + (pdfCount > 0 ? " · " + n(pdfCount, qsTr("%1 PDF among them"), qsTr("%1 PDFs among them")) : "")
        if (filter === "reading") return n(shown.length, qsTr("%1 book you’ve started"), qsTr("%1 books you’ve started"))
        if (filter === "new") return n(shown.length, qsTr("%1 book waiting"), qsTr("%1 books waiting"))
        if (filter === "finished") return n(shown.length, qsTr("%1 book read to the end"), qsTr("%1 books read to the end"))
        if (filter === "marks") return n(BookLibrary.marks.length, qsTr("%1 highlight or note, newest first"), qsTr("%1 highlights and notes, newest first"))
        if (filter === "recent") return qsTr("What you opened lately")
        if (filter === "pdfs") return qsTr("PDFs in Documents")
        if (filter === "markdown") return qsTr("Markdown files in Documents")
        return n(shown.length, qsTr("%1 book"), qsTr("%1 books"))
    }
    function hm(min) { return min >= 60 ? qsTr("%1 h %2 min").arg(Math.floor(min / 60)).arg(min % 60) : qsTr("%1 min").arg(min) }
    function leftText(b) {
        if (b.locked) return qsTr("Locked")
        if (b.finished) return qsTr("Done")
        if (!b.started) return qsTr("New")
        return Math.round(b.progress * 100) + "%"
    }

    // ---- the header ------------------------------------------------------------------------------
    Item {
        id: head
        x: 20; y: 16
        width: parent.width - 40; height: 40
        Column {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - tools.width - 16
            Text { width: parent.width; elide: Text.ElideRight   // (cut short beside the search, not under it)
                   text: lib.title(); color: lib.c.text; font.family: lib.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
            Text { width: parent.width; text: lib.subtitle(); elide: Text.ElideRight; color: lib.c.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(11) }
        }
        Row {
            id: tools
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            Rectangle {
                visible: lib.filter !== "marks"
                width: Math.min(210, lib.width * 0.22); height: 30
                radius: lib.c.fieldRadius
                color: lib.c.fieldBg
                border.width: 1; border.color: q.activeFocus ? lib.c.accent : lib.c.fieldBorder
                PathIcon { lineWidth: Icons.stroke(size); x: 9; anchors.verticalCenter: parent.verticalCenter; size: 14; path: Icons.search; color: lib.c.muted }
                TextInput {
                    id: q
                    x: 30; width: parent.width - 38
                    anchors.verticalCenter: parent.verticalCenter
                    clip: true
                    color: lib.c.fieldText; selectionColor: lib.c.accent
                    font.family: lib.t.font; font.pixelSize: Theme.fs(12)
                    onTextChanged: lib.query = text
                    Accessible.role: Accessible.EditableText
                    Accessible.name: qsTr("Search titles and authors")
                }
                Text {
                    // (inside the box in a narrow window: cut short, not under the buttons beside it)
                    x: 30; width: parent.width - 38; elide: Text.ElideRight
                    anchors.verticalCenter: parent.verticalCenter
                    visible: q.text === ""
                    text: lib.booksFilter ? qsTr("Titles and authors") : qsTr("Names")
                    color: lib.c.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Segmented {
                id: viewChoice
                visible: lib.booksFilter
                anchors.verticalCenter: parent.verticalCenter
                // two pictures, in words as tips and for screen readers (View › Books as a List)
                options: [{ icon: Icons.covers, value: false, name: qsTr("Books as Covers"), tip: qsTr("Books as Covers") },
                          { icon: Icons.listView, value: true, name: qsTr("Books as a List"), tip: qsTr("Books as a List") }]
                current: lib.listMode
                onPicked: (v) => lib.win.libraryList = v
            }
            PushButton { property string command: "addBooks"; text: qsTr("Add books…"); primary: true; fontSize: 12; onClicked: lib.win.run(command) }
        }
    }

    // ---- the books --------------------------------------------------------------------------------
    Flickable {
        id: flick
        visible: lib.booksFilter
        anchors.top: head.bottom; anchors.topMargin: 14
        anchors.bottom: parent.bottom
        x: 20; width: parent.width - 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentHeight: body.height + 20
        Column {
            id: body
            width: flick.width
            spacing: 14

            // Continue reading
            Rectangle {
                id: hero
                visible: lib.showHero
                width: parent.width
                height: 128
                radius: lib.c.radius + 4
                readonly property var b: lib.current || ({})
                readonly property var w: b.where || ({})
                color: lib.mono ? "#000000" : Qt.darker(lib.c.accent, lib.t.dark ? 1.9 : 1.7)
                border.width: lib.mono ? 1 : 0; border.color: "#FFFFFF"
                gradient: lib.mono ? null : heroGradient
                Gradient {
                    id: heroGradient
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: Qt.darker(lib.c.accent, lib.t.dark ? 2.2 : 1.9) }
                    GradientStop { position: 1; color: Qt.darker(lib.c.accent, lib.t.dark ? 1.6 : 1.35) }
                }
                BookCover { x: 18; y: 16; width: 64; height: 94; book: hero.b }
                Column {
                    x: 100; y: 16
                    width: parent.width - x - 160
                    spacing: 3
                    Text { text: qsTr("CONTINUE READING"); color: Qt.rgba(1, 1, 1, 0.75); font.family: lib.t.font; font.pixelSize: Theme.fs(9.5); font.letterSpacing: 1.2 }
                    Text { width: parent.width; text: hero.b.title || ""; elide: Text.ElideRight; color: "#FFFFFF"; font.family: "P052"; font.pixelSize: 21 }
                    Text {
                        width: parent.width
                        text: [hero.b.author, hero.w.title ? qsTr("Chapter %1 · %2").arg((hero.w.chapter || 0) + 1).arg(hero.w.title) : "",
                               hero.w.page ? qsTr("page %1 of %2").arg(hero.w.page).arg(hero.w.pages) : ""].filter((s) => s).join(" · ")
                        elide: Text.ElideRight
                        color: Qt.rgba(1, 1, 1, 0.8); font.family: lib.t.font; font.pixelSize: Theme.fs(11)
                    }
                    Item { width: 1; height: 6 }
                    Rectangle {
                        width: parent.width; height: 5; radius: 2.5
                        color: Qt.rgba(1, 1, 1, 0.22)
                        Rectangle { width: parent.width * (hero.b.progress || 0); height: 5; radius: 2.5; color: "#FFFFFF" }
                        Rectangle { x: parent.width * (hero.b.progress || 0) - 6; y: -3.5; width: 12; height: 12; radius: 6; color: "#FFFFFF" }
                    }
                    // How far, and how long is left: those that fit beside Continue (measured apart)
                    Row {
                        id: stats
                        width: parent.width
                        spacing: 16
                        topPadding: 4
                        TextMetrics { id: chapterWords; text: chapterLeft.text; font: chapterLeft.font }
                        TextMetrics { id: bookWords; text: bookLeft.text; font: bookLeft.font }
                        Text { id: readSoFar; text: qsTr("%1% read").arg(Math.round((hero.b.progress || 0) * 100)); color: "#FFFFFF"; font.family: lib.t.font; font.pixelSize: Theme.fs(10.5) }
                        Text {
                            id: chapterLeft
                            visible: hero.w.chapterLeft !== undefined && readSoFar.width + 16 + chapterWords.advanceWidth <= stats.width
                            text: qsTr("%1 min left in this chapter").arg(hero.w.chapterLeft || 0); color: Qt.rgba(1, 1, 1, 0.8); font.family: lib.t.font; font.pixelSize: Theme.fs(10.5)
                        }
                        Text {
                            id: bookLeft
                            visible: hero.w.bookLeft !== undefined
                                     && readSoFar.width + (chapterLeft.visible ? chapterLeft.width + 16 : 0) + 16 + bookWords.advanceWidth <= stats.width
                            text: qsTr("about %1 left in the book").arg(lib.hm(hero.w.bookLeft || 0)); color: Qt.rgba(1, 1, 1, 0.8); font.family: lib.t.font; font.pixelSize: Theme.fs(10.5)
                        }
                    }
                }
                Column {
                    anchors.right: parent.right; anchors.rightMargin: 18
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Rectangle {
                        anchors.right: parent.right
                        width: contRow.width + 24; height: 32
                        radius: lib.c.square ? 0 : 8
                        color: "#FFFFFF"
                        Row {
                            id: contRow
                            anchors.centerIn: parent
                            spacing: 6
                            PathIcon { lineWidth: Icons.stroke(size); anchors.verticalCenter: parent.verticalCenter; size: 14; path: Icons.book; color: lib.mono ? "#000000" : Qt.darker(lib.c.accent, 1.4) }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Continue"); color: lib.mono ? "#000000" : Qt.darker(lib.c.accent, 1.4); font.family: lib.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        }
                        MouseArea { anchors.fill: parent; onClicked: lib.win.openFiles([hero.b.path]) }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Continue reading")
                    }
                    Text {
                        anchors.right: parent.right
                        text: hero.b.lastRead ? qsTr("Where you were: %1").arg(lib.win.whenShort(hero.b.lastRead)) : ""
                        color: Qt.rgba(1, 1, 1, 0.7); font.family: lib.t.font; font.pixelSize: Theme.fs(10)
                    }
                }
            }

            Row {
                width: parent.width
                spacing: 8
                Text { id: sortHead; text: lib.filter === "all" ? qsTr("All books") : lib.title(); color: lib.c.text; font.family: lib.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Text { anchors.baseline: parent.children[0].baseline; width: Math.max(0, Math.min(implicitWidth, parent.width - sortHead.width - 8)); elide: Text.ElideRight
                       text: qsTr("by when you last read them"); color: lib.c.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(11) }
            }

            // Covers
            Flow {
                id: grid
                visible: !lib.listMode
                width: parent.width
                spacing: 16
                readonly property int per: Math.max(2, Math.floor((width + spacing) / (104 + spacing)))
                readonly property real cellW: (width - (per - 1) * spacing) / per
                Repeater {
                    model: lib.shown
                    delegate: Item {
                        id: cell
                        required property var modelData
                        readonly property bool picked: lib.win.selectedBook === modelData.path
                        width: grid.cellW
                        height: coverItem.height + 42
                        Rectangle {
                            visible: cell.picked
                            x: coverItem.x - 4; y: -4; width: coverItem.width + 8; height: coverItem.height + 8
                            radius: lib.c.square ? 0 : 7
                            color: "transparent"
                            border.width: 2; border.color: lib.c.accent
                        }
                        BookCover {
                            id: coverItem
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: Math.min(cell.width, 104); height: width * 1.45
                            book: cell.modelData
                        }
                        Text {
                            anchors.top: coverItem.bottom; anchors.topMargin: 7
                            width: parent.width
                            text: cell.modelData.title
                            elide: Text.ElideRight
                            color: lib.c.text; font.family: lib.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium
                        }
                        Item {
                            anchors.top: coverItem.bottom; anchors.topMargin: 23
                            width: parent.width; height: 14
                            Text {
                                width: parent.width - state.width - 4
                                text: cell.modelData.author
                                elide: Text.ElideRight
                                color: lib.c.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(10)
                            }
                            Row {
                                id: state
                                anchors.right: parent.right
                                spacing: 3
                                ProgressRing { visible: cell.modelData.started && !cell.modelData.finished && !cell.modelData.locked; anchors.verticalCenter: parent.verticalCenter; value: cell.modelData.progress }
                                PathIcon { lineWidth: Icons.stroke(size); visible: cell.modelData.finished; anchors.verticalCenter: parent.verticalCenter; size: 11; path: Icons.check; color: lib.c.ok }
                                Rectangle {
                                    visible: !cell.modelData.started && !cell.modelData.locked
                                    width: newText.implicitWidth + 8; height: 14; radius: lib.c.square ? 0 : 7
                                    color: lib.mono ? "transparent" : Qt.rgba(lib.c.accent.r, lib.c.accent.g, lib.c.accent.b, 0.14)
                                    border.width: lib.mono ? 1 : 0; border.color: lib.c.text
                                    Text { id: newText; anchors.centerIn: parent; text: qsTr("New"); color: lib.mono ? lib.c.text : lib.c.accent; font.family: lib.t.font; font.pixelSize: Theme.fs(9); font.weight: Font.DemiBold }
                                }
                                Text {
                                    visible: (cell.modelData.started && !cell.modelData.finished) || cell.modelData.finished || cell.modelData.locked
                                    text: lib.leftText(cell.modelData)
                                    color: cell.modelData.finished ? lib.c.ok : lib.c.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(10)
                                }
                            }
                        }
                        MouseArea {
                            anchors.fill: parent
                            onClicked: lib.win.pickBook(cell.modelData)
                            onDoubleClicked: lib.win.openBook(cell.modelData)
                        }
                        Accessible.role: Accessible.ListItem
                        Accessible.name: modelData.title + ", " + modelData.author + ", " + lib.leftText(modelData)
                    }
                }
            }

            // Rows
            Column {
                visible: lib.listMode
                width: parent.width
                Repeater {
                    model: lib.shown
                    delegate: Rectangle {
                        id: row
                        required property var modelData
                        width: parent.width; height: 58
                        radius: lib.c.itemRadius
                        color: lib.win.selectedBook === modelData.path ? lib.t.cSelBg : (rm.containsMouse ? lib.c.hover : "transparent")
                        BookCover { x: 6; anchors.verticalCenter: parent.verticalCenter; width: 32; height: 46; book: row.modelData }
                        Column {
                            x: 50; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width * 0.45
                            Text { width: parent.width; text: row.modelData.title; elide: Text.ElideRight; color: lib.c.text; font.family: lib.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
                            Text { width: parent.width; text: row.modelData.author; elide: Text.ElideRight; color: lib.c.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                        Rectangle {
                            x: parent.width * 0.55; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width * 0.2; height: 4; radius: 2
                            color: lib.c.divider
                            Rectangle { width: parent.width * (row.modelData.progress || 0); height: 4; radius: 2; color: lib.c.accent }
                        }
                        Text {
                            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                            text: lib.leftText(row.modelData)
                            color: lib.c.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(10.5)
                        }
                        MouseArea { id: rm; anchors.fill: parent; hoverEnabled: true; onClicked: lib.win.pickBook(row.modelData); onDoubleClicked: lib.win.openBook(row.modelData) }
                    }
                }
            }

            // Nothing yet
            Column {
                visible: lib.shown.length === 0
                width: parent.width
                topPadding: 40
                spacing: 10
                // Empty library: Reader's own picture; a search or a list with nothing in it: its tile
                Item {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 64; height: 64
                    readonly property bool searching: lib.all.length > 0 && lib.query !== ""
                    FxIcon { id: emptyShelf; visible: lib.all.length === 0; anchors.fill: parent; size: 64; iconId: "reader" }
                    IconTile {
                        visible: lib.all.length > 0 || !emptyShelf.available
                        anchors.fill: parent; size: 64
                        path: parent.searching ? Icons.search : Icons.library
                        fg: parent.searching ? "#475569" : "#4F46E5"
                        bg: parent.searching ? "#F1F5F9" : "#E0E7FF"
                    }
                }
                Text {
                    width: parent.width
                    horizontalAlignment: Text.AlignHCenter
                    text: lib.all.length === 0 ? qsTr("Your books, as covers") : (lib.query !== "" ? qsTr("No book matches “%1”").arg(lib.query) : qsTr("No books here"))
                    color: lib.c.text; font.family: lib.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    visible: lib.all.length === 0
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: qsTr("Put EPUB books and PDFs in Documents › Books, or drop them here. Books without DRM open here; a book's highlights and notes stay on this computer.")
                    color: lib.c.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Row {
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 8
                    PushButton { property string command: "addBooks"; text: qsTr("Add books…"); primary: true; onClicked: lib.win.run(command) }
                    PushButton { text: qsTr("Open a document…"); onClicked: lib.win.run("open") }
                }
            }
        }
        ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
    }

    // ---- documents: Recent, PDFs, Markdown -------------------------------------------------------------
    ListView {
        id: docs
        visible: lib.filter === "recent" || lib.filter === "pdfs" || lib.filter === "markdown"
        anchors.top: head.bottom; anchors.topMargin: 14
        anchors.bottom: parent.bottom
        x: 14; width: parent.width - 28
        clip: true
        model: {
            const q = lib.query.trim().toLowerCase()
            let l = lib.filter === "recent" ? BookLibrary.recent : BookLibrary.documents.filter((d) => d.kind === (lib.filter === "pdfs" ? "pdf" : "markdown"))
            if (q !== "") l = l.filter((d) => d.name.toLowerCase().indexOf(q) >= 0)
            return l
        }
        delegate: Rectangle {
            required property var modelData
            width: docs.width; height: 46
            radius: lib.c.itemRadius
            color: dm.containsMouse ? lib.c.hover : "transparent"
            IconTile {
                x: 8; anchors.verticalCenter: parent.verticalCenter
                size: 30
                path: parent.modelData.kind === "markdown" ? Icons.markdown : parent.modelData.kind === "epub" ? Icons.book : Icons.doc
                fg: parent.modelData.kind === "markdown" ? "#0F766E" : "#DC2626"
                bg: parent.modelData.kind === "markdown" ? "#CCFBF1" : "#FEE2E2"
            }
            Column {
                x: 48; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 180
                Text { width: parent.width; text: parent.parent.modelData.name; elide: Text.ElideMiddle; color: lib.c.text; font.family: lib.t.font; font.pixelSize: Theme.fs(12) }
                Text { width: parent.width; text: PdfApp.displayPath(parent.parent.modelData.folder); elide: Text.ElideMiddle; color: lib.c.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(10.5) }
            }
            Text {
                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                text: lib.win.whenShort(parent.modelData.modified)
                color: lib.c.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(10.5)
            }
            MouseArea { id: dm; anchors.fill: parent; hoverEnabled: true; onClicked: lib.win.openFiles([parent.modelData.path]) }
            Accessible.role: Accessible.ListItem
            Accessible.name: modelData.name
        }
        Column {
            anchors.centerIn: parent
            visible: docs.count === 0
            spacing: 10
            IconTile { anchors.horizontalCenter: parent.horizontalCenter; size: 56; path: Icons.doc; fg: "#DC2626"; bg: "#FEE2E2" }
            Text {
                anchors.horizontalCenter: parent.horizontalCenter
                text: lib.filter === "recent" ? qsTr("Nothing opened yet") : qsTr("None in Documents")
                color: lib.c.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
        ScrollBar { flickable: docs; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
    }

    // ---- Highlights & notes, from every book --------------------------------------------------------------
    ListView {
        id: marks
        visible: lib.filter === "marks"
        anchors.top: head.bottom; anchors.topMargin: 14
        anchors.bottom: parent.bottom
        x: 20; width: Math.min(parent.width - 40, 720)
        clip: true
        spacing: 8
        model: BookLibrary.marks
        delegate: Rectangle {
            id: mk
            required property var modelData
            width: marks.width; height: mkCol.height + 18
            radius: lib.c.radius
            color: lib.c.card; border.width: 1; border.color: lib.c.cardBorder
            Rectangle { width: 3; height: parent.height; radius: 1; color: lib.mono ? lib.c.text : ({ yellow: "#FACC15", green: "#4ADE80", blue: "#60A5FA", pink: "#F472B6", purple: "#A78BFA" })[mk.modelData.colour] || "#FACC15" }
            Column {
                id: mkCol
                x: 14; y: 9
                width: parent.width - 24
                spacing: 4
                Text { width: parent.width; text: "“" + mk.modelData.quote + "”"; wrapMode: Text.Wrap; color: lib.c.text; font.family: "P052"; font.pixelSize: 14 }
                Text { visible: (mk.modelData.note || "") !== ""; width: parent.width; text: mk.modelData.note || ""; wrapMode: Text.Wrap; color: lib.c.text; font.family: lib.t.font; font.pixelSize: Theme.fs(12) }
                Text { width: parent.width; text: mk.modelData.title + " · " + qsTr("Chapter %1").arg(mk.modelData.chapter + 1); elide: Text.ElideRight; color: lib.c.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(10.5) }
            }
            MouseArea { anchors.fill: parent; onClicked: lib.win.openBookAt(mk.modelData.path, mk.modelData.chapter, Number(mk.modelData.char)) }
        }
        Text {
            anchors.centerIn: parent
            visible: marks.count === 0
            width: parent.width - 40
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("Highlights and notes you make in your books gather here.")
            color: lib.c.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }

    // ---- dropping books on the library ---------------------------------------------------------------
    property int dropping: 0
    DropArea {
        anchors.fill: parent
        keys: ["text/uri-list"]
        onEntered: (drag) => {
            const n = (drag.urls || []).filter((u) => BookLibrary.isBookFile(PdfApp.localPath(u.toString()))).length
            lib.dropping = n
            if (n === 0) drag.accepted = false
        }
        onExited: lib.dropping = 0
        onDropped: (drop) => {
            const paths = drop.urls.map((u) => PdfApp.localPath(u.toString())).filter((p) => BookLibrary.isBookFile(p))
            lib.dropping = 0
            if (paths.length === 0) return
            drop.accept(Qt.CopyAction)
            BookLibrary.addBooks(paths)
        }
    }
    Rectangle {
        visible: lib.dropping > 0
        anchors.fill: parent; anchors.margins: 10
        radius: lib.c.radius + 4
        color: lib.mono ? Qt.rgba(1, 1, 1, 0.9) : Qt.rgba(lib.c.accent.r, lib.c.accent.g, lib.c.accent.b, 0.08)
        border.width: 2; border.color: lib.c.accent
        Column {
            anchors.centerIn: parent
            width: Math.min(420, parent.width - 40)
            spacing: 8
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 46; height: 46; radius: lib.c.square ? 0 : 23
                color: lib.mono ? "#000000" : lib.c.accent
                PathIcon { lineWidth: Icons.stroke(size); anchors.centerIn: parent; size: 22; path: Icons.drop; color: "#FFFFFF" }
            }
            Text { anchors.horizontalCenter: parent.horizontalCenter; text: lib.n(lib.dropping, qsTr("Drop to add %1 book"), qsTr("Drop to add %1 books")); color: lib.c.text; font.family: lib.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("They’re copied into Documents › Books. Covers, titles and chapters are read by Zirah’s safe book reader, one book at a time, with no internet.")
                color: lib.c.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }
    // What happened to each book added
    property var addingItems: []
    Connections { target: BookLibrary; function onAdding(items) { lib.addingItems = items; addingTimer.restart() } }
    Timer { id: addingTimer; interval: 12000; onTriggered: if (!lib.addingItems.some((i) => i.status === "reading")) lib.addingItems = [] }
    Glass {
        kind: "menu"
        visible: lib.addingItems.length > 0
        z: 20
        anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 14
        width: 290; height: addCol.height + 20
        Column {
            id: addCol
            x: 12; y: 10
            width: parent.width - 24
            spacing: 6
            Item {
                width: parent.width; height: 18
                Text { text: qsTr("Adding to your library"); color: lib.t.text; font.family: lib.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Item {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    width: 14; height: 14
                    PathIcon { anchors.fill: parent; size: 14; lineWidth: Icons.stroke(size); path: Icons.close; color: lib.t.muted }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Close")
                    MouseArea { id: addingClose; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; onClicked: lib.addingItems = [] }
                    HoverTip { target: addingClose; hovered: addingClose.containsMouse; text: qsTr("Close") }
                }
            }
            Repeater {
                model: lib.addingItems
                delegate: Row {
                    required property var modelData
                    width: addCol.width
                    spacing: 8
                    Rectangle {
                        width: 16; height: 16; radius: 8
                        anchors.verticalCenter: parent.verticalCenter
                        color: modelData.status === "added" ? lib.c.ok : modelData.status === "locked" ? "#F59E0B" : modelData.status === "failed" ? lib.c.bad : lib.c.accent
                        PathIcon {
                            lineWidth: Icons.stroke(size)
                            anchors.centerIn: parent; size: 11; color: "#FFFFFF"
                            path: parent.parent.modelData.status === "added" ? Icons.check : parent.parent.modelData.status === "locked" ? Icons.lock
                                : parent.parent.modelData.status === "failed" ? Icons.close : Icons.book
                        }
                    }
                    Column {
                        width: parent.width - 24
                        Text { width: parent.width; text: parent.parent.modelData.title || parent.parent.modelData.name; elide: Text.ElideRight; color: lib.t.text; font.family: lib.t.font; font.pixelSize: Theme.fs(11.5) }
                        Text {
                            width: parent.width
                            wrapMode: Text.Wrap
                            readonly property var m: parent.parent.modelData
                            text: m.status === "added" ? (m.kind === "pdf" ? lib.n(m.pages || 0, qsTr("Added · %1 page"), qsTr("Added · %1 pages")) : lib.n(m.chapters || 0, qsTr("Added · cover and %1 chapter read"), qsTr("Added · cover and %1 chapters read")))
                                : m.status === "locked" ? qsTr("Locked by its shop (DRM), not opened here.")
                                : m.status === "failed" ? (m.detail || qsTr("It isn’t a book Zirah Reader can read."))
                                : (m.kind === "pdf" ? qsTr("Reading its first page for the cover…") : qsTr("Reading its cover and chapters…"))
                            color: m.status === "locked" ? "#B45309" : lib.t.muted; font.family: lib.t.font; font.pixelSize: Theme.fs(10)
                        }
                    }
                }
            }
        }
    }

    component ProgressRing: Canvas {
        property real value: 0
        width: 11; height: 11
        onValueChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.lineWidth = 2
            ctx.strokeStyle = String(Qt.rgba(lib.c.muted.r, lib.c.muted.g, lib.c.muted.b, 0.35))
            ctx.beginPath(); ctx.arc(5.5, 5.5, 4.3, 0, Math.PI * 2); ctx.stroke()
            ctx.strokeStyle = String(lib.c.accent)
            ctx.beginPath(); ctx.arc(5.5, 5.5, 4.3, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * value); ctx.stroke()
        }
    }
}
