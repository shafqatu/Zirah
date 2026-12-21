import QtQuick
import Zirah.Ui

// A one-line text field on an app's page.
Rectangle {
    id: field
    property alias text: input.text
    property alias input: input
    property string placeholder: ""
    property bool mono: false
    property bool warn: false
    property string name: ""
    signal edited()
    signal accepted()
    readonly property var c: Theme.c
    implicitWidth: 180
    implicitHeight: 30
    radius: c.fieldRadius
    color: c.fieldBg
    border.width: input.activeFocus && !c.square ? 2 : 1
    border.color: warn ? c.warn : (input.activeFocus ? c.accent : c.fieldBorder)

    TextInput {
        id: input
        anchors.fill: parent
        anchors.leftMargin: 8; anchors.rightMargin: 8
        verticalAlignment: TextInput.AlignVCenter
        clip: true
        color: field.c.fieldText
        selectionColor: field.c.accent
        selectedTextColor: "#FFFFFF"
        selectByMouse: true
        font.family: field.mono ? Theme.t.monoFont : Theme.t.font
        font.pixelSize: Theme.fs(field.mono ? 12 : 13)
        Accessible.name: field.name || field.placeholder
        onTextEdited: field.edited()
        onAccepted: field.accepted()
    }
    Text {
        anchors.fill: input
        leftPadding: input.leftPadding
        verticalAlignment: Text.AlignVCenter
        visible: input.text === "" && !input.preeditText
        text: field.placeholder
        elide: Text.ElideRight
        color: field.c.muted
        opacity: 0.8
        font: input.font
    }
}
