import QtQuick
import Zirah.Ui

// An on/off switch as the design draws it: 36 × 20, the knob slides
Item {
    id: sw
    property bool checked: false
    property string name: ""
    signal toggled(bool on)
    implicitWidth: 36; implicitHeight: 20
    Accessible.role: Accessible.CheckBox
    Accessible.name: name
    Accessible.checked: checked
    activeFocusOnTab: true
    Keys.onSpacePressed: toggled(!checked)

    Rectangle {
        anchors.fill: parent
        radius: Tokens.round ? height / 2 : 0
        color: sw.checked ? Tokens.accFill : Tokens.switchOff
        border.width: sw.checked ? 0 : (Tokens.switchOffBorder === "transparent" ? 0 : 1)
        border.color: Tokens.switchOffBorder
        Behavior on color { ColorAnimation { duration: Theme.dur } }
        Rectangle {
            width: 16; height: 16; y: 2
            x: sw.checked ? parent.width - width - 2 : 2
            radius: Tokens.round ? 8 : 0
            color: sw.checked || !Tokens.mono ? "#FFFFFF" : Tokens.ink
            border.width: Tokens.mono ? 1.5 : (Tokens.classic ? 1 : 0)
            border.color: Tokens.knobLine
            Behavior on x { NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
        }
    }
    Rectangle {
        visible: sw.activeFocus
        anchors.fill: parent; anchors.margins: -3
        radius: Tokens.round ? height / 2 : 0
        color: "transparent"; border.width: 2; border.color: Tokens.acc
    }
    MouseArea { anchors.fill: parent; onClicked: sw.toggled(!sw.checked) }
}
