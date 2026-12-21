import QtQuick
import Zirah.Ui
import "Paint.js" as Paint

// A small label on Network's VPN, Hotspot and Metered pages: plain, or
// toned (ok, warn, bad, info), with an optional icon; on a deep hero it
// takes the hero's own chip colours (`deep`: Paint.deep(…)).
Rectangle {
    id: pill
    property string text
    property string tone: ""            // ok, warn, bad, info, or plain
    property string icon: ""
    property var deep: null
    property bool monoFace: false
    property real fontSize: 11
    readonly property var c: Theme.c
    readonly property var t: Theme.t
    readonly property color ink: deep ? deep.text
                               : c.mono ? c.text
                               : tone === "ok" ? c.ok : tone === "warn" ? c.warn : tone === "bad" ? c.bad : tone === "info" ? c.accent : c.text
    implicitWidth: row.implicitWidth + 16
    implicitHeight: 22
    radius: c.square ? 0 : height / 2
    color: deep ? deep.chip
         : c.mono ? c.bg
         : tone !== "" ? Paint.alpha(ink, t.dark ? 0.2 : 0.13) : c.card
    border.width: deep ? 1 : (c.mono || tone === "") ? 1 : 0
    border.color: deep ? deep.chipBorder : c.mono ? c.text : c.cardBorder
    Accessible.role: Accessible.StaticText
    Accessible.name: text
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 5
        PathIcon {
            visible: pill.icon !== ""
            anchors.verticalCenter: parent.verticalCenter
            size: 12; lineWidth: 2.4
            color: pill.ink
            path: pill.icon
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: pill.text
            color: pill.ink
            font.family: pill.monoFace ? pill.t.monoFont : pill.t.font
            font.pixelSize: Theme.fs(pill.fontSize); font.weight: Font.DemiBold
        }
    }
}
