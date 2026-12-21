import QtQuick
import Zirah.Ui

// One setting in a card: what it is on the left (with a line of help under
// it), its control on the right, and a divider below unless it's the last.
Item {
    id: row
    property string title: ""
    property string subtitle: ""
    property bool divider: true
    property bool dimmed: false           // shown but not in use right now
    default property alias trailing: slot.data
    readonly property var c: Theme.c
    width: parent ? parent.width : 0
    implicitHeight: Math.max(texts.implicitHeight, slot.height) + 24

    Column {
        id: texts
        x: 16
        anchors.verticalCenter: parent.verticalCenter
        width: Math.max(80, row.width - 32 - (slot.width > 0 ? slot.width + 14 : 0))
        spacing: 2
        opacity: row.dimmed ? 0.55 : 1
        Text {
            width: parent.width
            text: row.title
            wrapMode: Text.Wrap
            color: row.c.text
            font.family: Theme.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium
        }
        Text {
            width: parent.width
            visible: text !== ""
            text: row.subtitle
            wrapMode: Text.Wrap
            color: row.c.muted
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    Item {
        id: slot
        anchors.right: parent.right; anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        width: childrenRect.width; height: childrenRect.height
        opacity: row.dimmed ? 0.55 : 1
    }
    Rectangle { visible: row.divider; anchors.bottom: parent.bottom; width: parent.width; height: 1; color: row.c.divider }
}
