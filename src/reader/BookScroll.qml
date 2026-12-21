import QtQuick
import Zirah.Ui

// Scrolling (Look › Layout): each chapter laid out as one long column, like
// a web page, the chapters one after another. Each is drawn in strips as it
// comes into reader; highlights and chosen words are drawn over it as on a page.
Item {
    id: sc
    required property var reader
    readonly property var doc: reader.doc
    readonly property alias flick: list
    readonly property real colW: reader.paperW

    function showChapter(ch, y) {
        list.positionViewAtIndex(ch, ListView.Beginning)
        if (y > 0) list.contentY += y
    }
    function showChar(ch, chr) {
        const words = doc.words(ch, 0)
        let y = 0
        for (const w of words) if (w.c >= chr) { y = w.y; break }
        list.positionViewAtIndex(ch, ListView.Beginning)
        list.contentY += Math.max(0, y + reader.marginTop - 80)
    }

    // Where you are: the chapter at the top, and the first word showing in it
    Timer {
        id: placeTimer
        interval: 600
        onTriggered: {
            const item = list.itemAt(list.width / 2, list.contentY + 4)
            if (!item) return
            const ch = item.index
            const offset = list.contentY - item.y - sc.reader.marginTop
            let chr = 0
            for (const w of sc.doc.words(ch, 0)) if (w.y >= offset) { chr = w.c; break }
            sc.reader.chapter = ch
            sc.reader.page = 0
            sc.reader.place = { chapter: ch, char: chr }
            if (sc.reader.placed) sc.doc.setWhere(ch, chr, Math.min(1, (list.contentY + list.height) / Math.max(1, list.contentHeight)))
            sc.reader.turned += 1
        }
    }

    ListView {
        id: list
        anchors.fill: parent
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: sc.reader.scroll && sc.doc.layoutRevision > 0 ? sc.doc.chapterCount : 0
        cacheBuffer: 1200
        onContentYChanged: placeTimer.restart()
        delegate: Item {
            id: chapterItem
            required property int index
            readonly property real textH: sc.doc.heights.length > index ? sc.doc.heights[index] : 0
            readonly property var words: sc.doc.words(index, 0)
            width: list.width
            height: textH + sc.reader.marginTop + sc.reader.marginBottom
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: sc.colW; height: parent.height
                color: sc.reader.paper.bg
                // The chapter, in strips of 1000 points
                Item {
                    id: column
                    x: sc.reader.marginX; y: sc.reader.marginTop
                    width: sc.doc.pageWidth; height: chapterItem.textH
                    Repeater {
                        model: Math.ceil(chapterItem.textH / 1000)
                        delegate: Image {
                            required property int index
                            y: index * 1000
                            width: column.width
                            height: Math.min(1000, chapterItem.textH - y)
                            asynchronous: true
                            retainWhileLoading: true
                            cache: false
                            source: sc.doc.layoutRevision < 0 ? "" : sc.doc.tileSource(chapterItem.index, 0, sc.reader.dpr, sc.reader.paper.bg, 0, Math.round(y * sc.reader.dpr),
                                                      Math.round(width * sc.reader.dpr), Math.max(1, Math.round(height * sc.reader.dpr)))
                        }
                    }
                    Repeater {
                        model: sc.reader.highlightRects(chapterItem.index, 0, chapterItem.words)
                        delegate: Rectangle {
                            required property var modelData
                            x: modelData.x - 1; y: modelData.y; width: modelData.w + 2; height: modelData.h
                            radius: 2
                            color: sc.reader.mono ? "transparent" : sc.reader.hlColour(modelData.colour)
                            opacity: sc.reader.mono ? 1 : (sc.reader.night ? 0.34 : 0.42)
                            Rectangle { visible: sc.reader.mono; anchors.bottom: parent.bottom; width: parent.width; height: 2; color: sc.reader.paper.ink }
                            MouseArea {
                                anchors.fill: parent
                                onClicked: (m) => sc.reader.openMark(parent.modelData.id, parent.mapToItem(sc.reader, m.x, m.y))
                            }
                        }
                    }
                    Repeater {
                        model: sc.reader.hitRects(chapterItem.index, 0)
                        delegate: Rectangle {
                            required property var modelData
                            x: modelData.x - 1; y: modelData.y - 1; width: modelData.w + 2; height: modelData.h + 2
                            color: Qt.rgba(0.96, 0.62, 0.04, modelData.current ? 0.5 : 0.3)
                            border.width: modelData.current ? 1.5 : 0; border.color: "#F59E0B"
                        }
                    }
                    Repeater {
                        model: sc.reader.selectionRects(chapterItem.index, 0, chapterItem.words)
                        delegate: Rectangle {
                            required property var modelData
                            x: modelData.x - 1; y: modelData.y; width: modelData.w + 2; height: modelData.h
                            color: Qt.rgba(0.23, 0.51, 0.96, sc.reader.night ? 0.45 : 0.3)
                        }
                    }
                    MouseArea {
                        anchors.fill: parent
                        cursorShape: Qt.IBeamCursor
                        property int anchorWord: -1
                        onPressed: (m) => {
                            anchorWord = sc.reader.wordAt(chapterItem.words, m.x, m.y, false)
                            sc.reader.clearSelection()
                        }
                        onPositionChanged: (m) => {
                            if (anchorWord < 0) return
                            const w = sc.reader.wordAt(chapterItem.words, m.x, m.y, true)
                            if (w >= 0) sc.reader.select(chapterItem.index, 0, chapterItem.words, Math.min(anchorWord, w), Math.max(anchorWord, w), false)
                        }
                        onReleased: (m) => {
                            if (anchorWord < 0) return
                            const w = sc.reader.wordAt(chapterItem.words, m.x, m.y, true)
                            if (w === anchorWord) { sc.reader.clearSelection(); sc.reader.followLinkAt(chapterItem.index, 0, m.x, m.y); return }
                            sc.reader.select(chapterItem.index, 0, chapterItem.words, Math.min(anchorWord, w), Math.max(anchorWord, w), true,
                                           column.mapToItem(sc.reader, m.x, m.y))
                        }
                    }
                }
            }
        }
        ScrollBar { flickable: list; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
    }
}
