import QtQuick
import Zirah.Ui

// The line above a list or a page: Back (it says where to), the place's name,
// and All topics.
Item {
    id: bar
    property var host
    property string name: ""
    height: 52
    readonly property var c: Theme.c
    PushButton {
        id: backButton
        x: 14; anchors.verticalCenter: parent.verticalCenter
        width: Math.min(implicitWidth, bar.width * 0.45); height: 32
        fontSize: 13.5; padding: 14
        // (a question is too long a name for a button)
        text: "‹  " + (bar.host.before && bar.host.before.view === "page" ? qsTr("Back") : bar.host.backName)
        Accessible.name: qsTr("Back to %1").arg(bar.host.backName)
        property string command: "back"
        onClicked: bar.host.run("back")
        HoverHandler { id: backHover }
        HoverTip { target: backButton; hovered: backHover.hovered; command: "back"; text: qsTr("Back") }
    }
    Text {
        anchors.left: backButton.right; anchors.leftMargin: 14
        anchors.right: allButton.left; anchors.rightMargin: 14
        anchors.verticalCenter: parent.verticalCenter
        text: bar.name; elide: Text.ElideRight
        color: bar.c.text
        font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
    }
    PushButton {
        id: allButton
        anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
        height: 32; fontSize: 13.5; padding: 14
        text: qsTr("All topics")
        property string command: "home"
        onClicked: bar.host.run("home")
    }
    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: bar.c.divider }
}
