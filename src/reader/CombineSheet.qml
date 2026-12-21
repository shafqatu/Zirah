import QtQuick
import Zirah.Ui
import Zirah.Reader
import "Icons.js" as Icons

// Combine files into one new PDF: the open document (if it's a PDF) and
// any PDFs or pictures added here, in the order shown.
Sheet {
    id: sheet
    required property var win
    title: qsTr("Combine into one PDF")
    cardWidth: 460
    // [{ name, path?, doc? }]
    property var items: []

    function start() {
        const p = win.pane
        items = p && p.isPdf && p.ready ? [{ name: p.doc.name, doc: p.doc }] : []
        open()
        if (items.length === 0) Qt.callLater(add)
    }
    function add() {
        win.chooser.openIn("pick", PdfApp.lastFolder, { title: qsTr("Add Files"), action: qsTr("Add"), filter: "insert", multiple: true }, (paths) => {
            const list = items.slice()
            for (let i = 0; i < paths.length; ++i) list.push({ name: PdfApp.fileName(paths[i]), path: paths[i] })
            items = list
            card.forceActiveFocus()
        })
    }
    function move(i, d) {
        const list = items.slice()
        const j = i + d
        if (j < 0 || j >= list.length) return
        const x = list[i]; list[i] = list[j]; list[j] = x
        items = list
    }
    function remove(i) {
        const list = items.slice()
        list.splice(i, 1)
        items = list
    }
    function go() {
        if (items.length < 1) return
        const sources = items.map((it) => it.doc ? it.doc : it.path)
        close()
        const folder = PdfApp.lastFolder
        win.openNew("combine", sources, PdfApp.join(folder, PdfApp.freeName(folder, qsTr("Combined.pdf"))))
    }

    Text {
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("PDFs and pictures, one after another. The originals aren't changed.")
        color: Theme.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
    }
    Rectangle {
        width: parent.width
        height: Math.min(260, Math.max(60, list.contentHeight + 8))
        color: Theme.t.cBg
        radius: Theme.c.fieldRadius
        border.width: 1; border.color: Theme.t.divider
        clip: true
        ListView {
            id: list
            anchors.fill: parent; anchors.margins: 4
            model: sheet.items
            boundsBehavior: Flickable.StopAtBounds
            delegate: Rectangle {
                id: row
                required property var modelData
                required property int index
                width: list.width; height: 34
                color: rm.containsMouse ? Theme.t.cHover : "transparent"
                MouseArea { id: rm; anchors.fill: parent; hoverEnabled: true }
                Text {
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 120
                    elide: Text.ElideMiddle
                    text: (row.index + 1) + ".  " + row.modelData.name
                    color: Theme.t.cText; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
                }
                Row {
                    anchors.right: parent.right; anchors.rightMargin: 4
                    anchors.verticalCenter: parent.verticalCenter
                    ToolButton { iconSize: 14; icon: Icons.up; tip: qsTr("Move up"); enabled: row.index > 0; onClicked: sheet.move(row.index, -1) }
                    ToolButton { iconSize: 14; icon: Icons.down; tip: qsTr("Move down"); enabled: row.index < sheet.items.length - 1; onClicked: sheet.move(row.index, 1) }
                    ToolButton { iconSize: 12; icon: Icons.close; tip: qsTr("Remove"); onClicked: sheet.remove(row.index) }
                }
            }
        }
        Text {
            anchors.centerIn: parent
            visible: sheet.items.length === 0
            text: qsTr("Add PDFs or pictures to combine.")
            color: Theme.t.cMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        }
    }
    Item {
        width: parent.width
        height: 32
        FButton { text: qsTr("Add Files…"); onClicked: sheet.add() }
        Row {
            anchors.right: parent.right
            spacing: 8
            FButton { text: qsTr("Cancel"); onClicked: sheet.close() }
            FButton { text: qsTr("Combine"); primary: true; enabled: sheet.items.length >= 1; onClicked: sheet.go() }
        }
    }
}
