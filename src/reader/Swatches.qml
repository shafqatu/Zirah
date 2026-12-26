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
    // A colour's name in words (Icons.swatches names them in English)
    function word(name) {
        return ({ Yellow: qsTr("Yellow"), Green: qsTr("Green"), Blue: qsTr("Blue"), Pink: qsTr("Pink"), Red: qsTr("Red"), Black: qsTr("Black") })[name] || name
    }

    Repeater {
        model: Icons.swatches
        delegate: Item {
            id: sw
            required property var modelData
            required property int index
            readonly property bool on: row.current === index
            width: 24; height: 24
            Accessible.role: Accessible.RadioButton
            Accessible.name: row.word(modelData.name)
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
            MouseArea { id: swMouse; anchors.fill: parent; hoverEnabled: true; onClicked: row.picked(sw.index) }
            HoverTip { target: sw; hovered: swMouse.containsMouse; text: row.word(sw.modelData.name) }
        }
    }
}
