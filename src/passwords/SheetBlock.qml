import QtQuick
import Zirah.Ui

// A block in a sheet: an optional heading (with a radio button when the
// sheet offers a choice), a line of explanation, and fields.
Rectangle {
    id: block
    property string head: ""
    property string text: ""
    property bool radio: false
    property bool checked: false
    default property alias content: inner.data
    signal picked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color line: t.style === "glass" && t.dark ? t.cardBorder : c.cardBorder
    width: parent ? parent.width : 0
    height: column.implicitHeight + 20
    radius: c.itemRadius
    color: "transparent"
    border.width: radio && checked ? 2 : 1
    border.color: radio && checked ? c.accent : line
    Accessible.role: radio ? Accessible.RadioButton : Accessible.Grouping
    Accessible.name: head
    Accessible.checked: checked

    MouseArea { anchors.fill: parent; enabled: block.radio; onClicked: block.picked() }

    Column {
        id: column
        x: 12; y: 10
        width: parent.width - 24
        spacing: 6
        Row {
            visible: block.head !== ""
            spacing: 8
            Rectangle {
                visible: block.radio
                anchors.verticalCenter: parent.verticalCenter
                width: 14; height: 14
                radius: block.c.square ? 0 : 7
                color: "transparent"
                border.width: block.checked ? 4 : 1
                border.color: block.checked ? block.c.accent : block.t.muted
            }
            Text {
                text: block.head
                color: block.t.text
                font.family: block.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
        }
        Text {
            visible: block.text !== ""
            width: parent.width
            wrapMode: Text.Wrap
            text: block.text
            color: block.t.muted
            font.family: block.t.font; font.pixelSize: Theme.fs(12)
            lineHeight: 1.2
        }
        Column {
            id: inner
            width: parent.width
            spacing: 8
        }
    }
}
