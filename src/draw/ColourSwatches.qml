import QtQuick
import Zirah.Ui
import "DrawIcons.js" as Icons

// The marks' colours: 24 px dots (squares in the square themes), the chosen
// one ringed in the accent. The colours belong to the picture, so they're
// the same in every theme; the one-bit theme offers black and white.
Row {
    id: row
    property var colours: Theme.t.style === "mono" ? Icons.monoColours : Icons.colours
    property color current: "#DC2626"
    property bool enabled: true
    signal picked(color colour)
    readonly property var c: Theme.c
    readonly property var t: Theme.t
    // On a dark page the dark swatches need a light edge to be seen
    readonly property bool darkPage: { const k = Qt.color(t.cBg); return 0.2126 * k.r + 0.7152 * k.g + 0.0722 * k.b < 0.5 }
    spacing: 4
    opacity: enabled ? 1 : 0.45
    Accessible.role: Accessible.RadioButton
    Accessible.name: qsTr("Colour")
    // The colours' names, for tips and the screen reader
    function nameOf(name) {
        const names = {
            Red: qsTr("Red"), Orange: qsTr("Orange"), Yellow: qsTr("Yellow"), Green: qsTr("Green"),
            Blue: qsTr("Blue"), Black: qsTr("Black"), White: qsTr("White"), Pink: qsTr("Pink"),
            // (Whiteboard's inks and fills, src/whiteboard/WbIcons.js)
            Ink: qsTr("Ink"), Amber: qsTr("Amber"), Violet: qsTr("Violet"),
            "Light blue": qsTr("Light blue"), "Light red": qsTr("Light red"), "Light green": qsTr("Light green"),
            "Light amber": qsTr("Light amber"), "Light violet": qsTr("Light violet"), "Light grey": qsTr("Light grey")
        }
        return names[name] || name
    }

    Repeater {
        model: row.colours
        delegate: Item {
            id: sw
            required property var modelData
            readonly property bool on: Qt.colorEqual(row.current, modelData.hex)
            width: 24; height: 24
            Accessible.role: Accessible.RadioButton
            Accessible.name: row.nameOf(modelData.name)
            Accessible.checked: on
            // The ring: a gap in the page colour, then the accent
            Rectangle {
                visible: sw.on
                anchors.centerIn: parent
                width: 32; height: 32
                radius: row.c.square ? 0 : 16
                color: row.t.style === "mono" ? row.t.cText : row.c.accent
                Rectangle {
                    anchors.centerIn: parent
                    width: 28; height: 28
                    radius: row.c.square ? 0 : 14
                    color: row.t.cBg
                }
            }
            Rectangle {
                anchors.fill: parent
                radius: row.c.square ? 0 : width / 2
                color: sw.modelData.hex
                border.width: 1
                border.color: row.t.style === "mono" ? row.t.cText
                            : (row.darkPage ? Qt.rgba(1, 1, 1, 0.45) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.25))
            }
            MouseArea {
                id: swMouse
                anchors.fill: parent
                anchors.margins: -2
                hoverEnabled: true
                enabled: row.enabled
                onClicked: row.picked(sw.modelData.hex)
            }
            HoverTip { target: sw; hovered: swMouse.containsMouse; text: row.nameOf(sw.modelData.name) }
        }
    }
}
