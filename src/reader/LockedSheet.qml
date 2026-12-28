import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Reader
import "Icons.js" as Icons

// A book locked by the shop that sold it (DRM). Zirah Reader opens books
// without DRM only: it says so plainly and what can be done, never tries to
// break the lock, and never talks to a book shop. How it knows: the book's
// list of locked parts (META-INF/encryption.xml) names a shop's lock, or the
// book carries a shop's rights file. EPUB's own font scrambling isn't DRM.
Sheet {
    id: sheet
    property var book: ({})
    title: qsTr("“%1” is locked to another company’s app").arg(book.title || "")
    cardWidth: 540
    function start(b) { book = b; open() }

    Row {
        width: parent.width
        spacing: 16
        BookCover { width: 92; height: 132; book: sheet.book }
        Column {
            width: parent.width - 108
            spacing: 8
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: (sheet.book.lockedBy === "password"
                       ? qsTr("This PDF asks for a password. Open it from Documents to type it.")
                       : qsTr("It was sold with DRM, a lock that lets only the seller’s own reading apps open it.")
                         + (sheet.book.lockedBy ? " " + qsTr("This one is locked by %1.").arg(sheet.book.lockedBy) : "")
                         + " " + qsTr("Zirah Reader opens books without DRM only. It won’t try to unlock this one, and it never talks to a book shop."))
                color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }
    Text { text: qsTr("What you can do"); color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
    Repeater {
        model: [{ d: Icons.book, t: qsTr("Ask the shop for a copy without DRM."), s: qsTr("Many shops and publishers sell EPUBs marked “DRM-free”; those open here.") },
                { d: Icons.lock, t: qsTr("Read it where it was sold."), s: qsTr("The seller’s own app or e-reader can open it; Zirah doesn’t remove locks.") },
                { d: Icons.check, t: qsTr("Everything else opens as usual."), s: qsTr("Books you made, bought without DRM, or took from public-domain libraries.") }]
        delegate: Rectangle {
            required property var modelData
            width: parent.width; height: tipCol.height + 16
            radius: Theme.c.radius
            color: Theme.c.card; border.width: 1; border.color: Theme.c.cardBorder
            PathIcon { lineWidth: Icons.stroke(size); x: 12; y: 10; size: 16; path: parent.modelData.d; color: Theme.c.accent }
            Column {
                id: tipCol
                x: 40; y: 8
                width: parent.width - 52
                Text { width: parent.width; wrapMode: Text.Wrap; text: parent.parent.modelData.t; color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: parent.parent.modelData.s; color: Theme.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
            }
        }
    }
    Text {
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("How Zirah knows: the book’s list of locked parts (META-INF/encryption.xml) names a shop’s lock. Fonts scrambled the standard EPUB way aren’t a lock, and those books open as usual.")
        color: Theme.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5)
    }
    Row {
        anchors.right: parent.right
        spacing: 8
        PushButton { text: qsTr("Show in Files"); onClicked: PdfApp.showInFiles(sheet.book.path) }
        PushButton { text: qsTr("Move to Trash"); onClicked: { BookLibrary.removeBook(sheet.book.path); sheet.close() } }
        PushButton { text: qsTr("OK"); primary: true; onClicked: sheet.close() }
    }
}
