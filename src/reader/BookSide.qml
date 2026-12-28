import QtQuick
import Zirah.Ui
import Zirah.Reader
import "Icons.js" as Icons

// The book's side panel: Contents (chapters read are ticked, and how long each
// takes at your pace), Bookmarks, Notes (every highlight in book order, a
// small chart of where they cluster, Export as Markdown), and Search (every
// place a word appears, chapter by chapter, with a strip showing where in the
// book they are).
Rectangle {
    id: side
    required property var win
    readonly property var view: win.bookView
    readonly property var book: view ? view.doc : null
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property string mode: view ? view.side : ""
    implicitWidth: 262
    color: "transparent"
    Accessible.role: Accessible.Pane
    Accessible.name: mode === "search" ? qsTr("Search in the book") : qsTr("Contents, bookmarks and notes")

    readonly property int pps: book ? Math.max(1, Math.round(book.secondsPerPage)) : 60
    function minutes(pages) { return Math.max(1, Math.round(pages * pps / 60)) }
    function hm(min) { return min >= 60 ? qsTr("%1 h %2 min").arg(Math.floor(min / 60)).arg(min % 60) : qsTr("%1 min").arg(min) }

    Segmented {
        id: tabs
        visible: side.mode !== "search"
        anchors.horizontalCenter: parent.horizontalCenter
        y: 10
        options: [{ label: qsTr("Contents"), value: "contents" }, { label: qsTr("Bookmarks"), value: "bookmarks" }, { label: qsTr("Notes"), value: "notes" }]
        current: side.mode
        onPicked: (v) => side.view.side = v
    }

    // ---- Contents ---------------------------------------------------------------------------------
    ListView {
        id: chapters
        visible: side.mode === "contents"
        anchors.fill: parent
        anchors.topMargin: tabs.height + 18
        anchors.bottomMargin: 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: side.book && side.book.layoutRevision > 0 ? side.book.chapterCount : 0
        delegate: Rectangle {
            id: ch
            required property int index
            readonly property bool here: side.view.placeChapter === index
            readonly property bool done: index < side.view.placeChapter
            readonly property int pages: side.book.pageCounts[index] || 0
            width: chapters.width - 12; x: 6
            height: 30
            radius: side.c.itemRadius
            color: here ? side.t.cSelBg : (cm.containsMouse ? side.t.sideHover : "transparent")
            opacity: done ? 0.75 : 1
            Text {
                id: num
                x: 8; anchors.verticalCenter: parent.verticalCenter
                width: 18
                text: ch.index + 1
                color: ch.here ? side.t.cSelText : side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10.5)
            }
            Text {
                anchors.left: num.right; anchors.leftMargin: 4
                anchors.right: right.left; anchors.rightMargin: 6
                anchors.verticalCenter: parent.verticalCenter
                text: side.book.layoutRevision >= 0 ? side.book.chapterTitle(ch.index) : ""
                elide: Text.ElideRight
                color: ch.here ? side.t.cSelText : side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(11.5)
                font.weight: ch.here ? Font.DemiBold : Font.Normal
            }
            Item {
                id: right
                anchors.right: parent.right; anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                width: Math.max(14, minText.implicitWidth); height: 16
                PathIcon { lineWidth: Icons.stroke(size); visible: ch.done; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; size: 13; path: Icons.check; color: side.c.ok }
                Text {
                    id: minText
                    visible: !ch.done
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    text: ch.here ? qsTr("%1 min left").arg(side.minutes(Math.max(0, ch.pages - side.view.page - side.view.step)))
                                  : qsTr("%1 min").arg(side.minutes(ch.pages))
                    color: ch.here ? side.t.cSelText : side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10)
                }
            }
            // How far into the chapter you are
            Rectangle {
                visible: ch.here && ch.pages > 0
                x: 30; anchors.bottom: parent.bottom; anchors.bottomMargin: 3
                width: parent.width - 40; height: 2
                color: side.c.mono ? "transparent" : Qt.rgba(1, 1, 1, 0.35)
                Rectangle { width: parent.width * Math.min(1, (side.view.page + side.view.step) / Math.max(1, ch.pages)); height: 2; color: side.c.mono ? side.t.cSelText : side.c.accent }
            }
            MouseArea { id: cm; anchors.fill: parent; hoverEnabled: true; onClicked: side.view.goTo(ch.index, 0, true) }
            Accessible.role: Accessible.ListItem
            Accessible.name: side.book.chapterTitle(index)
        }
        ScrollBar { flickable: chapters; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
    }
    Item {
        visible: side.mode === "contents" && side.book !== null
        anchors.bottom: parent.bottom
        width: parent.width; height: 36
        Rectangle { width: parent.width; height: 1; color: side.c.divider }
        Text {
            x: 12; anchors.verticalCenter: parent.verticalCenter
            text: side.book ? qsTr("Book %1% read").arg(Math.round(side.view.progress * 100)) : ""
            color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10.5)
        }
        Text {
            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
            text: side.book ? qsTr("%1 left").arg(side.hm(side.minutes(Math.max(0, side.book.totalPages - side.view.global - side.view.step)))) : ""
            color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10.5)
        }
    }

    // ---- Bookmarks ---------------------------------------------------------------------------------
    ListView {
        id: marksList
        visible: side.mode === "bookmarks"
        anchors.fill: parent
        anchors.topMargin: tabs.height + 18
        clip: true
        spacing: 4
        model: side.book && side.view.marksRevision >= 0 ? side.book.bookmarks : []
        delegate: Rectangle {
            required property var modelData
            width: marksList.width - 12; x: 6; height: 44
            radius: side.c.itemRadius
            color: bm.containsMouse ? side.t.sideHover : "transparent"
            PathIcon { lineWidth: Icons.stroke(size); x: 8; anchors.verticalCenter: parent.verticalCenter; size: 14; path: Icons.bookmark; color: side.c.mono ? side.t.sideText : "#F59E0B" }
            Column {
                x: 30; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 60
                Text { width: parent.width; text: parent.parent.modelData.label; elide: Text.ElideRight; color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(11.5) }
                Text { width: parent.width; text: side.view.when(parent.parent.modelData.created); color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10) }
            }
            ToolButton {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                width: 26; height: 26; iconSize: 13; icon: Icons.close; tip: qsTr("Remove the bookmark")
                onClicked: side.book.removeBookmark(parent.modelData.id)
            }
            MouseArea { id: bm; anchors.fill: parent; anchors.rightMargin: 30; hoverEnabled: true; onClicked: side.view.goToPlace(parent.modelData.chapter, parent.modelData.char, true) }
        }
        Column {
            anchors.centerIn: parent
            width: parent.width - 32
            visible: marksList.count === 0
            spacing: 10
            IconTile { anchors.horizontalCenter: parent.horizontalCenter; size: 48; path: Icons.bookmark; fg: "#D97706"; bg: "#FEF3C7" }
            Text {
                width: parent.width
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("No bookmarks yet. The ribbon at the top marks a page.")
                color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }

    // ---- Notes -----------------------------------------------------------------------------------------
    Item {
        id: notes
        visible: side.mode === "notes"
        anchors.fill: parent
        anchors.topMargin: tabs.height + 18
        property string colour: ""
        readonly property var all: side.book && side.view.marksRevision >= 0 ? side.book.highlights.slice().sort((a, b) => a.chapter - b.chapter || a.char - b.char) : []
        readonly property var shown: colour === "" ? all : all.filter((m) => m.colour === colour)
        // Highlights by chapter
        Column {
            id: chart
            x: 12; width: parent.width - 24
            spacing: 4
            Item {
                width: parent.width; height: 14
                Text { text: qsTr("Highlights by chapter"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                Text {
                    anchors.right: parent.right
                    text: qsTr("%1 · %2 notes").arg(notes.all.length).arg(notes.all.filter((m) => (m.note || "").trim() !== "").length)
                    color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10)
                }
            }
            Row {
                id: bars
                width: parent.width; height: 34
                spacing: 2
                readonly property int n: side.book ? Math.max(1, side.book.chapterCount) : 1
                readonly property var counts: {
                    const out = new Array(n).fill(0)
                    for (const m of notes.all) if (m.chapter < n) out[m.chapter]++
                    return out
                }
                readonly property int most: Math.max(1, ...counts)
                Repeater {
                    model: bars.n
                    delegate: Rectangle {
                        required property int index
                        anchors.bottom: parent.bottom
                        width: (bars.width - (bars.n - 1) * 2) / bars.n
                        height: bars.counts[index] ? 6 + bars.counts[index] / bars.most * 26 : 2
                        radius: side.c.square ? 0 : 2
                        color: bars.counts[index] === 0 ? side.c.divider : (index === side.view.chapter ? side.c.accent : Qt.rgba(side.c.accent.r, side.c.accent.g, side.c.accent.b, 0.45))
                    }
                }
            }
            Item {
                width: parent.width; height: 12
                Text { text: qsTr("Ch. 1"); color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(9) }
                Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("you are here: %1").arg(side.view.chapter + 1); color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(9) }
                Text { anchors.right: parent.right; text: bars.n; color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(9) }
            }
            // The five colours, to show one
            Row {
                spacing: 6
                topPadding: 4
                Rectangle {
                    width: allText.implicitWidth + 12; height: 20; radius: side.c.square ? 0 : 10
                    color: notes.colour === "" ? side.c.accent : "transparent"
                    border.width: 1; border.color: side.c.divider
                    Text { id: allText; anchors.centerIn: parent; text: qsTr("All"); color: notes.colour === "" ? side.t.onAccent : side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(10) }
                    MouseArea { anchors.fill: parent; onClicked: notes.colour = "" }
                }
                Repeater {
                    model: side.view.colours
                    delegate: Rectangle {
                        id: colourDot
                        required property var modelData
                        width: 18; height: 18; radius: side.c.square ? 0 : 9
                        color: side.c.mono ? "#FFFFFF" : side.view.hlColour(modelData)
                        border.width: notes.colour === modelData ? 2 : (side.c.mono ? 1 : 0)
                        border.color: side.t.sideText
                        MouseArea { id: colourMouse; anchors.fill: parent; hoverEnabled: true; onClicked: notes.colour = notes.colour === parent.modelData ? "" : parent.modelData }
                        HoverTip { target: colourDot; hovered: colourMouse.containsMouse; text: side.view.colourWord(colourDot.modelData) }
                        Accessible.role: Accessible.Button
                        Accessible.name: side.view.colourWord(modelData)
                    }
                }
            }
        }
        ListView {
            id: noteList
            anchors.top: chart.bottom; anchors.topMargin: 10
            anchors.bottom: exportRow.top; anchors.bottomMargin: 6
            width: parent.width
            clip: true
            spacing: 6
            model: notes.shown
            delegate: Rectangle {
                id: card
                required property var modelData
                width: noteList.width - 20; x: 10
                height: cardCol.height + 14
                radius: side.c.radius
                color: side.c.card
                border.width: 1
                border.color: side.c.cardBorder
                Rectangle {
                    x: 0; y: 0; width: 3; height: parent.height; radius: 1
                    color: side.c.mono ? side.t.sideText : side.view.hlColour(card.modelData.colour)
                }
                Column {
                    id: cardCol
                    x: 12; y: 7
                    width: parent.width - 20
                    spacing: 4
                    Text {
                        width: parent.width
                        text: "“" + card.modelData.quote + "”"
                        wrapMode: Text.Wrap; maximumLineCount: 4; elide: Text.ElideRight
                        color: side.c.text; font.family: "P052"; font.pixelSize: 12
                    }
                    Row {
                        visible: (card.modelData.note || "").trim() !== ""
                        width: parent.width
                        spacing: 5
                        PathIcon { lineWidth: Icons.stroke(size); size: 12; path: Icons.note; color: side.c.muted }
                        Text { width: parent.width - 17; text: card.modelData.note || ""; wrapMode: Text.Wrap; color: side.c.text; font.family: side.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    Text {
                        width: parent.width
                        text: qsTr("Chapter %1").arg(card.modelData.chapter + 1) + " · " + side.view.when(card.modelData.created)
                        color: side.c.muted; font.family: side.t.font; font.pixelSize: Theme.fs(9.5)
                    }
                }
                MouseArea { anchors.fill: parent; onClicked: side.view.goToPlace(card.modelData.chapter, Number(card.modelData.char), true) }
            }
            Text {
                anchors.centerIn: parent
                width: parent.width - 32
                visible: noteList.count === 0
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: qsTr("Choose words on a page to highlight them in five colours, or add a note. They’re kept with your copy on this computer; the book never changes.")
                color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11.5)
            }
            ScrollBar { flickable: noteList; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
        }
        Item {
            id: exportRow
            anchors.bottom: parent.bottom
            width: parent.width; height: 40
            Rectangle {
                anchors.centerIn: parent
                width: parent.width - 20; height: 28
                radius: side.c.itemRadius
                color: em.containsMouse ? side.t.sideHover : side.c.card
                border.width: 1; border.color: side.c.cardBorder
                Row {
                    anchors.centerIn: parent
                    spacing: 6
                    PathIcon { lineWidth: Icons.stroke(size); anchors.verticalCenter: parent.verticalCenter; size: 13; path: Icons.exportFile; color: side.c.text }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Export as Markdown…"); color: side.c.text; font.family: side.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                MouseArea { id: em; anchors.fill: parent; hoverEnabled: true; onClicked: side.win.exportBookNotes() }
            }
        }
    }

    // ---- Search ----------------------------------------------------------------------------------------
    Item {
        id: search
        visible: side.mode === "search"
        anchors.fill: parent
        readonly property var hits: side.view ? side.view.hits : []
        readonly property var groups: {
            const out = []
            for (let i = 0; i < hits.length; ++i) {
                const h = hits[i]
                if (out.length === 0 || out[out.length - 1].chapter !== h.chapter) out.push({ chapter: h.chapter, items: [] })
                out[out.length - 1].items.push(Object.assign({ index: i }, h))
            }
            return out
        }
        Column {
            id: searchHead
            x: 12; y: 12
            width: parent.width - 24
            spacing: 6
            Text {
                width: parent.width
                text: side.view && side.view.findText !== "" ? qsTr("%1 found in %2 chapters").arg(search.hits.length + (side.view.hitsMore ? "+" : "")).arg(search.groups.length)
                                                             : qsTr("Search in the book")
                color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width
                visible: side.view && side.view.findText !== ""
                text: qsTr("“%1”, whole words, any case").arg(side.view ? side.view.findText : "")
                elide: Text.ElideRight
                color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10.5)
            }
            // Where it appears in the book
            Rectangle {
                visible: search.hits.length > 0
                width: parent.width; height: 54
                radius: side.c.radius
                color: side.c.card; border.width: 1; border.color: side.c.cardBorder
                Text { x: 8; y: 6; text: qsTr("Where it appears in the book"); color: side.c.text; font.family: side.t.font; font.pixelSize: Theme.fs(10) }
                Item {
                    id: strip
                    x: 8; y: 22; width: parent.width - 16; height: 18
                    Rectangle { width: parent.width; height: 6; anchors.verticalCenter: parent.verticalCenter; color: side.c.divider; radius: 3 }
                    Repeater {
                        model: search.hits
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            readonly property bool cur: index === side.view.hitIndex
                            x: strip.width * side.book.globalPage(modelData.chapter, modelData.page) / Math.max(1, side.book.totalPages)
                            anchors.verticalCenter: parent.verticalCenter
                            width: cur ? 3 : 2; height: cur ? 18 : 12
                            color: side.c.mono ? side.c.text : (cur ? side.c.accent : "#D97706")
                        }
                    }
                }
                Text { x: 8; anchors.bottom: parent.bottom; anchors.bottomMargin: 3; text: qsTr("start"); color: side.c.muted; font.family: side.t.font; font.pixelSize: Theme.fs(8.5) }
                Text { anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 3; text: qsTr("chapter %1").arg(side.view.chapter + 1); color: side.c.muted; font.family: side.t.font; font.pixelSize: Theme.fs(8.5) }
                Text { anchors.right: parent.right; anchors.rightMargin: 8; anchors.bottom: parent.bottom; anchors.bottomMargin: 3; text: qsTr("end"); color: side.c.muted; font.family: side.t.font; font.pixelSize: Theme.fs(8.5) }
            }
        }
        ListView {
            id: hitList
            anchors.top: searchHead.bottom; anchors.topMargin: 10
            anchors.bottom: parent.bottom
            width: parent.width
            clip: true
            model: search.groups
            delegate: Column {
                required property var modelData
                width: hitList.width
                Item {
                    width: parent.width; height: 24
                    Text {
                        x: 12; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 50
                        text: (parent.parent.modelData.chapter + 1) + " · " + side.book.chapterTitle(parent.parent.modelData.chapter)
                        elide: Text.ElideRight
                        color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                    }
                    Text { anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                           text: parent.parent.modelData.items.length; color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10) }
                }
                Repeater {
                    model: parent.modelData.items
                    delegate: Rectangle {
                        required property var modelData
                        readonly property bool cur: modelData.index === side.view.hitIndex
                        width: hitList.width - 12; x: 6
                        height: snip.implicitHeight + 10
                        radius: side.c.itemRadius
                        color: cur ? side.t.cSelBg : (hm.containsMouse ? side.t.sideHover : "transparent")
                        Text {
                            id: snip
                            x: 8; y: 5
                            width: parent.width - 52
                            textFormat: Text.StyledText
                            wrapMode: Text.Wrap
                            maximumLineCount: 3
                            elide: Text.ElideRight
                            text: "…" + side.esc(parent.modelData.before.slice(-50)) + "<b>" + side.esc(parent.modelData.match) + "</b>" + side.esc(parent.modelData.after.slice(0, 60)) + "…"
                            color: parent.cur ? side.t.cSelText : side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(10.5)
                        }
                        Text {
                            anchors.right: parent.right; anchors.rightMargin: 8; y: 5
                            text: qsTr("p. %1").arg(side.book.globalPage(parent.modelData.chapter, parent.modelData.page) + 1)
                            color: parent.cur ? side.t.cSelText : side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10)
                        }
                        MouseArea { id: hm; anchors.fill: parent; hoverEnabled: true; onClicked: side.view.showHit(parent.modelData.index) }
                    }
                }
            }
            ScrollBar { flickable: hitList; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
        }
    }
    function esc(s) { return String(s).replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;") }
}
