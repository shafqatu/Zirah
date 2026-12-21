import QtQuick
import Zirah.Ui

// The app's icon with a title and a line under it, at the top of the question.
Row {
    id: header
    property string icon: ""
    property string title: ""
    property string subtitle: ""
    property int size: 44
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    spacing: 12
    PackageIcon { source: header.icon; size: header.size }
    Column {
        anchors.verticalCenter: parent.verticalCenter
        width: header.width - header.size - header.spacing
        spacing: 2
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: header.title
            color: header.c.text
            font.family: header.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading
        }
        Text {
            visible: text !== ""
            width: parent.width
            elide: Text.ElideRight
            text: header.subtitle
            color: header.c.muted
            font.family: header.t.font; font.pixelSize: Theme.fs(12)
        }
    }
}
