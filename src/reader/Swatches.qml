import QtQuick
import Zirah.Ui
import "Icons.js" as Icons

// The annotation colours: pale for highlights and notes, strong for lines
// and text. These are the document's colours, so they stay the same in
// every theme.
Row {
    id: row
    property int current: 0
    property bool pale: true
    signal picked(int index)
    spacing: 6
    readonly property var c: Theme.c
    Accessible.role: Accessible.List
    Accessible.name: qsTr("Colour")

    Repeater {
        model: Icons.swatches
        delegate: Item {
            id: sw
            required property var modelData
            required property int index
            readonly property bool on: row.current === index
            width: 24; height: 24
            Accessible.role: Accessible.RadioButton
            Accessible.name: modelData.name
            Accessible.checked: on
            Rectangle {   // ring around the chosen one
                anchors.fill: parent
                anchors.margins: -2
                radius: row.c.square ? 0 : width / 2
                color: "transparent"
                border.width: sw.on ? 2 : 0
                border.color: row.c.accent
            }
            Rectangle {
                anchors.fill: parent
                anchors.margins: 1
                radius: row.c.square ? 0 : width / 2
                color: row.pale ? sw.modelData.fill : sw.modelData.ink
                border.width: 1
                border.color: Qt.rgba(0, 0, 0, 0.18)
            }
            MouseArea { anchors.fill: parent; onClicked: row.picked(sw.index) }
        }
    }
}
