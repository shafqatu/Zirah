import QtQuick
import Zirah.Ui
import Zirah.Paint
import "PaintIcons.js" as Icons

// The tools down the left: painting, then selecting, then Adjust and Filters;
// the two colours at the foot (a click on the one behind swaps them)
Item {
    id: rail
    property string tool: "brush"
    signal chosen(string id)
    signal colourClicked()
    signal swapClicked()
    implicitWidth: 50

    readonly property var names: ({
        brush: qsTr("Brush"), pencil: qsTr("Pencil"), spray: qsTr("Spray"), eraser: qsTr("Eraser"), fill: qsTr("Fill"),
        shapes: qsTr("Shapes"), text: qsTr("Text"), picker: qsTr("Pick a colour"), rect: qsTr("Select a rectangle"),
        lasso: qsTr("Lasso"), wand: qsTr("Magic wand"), move: qsTr("Move"), crop: qsTr("Crop"), adjust: qsTr("Adjust"), filters: qsTr("Filters")
    })

    // Closer together when the window is low: at the smallest window the last
    // tools lay over the two colours (25 Dec 2026)
    readonly property int buttons: Icons.rail.filter(function (r) { return !!r }).length
    readonly property int lines: Icons.rail.length - buttons
    readonly property real room: height - 7 - 9 - 36 - 8
    readonly property bool tight: buttons * 36 + lines * 9 + (Icons.rail.length - 1) * 3 > room
    readonly property real buttonHeight: tight ? Math.max(26, Math.floor((room - lines * 5 - (Icons.rail.length - 1)) / buttons)) : 36
    Column {
        y: 7
        anchors.horizontalCenter: parent.horizontalCenter
        spacing: rail.tight ? 1 : 3
        Repeater {
            model: Icons.rail
            delegate: Item {
                required property var modelData
                width: 38
                height: modelData ? rail.buttonHeight : (rail.tight ? 5 : 9)
                Rectangle {
                    visible: !parent.modelData
                    anchors.centerIn: parent
                    width: 26; height: 1
                    color: Tokens.line
                }
                RailButton {
                    visible: !!parent.modelData
                    anchors.fill: parent
                    path: parent.modelData ? parent.modelData.path : ""
                    label: parent.modelData ? rail.names[parent.modelData.id] + (parent.modelData.key ? "  (" + parent.modelData.key + ")" : "") : ""
                    command: parent.modelData ? "tool:" + parent.modelData.id : ""
                    on: parent.modelData ? (rail.tool === parent.modelData.id || (parent.modelData.id === "wand" && rail.tool === "samecolour")) : false
                    onClicked: rail.chosen(parent.modelData.id)
                }
            }
        }
    }

    // The two colours: the one in front paints
    Item {
        id: swatches
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom; anchors.bottomMargin: 9
        width: 36; height: 36
        Rectangle {
            x: 14; y: 14; width: 22; height: 22
            radius: Tokens.round ? 11 : 0
            color: PaintApp.colour2
            border.width: 1; border.color: Tokens.mono ? Tokens.ink : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.22)
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Second colour; swap the two (X)")
            MouseArea { id: swapMouse; anchors.fill: parent; hoverEnabled: true; onClicked: rail.swapClicked() }
            HoverTip { target: swapMouse; hovered: swapMouse.containsMouse; command: "swap"; text: qsTr("Second colour; swap the two (X)") }
        }
        Item {
            width: 24; height: 24
            Rectangle {   // a soft shadow under the front colour
                visible: !Tokens.mono
                y: 1; width: parent.width; height: parent.height
                radius: Tokens.round ? 12 : 0
                color: Qt.rgba(0, 0, 0, 0.25)
            }
            Rectangle {
                anchors.fill: parent
                radius: Tokens.round ? 12 : 0
                color: PaintApp.colour
                border.width: 1; border.color: Tokens.mono ? Tokens.ink : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.22)
            }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Colour")
            MouseArea { id: colourMouse; anchors.fill: parent; hoverEnabled: true; onClicked: rail.colourClicked() }
            HoverTip { target: colourMouse; hovered: colourMouse.containsMouse; text: qsTr("Choose the colour") }
        }
    }
}
