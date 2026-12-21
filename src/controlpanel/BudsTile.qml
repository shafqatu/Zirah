import QtQuick
import Zirah.Ui
import "Paint.js" as Paint

// One of a few to pick from, with room for a picture: the one in use has the
// accent's ring (Bluetooth › your earbuds: listening modes, what holding does,
// the microphone's two ways, which bud listens).
Rectangle {
    id: tile
    property bool on: false
    property string name
    property bool enabled: true
    property bool pickable: true        // false: only tells, nothing to pick
    default property alias content: inner.data
    signal picked()
    readonly property var c: Theme.c
    readonly property var t: Theme.t
    // Unix Classic's blue is too pale for words on its grey
    readonly property color accentInk: t.style === "unix" && !t.dark ? "#26335F" : c.accent
    radius: c.square ? 0 : Math.max(c.itemRadius, 8)
    color: on ? (c.mono ? c.bg : Paint.alpha(c.accent, Paint.isDark(c) ? 0.16 : 0.1)) : c.card
    border.width: on ? 2 : 1
    border.color: on ? (c.mono ? c.text : c.accent) : c.cardBorder
    opacity: enabled ? 1 : 0.5
    activeFocusOnTab: enabled && pickable
    Accessible.role: pickable ? Accessible.RadioButton : Accessible.Grouping
    Accessible.name: name
    Accessible.checked: on
    Keys.onSpacePressed: if (enabled && pickable) picked()
    Keys.onReturnPressed: if (enabled && pickable) picked()
    Rectangle {
        anchors.fill: parent; radius: tile.radius
        visible: tile.enabled && tile.pickable && !tile.on
        color: mouse.pressed ? Qt.rgba(0, 0, 0, 0.1) : mouse.containsMouse ? tile.c.hover : "transparent"
    }
    Item { id: inner; anchors.fill: parent }
    Rectangle {
        visible: tile.activeFocus
        anchors.fill: parent; anchors.margins: -3; radius: tile.radius + (tile.c.square ? 0 : 3)
        color: "transparent"; border.width: 2; border.color: tile.c.accent; opacity: 0.6
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: tile.enabled && tile.pickable; onClicked: if (!tile.on) tile.picked() }
}
