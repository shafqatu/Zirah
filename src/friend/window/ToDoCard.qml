import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// What to do, side by side: { d, hue, title, text, link, act }
PlainCard {
    id: card
    property string title: ""
    property var rows: []
    implicitHeight: col.implicitHeight + 32
    ColumnLayout {
        id: col
        x: 20; y: 15; width: parent.width - 40
        spacing: 13
        Text {
            visible: text !== ""
            Layout.fillWidth: true
            text: card.title; wrapMode: Text.Wrap
            color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.Bold
            Accessible.role: Accessible.Heading
        }
        RowLayout {
            Layout.fillWidth: true
            spacing: 18
            Repeater {
                model: card.rows
                delegate: RowLayout {
                    id: row
                    required property var modelData
                    Layout.fillWidth: true
                    Layout.preferredWidth: 100
                    Layout.alignment: Qt.AlignVCenter
                    spacing: 13
                    IconBox { Layout.preferredWidth: size; Layout.preferredHeight: size; size: 40; path: row.modelData.d; hue: row.modelData.hue }
                    Column {
                        Layout.fillWidth: true
                        spacing: 2
                        TwoLines { width: parent.width; title: row.modelData.title; titleSize: 13.5; text: row.modelData.text; textSize: 12 }
                        LinkText { visible: text !== ""; text: row.modelData.link || ""; font.pixelSize: Theme.fs(12.5); onClicked: row.modelData.act() }
                    }
                }
            }
        }
    }
}
