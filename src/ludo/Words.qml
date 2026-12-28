import QtQuick
import Zirah.Ui

// Text in the window's font and colours: size in the design's pixels
Text {
    property real size: 13
    property int weight: Font.Normal
    property bool muted: false
    font.family: Theme.t.font
    font.pixelSize: Theme.fs(size)
    font.weight: weight
    color: muted ? Theme.c.muted : Theme.c.text
    wrapMode: Text.WordWrap
    textFormat: Text.PlainText
    elide: wrapMode === Text.NoWrap ? Text.ElideRight : Text.ElideNone
}
