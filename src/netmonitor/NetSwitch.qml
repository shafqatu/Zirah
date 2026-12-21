import QtQuick
import Zirah.Ui

// An on/off switch as the board draws them (Quiet mode 38 x 22, blocklists
// 34 x 20). It doesn't flip itself: the page sets `checked` from what the
// security service says. Space or Enter toggles it from the keyboard.
Item {
    id: sw
    property bool checked: false
    property bool enabled: true
    property string name: ""
    property color onColor: Look.quietOn
    property int knob: 18
    signal toggled(bool on)
    implicitWidth: 38; implicitHeight: 22
    opacity: enabled ? 1 : 0.45
    activeFocusOnTab: enabled
    Accessible.role: Accessible.CheckBox
    Accessible.name: name
    Accessible.checked: checked
    Accessible.onToggleAction: if (enabled) sw.toggled(!sw.checked)
    Accessible.onPressAction: if (enabled) sw.toggled(!sw.checked)
    Keys.onSpacePressed: if (enabled) toggled(!checked)
    Keys.onReturnPressed: if (enabled) toggled(!checked)

    Rectangle {
        id: track
        anchors.fill: parent
        radius: Look.roundSwitch ? height / 2 : 0
        color: sw.checked ? sw.onColor : Look.switchOff
        border.width: Look.mono || (!sw.checked && Theme.c.square) ? 1 : 0
        border.color: Look.mono ? Look.monoInk : Theme.c.tOffBorder
        Behavior on color { ColorAnimation { duration: Theme.dur } }
        Rectangle {
            width: sw.knob; height: sw.knob
            y: (parent.height - height) / 2
            x: sw.checked ? parent.width - width - y : y
            radius: Look.roundSwitch ? width / 2 : 0
            color: "#FFFFFF"
            border.width: Look.mono ? 1 : 0
            border.color: "#000000"
            Behavior on x { NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
        }
    }
    Rectangle {   // keyboard focus
        visible: sw.activeFocus
        anchors.fill: parent; anchors.margins: -3
        radius: Look.roundSwitch ? height / 2 : 0
        color: "transparent"; border.width: 2; border.color: Look.link
    }
    MouseArea {
        anchors.fill: parent
        enabled: sw.enabled
        cursorShape: Qt.PointingHandCursor
        onClicked: { sw.forceActiveFocus(); sw.toggled(!sw.checked) }
    }
}
