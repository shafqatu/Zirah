import QtQuick
import Zirah.Ui
import Zirah.Audio

// A song's sound in a lilac tag ("FLAC · 24-bit · 96 kHz", "Album loudness −6.2 dB"),
// or, over the dark stage, a white-edged one.
Rectangle {
    id: tag
    property string text: ""
    property bool onStage: false
    implicitWidth: label.implicitWidth + 14
    implicitHeight: 20
    radius: Tokens.square ? 0 : 4
    color: onStage ? (Tokens.mono ? "#FFFFFF" : Qt.rgba(0, 0, 0, 0.35)) : Tokens.tagBg
    border.width: onStage || Tokens.mono ? 1 : 0
    border.color: onStage ? (Tokens.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.55)) : Tokens.tagBorder
    Text {
        id: label
        anchors.centerIn: parent
        text: tag.text
        color: tag.onStage ? (Tokens.mono ? "#000000" : "#FFFFFF") : Tokens.tagInk
        font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold
    }
}
