import QtQuick
import Zirah.Ui
import Zirah.Whiteboard
import "WbIcons.js" as Icons

// A Mermaid diagram's own toolbar, over its block (canvas board
// WhiteboardMermaid › On the board): its text in the editor, sketchy or
// normal, let go of the text (one undo links it again), copy its text.
Item {
    id: bar
    property BoardCanvas canvas
    signal editRequested(int id)
    implicitWidth: row.implicitWidth + 8
    implicitHeight: 34
    Accessible.role: Accessible.ToolBar
    Accessible.name: qsTr("Mermaid diagram")

    component BarButton: Item {
        id: b
        property string icon: ""
        property string label: ""
        signal clicked()
        width: bRow.implicitWidth + 20; height: 28
        Rectangle { anchors.fill: parent; radius: Tokens.btnRadius; color: bMouse.containsMouse ? Tokens.hover : "transparent" }
        Row {
            id: bRow
            anchors.centerIn: parent
            spacing: 6
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: b.icon; color: Tokens.text }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: b.label
                color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        MouseArea { id: bMouse; anchors.fill: parent; hoverEnabled: true; onClicked: b.clicked() }
        Accessible.role: Accessible.Button
        Accessible.name: label
    }

    Popover {
        anchors.fill: parent
        padding: 3
        Row {
            id: row
            spacing: 2
            BarButton { icon: Icons.icons.code; label: qsTr("Edit text"); onClicked: bar.editRequested(bar.canvas.diagramId) }
            Choice {
                anchors.verticalCenter: parent.verticalCenter
                width: 140
                options: [{ label: qsTr("Sketchy"), value: true }, { label: qsTr("Normal"), value: false }]
                current: bar.canvas.diagramSketchy
                onPicked: (v) => bar.canvas.setDiagramStyle(bar.canvas.diagramId, v)
            }
            BarButton { icon: Icons.icons.plain; label: qsTr("Make plain shapes"); onClicked: bar.canvas.makeDiagramPlain(bar.canvas.diagramId) }
            BarButton { icon: Icons.icons.copy; label: qsTr("Copy as Mermaid"); onClicked: bar.canvas.copyDiagramText(bar.canvas.diagramId) }
        }
    }
}
