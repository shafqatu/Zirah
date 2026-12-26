import QtQuick
import Zirah.Ui

// A small square button with a line icon (start, stop, more…).
Rectangle {
    id: b
    property string icon: ""
    property string label: ""
    property bool filled: false           // the icon drawn filled (play, stop)
    property bool enabled: true
    property string command: ""          // the window's command it runs (CommandList), for the check and the tip
    property var commands: null          // that CommandList: the tip shows its name and key
    signal clicked()
    width: 28; height: 28
    radius: Look.square ? 0 : 6
    color: mouse.pressed ? Theme.t.press : (mouse.containsMouse ? Theme.c.hover : Look.iconBg)
    border.width: Look.mono ? 1 : 0
    border.color: Look.ink
    opacity: enabled ? 1 : 0.4
    activeFocusOnTab: enabled
    Accessible.role: Accessible.Button
    Accessible.name: label
    Keys.onReturnPressed: if (enabled) clicked()
    Keys.onSpacePressed: if (enabled) clicked()
    Rectangle { anchors.fill: parent; anchors.margins: -2; radius: parent.radius + 2; color: "transparent"; border.width: 2; border.color: Look.accent; visible: b.activeFocus }
    PathIcon {
        anchors.centerIn: parent
        visible: !b.filled
        path: Look.icons[b.icon] || b.icon
        size: 15
        lineWidth: b.icon === "more" ? 3.2 : 2.2
        color: Look.ink
    }
    Shape2 {
        anchors.centerIn: parent
        visible: b.filled
        path: Look.icons[b.icon] || b.icon
        size: 13
        color: Look.ink
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        enabled: b.enabled
        cursorShape: Qt.PointingHandCursor
        onClicked: { b.used = true; b.clicked() }
        onContainsMouseChanged: if (!containsMouse) b.used = false
    }
    // The name (and key), shown while the pointer rests on it; gone once
    // it's clicked (a menu it opens comes right below it), back next time
    property bool used: false
    HoverTip { target: b; hovered: mouse.containsMouse && !b.used; commands: b.commands; command: b.command; text: b.label }
}
