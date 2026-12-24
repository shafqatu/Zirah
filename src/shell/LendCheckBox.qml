import QtQuick
import Zirah.Ui
import Zirah.Shell

// A small box to tick (a child's sites, the things to copy to a stick)
Rectangle {
    id: box
    property bool checked: false
    property bool enabled: true
    property string name: ""
    signal toggled(bool on)
    width: 16; height: 16
    radius: LendLook.square ? 0 : 4
    opacity: enabled ? 1 : 0.55
    color: checked ? (LendLook.mono ? LendLook.pen : Theme.c.accent) : Theme.c.fieldBg
    border.width: checked && !LendLook.mono ? 0 : 1.5
    border.color: LendLook.mono ? LendLook.pen : Theme.c.fieldBorder
    Accessible.role: Accessible.CheckBox
    Accessible.name: name
    Accessible.checked: checked
    PathIcon {
        visible: box.checked
        anchors.centerIn: parent
        size: 12; lineWidth: 3
        color: LendLook.mono ? LendLook.paper : "#FFFFFF"
        path: LendLook.checkPath
    }
    MouseArea {
        anchors.fill: parent
        anchors.margins: -6
        enabled: box.enabled
        cursorShape: Qt.PointingHandCursor
        onClicked: box.toggled(!box.checked)
    }
}
