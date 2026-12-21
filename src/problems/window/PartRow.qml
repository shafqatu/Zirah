import QtQuick
import Zirah.Ui

// A part of the report with its switch: what it is, a line under it.
Item {
    id: row
    property string icon: ""
    property color hue: Look.coat
    property string title: ""
    property string text: ""
    property bool checked: true
    signal toggled(bool on)
    width: parent ? parent.width : 300
    height: Math.max(48, two.implicitHeight + 12)
    IconBox { id: box; anchors.verticalCenter: parent.verticalCenter; size: 32; hue: row.hue; path: row.icon }
    TwoLines {
        id: two
        x: 44; anchors.verticalCenter: parent.verticalCenter
        width: parent.width - x - 60
        title: row.title; text: row.text
        titleSize: 13.5; textSize: 12
    }
    Toggle {
        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
        name: row.title
        checked: row.checked
        onToggled: (on) => row.toggled(on)
    }
}
