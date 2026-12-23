import QtQuick
import Zirah.Ui
import Zirah.Shell

// One of the things that stay the owner's: its icon dimmed under a steel lock
// (look: a brass eye instead, the icon as it is: Partner's folder to look at)
Column {
    id: tile
    property string icon: ""
    property string label: ""
    property int size: 34
    property bool look: false
    property real tileWidth: 76
    readonly property int badge: Math.max(16, Math.round(tile.size * 0.59))
    width: tileWidth
    spacing: 4
    Accessible.role: Accessible.StaticText
    Accessible.name: label

    Item {
        anchors.horizontalCenter: parent.horizontalCenter
        width: tile.size; height: tile.size
        FxIcon {
            id: pic
            size: tile.size
            iconId: tile.icon
            opacity: tile.look ? 1 : LendLook.sealOpacity
        }
        Rectangle {
            x: tile.size - tile.badge + 6; y: tile.size - tile.badge + 6
            width: tile.badge; height: tile.badge
            radius: LendLook.square ? 0 : width / 2
            border.width: LendLook.lockBorderWidth
            border.color: LendLook.lockBorder
            gradient: Gradient {
                GradientStop { position: 0; color: tile.look ? (LendLook.mono ? LendLook.pen : LendLook.brass2) : LendLook.lockTop }
                GradientStop { position: 0.5; color: tile.look ? (LendLook.mono ? LendLook.pen : LendLook.brass) : LendLook.lockMid }
                GradientStop { position: 1; color: tile.look ? (LendLook.mono ? LendLook.pen : LendLook.brass) : LendLook.lockBottom }
            }
            PathIcon {
                anchors.centerIn: parent
                size: Math.round(tile.badge * 0.6)
                lineWidth: 2.6
                color: LendLook.lockInk
                path: tile.look ? LendLook.eyePath : LendLook.lockPath
            }
        }
    }
    Text {
        width: tile.tileWidth
        horizontalAlignment: Text.AlignHCenter
        text: tile.label
        wrapMode: Text.Wrap
        maximumLineCount: 2
        elide: Text.ElideRight
        color: Theme.c.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
    }
}
