import QtQuick
import Zirah.Ui

// A tick box (the review sheet's rows, which copy to keep). It doesn't flip
// itself: the page sets `checked`.
Rectangle {
    id: box
    property bool checked: false
    property bool enabled: true
    property string name: ""
    signal toggled(bool on)
    width: 18; height: 18
    radius: DoctorLook.square ? 0 : 4
    opacity: enabled ? 1 : 0.45
    color: checked ? (DoctorLook.mono ? DoctorLook.ink : DoctorLook.accent) : "transparent"
    border.width: checked && !DoctorLook.mono ? 0 : 1.5
    border.color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.dk ? Qt.rgba(1, 1, 1, 0.4) : DoctorLook.classic ? Theme.t.bevelDark : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.3)
    activeFocusOnTab: enabled
    Accessible.role: Accessible.CheckBox
    Accessible.name: name
    Accessible.checked: checked
    Keys.onSpacePressed: if (enabled) toggled(!checked)
    PathIcon {
        visible: box.checked
        anchors.centerIn: parent
        size: 13; lineWidth: 3
        color: DoctorLook.mono ? DoctorLook.paper : "#FFFFFF"
        path: DoctorLook.icons.check
    }
    Rectangle { visible: box.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: box.radius + 3; color: "transparent"; border.width: 2; border.color: DoctorLook.accent }
    MouseArea { anchors.fill: parent; anchors.margins: -4; enabled: box.enabled; cursorShape: Qt.PointingHandCursor; onClicked: box.toggled(!box.checked) }
}
