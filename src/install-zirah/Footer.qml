import QtQuick
import Zirah.Ui

// The foot of a step: a line, what happens next, and the buttons
Item {
    id: foot
    property string text: ""
    property string icon: ""            // a line icon before the text
    default property alias buttons: row.data
    implicitHeight: 47
    Rectangle { width: parent.width; height: 1; color: Look.k.line }
    PathIcon {
        id: lead
        visible: foot.icon !== ""
        x: 0; y: 15 + (32 - 16) / 2
        size: 16; lineWidth: 2
        path: foot.icon
        color: Look.k.muted
    }
    Text {
        x: foot.icon !== "" ? 26 : 0
        y: 15; height: 32
        width: row.x - x - 10
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
        text: foot.text
        color: Look.k.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
    Row {
        id: row
        anchors.right: parent.right
        y: 15
        spacing: 10
    }
}
