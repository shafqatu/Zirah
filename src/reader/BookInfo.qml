import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Reader
import "Icons.js" as Icons

// A book's details (the board's "Book info" step): the cover large, how far
// you are, when you read it, your highlights and notes, and where the file
// is. Remove moves the file to the Trash; Export writes your highlights and
// notes as a Markdown file, which Zirah Reader opens.
Rectangle {
    id: info
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var b: win.selectedBook !== "" && BookLibrary.books.length >= 0 ? BookLibrary.details(win.selectedBook) : ({})
    implicitWidth: 264
    color: "transparent"
    Accessible.role: Accessible.Pane
    Accessible.name: qsTr("About this book")

    function hm(min) { return min >= 60 ? qsTr("%1 h %2 min").arg(Math.floor(min / 60)).arg(Math.round(min % 60)) : qsTr("%1 min").arg(Math.round(min)) }
    function size(bytes) { return bytes >= 1048576 ? (bytes / 1048576).toFixed(1) + " MB" : Math.max(1, Math.round(bytes / 1024)) + " kB" }

    Flickable {
        anchors.fill: parent
        anchors.bottomMargin: buttons.height + 10
        contentHeight: col.height + 20
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            x: 16; y: 16
            width: info.width - 32
            spacing: 8
            BookCover { anchors.horizontalCenter: parent.horizontalCenter; width: 120; height: 174; book: info.b }
            Item { width: 1; height: 4 }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: info.b.title || ""; color: info.c.text; font.family: "P052"; font.pixelSize: 18 }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: info.b.author || ""; color: info.c.muted; font.family: info.t.font; font.pixelSize: Theme.fs(11.5) }
            Flow {
                width: parent.width
                spacing: 4
                Repeater {
                    model: [(info.b.kind === "pdf" ? "PDF" : "EPUB") + " · " + info.size(info.b.size || 0),
                            info.b.kind === "pdf" ? ((info.b.pages === 1 ? qsTr("%1 page") : qsTr("%1 pages")).arg(info.b.pages || 0))
                                                   : ((info.b.chapters === 1 ? qsTr("%1 chapter") : qsTr("%1 chapters")).arg(info.b.chapters || 0))]
                    delegate: Rectangle {
                        required property var modelData
                        width: chipText.implicitWidth + 12; height: 20; radius: info.c.square ? 0 : 10
                        color: info.c.mono ? "transparent" : Qt.rgba(info.c.accent.r, info.c.accent.g, info.c.accent.b, 0.1)
                        border.width: info.c.mono ? 1 : 0; border.color: info.c.text
                        Text { id: chipText; anchors.centerIn: parent; text: parent.modelData; color: info.c.text; font.family: info.t.font; font.pixelSize: Theme.fs(10) }
                    }
                }
            }
            // How far, and the reading sessions
            Rectangle {
                visible: !info.b.locked
                width: parent.width; height: 96
                radius: info.c.radius
                color: info.c.card; border.width: 1; border.color: info.c.cardBorder
                Text {
                    x: 10; y: 8
                    text: info.b.finished ? qsTr("Finished") : info.b.started ? qsTr("%1% read").arg(Math.round((info.b.progress || 0) * 100)) : qsTr("Not started")
                    color: info.c.text; font.family: info.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text {
                    anchors.right: parent.right; anchors.rightMargin: 10; y: 10
                    visible: (info.b.left || -1) > 0
                    text: qsTr("about %1 left").arg(info.hm((info.b.left || 0) / 60))
                    color: info.c.muted; font.family: info.t.font; font.pixelSize: Theme.fs(10)
                }
                Row {
                    id: sessions
                    x: 10; y: 34
                    width: parent.width - 20; height: 34
                    spacing: 3
                    readonly property var list: info.b.sessions || []
                    readonly property real most: Math.max(1, ...list.map((s) => s.minutes))
                    Repeater {
                        model: sessions.list
                        delegate: Rectangle {
                            required property var modelData
                            required property int index
                            anchors.bottom: parent.bottom
                            width: Math.max(4, (sessions.width - 13 * 3) / 14)
                            height: Math.max(3, modelData.minutes / sessions.most * sessions.height)
                            radius: info.c.square ? 0 : 2
                            color: index === sessions.list.length - 1 ? info.c.accent : Qt.rgba(info.c.accent.r, info.c.accent.g, info.c.accent.b, info.c.mono ? 1 : 0.45)
                        }
                    }
                    Text {
                        visible: sessions.list.length === 0
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Your reading sessions show here.")
                        color: info.c.muted; font.family: info.t.font; font.pixelSize: Theme.fs(10)
                    }
                }
                Text {
                    visible: sessions.list.length > 0
                    x: 10; anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                    text: sessions.list.length > 0 ? Qt.formatDate(new Date(sessions.list[0].day), "d MMM") : ""
                    color: info.c.muted; font.family: info.t.font; font.pixelSize: Theme.fs(9)
                }
                Text {
                    visible: sessions.list.length > 0
                    anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                    text: qsTr("Reading sessions")
                    color: info.c.muted; font.family: info.t.font; font.pixelSize: Theme.fs(9)
                }
                Text {
                    visible: sessions.list.length > 0
                    anchors.right: parent.right; anchors.rightMargin: 10; anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                    text: qsTr("today")
                    color: info.c.muted; font.family: info.t.font; font.pixelSize: Theme.fs(9)
                }
            }
            Repeater {
                model: [{ k: qsTr("Last read"), v: info.b.lastRead ? info.win.whenShort(info.b.lastRead) : qsTr("Never") },
                        { k: qsTr("Your marks"), v: qsTr("%1 highlights · %2 notes").arg(info.b.highlights || 0).arg(info.b.notes || 0) },
                        { k: qsTr("File"), v: PdfApp.displayPath(info.b.path || "") }]
                delegate: Item {
                    required property var modelData
                    width: col.width; height: Math.max(18, vText.implicitHeight)
                    Text { text: parent.modelData.k; color: info.c.muted; font.family: info.t.font; font.pixelSize: Theme.fs(10.5) }
                    Text {
                        id: vText
                        x: 78; width: parent.width - 78
                        text: parent.modelData.v
                        wrapMode: Text.WrapAnywhere
                        color: info.c.text; font.family: info.t.font; font.pixelSize: Theme.fs(10.5)
                    }
                }
            }
            Row {
                spacing: 12
                Text {
                    text: qsTr("Show in Files"); color: info.c.accent; font.family: info.t.font; font.pixelSize: Theme.fs(11)
                    MouseArea { anchors.fill: parent; onClicked: info.win.run("bookShow") }
                }
                Text {
                    text: qsTr("Remove from library…"); color: info.c.bad; font.family: info.t.font; font.pixelSize: Theme.fs(11)
                    MouseArea { anchors.fill: parent; onClicked: info.win.run("bookRemove") }
                }
            }
        }
    }
    Column {
        id: buttons
        anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        x: 14; width: parent.width - 28
        spacing: 6
        PushButton {
            width: parent.width
            text: info.b.locked ? qsTr("Why is it locked?") : info.b.started ? qsTr("Continue reading") : qsTr("Start reading")
            primary: true
            property string command: "bookOpen"
            onClicked: info.win.run(command)
        }
        PushButton {
            visible: (info.b.highlights || 0) > 0
            width: parent.width
            text: qsTr("Export highlights and notes…")
            property string command: "bookExport"
            onClicked: info.win.run(command)
        }
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("Remove moves the file to the Trash; your highlights stay until it’s emptied.")
            color: info.c.muted; font.family: info.t.font; font.pixelSize: Theme.fs(9.5)
        }
    }
}
