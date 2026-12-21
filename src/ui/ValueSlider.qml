import QtQuick
import Zirah.Ui

// A slider for an app's page (volume, balance). Like Toggle it doesn't move
// itself: it says where it was dragged, and the page sets `value` from the
// real setting.
Item {
    id: s
    property real value: 0
    property real from: 0
    property real to: 100
    property real step: 5
    property bool centered: false      // filled from the middle (balance)
    property bool enabled: true
    property string name: ""
    signal moved(real value)
    readonly property var c: Theme.c
    readonly property real frac: to > from ? Math.max(0, Math.min(1, (value - from) / (to - from))) : 0
    implicitWidth: 200; implicitHeight: 22
    opacity: enabled ? 1 : 0.5
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: name

    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        width: parent.width; height: 4
        radius: s.c.square ? 0 : 2
        color: s.c.tOff
        border.width: s.c.tOffBorder !== "transparent" ? 1 : 0; border.color: s.c.tOffBorder
    }
    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        x: s.centered ? Math.min(s.frac, 0.5) * parent.width : 0
        width: s.centered ? Math.abs(s.frac - 0.5) * parent.width : Math.max(4, s.frac * parent.width)
        height: 4
        radius: s.c.square ? 0 : 2
        color: s.c.accent
    }
    Rectangle {
        anchors.verticalCenter: parent.verticalCenter
        x: (parent.width - width) * s.frac
        width: 16; height: 16
        radius: s.c.square ? 0 : 8
        color: "#FFFFFF"
        border.width: s.activeFocus ? 2 : 1
        border.color: s.activeFocus ? s.c.accent : s.c.sBorder
    }
    MouseArea {
        anchors.fill: parent
        enabled: s.enabled
        function set(mx) {
            const f = Math.max(0, Math.min(1, (mx - 8) / Math.max(1, width - 16)))
            let v = s.from + f * (s.to - s.from)
            // Balance snaps to the middle
            if (s.centered && Math.abs(f - 0.5) < 0.04) v = (s.from + s.to) / 2
            s.moved(v)
        }
        onPressed: (e) => { s.forceActiveFocus(); set(e.x) }
        onPositionChanged: (e) => { if (pressed) set(e.x) }
    }
    Keys.onLeftPressed: if (enabled) s.moved(Math.max(from, value - step))
    Keys.onRightPressed: if (enabled) s.moved(Math.min(to, value + step))
}
