import QtQuick
import Zirah.Ui

// A small status label with a dot: ok, warn, bad or none.
Rectangle {
    id: chip
    property string text: ""
    property string kind: "ok"
    property bool dot: true
    readonly property var c: Theme.c
    readonly property color dotColor: kind === "warn" ? c.warn : (kind === "bad" ? c.bad : (kind === "ok" ? c.ok : c.muted))
    implicitWidth: row.implicitWidth + 18
    implicitHeight: 22
    radius: c.chipRadius
    // Mono: the page's own colour with an outline in its ink (it was white
    // on white in Mono Inverted, where the text is white)
    color: c.mono ? c.bg : (kind === "warn" || kind === "bad" ? Qt.rgba(dotColor.r, dotColor.g, dotColor.b, 0.16) : c.segBg)
    border.width: c.mono ? 1 : 0
    border.color: c.text
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 6
        Rectangle {
            visible: chip.dot
            anchors.verticalCenter: parent.verticalCenter
            width: 7; height: 7; radius: chip.c.square ? 0 : 3.5
            color: chip.dotColor
        }
        Text {
            text: chip.text
            color: chip.c.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }
}
