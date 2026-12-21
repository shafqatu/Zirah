import QtQuick
import Zirah.Ui

// A tick box with its words: the recovery key's "I've kept it somewhere
// safe", the first account's "administrator" (ticked, and fixed)
Item {
    id: check
    property bool checked: false
    property bool enabled: true
    property bool warn: false               // ticking it is what's missing
    property string text: ""
    property string sub: ""
    signal toggled()
    implicitWidth: 28 + Math.max(label.implicitWidth, subText.visible ? subText.implicitWidth : 0)
    implicitHeight: Math.max(20, words.implicitHeight)
    activeFocusOnTab: enabled
    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    Accessible.checked: checked
    Keys.onSpacePressed: if (enabled) toggled()

    Rectangle {
        id: box
        y: 1
        width: 18; height: 18
        radius: Look.square ? 0 : 4
        opacity: check.enabled ? 1 : 0.55
        color: check.checked ? Look.k.accFill : (Look.mono ? Look.paper : Look.k.tile)
        border.width: check.checked && !Look.mono ? 0 : (Look.mono ? 1.5 : 1.5)
        border.color: check.warn ? Look.tone.bad.fill : Look.mono ? Look.ink : Look.dk ? Qt.rgba(1, 1, 1, 0.4) : Look.classic ? "#5E6373" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.3)
        PathIcon {
            visible: check.checked
            anchors.centerIn: parent
            size: 13; lineWidth: 3
            path: "M5 12.5l4.5 4.5L19 7.5"
            color: Look.mono ? Look.paper : "#FFFFFF"
        }
        Rectangle {   // keyboard focus
            visible: check.activeFocus
            anchors.fill: parent; anchors.margins: -3
            radius: parent.radius + 3
            color: "transparent"; border.width: 2; border.color: Look.k.acc
        }
    }
    Column {
        id: words
        x: 28
        width: check.width - 28
        spacing: 2
        Text {
            id: label
            width: parent.width
            wrapMode: Text.Wrap
            text: check.text
            color: Look.k.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        Text {
            id: subText
            visible: text !== ""
            width: parent.width
            wrapMode: Text.Wrap
            text: check.sub
            color: Look.k.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
    MouseArea {
        anchors.fill: parent
        enabled: check.enabled
        cursorShape: Qt.PointingHandCursor
        onClicked: check.toggled()
    }
}
