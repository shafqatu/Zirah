import QtQuick
import Zirah.Ui
import "Icons.js" as Icons

// A check box with a label and a line of help under it (Finalize for sharing).
Item {
    id: row
    property string text: ""
    property string note: ""
    property bool checked: false
    property bool enabled: true
    property bool onPopup: true            // on a Glass menu card (popup colours) or on the page
    signal toggled(bool on)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    width: parent ? parent.width : 300
    implicitHeight: Math.max(18, texts.implicitHeight) + 4
    opacity: enabled ? 1 : 0.5
    activeFocusOnTab: enabled
    Accessible.role: Accessible.CheckBox
    Accessible.name: text
    Accessible.checked: checked
    Keys.onSpacePressed: if (enabled) toggled(!checked)

    Rectangle {
        id: box
        y: 1
        width: 16; height: 16
        radius: row.c.square ? 0 : 4
        color: row.checked ? row.c.accent : "transparent"
        border.width: row.checked ? 0 : 1
        border.color: row.onPopup ? row.t.muted : row.c.muted
        PathIcon {
            anchors.centerIn: parent
            visible: row.checked
            size: 12; lineWidth: Icons.stroke(size)
            path: "M5 12l5 5 9-10"
            color: "#FFFFFF"
        }
        Rectangle {
            visible: row.activeFocus
            anchors.fill: parent; anchors.margins: -3
            radius: parent.radius + 3
            color: "transparent"; border.width: 2; border.color: row.c.accent
        }
    }
    Column {
        id: texts
        anchors.left: box.right; anchors.leftMargin: 10
        anchors.right: parent.right
        spacing: 1
        Text {
            width: parent.width
            text: row.text
            wrapMode: Text.Wrap
            color: row.onPopup ? row.t.text : row.c.text
            font.family: row.t.font; font.pixelSize: Theme.fs(13)
        }
        Text {
            width: parent.width
            visible: row.note !== ""
            text: row.note
            wrapMode: Text.Wrap
            color: row.onPopup ? row.t.muted : row.c.muted
            font.family: row.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    MouseArea { anchors.fill: parent; enabled: row.enabled; onClicked: row.toggled(!row.checked) }
}
