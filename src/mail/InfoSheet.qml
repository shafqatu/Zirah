import QtQuick
import Zirah.Ui

// Facts to read (a certificate's details), with Close.
Item {
    id: sheet
    anchors.fill: parent
    visible: false
    z: 80
    property string title: ""
    property string text: ""
    readonly property var t: Theme.t

    function show(titleText, bodyText) {
        title = titleText
        text = bodyText
        visible = true
        card.forceActiveFocus()
    }
    function close() { visible = false }

    Rectangle { anchors.fill: parent; color: sheet.t.ovBg; MouseArea { anchors.fill: parent; onClicked: sheet.close() } }
    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(520, parent.width - 40)
        height: col.implicitHeight + 40
        focus: true
        Keys.onEscapePressed: sheet.close()
        Keys.onReturnPressed: sheet.close()
        Accessible.role: Accessible.Dialog
        Accessible.name: sheet.title
        MouseArea { anchors.fill: parent }
        Column {
            id: col
            x: 20; y: 20
            width: parent.width - 40
            spacing: 12
            Text { width: parent.width; text: sheet.title; wrapMode: Text.Wrap; color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
            TextEdit {
                width: parent.width
                text: sheet.text
                readOnly: true
                selectByMouse: true
                wrapMode: TextEdit.Wrap
                color: sheet.t.text
                selectionColor: sheet.t.accent
                font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
            }
            PushButton { anchors.right: parent.right; primary: true; text: qsTr("Close"); onClicked: sheet.close() }
        }
    }
}
