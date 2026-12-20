import QtQuick
import Ferrix.Ui
import "Paint.js" as Paint

// A provider's letters in a small square of its colour (the board "Any VPN"):
// letters, never anyone's own sign.
Rectangle {
    id: m
    property string text
    property color hue: "#4F46E5"
    readonly property var c: Theme.c
    readonly property var p: Paint.hue(hue, Theme.t, c)
    width: 34; height: width
    radius: c.square ? 0 : Math.round(width * 0.26)
    color: c.mono ? c.bg : p.soft
    border.width: 1
    border.color: c.mono ? c.text : p.line
    Text { anchors.centerIn: parent; text: m.text; color: m.c.mono ? m.c.text : m.p.ink; font.family: Theme.t.font; font.pixelSize: Math.round(m.width * 0.41); font.weight: Font.Bold }
}
