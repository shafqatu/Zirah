import QtQuick
import Zirah.Ui

// A card floating over the board (the design's Pen, Style, Detect shapes,
// Frames and Shapes cards): solid, with the theme's edge and a soft or hard
// shadow. Content goes in a column with `padding`.
Item {
    id: pop
    property real padding: 14
    property alias spacing: column.spacing
    default property alias content: column.data
    property bool fixedHeight: false
    implicitWidth: 250
    implicitHeight: fixedHeight ? height : column.implicitHeight + 2 * padding

    // Shadow: soft in the modern themes, a hard offset in the classic ones
    Rectangle {
        visible: Tokens.hardShadow
        x: 3; y: 3; width: parent.width; height: parent.height
        color: Tokens.dark && Tokens.mono ? "#FFFFFF" : "#000000"
        opacity: Tokens.mono ? 1 : 0.3
    }
    Repeater {
        model: Tokens.hardShadow ? 0 : 4
        Rectangle {
            required property int index
            x: -index; y: 2 + index * 2
            width: pop.width + 2 * index; height: pop.height + index
            radius: Tokens.radius + index
            color: "#0F172A"
            opacity: 0.035
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: Tokens.radius
        color: Tokens.card
        border.width: 1
        border.color: Tokens.cardBorder
    }
    // Clicks on the card stay on the card
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }
    Column {
        id: column
        x: pop.padding; y: pop.padding
        width: pop.width - 2 * pop.padding
        spacing: 10
    }
}
