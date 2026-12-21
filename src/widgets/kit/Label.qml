import QtQuick
import Zirah.Ui

// Text in the look: big (20, bold), huge (50, light: a clock), large (40,
// light), small (11.5), muted, bold. Plain text only. Wraps when given a width.
Text {
    property bool big: false
    property bool huge: false
    property bool large: false
    property bool small: false
    property bool muted: false
    property bool bold: false
    color: muted ? Look.muted : Look.ink
    font.family: Look.font
    font.pixelSize: Theme.fs(huge ? 50 : large ? 40 : big ? 20 : small ? 11.5 : 13)
    font.weight: huge || large ? Font.Light : (big || bold) ? Font.Bold : Font.Normal
    textFormat: Text.PlainText
    wrapMode: Text.Wrap
}
