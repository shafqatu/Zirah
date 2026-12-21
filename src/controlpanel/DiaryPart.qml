import QtQuick
import Zirah.Ui

// One of the two lists of putting back: what goes back, what stays (DiaryBack.qml)
Card {
    id: part
    readonly property var t: Theme.t
    property string title
    property var rows: []       // {a, b, d}: what, how, its sign
    property var mood           // {ink, soft}

    component Words: Text {
        textFormat: Text.PlainText
        color: part.c.text
        font.family: part.t.font; font.pixelSize: Theme.fs(12.5)
        wrapMode: Text.Wrap
    }

    Item {
        width: parent.width; height: head.implicitHeight + 22
        Words { id: head; x: 16; y: 13; width: parent.width - 32; text: part.title; font.pixelSize: Theme.fs(13.5); font.weight: Font.Bold; Accessible.role: Accessible.Heading; Accessible.name: text }
    }
    Repeater {
        model: part.rows
        delegate: Item {
            id: row
            required property var modelData
            width: parent.width; height: Math.max(52, texts.implicitHeight + 16)
            Rectangle { width: parent.width; height: 1; color: part.c.divider }
            Rectangle {
                id: sign
                x: 16; anchors.verticalCenter: parent.verticalCenter
                width: 28; height: 28; radius: part.c.square ? 0 : 7
                color: part.mood.soft; border.width: part.c.mono ? 1 : 0; border.color: part.c.text
                PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2; path: row.modelData.d; color: part.mood.ink }
            }
            Column {
                id: texts
                anchors.left: sign.right; anchors.leftMargin: 12
                anchors.right: parent.right; anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Words { width: parent.width; text: Say.digits(row.modelData.a); font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Words { width: parent.width; maximumLineCount: 2; elide: Text.ElideRight; text: Say.digits(row.modelData.b); color: part.c.muted; font.pixelSize: Theme.fs(12) }
            }
        }
    }
}
