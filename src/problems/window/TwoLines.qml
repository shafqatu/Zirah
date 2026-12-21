import QtQuick
import Zirah.Ui

// A line and the smaller one under it; names are always plain text.
Column {
    id: two
    property string title: ""
    property string text: ""
    property real titleSize: 14
    property real textSize: 12.5
    property bool one: false            // both on one line each, cut at the end
    property bool middle: false         // a file's name is cut in the middle
    spacing: 2
    Text {
        width: parent.width
        text: two.title; textFormat: Text.PlainText
        wrapMode: two.one ? Text.NoWrap : Text.WrapAtWordBoundaryOrAnywhere
        elide: two.middle ? Text.ElideMiddle : Text.ElideRight
        maximumLineCount: two.one ? 1 : 3
        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(two.titleSize); font.weight: Font.DemiBold
    }
    Text {
        visible: text !== ""
        width: parent.width
        text: two.text; textFormat: Text.PlainText
        wrapMode: two.one ? Text.NoWrap : Text.Wrap
        elide: Text.ElideRight
        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(two.textSize)
    }
}
