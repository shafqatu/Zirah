import QtQuick
import Zirah.Ui

// A line that wants to be read, washed in a colour. Its text has the strong
// part in <b>…</b>; a name put into it goes through FriendLook.plain first.
Rectangle {
    id: strip
    property color hue: FriendLook.red
    property string icon: FriendLook.icons.phone
    property string text: ""
    readonly property var h: FriendLook.hue(hue)
    implicitHeight: Math.max(50, said.implicitHeight + 22)
    radius: FriendLook.cardR
    color: FriendLook.mono ? FriendLook.paper : h.wash
    border.width: FriendLook.mono ? 2 : 1
    border.color: FriendLook.mono ? FriendLook.ink : h.line
    Accessible.role: Accessible.StaticText
    Accessible.name: text.replace(/<[^>]*>/g, "")
    PathIcon { id: ic; x: 16; anchors.verticalCenter: parent.verticalCenter; size: 20; lineWidth: 2.2; path: strip.icon; color: strip.h.ink }
    Text {
        id: said
        anchors { left: ic.right; leftMargin: 13; right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
        textFormat: Text.StyledText; wrapMode: Text.Wrap
        text: strip.text
        lineHeight: 1.1
        color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(13)
        Accessible.ignored: true
    }
}
