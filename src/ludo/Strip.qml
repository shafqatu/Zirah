import QtQuick
import Zirah.Ui

// A tinted line across a page: the door, and what goes through it
Rectangle {
    id: strip
    property string icon: ""
    property string hue: "green"
    property var lu
    property string text: ""
    default property alias extra: extraRow.data
    readonly property var fx: lu && lu.fx ? lu.fx[hue] : ({ wash: "transparent", line: "grey", ink: "black" })
    implicitHeight: Math.max(words.implicitHeight, 22) + 20
    implicitWidth: 400
    radius: Theme.c.radius
    color: fx.wash
    border.color: fx.line
    border.width: 1
    PathIcon {
        id: ic
        x: 15
        anchors.verticalCenter: parent.verticalCenter
        size: 19
        path: strip.icon
        color: strip.fx.ink
        lineWidth: 2.2
    }
    Words {
        id: words
        x: ic.x + ic.width + 12
        width: parent.width - x - 15 - (extraRow.width > 0 ? extraRow.width + 10 : 0)
        anchors.verticalCenter: parent.verticalCenter
        text: strip.text
        size: 12.5
        lineHeight: 1.15
    }
    Row {
        id: extraRow
        anchors.right: parent.right
        anchors.rightMargin: 12
        anchors.verticalCenter: parent.verticalCenter
        spacing: 8
    }
}
