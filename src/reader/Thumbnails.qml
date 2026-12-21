import QtQuick
import Zirah.Ui
import "Icons.js" as Icons

// The sidebar: page thumbnails (click to go there), or the document's
// contents (its outline, or a Markdown file's headings).
Rectangle {
    id: side
    required property var win
    readonly property var pane: win.pane
    readonly property var t: Theme.t
    readonly property bool pdf: pane !== null && pane.isPdf && pane.ready
    readonly property var outline: pdf ? pane.doc.outline : (pane !== null && !pane.isPdf ? pane.headings : [])
    property string show: "pages"
    readonly property string shown: !pdf ? "contents" : (outline.length === 0 ? "pages" : show)
    implicitWidth: 156
    color: "transparent"              // on its floating panel, which paints it
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Pages")

    Segmented {
        id: seg
        visible: side.pdf && side.outline.length > 0
        anchors.horizontalCenter: parent.horizontalCenter
        y: 10
        options: [{ label: qsTr("Pages"), value: "pages" }, { label: qsTr("Contents"), value: "contents" }]
        current: side.show
        onPicked: (v) => side.show = v
    }

    // ---- thumbnails ----------------------------------------------------------------
    ListView {
        id: thumbs
        visible: side.shown === "pages"
        anchors.fill: parent
        anchors.topMargin: seg.visible ? seg.height + 18 : 10
        clip: true
        spacing: 10
        boundsBehavior: Flickable.StopAtBounds
        model: side.pdf ? side.pane.doc.pageCount : 0
        cacheBuffer: 400
        currentIndex: side.pdf ? side.pane.currentPage : -1
        onCurrentIndexChanged: positionViewAtIndex(currentIndex, ListView.Contain)
        Accessible.role: Accessible.List
        delegate: Item {
            id: thumb
            required property int index
            readonly property var size: side.pane.pageSizeAt(index)
            readonly property bool here: side.pane.currentPage === index
            // Fits a 100 × 130 box
            readonly property real w: Math.min(100, 130 * size.w / Math.max(1, size.h))
            width: thumbs.width
            height: paper.height + 28
            Accessible.role: Accessible.ListItem
            Accessible.name: qsTr("Page %1").arg(index + 1)
            Rectangle {
                id: paper
                anchors.horizontalCenter: parent.horizontalCenter
                width: thumb.w + 2
                height: thumb.w * thumb.size.h / thumb.size.w + 2
                color: "#FFFFFF"
                border.width: thumb.here ? 2 : 1
                border.color: thumb.here ? Theme.c.accent : side.t.sideBorder
                Image {
                    anchors.fill: parent
                    anchors.margins: thumb.here ? 2 : 1
                    asynchronous: true
                    retainWhileLoading: true
                    smooth: true
                    fillMode: Image.Stretch
                    source: side.pane.thumbSource(thumb.index)
                }
            }
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.top: paper.bottom; anchors.topMargin: 4
                width: num.implicitWidth + 14; height: 18
                radius: Theme.c.square ? 0 : 9
                color: thumb.here ? Theme.c.accent : "transparent"
                Text {
                    id: num
                    anchors.centerIn: parent
                    text: thumb.index + 1
                    color: thumb.here ? side.t.onAccent : side.t.sideText
                    font.family: side.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            MouseArea { anchors.fill: parent; onClicked: side.pane.goToPage(thumb.index, 0) }
        }
        ScrollBar { flickable: thumbs; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
    }

    // ---- contents ---------------------------------------------------------------------
    ListView {
        id: toc
        visible: side.shown === "contents"
        anchors.fill: parent
        anchors.topMargin: seg.visible ? seg.height + 18 : 10
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        model: side.outline
        Accessible.role: Accessible.Tree
        delegate: Rectangle {
            id: entry
            required property var modelData
            required property int index
            width: toc.width
            height: label.implicitHeight + 10
            color: em.containsMouse ? side.t.sideHover : "transparent"
            Accessible.role: Accessible.TreeItem
            Accessible.name: modelData.title
            Text {
                id: label
                x: 10 + Math.min(4, entry.modelData.level) * 10
                width: parent.width - x - 8
                anchors.verticalCenter: parent.verticalCenter
                text: entry.modelData.title
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                color: side.t.sideText
                font.family: side.t.font
                font.pixelSize: Theme.fs(entry.modelData.level === 0 ? 12 : 11)
                font.weight: entry.modelData.level === 0 ? Font.Medium : Font.Normal
            }
            MouseArea {
                id: em
                anchors.fill: parent
                hoverEnabled: true
                onClicked: side.pane.goToOutline(entry.modelData)
            }
        }
        Text {
            anchors.centerIn: parent
            width: parent.width - 24
            visible: toc.count === 0
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: side.pane !== null && !side.pane.isPdf ? qsTr("No headings") : ""
            color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(12)
        }
        ScrollBar { flickable: toc; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom }
    }
}
