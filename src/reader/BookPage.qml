import QtQuick
import Zirah.Ui

// One page of a book in the reading reader: the paper, the running head, the
// page as the safe book reader drew it, and over it what the person made:
// highlights (five colours; Mono draws five kinds of underline), the words
// chosen, search hits, and the bookmark's ribbon. Words come from the reader
// with their boxes in the page's own units, which are this item's pixels.
Item {
    id: pg
    required property var reader          // BookView
    property int chapter: -1
    property int page: -1
    property bool leftPage: true        // in a spread: the left page
    property bool running: true         // the running head and the number
    readonly property var doc: reader.doc
    readonly property bool real: chapter >= 0 && page >= 0 && doc.layoutRevision >= 0 && chapter < doc.chapterCount
    readonly property real textW: doc.pageWidth
    readonly property real textH: doc.pageHeight
    readonly property var words: real && doc.layoutRevision >= 0 ? doc.words(chapter, page) : []
    readonly property var paper: reader.paper

    // The page's paper
    Rectangle {
        anchors.fill: parent
        color: pg.paper.bg
        border.width: reader.paperEdge ? 1 : 0
        border.color: pg.paper.rule
        radius: reader.square ? 0 : 3
    }
    // The fold between two pages
    Rectangle {
        visible: reader.spread && !reader.flat
        width: 22; height: parent.height
        x: pg.leftPage ? parent.width - width : 0
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: pg.leftPage ? "transparent" : Qt.rgba(0, 0, 0, reader.night ? 0.3 : 0.07) }
            GradientStop { position: 1; color: pg.leftPage ? Qt.rgba(0, 0, 0, reader.night ? 0.3 : 0.07) : "transparent" }
        }
    }

    // Running head: the book's title on the left page, the chapter on the right
    Text {
        visible: pg.running && pg.real
        x: reader.marginX; y: Math.max(8, reader.marginTop - 30)
        width: parent.width - 2 * reader.marginX
        horizontalAlignment: pg.leftPage ? Text.AlignLeft : Text.AlignRight
        text: (pg.doc.layoutRevision >= 0 ? (pg.leftPage || !reader.spread ? pg.doc.title : pg.doc.chapterTitle(pg.chapter)) : "").toUpperCase()
        elide: Text.ElideRight
        color: pg.paper.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(9); font.letterSpacing: 1.6
    }

    // The words, drawn by the safe reader on the paper's colour
    Item {
        id: block
        x: reader.marginX; y: reader.marginTop
        width: pg.textW; height: pg.textH
        Image {
            id: pic
            anchors.fill: parent
            visible: pg.real && !reader.scroll
            asynchronous: true
            retainWhileLoading: true
            cache: false
            smooth: true
            source: pg.real && !reader.scroll && pg.doc.layoutRevision > 0 ? pg.doc.pageSource(pg.chapter, pg.page, reader.dpr, pg.paper.bg) : ""
            sourceSize: Qt.size(Math.round(pg.textW * reader.dpr), Math.round(pg.textH * reader.dpr))
        }

        // Highlights on this page (once the page drawn for this layout is in: the
        // words' boxes are this layout's, and the picture kept while it loads isn't)
        readonly property bool current: pic.status === Image.Ready && pic.source.toString().indexOf("/" + pg.doc.layoutRevision + "/") > 0
        Repeater {
            model: pg.real && block.current ? reader.highlightRects(pg.chapter, pg.page, pg.words) : []
            delegate: Item {
                required property var modelData
                x: modelData.x - 1; y: modelData.y; width: modelData.w + 2; height: modelData.h
                Rectangle {
                    anchors.fill: parent
                    visible: !reader.mono
                    radius: 2
                    color: reader.hlColour(parent.modelData.colour)
                    opacity: reader.night ? 0.34 : 0.42
                }
                // Mono: five kinds of underline for the five colours
                MonoUnderline { visible: reader.mono; kind: parent.modelData.colour; ink: pg.paper.ink; anchors.bottom: parent.bottom; width: parent.width }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    onClicked: (m) => reader.openMark(parent.modelData.id, pg.mapToItem(reader, parent.x + m.x + block.x, parent.y + block.y))
                }
            }
        }
        // Search hits on this page
        Repeater {
            model: pg.real && block.current ? reader.hitRects(pg.chapter, pg.page) : []
            delegate: Rectangle {
                required property var modelData
                x: modelData.x - 1; y: modelData.y - 1; width: modelData.w + 2; height: modelData.h + 2
                radius: 2
                color: reader.mono ? "transparent" : Qt.rgba(0.96, 0.62, 0.04, modelData.current ? 0.5 : 0.3)
                border.width: reader.mono || modelData.current ? 1.5 : 0
                border.color: reader.mono ? pg.paper.ink : "#F59E0B"
            }
        }
        // The words chosen
        Repeater {
            model: pg.real ? reader.selectionRects(pg.chapter, pg.page, pg.words) : []
            delegate: Rectangle {
                required property var modelData
                x: modelData.x - 1; y: modelData.y; width: modelData.w + 2; height: modelData.h
                color: reader.mono ? pg.paper.ink : Qt.rgba(0.23, 0.51, 0.96, reader.night ? 0.45 : 0.3)
                opacity: reader.mono ? 0.5 : 1
            }
        }
        // Choosing words: press, drag, let go
        MouseArea {
            anchors.fill: parent
            enabled: pg.real
            cursorShape: Qt.IBeamCursor
            property int anchorWord: -1
            onPressed: (m) => {
                anchorWord = reader.wordAt(pg.words, m.x, m.y, false)
                reader.clearSelection()
                if (anchorWord >= 0) reader.select(pg.chapter, pg.page, pg.words, anchorWord, anchorWord, false)
            }
            onPositionChanged: (m) => {
                if (anchorWord < 0) return
                const w = reader.wordAt(pg.words, m.x, m.y, true)
                if (w >= 0) reader.select(pg.chapter, pg.page, pg.words, Math.min(anchorWord, w), Math.max(anchorWord, w), false)
            }
            // A double click chooses one word
            onDoubleClicked: (m) => {
                const w = reader.wordAt(pg.words, m.x, m.y, false)
                if (w >= 0) reader.select(pg.chapter, pg.page, pg.words, w, w, true, pg.mapToItem(reader, block.x + m.x, block.y + m.y))
            }
            onReleased: (m) => {
                if (anchorWord < 0) { reader.tapped(pg, m.x + block.x); return }
                const w = reader.wordAt(pg.words, m.x, m.y, true)
                if (w === anchorWord && !reader.dragged(m)) {
                    // A tap, not a choice: links first, then turning the page
                    // (Turning pages is for taps beside the words, so a double click can choose one)
                    reader.clearSelection()
                    reader.followLinkAt(pg.chapter, pg.page, m.x, m.y)
                    return
                }
                reader.select(pg.chapter, pg.page, pg.words, Math.min(anchorWord, w < 0 ? anchorWord : w), Math.max(anchorWord, w), true,
                            pg.mapToItem(reader, block.x + m.x, block.y + m.y))
            }
        }
    }

    // The bookmark's ribbon
    Rectangle {
        visible: pg.real && reader.bookmarkedOn(pg.chapter, pg.page) && (!reader.spread || !pg.leftPage)
        anchors.right: parent.right; anchors.rightMargin: 28
        y: 0
        width: 14; height: 30
        color: reader.mono ? pg.paper.ink : "#F59E0B"
        Rectangle {
            anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter
            width: 10; height: 10; rotation: 45; y: parent.height - 5
            color: pg.paper.bg
        }
    }

    // The page's number
    Text {
        visible: pg.running && pg.real
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height - Math.max(24, reader.marginBottom - 12)
        text: pg.doc.layoutRevision >= 0 ? pg.doc.globalPage(pg.chapter, pg.page) + 1 : ""
        color: pg.paper.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(10)
    }

    component MonoUnderline: Canvas {
        property string kind: "yellow"
        property color ink: "black"
        height: kind === "pink" ? 5 : 4
        onKindChanged: requestPaint()
        onWidthChanged: requestPaint()
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.strokeStyle = ink
            ctx.lineWidth = 1.6
            if (kind === "green") ctx.setLineDash([3, 2])
            else if (kind === "blue") ctx.setLineDash([1, 2])
            ctx.beginPath()
            if (kind === "purple") {
                for (let x = 0; x <= width; x += 2) ctx.lineTo(x, 2 + Math.sin(x / 2) * 1.5)
            } else {
                ctx.moveTo(0, 1.5); ctx.lineTo(width, 1.5)
                if (kind === "pink") { ctx.moveTo(0, 4); ctx.lineTo(width, 4) }
            }
            ctx.stroke()
        }
    }
}
