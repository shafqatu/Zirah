import QtQuick
import Zirah.Ui
import Zirah.Camera

// A round tool under the picture with its word below (Timer, Flip, Grid, the camera)
Item {
    id: tb
    property string icon: ""
    property string label: ""
    property string tip: ""
    property string command: ""        // its command in the window's list (name and key in the tip)
    property bool on: false
    signal clicked()
    width: 54; height: 58
    Accessible.role: Accessible.Button
    Accessible.name: tip !== "" ? tip : label
    activeFocusOnTab: true
    Keys.onSpacePressed: clicked()
    Rectangle {
        id: face
        anchors.horizontalCenter: parent.horizontalCenter
        width: 38; height: 38
        radius: Tokens.toolR
        color: tb.on ? Tokens.toolOnBg : (mouse.containsMouse ? Tokens.hover : Tokens.toolBg)
        border.width: tb.activeFocus ? 2 : 1
        border.color: tb.activeFocus ? Tokens.accent : tb.on ? Tokens.accent : Tokens.toolBorder
        PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 2; path: tb.icon; color: tb.on ? Tokens.toolOnInk : Tokens.ink }
    }
    Text {
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.top: face.bottom; anchors.topMargin: 4
        // (its word cut short under the button, not over the next one; the tip has it whole)
        width: Math.min(implicitWidth, tb.width + 8)
        horizontalAlignment: Text.AlignHCenter
        elide: Text.ElideRight
        text: tb.label
        color: tb.on ? Tokens.accent : Tokens.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5); font.weight: tb.on ? Font.DemiBold : Font.Normal
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: tb.clicked() }
    HoverTip { target: tb; hovered: mouse.containsMouse; command: tb.command; text: tb.tip !== "" ? tb.tip : tb.label }
}
