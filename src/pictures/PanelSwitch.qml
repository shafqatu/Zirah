import QtQuick
import Ferrix.Ui

// A switch with its words: the name and a muted line under it
Item {
    id: s
    property string text: ""
    property string sub: ""
    property bool checked: false
    property bool enabled: true
    signal toggled(bool on)
    implicitHeight: sub !== "" ? 36 : 24
    implicitWidth: 240
    opacity: enabled ? 1 : 0.45
    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    Accessible.checked: checked
    activeFocusOnTab: enabled
    Keys.onSpacePressed: if (enabled) toggled(!checked)
    Column {
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width - 46
        spacing: 1
        Text { width: parent.width; text: s.text; wrapMode: Text.WordWrap; font.family: Tokens.font; font.pixelSize: Theme.fs(12); color: Tokens.sideText }
        Text { visible: s.sub !== ""; width: parent.width; text: s.sub; wrapMode: Text.WordWrap; font.family: Tokens.font; font.pixelSize: Theme.fs(11); color: Tokens.sideMuted }
    }
    Rectangle {
        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
        width: 34; height: 20; radius: Tokens.round ? 10 : 0
        color: s.checked ? Tokens.accFill : Tokens.switchOff
        border.width: s.checked ? 0 : 1; border.color: Tokens.switchOffBorder
        Rectangle {
            x: s.checked ? parent.width - width - 2 : 2; y: 2
            width: 16; height: 16; radius: Tokens.round ? 8 : 0
            color: s.checked || !Tokens.mono ? "#FFFFFF" : Tokens.ink
            border.width: Tokens.mono || Tokens.classic ? 1 : 0; border.color: Tokens.knobLine
            Behavior on x { enabled: !Theme.reduceMotion; NumberAnimation { duration: Theme.dur } }
        }
    }
    MouseArea { anchors.fill: parent; enabled: s.enabled; onClicked: s.toggled(!s.checked) }
}
