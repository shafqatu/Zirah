import QtQuick
import Ferrix.Ui

// Asks before something that can't be undone (deleting for good, closing
// without saving). Options: { danger (default true), alt, onAlt } adds a third
// button on the left, as in "Don't Save / Cancel / Save"; cancel names the
// button that says no ("Not now"), Cancel by default.
Item {
    id: dialog
    anchors.fill: parent
    visible: false
    z: 110
    property string title: ""
    property string body: ""
    property string action: ""
    property var onAccept: null
    property bool danger: true
    property string altText: ""
    property var altCallback: null
    property string cancelText: ""
    signal closed()
    readonly property var t: Theme.t

    function ask(titleText, bodyText, actionText, accept, options) {
        const o = options || {}
        title = titleText; body = bodyText; action = actionText; onAccept = accept
        danger = o.danger !== false
        altText = o.alt || ""; altCallback = o.onAlt || null
        cancelText = o.cancel || ""
        visible = true
        card.forceActiveFocus()
    }
    function close() { visible = false; onAccept = null; altCallback = null; closed() }

    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        // Wide enough for its three buttons beside each other, whatever the language
        width: dialog.altText !== "" ? Math.min(dialog.width - 24, Math.max(420, third.width + buttons.width + 64)) : 380
        height: col.implicitHeight + 40
        focus: true
        Keys.onEscapePressed: dialog.close()
        Keys.onReturnPressed: confirm.clicked()
        Accessible.role: Accessible.Dialog
        Accessible.name: dialog.title

        Column {
            id: col
            x: 20; y: 20
            width: parent.width - 40
            spacing: 10
            Text { width: parent.width; text: dialog.title; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: dialog.t.text; font.family: dialog.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
            Text { width: parent.width; text: dialog.body; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: dialog.t.muted; font.family: dialog.t.font; font.pixelSize: Theme.fs(13) }
            Item { width: 1; height: 6 }
            Item {
                width: parent.width; height: buttons.height
                FButton {
                    id: third
                    visible: dialog.altText !== ""
                    text: dialog.altText
                    onClicked: { const f = dialog.altCallback; dialog.close(); if (f) f() }
                }
                Row {
                    id: buttons
                    anchors.right: parent.right
                    spacing: 8
                    FButton { text: dialog.cancelText !== "" ? dialog.cancelText : qsTr("Cancel"); onClicked: dialog.close() }
                    FButton {
                        id: confirm
                        text: dialog.action; danger: dialog.danger; primary: !dialog.danger
                        onClicked: { const f = dialog.onAccept; dialog.close(); if (f) f() }
                    }
                }
            }
        }
    }
}
