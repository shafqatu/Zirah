import QtQuick
import Zirah.Ui

// A small heading over a part of a page, with a note or a link on its right
Item {
    id: sec
    property string text: ""
    property string note: ""
    property string link: ""
    signal linkClicked()
    implicitHeight: 24
    implicitWidth: 300
    Text {
        id: head
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.bottomMargin: 3
        text: sec.text
        font.family: Theme.t.font
        font.pixelSize: Theme.fs(11)
        font.weight: Font.Bold
        font.letterSpacing: 0.6
        font.capitalization: Font.AllUppercase
        color: Theme.c.muted
    }
    Text {
        anchors.left: head.right
        anchors.leftMargin: 8
        anchors.baseline: head.baseline
        visible: sec.note !== ""
        text: sec.note
        font.family: Theme.t.font
        font.pixelSize: Theme.fs(11.5)
        color: Theme.c.muted
    }
    LinkText {
        anchors.right: parent.right
        anchors.baseline: head.baseline
        visible: sec.link !== ""
        text: sec.link
        onClicked: sec.linkClicked()
    }
}
