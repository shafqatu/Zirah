import QtQuick
import Zirah.Ui
import Zirah.Draw
import Zirah.Whiteboard
import "WbIcons.js" as Icons

// The Pen card (board Whiteboard › Board): ink, width, and the switches for
// tablet pressure and smoothing. The highlighter gets its own colours.
Popover {
    id: card
    property BoardCanvas canvas
    readonly property bool highlighter: canvas.tool === "highlighter"
    readonly property var d: canvas.defaults
    width: 250
    spacing: 12

    Text {
        text: card.highlighter ? qsTr("Highlighter") : qsTr("Pen")
        color: Tokens.text
        font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
    }
    ColourSwatches {
        colours: Tokens.mono ? Icons.monoInks : (card.highlighter ? Icons.highlights : Icons.inks)
        current: (card.highlighter ? card.d.hlColour : card.d.penColour) || "#2563EB"
        onPicked: (c) => card.canvas.setStyle(card.highlighter ? "hlColour" : "penColour", c.toString().toUpperCase())
    }
    Choice {
        width: parent.width
        cellHeight: 26
        options: [{ label: qsTr("Fine"), value: "fine" }, { label: qsTr("Medium"), value: "medium" }, { label: qsTr("Bold"), value: "bold" }]
        current: card.highlighter ? card.d.hlWidth : card.d.penWidth
        onPicked: (v) => card.canvas.setStyle(card.highlighter ? "hlWidth" : "penWidth", v)
    }
    Repeater {
        model: card.highlighter ? [] : [
            { key: "pressure", label: qsTr("Pressure"), sub: qsTr("Thicker where a tablet pen presses harder") },
            { key: "smooth", label: qsTr("Smooth my lines"), sub: qsTr("Evens out shaky strokes a little") }]
        delegate: Item {
            id: row
            required property var modelData
            width: card.width - 2 * card.padding
            height: Math.max(36, words.implicitHeight)
            Column {
                id: words
                width: parent.width - 48
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text { text: row.modelData.label; color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
                Text {
                    width: parent.width
                    wrapMode: Text.WordWrap
                    text: row.modelData.sub
                    color: Tokens.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Toggle {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                name: row.modelData.label
                checked: row.modelData.key === "pressure" ? card.canvas.pressure : card.canvas.smoothLines
                onToggled: (on) => { if (row.modelData.key === "pressure") card.canvas.pressure = on; else card.canvas.smoothLines = on }
            }
        }
    }
}
