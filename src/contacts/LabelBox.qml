import QtQuick
import Zirah.Ui
import Zirah.Contacts

// The label in front of a field in the editor ("mobile", "work"): plain, or a
// little menu when the label can be changed (`options`).
Rectangle {
    id: lb
    property string label: ""
    property var options: []
    signal menuAsked()
    width: 82; height: 30
    radius: Theme.c.fieldRadius
    color: options.length && lm.containsMouse ? Theme.c.hover : (Look.mono ? Look.paper : (Look.dark ? Qt.rgba(1, 1, 1, 0.04) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.035)))
    border.width: options.length || Look.mono ? 1 : 0
    border.color: Theme.c.fieldBorder
    Text {
        x: 8; anchors.verticalCenter: parent.verticalCenter
        width: parent.width - (lb.options.length ? 26 : 12)
        elide: Text.ElideRight
        text: lb.label
        color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
    }
    PathIcon {
        visible: lb.options.length > 0
        anchors.right: parent.right; anchors.rightMargin: 7; anchors.verticalCenter: parent.verticalCenter
        size: 10; lineWidth: 2.6; path: Look.icons.caret; color: Theme.c.muted
    }
    MouseArea {
        id: lm
        anchors.fill: parent
        enabled: lb.options.length > 0
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        onClicked: lb.menuAsked()
    }
    Accessible.role: lb.options.length ? Accessible.ComboBox : Accessible.StaticText
    Accessible.name: lb.label
}
