import QtQuick
import Zirah.Ui
import "Paint.js" as Paint

// A line icon in a small square tinted with its own colour (the boards'
// icon boxes): a VPN in the list, a device on the hotspot, a network.
Rectangle {
    id: box
    property string path
    property color hue: "#64748B"
    property int glyph: Math.round(width * 0.53)
    readonly property var c: Theme.c
    readonly property var p: Paint.hue(hue, Theme.t, c)
    width: 32; height: width
    radius: c.square ? 0 : Math.round(width / 4)
    color: c.mono ? c.bg : p.soft
    border.width: c.mono ? 1 : 0
    border.color: c.text
    PathIcon { anchors.centerIn: parent; size: box.glyph; lineWidth: 2; color: box.c.mono ? box.c.text : box.p.ink; path: box.path }
}
