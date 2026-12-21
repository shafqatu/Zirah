import QtQuick
import Zirah.Ui
import Zirah.Contacts

// A choice with a round button, a label and a line under it (Export's who and how)
Rectangle {
    id: ch
    property bool on: false
    property string label: ""
    property string sub: ""
    signal picked()
    width: 300; height: sub ? 44 : 34
    radius: Look.ir
    color: on ? Look.accentSoft : (m.containsMouse ? Theme.c.hover : Look.card)
    border.width: on ? 2 : 1; border.color: on ? Look.accent : Look.cardBorder
    Rectangle {
        x: 12; anchors.verticalCenter: parent.verticalCenter
        width: 14; height: 14; radius: 7
        color: ch.on ? Look.accentFill : (Look.mono ? Look.paper : Theme.c.fieldBg)
        border.width: ch.on ? 0 : 1.5; border.color: Look.cardBorder
        Rectangle { visible: ch.on; anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: Look.mono ? Look.paper : "#FFFFFF" }
    }
    Column {
        x: 36; anchors.verticalCenter: parent.verticalCenter
        width: parent.width - 46
        Text { width: parent.width; elide: Text.ElideRight; text: ch.label; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
        Text { visible: ch.sub !== ""; width: parent.width; elide: Text.ElideRight; text: ch.sub; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
    }
    MouseArea { id: m; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: ch.picked() }
    Accessible.role: Accessible.RadioButton
    Accessible.name: ch.label
    Accessible.checked: ch.on
}
