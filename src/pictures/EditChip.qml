import QtQuick
import Zirah.Ui

// A choice tile in the Edit panel: a word (and a small picture or line under
// it), ringed when chosen. A tile with only a picture has a `tip` (and a
// `command`: then the tip is the command's name and keys, the window's tipOf).
Item {
    id: c
    property string text: ""
    property string sub: ""
    property bool on: false
    property bool enabled: true
    property real fontSize: 12
    property string tip: ""
    property string command: ""
    default property alias extra: box.data
    signal clicked()
    implicitHeight: sub !== "" ? 42 : 30
    implicitWidth: 80
    opacity: enabled ? 1 : 0.45
    Accessible.role: Accessible.RadioButton
    Accessible.name: text
    Accessible.checked: on
    activeFocusOnTab: enabled
    Keys.onSpacePressed: if (enabled) clicked()
    Rectangle {
        anchors.fill: parent
        radius: Tokens.ir
        color: c.on ? (Tokens.mono ? Tokens.ink : Tokens.accSoft) : mouse.containsMouse ? Tokens.hover : Tokens.tile
        border.width: c.on ? 2 : 1
        border.color: c.on ? Tokens.acc : Tokens.ringOff
    }
    Item { id: box; anchors.fill: parent }
    Column {
        anchors.verticalCenter: parent.verticalCenter
        x: c.sub !== "" ? 9 : 0
        width: c.sub !== "" ? parent.width - 18 : parent.width
        spacing: 1
        Text {
            width: parent.width
            horizontalAlignment: c.sub !== "" ? Text.AlignLeft : Text.AlignHCenter
            text: c.text
            elide: Text.ElideRight
            font.family: Tokens.font; font.pixelSize: c.fontSize; font.weight: c.on ? Font.Bold : Font.DemiBold
            color: c.on ? (Tokens.mono ? Tokens.paper : Tokens.acc) : Tokens.sideText
        }
        Text {
            visible: c.sub !== ""
            width: parent.width
            text: c.sub
            elide: Text.ElideRight
            font.family: Tokens.font; font.pixelSize: Theme.fs(11)
            color: c.on && Tokens.mono ? Tokens.paper : Tokens.sideMuted
        }
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; enabled: c.enabled; onClicked: c.clicked() }
    HoverTip { target: c; hovered: mouse.containsMouse && (c.tip !== "" || c.command !== ""); command: c.command; text: c.tip }
}
