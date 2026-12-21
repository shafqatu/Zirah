import QtQuick
import Zirah.Ui
import Zirah.Widgets

// The head of one of Zirah's own widgets: a line icon and a few words, muted
// (the board's head row: 14 px icon, 6 px apart)
Row {
    id: head
    property string icon: ""
    property string text: ""
    spacing: 6

    PathIcon {
        anchors.verticalCenter: parent.verticalCenter
        path: head.icon
        size: 14
        lineWidth: 1.9
        color: Look.muted
        visible: head.icon !== ""
    }
    Label {
        anchors.verticalCenter: parent.verticalCenter
        small: true
        bold: true
        muted: true
        text: head.text
    }
}
