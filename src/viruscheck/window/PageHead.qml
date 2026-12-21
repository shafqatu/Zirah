import QtQuick
import Zirah.Ui

Column {
    id: head
    property string title: ""
    property string text: ""
    spacing: 2
    Text {
        width: parent.width; text: head.title; textFormat: Text.PlainText; elide: Text.ElideMiddle
        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.Bold
        Accessible.role: Accessible.Heading
    }
    Text { width: parent.width; text: head.text; wrapMode: Text.Wrap; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(13) }
}
