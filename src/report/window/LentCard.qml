import QtQuick
import Zirah.Ui

// This computer was lent this week (src/lend): who, for how long, whether
// anything of yours was reached and what the walls stopped, and what was
// plugged in while it was lent. Report.report's "lent": [{icon, title, text}].
PlainCard {
    id: card
    property var rows: []
    implicitHeight: list.implicitHeight + 24
    Column {
        id: list
        x: 14; y: 12; width: card.width - 28
        spacing: 10
        Repeater {
            model: card.rows
            delegate: Item {
                id: row
                required property var modelData
                width: list.width; height: Math.max(32, words.implicitHeight)
                IconBox { id: box; anchors.verticalCenter: parent.verticalCenter; size: 32; path: WeekLook.icons[row.modelData.icon] || ""; hue: WeekLook.hueFor(row.modelData.icon) }
                TwoLines { id: words; anchors { left: box.right; leftMargin: 11; right: parent.right; verticalCenter: parent.verticalCenter } spacing: 1; titleSize: 12.5; textSize: 12; title: row.modelData.title; text: row.modelData.text || "" }
            }
        }
    }
}
