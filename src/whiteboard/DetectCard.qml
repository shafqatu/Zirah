import QtQuick
import Zirah.Ui
import Zirah.Whiteboard
import "WbIcons.js" as Icons

// Detect shapes (board Whiteboard › Shape detection): the switch, the shapes
// it knows, and how it behaves.
Popover {
    id: card
    property BoardCanvas canvas
    width: 330
    padding: 14
    spacing: 10

    Item {
        width: parent.width; height: 22
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: qsTr("Detect shapes")
            color: Tokens.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        Toggle {
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            name: qsTr("Detect shapes")
            checked: card.canvas.detectShapes
            onToggled: (on) => card.canvas.detectShapes = on
        }
    }
    Grid {
        width: parent.width
        columns: 5
        rowSpacing: 8
        opacity: card.canvas.detectShapes ? 1 : 0.4
        Repeater {
            model: Icons.known
            Column {
                required property var modelData
                width: (card.width - 2 * card.padding) / 5
                spacing: 4
                PathIcon {
                    anchors.horizontalCenter: parent.horizontalCenter
                    size: 22; lineWidth: 1.8
                    path: parent.modelData.path
                    color: Tokens.mono ? Tokens.text : (Tokens.dark ? "#CBD5E1" : "#334155")
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTranslate("Whiteboard", parent.modelData.name)
                    color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
    }
    Text {
        width: parent.width
        wrapMode: Text.WordWrap
        lineHeight: 1.3
        text: Tokens.keys(qsTr("Lift the pen to tidy. A head drawn on a line's end makes it an arrow; lines join the shapes they're drawn between. Keep as drawn (or Ctrl+Z) gives your drawing back; Shift makes perfect squares, circles and straight lines."))
        color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
}
