import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.Reader
import "Icons.js" as Icons

// The first start after the rename (the board's "First start" step): one
// card that says what changed and what came over. zirah-migrate moved the
// settings, signatures, "Open with" choices and the dock pin at log-in and
// noted them (src/reader/migrate); marks inside PDFs needed nothing moved.
Sheet {
    id: sheet
    required property var win
    title: ""
    cardWidth: 560
    readonly property var w: BookLibrary.welcome
    onClosed: BookLibrary.dismissWelcome()

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: 18
        Column {
            spacing: 4
            FxIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 52; iconId: "pdf"; opacity: 0.55 }
            Text { anchors.horizontalCenter: parent.horizontalCenter; text: "Zirah PDF"; font.strikeout: true; color: Theme.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10) }
        }
        PathIcon { lineWidth: Icons.stroke(size); anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: -8; size: 26; path: "M4 12h15 M14 7l5 5-5 5"; color: Theme.c.accent }
        Column {
            spacing: 4
            FxIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 52; iconId: "reader" }
            Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Zirah Reader"); color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.DemiBold }
        }
    }
    Text {
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        text: qsTr("Zirah PDF is now Zirah Reader")
        color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    Text {
        width: parent.width
        horizontalAlignment: Text.AlignHCenter
        wrapMode: Text.Wrap
        text: qsTr("The same app with a new name. It opens your PDFs and Markdown files as before, and now reads books too.")
        color: Theme.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
    Row {
        width: parent.width
        spacing: 12
        Rectangle {
            width: (parent.width - 12) / 2; height: 150
            radius: Theme.c.radius
            color: Theme.c.card; border.width: 1; border.color: Theme.c.cardBorder
            Column {
                x: 12; y: 10; width: parent.width - 24
                spacing: 5
                Text { text: qsTr("Came with you"); color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                Repeater {
                    model: [qsTr("Your settings: zoom, panels and last folder"),
                            sheet.w.signatures === 1 ? qsTr("Your saved signature") : sheet.w.signatures > 1 ? qsTr("Your %1 saved signatures").arg(sheet.w.signatures) : qsTr("Your saved signatures"),
                            qsTr("Highlights, notes and forms inside your PDFs"),
                            qsTr("PDFs and Markdown still open here"),
                            qsTr("Your dock pin and “Open with” choices")]
                    delegate: Row {
                        required property var modelData
                        spacing: 6
                        PathIcon { lineWidth: Icons.stroke(size); anchors.verticalCenter: parent.verticalCenter; size: 13; path: Icons.check; color: Theme.c.ok }
                        Text { text: parent.modelData; color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
        }
        Rectangle {
            width: (parent.width - 12) / 2; height: 150
            radius: Theme.c.radius
            color: Theme.c.mono ? Theme.c.card : Qt.rgba(0.96, 0.62, 0.04, 0.08)
            border.width: 1; border.color: Theme.c.mono ? Theme.c.cardBorder : Qt.rgba(0.96, 0.62, 0.04, 0.35)
            Text { x: 12; y: 10; text: qsTr("New: books"); color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Row {
                x: 18; y: 36
                spacing: -10
                Repeater {
                    model: [{ title: "A Short History of Bridges", author: "Priya Nair", hue: "#0F766E" }, { title: "Salt and Cedar", author: "Alex Moreno", hue: "#9A3412" },
                            { title: "The Lighthouse Keeper’s Year", author: "Sam Lee", hue: "#1E3A8A" }]
                    delegate: BookCover { required property var modelData; required property int index; width: 44; height: 64; book: modelData; rotation: (index - 1) * 6 }
                }
            }
            Text {
                x: 12; y: 108; width: parent.width - 24
                wrapMode: Text.Wrap
                text: qsTr("Put EPUB books in Documents › Books, or drop them on the library. Books without DRM only.")
                color: Theme.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10)
            }
        }
    }
    Row {
        anchors.right: parent.right
        spacing: 8
        PushButton { text: qsTr("Open a document…"); onClicked: { sheet.close(); sheet.win.run("open") } }
        PushButton { text: qsTr("Show the library"); primary: true; onClicked: { sheet.close(); sheet.win.showLibraryNow() } }
    }
}
