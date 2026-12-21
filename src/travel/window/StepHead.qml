import QtQuick
import QtQuick.Layouts
import Zirah.Ui

// The top of a step: what it asks, and the five steps as dots.
Item {
    id: head
    property string title: ""
    property string text: ""
    property int step: 0
    Layout.fillWidth: true
    implicitHeight: words.implicitHeight
    Column {
        id: words
        width: parent.width - (dots.visible ? dots.width + 16 : 0)
        spacing: 2
        Line { width: parent.width; text: head.title; size: 21; font.weight: Font.Bold; Accessible.role: Accessible.Heading }
        Line { width: parent.width; text: head.text; size: 12.5; soft: true }
    }
    Row {
        id: dots
        visible: head.step > 0
        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
        spacing: 6
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("Step %1 of 5").arg(head.step)
        Repeater {
            model: 5
            Rectangle {
                required property int index
                width: index + 1 === head.step ? 22 : 7; height: 7; radius: VirusLook.square ? 0 : 3.5
                color: index + 1 <= head.step ? VirusLook.accent : VirusLook.track
                border.width: VirusLook.mono ? 1 : 0; border.color: VirusLook.ink
            }
        }
    }
}
