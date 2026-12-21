import QtQuick
import Zirah.Ui

// A line at the foot of the window that goes by itself.
Rectangle {
    id: toast
    property string words: ""
    function say(text) { words = text; opacity = 1; away.restart() }
    anchors.horizontalCenter: parent.horizontalCenter
    width: Math.min(line.implicitWidth + 32, parent.width - 48)
    height: line.implicitHeight + 18
    radius: FriendLook.square ? 0 : 10
    color: FriendLook.mono ? FriendLook.ink : FriendLook.dk ? "#F4F4F5" : "#1E293B"
    border.width: FriendLook.mono ? 1 : 0
    border.color: FriendLook.paper
    opacity: 0
    visible: opacity > 0
    Behavior on opacity { NumberAnimation { duration: Theme.dur } }
    Accessible.role: Accessible.AlertMessage
    Accessible.name: words
    Text {
        id: line
        anchors.centerIn: parent
        width: Math.min(implicitWidth, toast.parent.width - 80)
        text: toast.words; textFormat: Text.PlainText
        wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
        horizontalAlignment: Text.AlignHCenter
        color: FriendLook.mono ? FriendLook.paper : FriendLook.dk ? "#18181B" : "#FFFFFF"
        font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
    }
    Timer { id: away; interval: 6000; onTriggered: toast.opacity = 0 }
    MouseArea { anchors.fill: parent; onClicked: toast.opacity = 0 }
}
