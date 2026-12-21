import QtQuick
import Zirah.Ui

// A tool on the rail: its line icon, tinted when chosen; its tip names the
// tool and its key (`command` in the window's list)
Item {
    id: btn
    property string path: ""
    property string label: ""
    property string command: ""
    property bool on: false
    signal clicked()
    implicitWidth: 38; implicitHeight: 36
    Accessible.role: Accessible.Button
    Accessible.name: label
    Accessible.checked: on
    activeFocusOnTab: true
    Keys.onSpacePressed: clicked()

    Rectangle {
        anchors.fill: parent
        radius: Tokens.ir
        color: btn.on ? (Tokens.mono ? Tokens.ink : Tokens.accSoft) : (mouse.containsMouse ? Tokens.hover : "transparent")
        border.width: btn.on && !Tokens.mono ? 1 : 0
        border.color: Tokens.rgba(Tokens.dark ? "#60A5FA" : Theme.t.accent, 0.35)
    }
    Rectangle {   // keyboard focus
        visible: btn.activeFocus
        anchors.fill: parent; anchors.margins: -2
        radius: Tokens.ir + 2
        color: "transparent"; border.width: 2; border.color: Tokens.acc
    }
    PathIcon {
        anchors.centerIn: parent
        size: 20
        lineWidth: 1.8
        path: btn.path
        color: btn.on ? (Tokens.mono ? Tokens.paper : Tokens.acc) : Tokens.sideText
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: btn.clicked() }
    HoverTip { target: btn; hovered: mouse.containsMouse; command: btn.command; text: btn.label }
}
