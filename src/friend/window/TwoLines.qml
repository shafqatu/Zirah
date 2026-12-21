import QtQuick
import Zirah.Ui

// A line and the smaller one under it; names in them are always plain text.
Column {
    id: two
    property string title: ""
    property string text: ""
    property real titleSize: 14
    property real textSize: 12.5
    property int titleWeight: Font.DemiBold
    property color titleColor: Theme.c.text
    property color textColor: Theme.c.muted
    property bool one: false            // both on one line each, cut at the end
    property bool heading: false
    property bool centered: false
    spacing: 1
    Text {
        width: parent.width
        text: two.title; textFormat: Text.PlainText
        horizontalAlignment: two.centered ? Text.AlignHCenter : Text.AlignLeft
        wrapMode: two.one ? Text.NoWrap : Text.WrapAtWordBoundaryOrAnywhere
        elide: Text.ElideRight
        maximumLineCount: two.one ? 1 : 3
        color: two.titleColor; font.family: Theme.t.font; font.pixelSize: Theme.fs(two.titleSize); font.weight: two.titleWeight
        Accessible.role: two.heading ? Accessible.Heading : Accessible.StaticText
    }
    Text {
        visible: text !== ""
        width: parent.width
        text: two.text; textFormat: Text.PlainText
        horizontalAlignment: two.centered ? Text.AlignHCenter : Text.AlignLeft
        wrapMode: two.one ? Text.NoWrap : Text.Wrap
        elide: Text.ElideRight
        lineHeight: two.one ? 1 : 1.12
        color: two.textColor; font.family: Theme.t.font; font.pixelSize: Theme.fs(two.textSize)
    }
}
