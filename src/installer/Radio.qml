import QtQuick
import Zirah.Ui

// One choice of "Install for", with a short reason under it when it can't be chosen.
Item {
    id: radio
    property string text: ""
    property string hint: ""
    property bool checked: false
    property bool enabled: true
    signal clicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    implicitHeight: Math.max(18, col.implicitHeight)
    Accessible.role: Accessible.RadioButton
    Accessible.checked: checked
    Accessible.name: text
    Accessible.description: hint
    activeFocusOnTab: enabled
    Keys.onSpacePressed: if (enabled) clicked()

    Rectangle {
        id: dot
        y: 1
        width: 16; height: 16; radius: 8
        opacity: radio.enabled ? 1 : 0.45
        color: radio.checked ? (radio.c.mono ? Look.paper : "#FFFFFF") : radio.c.fieldBg
        border.width: radio.checked ? 5 : 1.5
        border.color: radio.c.mono ? Look.ink : (radio.checked ? radio.c.accent : radio.c.fieldBorder)
    }
    Rectangle {   // keyboard focus
        visible: radio.activeFocus
        anchors.fill: dot; anchors.margins: -3; radius: width / 2
        color: "transparent"; border.width: 2; border.color: radio.c.accent
    }
    Column {
        id: col
        x: 26
        width: parent.width - 26
        spacing: 1
        Text {
            width: parent.width
            wrapMode: Text.Wrap
            text: radio.text
            opacity: radio.enabled ? 1 : 0.55
            color: radio.c.text
            font.family: radio.t.font; font.pixelSize: Theme.fs(13)
        }
        Text {
            visible: text !== ""
            width: parent.width
            wrapMode: Text.Wrap
            text: radio.hint
            color: radio.c.muted
            font.family: radio.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    MouseArea { anchors.fill: parent; enabled: radio.enabled; onClicked: radio.clicked() }
}
