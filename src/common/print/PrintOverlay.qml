import QtQuick
import Zirah.Ui
import Zirah.Print

// The print sheet inside one of Zirah's own app windows: the window dims and
// the sheet's two panels float over it on the theme's popover colour, like
// the apps' other sheets. Ctrl+P in Pictures, Notes, Zirah PDF, Mail and
// Whiteboard.
//
//   PrintOverlay {
//       id: printer; anchors.fill: parent
//       onWantDocument: (o, forPrint) => printer.deliver(App.makePrintPdf(o), forPrint)
//       onDone: (r) => if (r.printed) toast(…)
//   }
//   printer.open({ title: "Notes.txt", remakes: true })      // or { title, document: "/path.pdf" }
Item {
    id: overlay
    visible: false
    z: 150
    property alias sheet: sheet
    signal wantDocument(var options, bool forPrint)
    signal done(var result)

    function open(o) {
        o = o || {}
        sheet.title = o.title || ""
        sheet.appName = o.appName || ""
        sheet.remakes = !!o.remakes
        sheet.finalDiffers = !!o.finalDiffers
        sheet.showLayout = o.showLayout !== false
        sheet.papers = o.papers || ["A4", "Letter", "A5"]
        sheet.currentPage = o.currentPage || 0
        sheet.extra = o.extra || null
        sheet.making = !!o.remakes && !o.document
        sheet.document = o.document || ""
        if (o.paper) sheet.paper = o.paper
        if (o.landscape !== undefined) sheet.landscape = o.landscape
        visible = true
        sheet.start()
    }
    function deliver(path, forPrint) {
        sheet.making = false
        sheet.deliver(path, forPrint)
    }
    function close() { visible = false }

    // The window behind, dimmed; clicks don't reach it
    Rectangle {
        anchors.fill: parent
        color: Theme.t.style === "mono" ? Qt.rgba(1, 1, 1, 0.6) : (Theme.dark || Theme.t.style === "glass") ? Qt.rgba(0, 0, 0, 0.5) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32)
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }
    }
    // The card the two panels float on
    Rectangle {
        id: card
        anchors.centerIn: parent
        width: Math.min(parent.width - 32, 1000)
        height: Math.min(parent.height - 32, 700)
        radius: Theme.t.popRadius
        color: Theme.t.popSolid
        border.width: 1
        border.color: Theme.t.popBorder
        PrintSheet {
            id: sheet
            anchors.fill: parent
            anchors.margins: Theme.t.panelGap
            onWantDocument: (o, forPrint) => overlay.wantDocument(o, forPrint)
            onFinished: (r) => { overlay.visible = false; overlay.done(r) }
        }
    }
}
