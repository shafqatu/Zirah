import QtQuick
import Zirah.Ui
import "PaintIcons.js" as Icons

// An on/off pill: a tick when on, a plus when off (Pressure, Tidy shapes, Preview)
Item {
    id: pill
    property string label: ""
    property string command: ""          // the id it runs in the window's list, if any
    property bool on: false
    property real fontSize: 12
    signal clicked()
    implicitWidth: row.implicitWidth + 20
    implicitHeight: 26
    Accessible.role: Accessible.CheckBox
    Accessible.name: label
    Accessible.checked: on
    activeFocusOnTab: true
    Keys.onSpacePressed: clicked()

    Rectangle {
        anchors.fill: parent
        radius: Tokens.pillR
        color: pill.on ? Tokens.accSoft : (mouse.containsMouse ? Tokens.hover : "transparent")
        border.width: pill.on ? (Tokens.mono ? 1 : 0) : 1
        border.color: pill.on ? Tokens.ink : Tokens.ringOff
    }
    Rectangle {
        visible: pill.activeFocus
        anchors.fill: parent; anchors.margins: -2; radius: Tokens.pillR + 2
        color: "transparent"; border.width: 2; border.color: Tokens.acc
    }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 5
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.4; path: pill.on ? Icons.check : Icons.plus; color: pill.on ? Tokens.acc : Tokens.muted }
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: pill.label
            color: pill.on ? Tokens.acc : Tokens.muted
            font.family: Tokens.font; font.pixelSize: Theme.fs(pill.fontSize); font.weight: Font.DemiBold
        }
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; onClicked: pill.clicked() }
}
