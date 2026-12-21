import QtQuick
import Zirah.Ui

// A small square button with a line icon (and its name for screen readers),
// framed like the page's secondary buttons.
Item {
    id: button
    property string icon: ""
    property string name: ""
    property bool danger: false
    property bool enabled: true
    property string command: ""          // the window's command it runs (CommandList), for the check and the tip
    property var commands: null          // that CommandList: the tip shows its name and key
    signal clicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    implicitWidth: 30
    implicitHeight: 30
    opacity: enabled ? 1 : 0.45
    Accessible.role: Accessible.Button
    Accessible.name: name
    activeFocusOnTab: enabled
    Keys.onSpacePressed: clicked()
    Keys.onReturnPressed: clicked()

    Rectangle {
        anchors.fill: parent
        radius: Math.min(button.t.pRadius, 7)
        border.width: 1
        border.color: button.c.sBorder
        gradient: Gradient {
            GradientStop { position: 0; color: button.c.sBg }
            GradientStop { position: 1; color: button.c.sBg2 }
        }
        Rectangle { anchors.fill: parent; radius: parent.radius; color: mouse.pressed ? Qt.rgba(0, 0, 0, 0.12) : (mouse.containsMouse ? button.c.hover : "transparent") }
        Rectangle {
            visible: button.activeFocus
            anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3
            color: "transparent"; border.width: 2; border.color: button.c.accent
        }
    }
    PathIcon {
        anchors.centerIn: parent
        size: 16
        path: button.icon
        color: button.danger && !button.c.mono ? button.c.bad : button.c.sText
    }
    // The name (and the key), shown while the pointer rests on it
    HoverTip { target: button; hovered: mouse.containsMouse; commands: button.commands; command: button.command; text: button.name }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: button.enabled; onClicked: button.clicked() }
}
