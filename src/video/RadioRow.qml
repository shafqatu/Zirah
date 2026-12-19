import QtQuick
import Ferrix.Ui
import Ferrix.Video

// One choice of several (a subtitle or sound track): a round mark, the name,
// a line under it, and a badge on the right (5.1, SRT…).
Rectangle {
    id: rr
    property string label: ""
    property string detail: ""
    property string badge: ""
    property bool checked: false
    signal clicked()
    width: parent ? parent.width : 200
    height: detail !== "" ? 42 : 32
    radius: Tokens.smallR
    color: checked ? Tokens.sideAccentSoft : (mouse.containsMouse ? Theme.t.sideHover : "transparent")
    border.width: checked && Tokens.mono ? 1 : 0; border.color: "#000000"
    Rectangle {
        x: 8; anchors.verticalCenter: parent.verticalCenter
        width: 16; height: 16; radius: 8
        color: rr.checked ? "#FFFFFF" : "transparent"
        border.width: rr.checked ? 5 : 1.5
        border.color: rr.checked ? Tokens.sideAccent : Tokens.sideMuted
    }
    Column {
        x: 32; anchors.verticalCenter: parent.verticalCenter
        width: parent.width - x - badgeBox.width - 14
        spacing: 1
        Text { width: parent.width; elide: Text.ElideRight; text: rr.label; color: Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: rr.checked ? Font.DemiBold : Font.Normal }
        Text { width: parent.width; visible: rr.detail !== ""; elide: Text.ElideRight; text: rr.detail; color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
    }
    Rectangle {
        id: badgeBox
        visible: rr.badge !== ""
        anchors.right: parent.right; anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        width: visible ? badgeText.implicitWidth + 10 : 0; height: 18
        radius: Tokens.square ? 0 : 4
        color: rr.checked ? Tokens.sideAccent : Tokens.sideCard
        border.width: 1; border.color: rr.checked ? Tokens.sideAccent : Tokens.sideCardBorder
        Text { id: badgeText; anchors.centerIn: parent; text: rr.badge; color: rr.checked ? (Tokens.mono ? "#FFFFFF" : (Theme.t.dark ? "#0B1220" : "#FFFFFF")) : Tokens.sideText; font.family: Theme.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold }
    }
    MouseArea { id: mouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: rr.clicked() }
    Accessible.role: Accessible.RadioButton
    Accessible.name: label
    Accessible.checked: checked
}
