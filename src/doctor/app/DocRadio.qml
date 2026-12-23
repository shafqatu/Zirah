import QtQuick
import Zirah.Ui

// One of a few choices (which copy is kept). It doesn't pick itself.
Rectangle {
    id: dot
    property bool checked: false
    property string name: ""
    signal picked()
    width: 18; height: 18
    radius: DoctorLook.square ? 0 : 9
    color: "transparent"
    border.width: 1.5
    border.color: checked ? (DoctorLook.mono ? DoctorLook.ink : DoctorLook.accent)
                          : DoctorLook.mono ? DoctorLook.ink : DoctorLook.dk ? Qt.rgba(1, 1, 1, 0.4) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.3)
    activeFocusOnTab: true
    Accessible.role: Accessible.RadioButton
    Accessible.name: name
    Accessible.checked: checked
    Keys.onSpacePressed: picked()
    Rectangle {
        visible: dot.checked
        anchors.centerIn: parent
        width: 8; height: 8; radius: DoctorLook.square ? 0 : 4
        color: DoctorLook.mono ? DoctorLook.ink : DoctorLook.accent
    }
    Rectangle { visible: dot.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: dot.radius + 3; color: "transparent"; border.width: 2; border.color: DoctorLook.accent }
    MouseArea { anchors.fill: parent; anchors.margins: -4; cursorShape: Qt.PointingHandCursor; onClicked: dot.picked() }
}
