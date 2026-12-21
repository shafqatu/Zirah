import QtQuick
import Zirah.Ui
import "CpItems.js" as CpItems

// One question in a list: its topic's picture (search results), the question,
// and the topic's name at the right.
Rectangle {
    id: row
    property string text: ""
    property string icon: ""            // an app's id, or "cp:displays"; "" for none
    property string side: ""
    property bool current: false
    signal clicked()
    readonly property var c: Theme.c
    height: Math.max(46, Theme.fs(15.5) * 2.9)
    radius: c.itemRadius
    color: mouse.pressed ? Theme.t.press : mouse.containsMouse || current ? c.hover : "transparent"
    border.width: activeFocus ? 2 : 0
    border.color: c.accent
    activeFocusOnTab: true
    Accessible.role: Accessible.Link
    Accessible.name: side !== "" ? text + ", " + side : text
    Accessible.onPressAction: clicked()
    Keys.onReturnPressed: clicked()
    Keys.onSpacePressed: clicked()
    TopicIcon { id: pic; visible: row.icon !== ""; x: 12; anchors.verticalCenter: parent.verticalCenter; icon: row.icon; size: 28 }
    Text {
        x: row.icon !== "" ? 52 : 14
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width - x - (sideText.visible ? sideText.width + 26 : 14)
        text: row.text
        elide: Text.ElideRight
        color: row.c.text
        font.family: Theme.t.font; font.pixelSize: Theme.fs(15.5); font.weight: Font.DemiBold
    }
    Text {
        id: sideText
        visible: row.side !== "" && row.width > 420
        anchors.right: parent.right; anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        text: row.side
        color: row.c.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(13.5)
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: row.clicked() }
}
