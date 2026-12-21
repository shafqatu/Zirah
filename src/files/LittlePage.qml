import QtQuick
import Zirah.Ui

// One version of a file as a little page: paper, with the shape of what's on
// it (image://oldpage, oldfile.cpp).
Rectangle {
    id: paper
    property string source: ""
    property bool picked: false
    readonly property var t: Theme.t
    readonly property bool mono: t.style === "mono"
    width: 48; height: 60
    radius: t.appRadius === 0 ? 0 : Math.max(2, Math.round(width / 16))
    color: t.dark && !mono ? "#EFEDE6" : "#FFFFFF"
    border.width: 1
    border.color: mono ? "#000000" : t.dark ? Qt.rgba(1, 1, 1, 0.25) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.3)
    Image {
        anchors.fill: parent; anchors.margins: 1
        source: paper.source !== "" && paper.mono ? paper.source + "?ink" : paper.source
        asynchronous: true
        cache: false
        sourceSize: Qt.size(Math.round(width * Screen.devicePixelRatio), Math.round(height * Screen.devicePixelRatio))
    }
    Rectangle {
        visible: paper.picked
        anchors.fill: parent; anchors.margins: -4
        radius: paper.radius === 0 ? 0 : paper.radius + 4
        color: "transparent"
        border.width: 3
        border.color: paper.mono ? paper.t.cText : paper.t.accent
    }
}
