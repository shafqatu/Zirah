import QtQuick
import Zirah.Ui

// The professor's card: him on the left, what he says beside him.
HeroCard {
    id: card
    property string move: "calm"
    property bool loop: false
    property string title: ""
    property string text: ""
    property color titleColor: VirusLook.vInk
    property real titleSize: 27
    property real picture: Math.min(height, 190) - 14
    // (a small window: the numbers go under the words)
    readonly property bool narrow: side.width > 0 && width < 780
    readonly property real extra: narrow ? side.height + 14 : 0
    default property alias trailing: side.data
    content: [
        Professor {
            id: prof
            anchors.bottom: parent.bottom
            anchors.bottomMargin: -1
            x: 26; width: card.picture; height: card.picture
            move: card.move; loop: card.loop
        },
        Column {
            id: said
            anchors.verticalCenter: parent.verticalCenter
            anchors.verticalCenterOffset: -card.extra / 2
            anchors.left: prof.right; anchors.leftMargin: 22
            width: (card.narrow || side.width === 0 ? parent.width - 22 : side.x - 16) - x
            spacing: 7
            Text {
                width: parent.width; text: card.title; textFormat: Text.PlainText; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
                color: card.titleColor; font.family: Theme.t.font; font.pixelSize: Theme.fs(card.titleSize); font.weight: Font.Bold
                Accessible.role: Accessible.Heading
            }
            Text { width: parent.width; text: card.text; textFormat: Text.PlainText; wrapMode: Text.Wrap; lineHeight: 1.25; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14) }
        },
        Row {
            id: side
            x: card.narrow ? said.x : parent.width - width - 36
            y: card.narrow ? said.y + said.height + 14 : (parent.height - height) / 2
            spacing: 18
        }
    ]
}
