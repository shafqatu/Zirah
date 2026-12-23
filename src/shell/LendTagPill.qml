import QtQuick
import Zirah.Ui
import Zirah.Shell

// The Lent mark: a brass tag with the key ("Lent to Alex · until 15:05").
// big: the minutes in large type beside it (a child's tag)
Item {
    id: tag
    property string text: ""
    property string big: ""
    property string after: ""
    property real fontSize: 12
    readonly property var lk: LendLook
    readonly property int h: Math.round(fontSize + 10)
    implicitWidth: row.implicitWidth + 18
    implicitHeight: Math.max(h, row.implicitHeight + 2)
    width: implicitWidth; height: implicitHeight

    Repeater {
        model: tag.lk.tagShadow ? 2 : 0
        delegate: Rectangle {
            required property int index
            x: -index; y: 1 + index * 2
            width: tag.width + 2 * index; height: tag.height + index
            radius: tag.lk.tagRadius + index
            color: Qt.rgba(122 / 255, 79 / 255, 10 / 255, 0.18 - index * 0.08)
        }
    }
    Rectangle {
        anchors.fill: parent
        radius: tag.lk.tagRadius
        border.width: 1
        border.color: tag.lk.tagBorder
        gradient: Gradient {
            GradientStop { position: 0; color: tag.lk.tagTop }
            GradientStop { position: 1; color: tag.lk.tagBottom }
        }
    }
    Row {
        id: row
        x: 8
        anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        PathIcon {
            anchors.verticalCenter: parent.verticalCenter
            size: Math.round(tag.fontSize + 2)
            lineWidth: 2.2
            color: tag.lk.tagInk
            path: tag.lk.keyPath
        }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: tag.text
            color: tag.lk.tagInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(tag.fontSize); font.weight: Font.Bold
        }
        Text {
            visible: tag.big !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: tag.big
            color: tag.lk.tagInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(tag.fontSize * 1.6); font.weight: Font.Black
        }
        Text {
            visible: tag.after !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: tag.after
            color: tag.lk.tagInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(tag.fontSize); font.weight: Font.Bold
        }
    }
}
