import QtQuick
import Zirah.Ui

// An on/off switch for an app's page. It doesn't flip itself: the page sets
// `checked` from the real setting once the change took.
Item {
    id: sw
    property bool checked: false
    property bool enabled: true
    property string name: ""
    signal toggled(bool on)
    readonly property var c: Theme.c
    implicitWidth: 38; implicitHeight: 22
    opacity: enabled ? 1 : 0.5
    Accessible.role: Accessible.CheckBox
    Accessible.name: name
    Accessible.checked: checked

    Rectangle {
        anchors.fill: parent
        radius: sw.c.square ? 0 : height / 2
        color: sw.checked ? sw.c.accent : sw.c.tOff
        border.width: !sw.checked && sw.c.tOffBorder !== "transparent" ? 1 : 0
        border.color: sw.c.tOffBorder
        Behavior on color { ColorAnimation { duration: Theme.dur } }
        Rectangle {
            width: 16; height: 16; y: 3
            x: sw.checked ? parent.width - width - 3 : 3
            radius: sw.c.square ? 0 : 8
            color: "#FFFFFF"
            border.width: sw.c.mono ? 1 : 0
            border.color: "#000000"
            Behavior on x { NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
        }
    }
    MouseArea { anchors.fill: parent; enabled: sw.enabled; onClicked: sw.toggled(!sw.checked) }
}
