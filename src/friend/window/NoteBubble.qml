import QtQuick
import Zirah.Ui

// A note on the friend's screen, as they see it there.
Rectangle {
    id: bubble
    property string text: ""
    property real size: 1                // the friend's screen is drawn smaller here
    color: FriendLook.mono ? FriendLook.paper : FriendLook.dk ? "#134E4A" : FriendLook.classic ? "#CDEBE7" : "#F0FDFA"
    readonly property color words: FriendLook.mono ? FriendLook.ink : FriendLook.dk ? "#FFFFFF" : "#134E4A"
    width: Math.round(190 * size)
    height: line.implicitHeight + Math.round(22 * size)
    radius: FriendLook.square ? 0 : 10 * size
    border.width: 2; border.color: FriendLook.samFill
    Text {
        id: line
        x: Math.round(14 * bubble.size); y: Math.round(11 * bubble.size); width: parent.width - 2 * x
        text: bubble.text; textFormat: Text.PlainText; wrapMode: Text.WrapAtWordBoundaryOrAnywhere
        color: bubble.words
        lineHeight: 1.15
        font.family: Theme.t.font; font.pixelSize: Math.max(11, Math.round(14 * bubble.size)); font.weight: Font.DemiBold
    }
}
