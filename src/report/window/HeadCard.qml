import QtQuick
import Zirah.Ui

// The professor with what he has to say: a line above, the headline, a line under.
HeroCard {
    id: card
    property string move: "calm"
    property string above: ""
    property string title: ""
    property string text: ""
    property real titleSize: 21
    property real picture: height - 8
    property real gap: 18
    property bool one: true                  // the headline on one line
    default property alias trailing: side.data
    implicitHeight: 112
    content: [
        Professor {
            id: prof
            anchors.bottom: parent.bottom; anchors.bottomMargin: -1
            x: card.gap; width: card.picture; height: card.picture
            move: card.move
        },
        Column {
            anchors { left: prof.right; leftMargin: card.gap; right: side.left; rightMargin: 14; verticalCenter: parent.verticalCenter }
            spacing: 3
            Text { visible: text !== ""; width: parent.width; elide: Text.ElideRight; text: card.above; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
            Text {
                width: parent.width; text: card.title; textFormat: Text.PlainText
                wrapMode: card.one ? Text.NoWrap : Text.Wrap; elide: Text.ElideRight; maximumLineCount: card.one ? 1 : 2
                fontSizeMode: card.one ? Text.HorizontalFit : Text.FixedSize; minimumPixelSize: Theme.fs(15)
                color: WeekLook.heroInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(card.titleSize); font.weight: Font.Bold
                Accessible.role: Accessible.Heading
            }
            Text { visible: text !== ""; width: parent.width; wrapMode: Text.Wrap; text: card.text; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
        },
        Row { id: side; anchors { right: parent.right; rightMargin: 18; verticalCenter: parent.verticalCenter } spacing: 8 }
    ]
}
