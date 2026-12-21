import QtQuick
import Zirah.Ui
import Zirah.Shell

// What a card of a friend's visit throws on the screen: hard in the classic
// looks, soft in the others. Its window keeps 8 points free for it.
Item {
    id: shadow
    required property Item of
    readonly property bool hard: Theme.t.hardShadow ? true : false
    visible: of.visible
    Rectangle {
        visible: shadow.hard
        x: shadow.of.x + 4; y: shadow.of.y + 4; width: shadow.of.width; height: shadow.of.height; radius: shadow.of.radius
        color: Qt.rgba(0, 0, 0, FriendLook.mono ? 1 : 0.35)
    }
    Repeater {
        model: shadow.hard || FriendLook.mono ? 0 : 6
        delegate: Rectangle {
            required property int index
            x: shadow.of.x - index; y: shadow.of.y - index + 2
            width: shadow.of.width + 2 * index; height: shadow.of.height + 2 * index
            radius: shadow.of.radius + index
            color: Qt.rgba(0, 0, 0, 0.045)
        }
    }
}
