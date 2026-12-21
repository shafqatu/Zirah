import QtQuick
import Zirah.Ui

// Words on a page: names of files and drives are always plain text.
Text {
    property real size: 13
    property bool strong: false
    property bool soft: false
    textFormat: Text.PlainText
    wrapMode: Text.Wrap
    color: soft ? Theme.c.muted : Theme.c.text
    font.family: Theme.t.font
    font.pixelSize: Theme.fs(size)
    font.weight: strong ? Font.DemiBold : Font.Normal
}
