import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Reader
import "Icons.js" as Icons

// The library's sidebar: Zirah Reader, the library's shelves with how many
// books each holds, the documents, the folders the library looks in, and
// this week's reading (counted on this computer only).
Rectangle {
    id: side
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var books: BookLibrary.books
    implicitWidth: 228
    color: "transparent"
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("Library")

    component Heading: Text {
        x: 14
        color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold
        topPadding: 8; bottomPadding: 2
    }
    component Entry: Rectangle {
        id: entry
        property string icon: ""
        property string label: ""
        property string value: ""
        property var count: undefined
        readonly property bool on: side.win.libraryFilter === value
        width: parent ? parent.width - 12 : 0; x: 6
        height: 28
        radius: side.c.itemRadius
        color: on ? side.t.cSelBg : (em.containsMouse ? side.t.sideHover : "transparent")
        PathIcon { lineWidth: Icons.stroke(size); x: 8; anchors.verticalCenter: parent.verticalCenter; size: 15; path: entry.icon; color: entry.on ? side.t.cSelText : side.t.sideText }
        Text {
            x: 30; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 34
            text: entry.label
            elide: Text.ElideRight
            color: entry.on ? side.t.cSelText : side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(12)
            font.weight: entry.on ? Font.DemiBold : Font.Normal
        }
        Text {
            visible: entry.count !== undefined
            anchors.right: parent.right; anchors.rightMargin: 9; anchors.verticalCenter: parent.verticalCenter
            text: entry.count === undefined ? "" : entry.count
            color: entry.on ? side.t.cSelText : side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10.5)
        }
        MouseArea { id: em; anchors.fill: parent; hoverEnabled: true; onClicked: { side.win.libraryFilter = entry.value; side.win.selectedBook = "" } }
        Accessible.role: Accessible.ListItem
        Accessible.name: label
        Accessible.selected: on
    }

    // Zirah Reader, and what it opens
    Row {
        x: 14; y: 14
        spacing: 10
        FxIcon { id: mark; size: 34; iconId: "reader" }
        Column {
            anchors.verticalCenter: parent.verticalCenter
            Text { text: qsTr("Zirah Reader"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { text: qsTr("PDFs, Markdown, books"); color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(10) }
        }
    }

    Flickable {
        id: list
        y: 60
        width: parent.width
        height: parent.height - y - week.height - 16
        clip: true
        contentHeight: col.height
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            width: list.width
            spacing: 1
            Heading { text: qsTr("Library") }
            Entry { icon: Icons.readingNow; label: qsTr("Reading now"); value: "reading"; count: side.books.filter((b) => b.started && !b.finished && !b.locked).length }
            Entry { icon: Icons.library; label: qsTr("All books"); value: "all"; count: side.books.length }
            Entry { icon: Icons.notStarted; label: qsTr("Not started"); value: "new"; count: side.books.filter((b) => !b.started && !b.locked).length }
            Entry { icon: Icons.finished; label: qsTr("Finished"); value: "finished"; count: side.books.filter((b) => b.finished).length }
            Entry { icon: Icons.highlighter; label: qsTr("Highlights & notes"); value: "marks"; count: BookLibrary.marks.length }
            Heading { text: qsTr("Documents") }
            Entry { icon: Icons.clock; label: qsTr("Recent"); value: "recent" }
            Entry { icon: Icons.doc; label: qsTr("PDFs"); value: "pdfs"; count: BookLibrary.documents.filter((d) => d.kind === "pdf").length }
            Entry { icon: Icons.markdown; label: qsTr("Markdown"); value: "markdown"; count: BookLibrary.documents.filter((d) => d.kind === "markdown").length }
            Heading { text: qsTr("Folders") }
            Entry { icon: Icons.folder; label: qsTr("Books"); value: "folder:" + BookLibrary.booksFolder }
            Repeater {
                model: BookLibrary.folders
                delegate: Entry {
                    required property var modelData
                    icon: Icons.folder; label: PdfApp.fileName(modelData); value: "folder:" + modelData
                }
            }
            Rectangle {
                width: parent.width - 12; x: 6; height: 28
                radius: side.c.itemRadius
                color: am.containsMouse ? side.t.sideHover : "transparent"
                PathIcon { lineWidth: Icons.stroke(size); x: 8; anchors.verticalCenter: parent.verticalCenter; size: 15; path: Icons.plus; color: side.t.sideMuted }
                Text { x: 30; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Add a folder…"); color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(12) }
                MouseArea { id: am; anchors.fill: parent; hoverEnabled: true; onClicked: side.win.run("addFolder") }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Add a folder to the library")
            }
        }
    }

    // This week
    Rectangle {
        id: week
        anchors.bottom: parent.bottom; anchors.bottomMargin: 10
        x: 10; width: parent.width - 20; height: 104
        radius: side.c.radius
        color: side.c.card; border.width: 1; border.color: side.c.cardBorder
        readonly property var days: BookLibrary.week
        readonly property real most: Math.max(10, ...days.map((d) => d.minutes))
        Text { x: 10; y: 8; text: qsTr("This week"); color: side.c.text; font.family: side.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
        Text {
            anchors.right: parent.right; anchors.rightMargin: 10; y: 8
            readonly property int m: BookLibrary.weekMinutes
            text: m >= 60 ? qsTr("%1 h %2 min").arg(Math.floor(m / 60)).arg(m % 60) : qsTr("%1 min").arg(m)
            color: side.c.accent; font.family: side.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
        }
        Row {
            id: bars
            x: 10; y: 30
            width: parent.width - 20; height: 34
            spacing: 6
            Repeater {
                model: week.days
                delegate: Item {
                    required property var modelData
                    width: (bars.width - 6 * 6) / 7; height: bars.height
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: Math.max(3, parent.modelData.minutes / week.most * parent.height)
                        radius: side.c.square ? 0 : 2
                        color: parent.modelData.future ? side.c.divider
                             : parent.modelData.today ? side.c.accent : Qt.rgba(side.c.accent.r, side.c.accent.g, side.c.accent.b, side.c.mono ? 1 : 0.45)
                    }
                }
            }
        }
        Row {
            x: 10; y: 68
            width: parent.width - 20
            spacing: 6
            Repeater {
                model: week.days
                delegate: Text {
                    required property var modelData
                    width: (parent.width - 36) / 7
                    horizontalAlignment: Text.AlignHCenter
                    text: modelData.day
                    color: modelData.today ? side.c.text : side.c.muted; font.family: side.t.font; font.pixelSize: Theme.fs(9); font.weight: modelData.today ? Font.DemiBold : Font.Normal
                }
            }
        }
        Row {
            x: 10; y: 84
            spacing: 4
            PathIcon { lineWidth: Icons.stroke(size); anchors.verticalCenter: parent.verticalCenter; size: 10; path: Icons.lock; color: side.c.muted }
            Text { text: qsTr("Kept on this computer only"); color: side.c.muted; font.family: side.t.font; font.pixelSize: Theme.fs(9) }
        }
        Accessible.role: Accessible.Chart
        Accessible.name: qsTr("Reading this week")
    }
}
