import QtQuick
import Zirah.Ui

PlainCard {
    id: card
    property var rows: []
    implicitHeight: Math.max(178, list.y + list.implicitHeight + 12)
    Text { x: 13; y: 10; text: qsTr("The computer"); color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
    Column {
        id: list
        x: 13; y: 37; width: card.width - 26
        spacing: 10
        Repeater {
            model: card.rows
            delegate: Item {
                id: row
                required property var modelData
                width: list.width; height: Math.max(32, words.implicitHeight)
                IconBox { id: box; anchors.verticalCenter: parent.verticalCenter; size: 30; path: WeekLook.icons[row.modelData.icon] || ""; hue: WeekLook.hueFor(row.modelData.icon) }
                TwoLines { id: words; anchors { left: box.right; leftMargin: 10; right: parent.right; verticalCenter: parent.verticalCenter } spacing: 0; titleSize: 12.5; textSize: 11.5; title: row.modelData.title; text: row.modelData.text }
            }
        }
    }
}
