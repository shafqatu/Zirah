import QtQuick
import Zirah.Ui

// A one-line text field in a dialog, in the theme's pop-up colours (Field is
// the page's, white even on Glass's dark dialogs). An optional magnifier for
// searches; `secret` hides what's typed.
Rectangle {
    id: field
    property alias text: input.text
    property alias input: input
    property string placeholder: ""
    property string name: ""
    property bool secret: false
    property bool mono: false
    property bool search: false
    property bool warn: false
    signal edited()
    signal accepted()
    readonly property var t: Theme.t
    implicitWidth: 220
    implicitHeight: 30
    radius: t.appRadius === 0 ? 0 : 6
    color: t.fieldBg
    border.width: input.activeFocus && t.appRadius !== 0 ? 2 : 1
    border.color: warn ? Theme.c.warn : (input.activeFocus ? t.accent : t.fieldBorder)

    PathIcon {
        id: glass
        visible: field.search
        x: 10
        anchors.verticalCenter: parent.verticalCenter
        size: 14
        lineWidth: 2.2
        path: "M11 4a7 7 0 1 0 0 14 7 7 0 1 0 0-14 M20 20l-4-4"
        color: field.t.muted
    }
    TextInput {
        id: input
        anchors.fill: parent
        anchors.leftMargin: field.search ? 32 : 9
        anchors.rightMargin: 9
        verticalAlignment: TextInput.AlignVCenter
        clip: true
        color: field.t.fieldText
        selectionColor: field.t.accent
        selectedTextColor: field.t.onAccent
        selectByMouse: true
        echoMode: field.secret ? TextInput.Password : TextInput.Normal
        font.family: field.mono ? field.t.monoFont : field.t.font
        font.pixelSize: Theme.fs(field.mono ? 12.5 : 13)
        Accessible.role: Accessible.EditableText
        Accessible.name: field.name || field.placeholder
        Accessible.passwordEdit: field.secret
        onTextEdited: field.edited()
        onAccepted: field.accepted()
    }
    Text {
        anchors.fill: input
        verticalAlignment: Text.AlignVCenter
        visible: input.text === "" && !input.preeditText
        text: field.placeholder
        elide: Text.ElideRight
        color: field.t.muted
        opacity: 0.85
        font.family: field.t.font
        font.pixelSize: Theme.fs(12.5)
    }
}
