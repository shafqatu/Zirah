import QtQuick
import Zirah.Ui

// A button that does its work only when it's held down for a while (3 seconds),
// with the mouse or with Space: one press can't, and the fill shows how far it
// is. Let go too soon, and it empties again. (No Accessible press action: another
// program could press it for the person.)
Item {
    id: hold
    property string text: ""
    property int ms: 3000
    signal done()
    property real got: 0                // 0…1
    property bool keyDown: false
    property bool fired: false          // done, until it's let go
    readonly property bool holding: enabled && !fired && (mouse.pressed || keyDown)
    readonly property var red: FriendLook.hue(FriendLook.red)
    implicitWidth: label.implicitWidth + 21 + 32
    implicitHeight: 30
    opacity: enabled ? 1 : 0.45
    activeFocusOnTab: enabled
    Accessible.role: Accessible.Button
    Accessible.name: text
    Accessible.description: qsTr("Hold it down for 3 seconds")
    Keys.onPressed: (e) => { if (e.key === Qt.Key_Space) { if (!e.isAutoRepeat) hold.keyDown = true; e.accepted = true } }
    Keys.onReleased: (e) => { if (e.key === Qt.Key_Space && !e.isAutoRepeat) { hold.keyDown = false; e.accepted = true } }
    onActiveFocusChanged: if (!activeFocus) keyDown = false
    onEnabledChanged: if (!enabled) { keyDown = false; got = 0 }
    onKeyDownChanged: if (!keyDown && !mouse.pressed) fired = false
    Timer {
        interval: 30; repeat: true
        running: hold.holding || hold.got > 0
        onTriggered: {
            if (hold.holding) hold.got = Math.min(1, hold.got + interval / hold.ms)
            else hold.got = Math.max(0, hold.got - 4 * interval / hold.ms)
            if (hold.got >= 1) {
                hold.got = 0
                hold.fired = true
                hold.done()
            }
        }
    }
    Rectangle {
        id: face
        anchors.fill: parent
        radius: Math.min(Theme.t.pRadius, 7)
        color: FriendLook.mono ? FriendLook.paper : Theme.c.sBg
        border.width: FriendLook.mono ? 2 : 1.5
        border.color: FriendLook.mono ? FriendLook.ink : FriendLook.full(FriendLook.red)
        clip: true
        Rectangle {
            width: parent.width * hold.got; height: parent.height
            radius: parent.radius
            color: FriendLook.mono ? FriendLook.alpha(FriendLook.ink, 0.25) : hold.red.soft
        }
        Rectangle {
            visible: hold.activeFocus
            anchors.fill: parent; anchors.margins: -3; radius: parent.radius + 3
            color: "transparent"; border.width: 2; border.color: FriendLook.accent
        }
    }
    Row {
        anchors.centerIn: parent
        spacing: 6
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2; path: FriendLook.icons.hand; color: label.color }
        Text {
            id: label
            text: hold.text
            color: FriendLook.badInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Bold
        }
    }
    MouseArea { id: mouse; anchors.fill: parent; enabled: hold.enabled; cursorShape: Qt.PointingHandCursor; onPressedChanged: if (!pressed && !hold.keyDown) hold.fired = false }
}
