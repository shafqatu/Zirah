import QtQuick
import Zirah.Ui

// A Linux box's tile in the shell, as Lockers draws it: its letter on its
// hue (from boxanswers.cpp, as zirah-box-doors tells it). The badge on the
// sign-in light, its card, and the question which box a link goes to.
Rectangle {
    id: badge
    property string letter: "?"
    property string hue: "#64748B"
    property int size: 34
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    width: size; height: size
    radius: t.popRadius === 0 ? 0 : Math.round(size * 0.26)
    color: mono ? "#FFFFFF" : hue
    border.width: mono ? 1 : 0; border.color: "#000000"
    gradient: mono ? null : shine
    Gradient { id: shine; GradientStop { position: 0; color: Qt.lighter(badge.hue, 1.18) } GradientStop { position: 1; color: badge.hue } }
    Text {
        textFormat: Text.PlainText
        anchors.centerIn: parent
        text: badge.letter
        color: badge.mono ? "#000000" : "#FFFFFF"
        font.family: badge.t.font; font.pixelSize: Math.round(badge.size * 0.48); font.weight: Font.Bold
    }
}
