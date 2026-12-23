import QtQuick
import Zirah.Ui
import Zirah.Shell

// The brass key in a circle at the head of every Lend card (a square in the square looks)
Item {
    id: badge
    property int size: 44
    width: size; height: size
    readonly property var lk: LendLook

    // (its soft brass shadow: 0 4px 12px, drawn in two steps)
    Repeater {
        model: badge.lk.badgeShadow ? 2 : 0
        delegate: Rectangle {
            required property int index
            x: -index; y: 3 + index * 2
            width: badge.size + 2 * index; height: badge.size + index
            radius: badge.lk.square ? 0 : width / 2
            color: Qt.rgba(122 / 255, 79 / 255, 10 / 255, 0.16 - index * 0.07)
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: badge.lk.square ? 0 : width / 2
        border.width: badge.lk.mono ? 1.5 : 0
        border.color: badge.lk.pen
        gradient: Gradient {
            GradientStop { position: 0; color: badge.lk.badgeTop }
            GradientStop { position: 1; color: badge.lk.badgeBottom }
        }
    }
    PathIcon {
        anchors.centerIn: parent
        size: Math.round(badge.size * 0.55)
        lineWidth: 2.2
        color: badge.lk.badgeInk
        path: badge.lk.keyPath
    }
}
