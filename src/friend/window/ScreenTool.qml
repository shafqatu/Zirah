import QtQuick
import Zirah.Ui

// A tool under the friend's screen: an icon and its word, filled while it's in
// the hand. Without its word when there's no room.
Item {
    id: tool
    property string path: ""
    property string text: ""
    property bool on: false
    property bool toggle: false
    property bool ready: true
    property bool compact: false
    property string command: ""          // its command in the window's list (GiveMain.qml)
    signal clicked()
    readonly property real wide: label.implicitWidth + 53           // with its word
    implicitWidth: compact ? 44 : wide
    implicitHeight: 36
    opacity: ready ? 1 : 0.45
    activeFocusOnTab: ready
    Accessible.role: toggle ? Accessible.RadioButton : Accessible.Button
    Accessible.name: text
    Accessible.checked: on
    Keys.onSpacePressed: if (ready) clicked()
    Keys.onReturnPressed: if (ready) clicked()
    Rectangle {
        anchors.fill: parent
        radius: Math.min(Theme.t.pRadius, 7)
        border.width: 1
        border.color: tool.on ? (FriendLook.mono ? FriendLook.ink : FriendLook.samFill) : Theme.c.sBorder
        gradient: Gradient {
            GradientStop { position: 0; color: tool.on ? FriendLook.samFill : Theme.c.sBg }
            GradientStop { position: 1; color: tool.on ? FriendLook.samFill : Theme.c.sBg2 }
        }
        Rectangle { anchors.fill: parent; radius: parent.radius; visible: tool.ready; color: mouse.pressed ? Qt.rgba(0, 0, 0, 0.12) : mouse.containsMouse ? (tool.on ? Qt.rgba(1, 1, 1, 0.14) : Theme.c.hover) : "transparent" }
        Rectangle { visible: tool.activeFocus; anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3; color: "transparent"; border.width: 2; border.color: FriendLook.accent }
    }
    readonly property color ink: on ? FriendLook.onFill : Theme.c.sText
    PathIcon { x: tool.compact ? (tool.width - 17) / 2 : 15; anchors.verticalCenter: parent.verticalCenter; size: 17; lineWidth: 2; path: tool.path; color: tool.ink }
    Text { id: label; visible: !tool.compact; x: 39; anchors.verticalCenter: parent.verticalCenter; text: tool.text; textFormat: Text.PlainText; color: tool.ink; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: tool.on ? Font.DemiBold : Font.Medium }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: tool.ready; onClicked: tool.clicked() }
    // Its word, when only the icon fits
    Rectangle {
        visible: tool.compact && (mouse.containsMouse || tool.activeFocus)
        anchors { bottom: parent.top; bottomMargin: 6 }
        x: Math.max(-tool.x, (tool.width - width) / 2)
        width: tip.implicitWidth + 18; height: tip.implicitHeight + 10
        radius: FriendLook.square ? 0 : 6
        color: Theme.t.popSolid; border.width: 1; border.color: FriendLook.ringOff
        Text { id: tip; anchors.centerIn: parent; text: tool.text; textFormat: Text.PlainText; color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
    }
}
