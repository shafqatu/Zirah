import QtQuick
import Zirah.Ui

// A heading inside a page: a few words, and a note on the right ("time each one adds").
Item {
    id: head
    property string text: ""
    property string note: ""
    width: parent ? parent.width : 0
    height: label.implicitHeight + 2
    Text {
        id: label
        width: parent.width - noteText.implicitWidth - 12
        text: head.text
        elide: Text.ElideRight
        color: DoctorLook.text
        font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
        Accessible.role: Accessible.Heading
    }
    Text {
        id: noteText
        anchors.right: parent.right; anchors.baseline: label.baseline
        text: head.note
        color: DoctorLook.muted
        font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
    }
}
