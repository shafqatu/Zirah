import QtQuick
import Zirah.Ui
import Zirah.Reader
import "Icons.js" as Icons

// The document toolbar, as in the design: labelled buttons for the file,
// pages and sharing; Search and Finalize on the right. It sits at the top of
// the document's floating panel, over the library too (Library lit; what needs
// a document waits for one). When the labels don't fit, they go and the icons
// stay.
Rectangle {
    id: bar
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var pane: win.shownPane
    readonly property bool pdf: pane !== null && pane.isPdf && pane.ready
    // The labelled buttons' full width, measured apart (as ToolButton sizes
    // them), with the separators, the gaps and the room the right-hand group keeps
    FontMetrics { id: labelMetrics; font.family: bar.t.font; font.pixelSize: Theme.fs(11) }
    readonly property real fullWidth: labelMetrics.height < 0 ? 0 : [qsTr("Library"), qsTr("Night"), qsTr("Open"), qsTr("Save"), qsTr("Undo"), qsTr("Redo"), qsTr("Rotate"), qsTr("Pages"),
                                       qsTr("Combine"), qsTr("Scan"), qsTr("Fill & Sign"), qsTr("Convert"), qsTr("Search"), qsTr("Finalize"),
                                       qsTr("Inspector")]
        .reduce((sum, label) => sum + Math.max(52, Math.ceil(labelMetrics.advanceWidth(label)) + 14), 0)
        + 14 * 2 + 2 * 2 + 2 * 15 + 20 + 24
    readonly property bool compact: width < fullWidth
    implicitHeight: compact ? 46 : 56
    color: "transparent"
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: bar.c.divider }

    component Sep: Rectangle {
        width: 1; height: 30
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        color: bar.c.divider
    }
    component Btn: ToolButton {
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        text: bar.compact ? "" : label
        tip: label
        property string label: ""
    }

    Row {
        id: leftRow
        x: 10
        height: parent.height - 1
        spacing: 2
        Btn { icon: Icons.library; label: qsTr("Library"); on: bar.win.libraryShown; onClicked: bar.win.run("library") }
        Btn { icon: Icons.open; label: qsTr("Open"); onClicked: bar.win.run("open") }
        Btn { icon: Icons.save; label: qsTr("Save"); enabled: bar.pane !== null && bar.pane.ready; onClicked: bar.win.run("save") }
        Btn { icon: Icons.undo; label: qsTr("Undo"); enabled: bar.pdf && bar.pane.doc.canUndo; onClicked: bar.win.run("undo") }
        Btn { icon: Icons.redo; label: qsTr("Redo"); enabled: bar.pdf && bar.pane.doc.canRedo; onClicked: bar.win.run("redo") }
        Item { width: 6; height: 1 }
        Sep {}
        Item { width: 6; height: 1 }
        Btn { property bool upright: true; icon: Icons.rotate; label: qsTr("Rotate"); enabled: bar.pdf; onClicked: bar.win.run("rotate") }
        Btn { icon: Icons.pages; label: qsTr("Pages"); enabled: bar.pdf; on: bar.win.mode === "pages"; onClicked: bar.win.run("pages") }
        Btn { icon: Icons.combine; label: qsTr("Combine"); onClicked: bar.win.run("combine") }
        Btn { icon: Icons.scan; label: qsTr("Scan"); on: bar.win.mode === "scan"; onClicked: bar.win.run("scan") }
        Item { width: 6; height: 1 }
        Sep {}
        Item { width: 6; height: 1 }
        Btn { icon: Icons.sign; label: qsTr("Fill & Sign"); enabled: bar.pdf; on: bar.win.mode === "sign"; onClicked: bar.win.run("sign") }
        Btn { id: convertButton; icon: Icons.convert; label: qsTr("Convert"); onClicked: bar.win.openConvertMenu(convertButton) }
    }
    Row {
        anchors.right: parent.right; anchors.rightMargin: 10
        height: parent.height - 1
        spacing: 2
        visible: leftRow.width + width + 24 < bar.width
        Btn { icon: Icons.search; label: qsTr("Search"); enabled: bar.pane !== null && bar.pane.ready; on: bar.win.findOpen; onClicked: bar.win.run("find") }
        // Night colours for PDFs: pages light on dark, their colours' hues kept
        Btn { icon: Icons.moon; label: qsTr("Night"); enabled: bar.pdf; on: BookLibrary.look.pdfNight === true || BookLibrary.look.pdfNight === "true"; onClicked: bar.win.run("pdfNight") }
        Btn { icon: Icons.finalize; label: qsTr("Finalize"); enabled: bar.pdf; onClicked: bar.win.run("finalize") }
        Btn { icon: Icons.inspector; label: qsTr("Inspector"); enabled: bar.pane !== null; on: bar.win.inspectorShown && bar.pane !== null; onClicked: bar.win.run("inspector") }
    }
}
