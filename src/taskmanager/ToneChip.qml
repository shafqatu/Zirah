import QtQuick
import Zirah.Ui
import "Tm.js" as Tm

// A chip in one of the design's tones: info (the accent), ok, warn, bad or
// none; with a dot for a state ("Running since 09:12", "Failed at 14:22")
Rectangle {
    id: chip
    property string text: ""
    property string tone: "info"
    property bool dot: false
    property real fontSize: 11.5
    property real maxWidth: 1e6        // longer words are cut short ("…", in full in the tip)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var k: Tm.tone(tone, t, c)
    visible: text !== ""
    implicitWidth: label.implicitWidth + (dot ? 11 : 0) + 16
    implicitHeight: 20
    width: Math.min(implicitWidth, maxWidth); height: implicitHeight
    radius: c.chipRadius
    color: k.soft
    border.width: c.mono || tone === "none" ? 1 : 0
    border.color: c.mono ? c.text : k.line
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 5
        Rectangle {
            visible: chip.dot
            anchors.verticalCenter: parent.verticalCenter
            width: 6; height: 6; radius: chip.c.square ? 0 : 3
            color: chip.k.fill
        }
        Text {
            id: label
            width: Math.min(implicitWidth, chip.width - 16 - (chip.dot ? 11 : 0))
            elide: Text.ElideRight
            text: chip.text
            color: chip.k.ink
            font.family: chip.t.font; font.pixelSize: Theme.fs(chip.fontSize); font.weight: Font.DemiBold
        }
    }
}
