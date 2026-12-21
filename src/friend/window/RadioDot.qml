import QtQuick
import Zirah.Ui

Rectangle {
    property bool on: false
    property color hue: Theme.c.accent
    width: 18; height: 18; radius: 9
    color: on ? (FriendLook.mono ? FriendLook.paper : "#FFFFFF") : "transparent"
    border.width: on ? 5.5 : 1.5
    border.color: FriendLook.mono ? FriendLook.ink : on ? hue : FriendLook.classic ? FriendLook.t.cardBorder : FriendLook.dk ? FriendLook.w(0.4) : FriendLook.n(0.3)
}
