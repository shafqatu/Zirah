import QtQuick
import Zirah.Ui
import Zirah.Recorder
import "RecorderIcons.js" as Icons

// The big red button: a dot to record (or resume), two bars to pause. Square
// in the square themes, as the board draws it.
Item {
    id: b
    property bool recording: false      // shows pause
    property bool enabled: true
    property string tip: ""
    property string command: ""          // its command in the window's list: the tip shows its name and keys
    signal clicked()
    width: 52; height: 52
    opacity: enabled ? 1 : 0.45
    Accessible.role: Accessible.Button
    Accessible.name: tip
    activeFocusOnTab: true
    Keys.onSpacePressed: if (enabled) clicked()

    Rectangle {
        anchors.fill: parent
        radius: Tokens.square ? 0 : width / 2
        color: Tokens.rec
        border.width: Tokens.mono ? 2 : (b.activeFocus ? 2 : 0)
        border.color: Tokens.mono ? Tokens.monoInk : Tokens.accent
        Rectangle { anchors.fill: parent; radius: parent.radius; color: mouse.pressed ? Qt.rgba(0, 0, 0, 0.15) : (mouse.containsMouse ? Qt.rgba(1, 1, 1, 0.12) : "transparent") }
    }
    // Record: a white dot, round in every theme (a square would read as Stop)
    Rectangle {
        visible: !b.recording
        anchors.centerIn: parent
        width: 16; height: 16
        radius: 8
        color: Tokens.mono ? Tokens.monoBg : "#FFFFFF"
    }
    PathIcon {
        visible: b.recording
        anchors.centerIn: parent
        size: 22; lineWidth: 2.4
        path: Icons.pause
        color: Tokens.mono ? Tokens.monoBg : "#FFFFFF"
    }
    MouseArea {
        id: mouse
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: b.enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: if (b.enabled) b.clicked()
    }
    HoverTip { target: b; hovered: mouse.containsMouse; command: b.command; text: b.tip }
}
