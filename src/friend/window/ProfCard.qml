import QtQuick
import Zirah.Ui

// The professor's card: him on the left, what he says beside him, and what
// stands on the right (numbers).
HeroCard {
    id: card
    property string move: "calm"
    property bool loop: false
    property string title: ""
    property string text: ""
    property color titleColor: FriendLook.samInk
    property real titleSize: 25
    property real textSize: 13.5
    property real picture: height - 10
    property real indent: 26
    property real sunk: 0               // how far the foot of his picture is below the card
    property real wordsWidth: 4000           // at most
    property real numbersApart: 24
    readonly property real implicitWords: said.implicitHeight
    default property alias trailing: side.data
    content: [
        Professor {
            id: prof
            anchors.bottom: parent.bottom
            anchors.bottomMargin: -1 - card.sunk
            x: card.indent; width: card.picture; height: card.picture
            move: card.move; loop: card.loop
        },
        TwoLines {
            id: said
            anchors { left: prof.right; leftMargin: 22; verticalCenter: parent.verticalCenter }
            width: Math.min(card.wordsWidth, side.x - (side.width > 0 ? 16 : 0) - x)
            spacing: 5
            heading: true
            titleWeight: Font.Bold
            title: card.title; titleSize: card.titleSize; titleColor: card.titleColor
            text: card.text; textSize: card.textSize; textColor: Theme.c.text
        },
        Row { id: side; anchors { right: parent.right; rightMargin: card.indent + 2; verticalCenter: parent.verticalCenter } spacing: card.numbersApart }
    ]
}
