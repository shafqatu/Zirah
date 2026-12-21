import QtQuick
import Zirah.Ui

// A check box with its text, for the sheets ("I have written the passphrase down").
Item {
    id: box
    property bool checked: false
    property string text: ""
    property color textColor: Theme.t.text
    readonly property var c: Theme.c
    implicitWidth: label.x + label.implicitWidth
    implicitHeight: Math.max(16, label.implicitHeight)
    activeFocusOnTab: true
    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    Accessible.checked: checked
    Keys.onSpacePressed: checked = !checked

    Rectangle {
        id: square
        y: Math.max(0, (Math.min(label.implicitHeight, 32) - height) / 2) + 1
        width: 15; height: 15
        radius: box.c.square ? 0 : 4
        color: box.checked ? box.c.accent : box.c.fieldBg
        border.width: box.checked ? 0 : 1
        border.color: box.c.mono ? Theme.t.cText : box.c.fieldBorder
        PathIcon {
            visible: box.checked
            anchors.centerIn: parent
            size: 12; lineWidth: 3
            path: "M5 12l5 5L20 7"
            color: Theme.t.onAccent
        }
        Rectangle {
            visible: box.activeFocus
            anchors.fill: parent; anchors.margins: -3
            radius: parent.radius + 3
            color: "transparent"; border.width: 2; border.color: box.c.accent
        }
    }
    Text {
        id: label
        x: 23
        width: box.width - x
        wrapMode: Text.Wrap
        text: box.text
        color: box.textColor
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        lineHeight: 1.15
    }
    MouseArea { anchors.fill: parent; onClicked: { box.checked = !box.checked; box.forceActiveFocus() } }
}
