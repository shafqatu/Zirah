import QtQuick
import Zirah.Ui
import Zirah.Shell

// The friend: the first letter of their name, on their green.
Rectangle {
    id: face
    property real size: 36
    property string name: ""
    property bool asleep: false
    width: size; height: size; radius: size / 2
    color: asleep && !FriendLook.mono ? FriendLook.mix(FriendLook.samFill, FriendLook.dk ? "#52525B" : "#CBD5E1", 0.6) : FriendLook.samFill
    Text {
        anchors.centerIn: parent
        text: Array.from(face.name)[0] ? Array.from(face.name)[0].toLocaleUpperCase() : ""
        textFormat: Text.PlainText
        color: FriendLook.onFill
        font.family: Theme.t.font; font.pixelSize: Math.round(face.size * 0.46); font.weight: Font.Bold
    }
}
