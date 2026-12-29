import QtQuick
import Zirah.Ui

// A card: an icon box, a title, a line or two, and whatever goes on its right
// (below: under the words, for a card in the narrow side of the playing page)
Rectangle {
    id: card
    property string icon: ""
    property string hue: "blue"
    property var lu
    property string title: ""
    property string text: ""
    property int boxSize: 30
    property bool below: false
    default property alias extra: extraRow.data
    implicitHeight: Math.max(row.implicitHeight, boxSize) + 20
    implicitWidth: 300
    radius: Theme.c.radius
    color: Theme.c.card
    border.color: Theme.c.cardBorder
    border.width: 1
    Row {
        id: row
        x: 12
        y: 10
        width: parent.width - 24
        spacing: 10
        IconBox { id: ib; icon: card.icon; hue: card.hue; lu: card.lu; boxSize: card.boxSize; anchors.verticalCenter: parent.verticalCenter }
        Column {
            id: words
            width: row.width - ib.width - (card.below ? 10 : extraRow.width + (extraRow.width > 0 ? 20 : 10))
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Words { width: parent.width; text: card.title; size: 13; weight: Font.DemiBold; visible: text !== "" }
            Words { width: parent.width; text: card.text; size: 11.5; muted: true; visible: text !== "" }
        }
        Row {
            id: extraRow
            parent: card.below ? words : row
            anchors.verticalCenter: card.below ? undefined : parent.verticalCenter
            spacing: 8
        }
    }
}
