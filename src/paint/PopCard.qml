import QtQuick
import Zirah.Ui

// A card that pops up over the picture (brushes, blend modes): solid, with
// the theme's shadow, bevel or one-bit outline
Item {
    id: card
    default property alias content: inner.data
    property real padding: 14
    property real radius: Tokens.r
    readonly property real innerWidth: width - 2 * padding
    implicitHeight: inner.childrenRect.height + 2 * padding

    // Soft shadow, or the hard offset of the classic and one-bit themes
    Repeater {
        model: Tokens.square ? 0 : 8
        delegate: Rectangle {
            required property int index
            readonly property real g: index * 2.5 - 4
            x: -g; y: 8 - g
            width: card.width + 2 * g; height: card.height + 2 * g
            radius: card.radius + Math.max(0, g)
            color: Qt.rgba(15 / 255, 23 / 255, 42 / 255, Tokens.dark ? 0.06 : 0.022)
        }
    }
    Rectangle {
        visible: Tokens.square
        x: 3; y: 3; width: parent.width; height: parent.height
        color: Tokens.mono ? Tokens.ink : Qt.rgba(0, 0, 0, 0.35)
    }
    Rectangle {
        anchors.fill: parent
        radius: card.radius
        color: Tokens.pop
        border.width: 1
        border.color: Tokens.popBorder
    }
    Item {   // the classic themes' bevel
        visible: Theme.t.bevel === true
        anchors.fill: parent; anchors.margins: 1
        Rectangle { anchors { left: parent.left; right: parent.right; top: parent.top } height: 1; color: Theme.t.bevelLight }
        Rectangle { anchors { left: parent.left; top: parent.top; bottom: parent.bottom } width: 1; color: Theme.t.bevelLight }
        Rectangle { anchors { left: parent.left; right: parent.right; bottom: parent.bottom } height: 1; color: Theme.t.bevelDark }
        Rectangle { anchors { right: parent.right; top: parent.top; bottom: parent.bottom } width: 1; color: Theme.t.bevelDark }
    }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onWheel: (w) => w.accepted = true }
    Item {
        id: inner
        x: card.padding; y: card.padding
        width: card.width - 2 * card.padding
        height: childrenRect.height
    }
}
