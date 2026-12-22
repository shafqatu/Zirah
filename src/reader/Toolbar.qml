import QtQuick
import Zirah.Ui
import Zirah.Reader
import "Icons.js" as Icons

// The document toolbar, as in the design: labelled buttons for the file,
// pages and sharing; Search, Night, Finalize and Inspector on the right. It
// sits at the top of the document's floating panel, over the library too
// (Library lit; what needs a document waits for one). When the labels don't
// fit, they go and the icons stay; when the icons don't fit either, the last
// ones go into More (OverflowRow), which lists them from the window's commands.
Rectangle {
    id: bar
    required property var win
    property var commands: null          // the window's CommandList (Main.qml)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var pane: win.shownPane
    readonly property bool pdf: pane !== null && pane.isPdf && pane.ready
    // The labelled buttons' full width, measured apart (as ToolButton sizes
    // them), with the separators, the gaps and the room between the two groups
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

    // A hairline between two groups, with room on either side (as wide as it was: 21 between the buttons)
    component Sep: Item {
        width: 17; height: 30
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        Rectangle { anchors.centerIn: parent; width: 1; height: 30; color: bar.c.divider }
    }
    component Btn: ToolButton {
        text: bar.compact ? "" : label
        tip: label
        property string label: ""
    }

    OverflowRow {
        id: row
        commands: bar.commands
        labels: !bar.compact
        x: 10
        width: parent.width - 20
        height: parent.height - 1
        spacing: 2
        // Everything at its own width, the room between the groups left out
        readonly property real natural: [library, open, save, undo, redo, rotateGroup, pages, combine, scan, signGroup, convert,
                                         search, night, finalize, inspector].reduce((sum, k) => sum + k.width, 0) + 15 * spacing

        Btn { id: library; command: "library"; icon: Icons.library; label: qsTr("Library"); on: bar.win.libraryShown; onClicked: bar.win.run(command) }
        Btn { id: open; command: "open"; icon: Icons.open; label: qsTr("Open"); onClicked: bar.win.run(command) }
        Btn { id: save; command: "save"; icon: Icons.save; label: qsTr("Save"); enabled: bar.pane !== null && bar.pane.ready; onClicked: bar.win.run(command) }
        Btn { id: undo; command: "undo"; icon: Icons.undo; label: qsTr("Undo"); enabled: bar.pdf && bar.pane.doc.canUndo; onClicked: bar.win.run(command) }
        Btn { id: redo; command: "redo"; icon: Icons.redo; label: qsTr("Redo"); enabled: bar.pdf && bar.pane.doc.canRedo; onClicked: bar.win.run(command) }
        // (the hairline goes into More with the button after it)
        Item {
            id: rotateGroup
            property string command: "rotate"
            readonly property string icon: Icons.rotate
            width: rotateRow.width; height: rotateButton.height
            Row {
                id: rotateRow
                spacing: 2
                Sep {}
                Btn { id: rotateButton; property bool upright: true; command: "rotate"; icon: Icons.rotate; label: qsTr("Rotate"); enabled: bar.pdf; onClicked: bar.win.run(command) }
            }
        }
        Btn { id: pages; command: "pages"; icon: Icons.pages; label: qsTr("Pages"); enabled: bar.pdf; on: bar.win.mode === "pages"; onClicked: bar.win.run(command) }
        Btn { id: combine; command: "combine"; icon: Icons.combine; label: qsTr("Combine"); onClicked: bar.win.run(command) }
        Btn { id: scan; command: "scan"; icon: Icons.scan; label: qsTr("Scan"); onClicked: bar.win.run(command) }   // opens Zirah Scan
        Item {
            id: signGroup
            property string command: "sign"
            readonly property string icon: Icons.sign
            width: signRow.width; height: signButton.height
            Row {
                id: signRow
                spacing: 2
                Sep {}
                Btn { id: signButton; command: "sign"; icon: Icons.sign; label: qsTr("Fill & Sign"); enabled: bar.pdf; on: bar.win.mode === "sign"; onClicked: bar.win.run(command) }
            }
        }
        // Convert opens its own menu (in More: the list's Convert, which has it too)
        Btn { id: convert; command: "convert"; icon: Icons.convert; label: qsTr("Convert"); onClicked: bar.win.openConvertMenu(convert) }
        // The room between the groups, while there is room: the rest stands at the right
        Item { width: Math.max(0, row.width - row.natural - row.spacing); height: 1 }
        Btn { id: search; command: "find"; icon: Icons.search; label: qsTr("Search"); enabled: bar.pane !== null && bar.pane.ready; on: bar.win.findOpen; onClicked: bar.win.run(command) }
        // Night colours for PDFs: pages light on dark, their colours' hues kept
        Btn { id: night; command: "pdfNight"; icon: Icons.moon; label: qsTr("Night"); enabled: bar.pdf; on: bar.win.pdfNight; onClicked: bar.win.run(command) }
        Btn { id: finalize; command: "finalize"; icon: Icons.finalize; label: qsTr("Finalize"); enabled: bar.pdf; onClicked: bar.win.run(command) }
        Btn { id: inspector; command: "inspector"; icon: Icons.inspector; label: qsTr("Inspector"); enabled: bar.pane !== null; on: bar.win.inspectorShown && bar.pane !== null; onClicked: bar.win.run(command) }
    }
}
