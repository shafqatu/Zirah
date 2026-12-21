import QtQuick
import Zirah.Ui

// One row of the Style card: a muted label 82 px wide, then its control.
Item {
    id: row
    property string label: ""
    default property alias control: slot.data
    width: parent ? parent.width : 260
    implicitHeight: Math.max(30, slot.childrenRect.height)
    Text {
        width: 82
        anchors.verticalCenter: parent.verticalCenter
        text: row.label
        elide: Text.ElideRight
        color: Tokens.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
    Item {
        id: slot
        x: 90
        width: row.width - 90
        height: childrenRect.height
        anchors.verticalCenter: parent.verticalCenter
    }
}
