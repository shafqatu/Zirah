import QtQuick
import Zirah.Ui

// A card: an icon box, a title, a line or two, and whatever goes on its right
Rectangle {
    id: card
    property string icon: ""
    property string hue: "blue"
    property var lu
    property string title: ""
    property string text: ""
    property int boxSize: 30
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
            width: row.width - ib.width - extraRow.width - (extraRow.width > 0 ? 20 : 10)
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Words { width: parent.width; text: card.title; size: 13; weight: Font.DemiBold; visible: text !== "" }
            Words { width: parent.width; text: card.text; size: 11.5; muted: true; visible: text !== "" }
        }
        Row {
            id: extraRow
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
        }
    }
}
