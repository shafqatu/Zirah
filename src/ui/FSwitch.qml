import QtQuick
import Zirah.Ui

// An on/off switch in the theme's accent.
Item {
    id: sw
    property bool checked: false
    signal toggled(bool on)
    readonly property var t: Theme.t
    width: 40; height: 24

    Rectangle {
        anchors.fill: parent
        radius: 12
        color: sw.checked ? sw.t.accent : sw.t.tOff
        border.width: sw.t.tOffBorder === "transparent" ? 0 : 1
        border.color: sw.t.tOffBorder
        Behavior on color { ColorAnimation { duration: Theme.dur } }
        Rectangle {
            width: 18; height: 18; radius: 9
            y: 3
            x: sw.checked ? parent.width - width - 3 : 3
            color: "#FFFFFF"
            border.width: sw.t.style === "mono" ? 1 : 0
            border.color: "#000000"
            Behavior on x { NumberAnimation { duration: Theme.dur; easing.type: Easing.OutCubic } }
        }
    }
    MouseArea { anchors.fill: parent; onClicked: { sw.checked = !sw.checked; sw.toggled(sw.checked) } }
}
