import QtQuick
import Zirah.Ui

// Asks before something that can't be undone (deleting for good, closing
// without saving). Options: { danger (default true), alt, onAlt } adds a third
// button on the left, as in "Don't Save / Cancel / Save"; cancel names the
// button that says no ("Not now"), Cancel by default. lines: [{ bold, text }]
// lists what's at stake under the words (each with a red dot), and warn puts
// a warning sign before the title (skipping a security fix, Updates).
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
    property var lines: []
    property bool warn: false
    signal closed()
    readonly property var t: Theme.t

    function ask(titleText, bodyText, actionText, accept, options) {
        const o = options || {}
        title = titleText; body = bodyText; action = actionText; onAccept = accept
        danger = o.danger !== false
        altText = o.alt || ""; altCallback = o.onAlt || null
        cancelText = o.cancel || ""
        lines = o.lines || []
        warn = o.warn === true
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
        width: dialog.altText !== "" ? Math.min(dialog.width - 24, Math.max(420, third.width + buttons.width + 64))
             : dialog.warn || dialog.lines.length > 0 ? Math.min(dialog.width - 24, 440) : 380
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
            Row {
                width: parent.width
                spacing: dialog.warn ? 10 : 0
                Rectangle {
                    visible: dialog.warn
                    anchors.verticalCenter: parent.verticalCenter
                    width: 34; height: 34
                    radius: dialog.t.style === "mono" || dialog.t.style === "unix" || dialog.t.style === "gray" ? 0 : 17
                    color: dialog.t.style === "mono" ? "transparent" : "#FEF3C7"
                    border.width: dialog.t.style === "mono" ? 2 : 0
                    border.color: dialog.t.text
                    PathIcon {
                        anchors.centerIn: parent
                        size: 20; lineWidth: 2.2
                        color: dialog.t.style === "mono" ? dialog.t.text : "#B45309"
                        path: "M12 3l9 16H3z M12 10v4 M12 17v.5"
                    }
                }
                Text { width: parent.width - (dialog.warn ? 44 : 0); anchors.verticalCenter: parent.verticalCenter; text: dialog.title; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: dialog.t.text; font.family: dialog.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
            }
            Text { width: parent.width; text: dialog.body; textFormat: Text.PlainText; wrapMode: Text.Wrap; color: dialog.t.muted; font.family: dialog.t.font; font.pixelSize: Theme.fs(13) }
            Repeater {
                model: dialog.lines
                delegate: Row {
                    required property var modelData
                    width: col.width
                    spacing: 9
                    Rectangle { y: 6; width: 8; height: 8; radius: dialog.t.style === "mono" ? 0 : 4; color: dialog.t.style === "mono" ? dialog.t.text : "#DC2626" }
                    Text {
                        width: parent.width - 17
                        wrapMode: Text.Wrap
                        textFormat: Text.StyledText
                        // (plain words from the update's signed notes, made safe for the bold)
                        text: "<b>" + String(modelData.bold || "").replace(/&/g, "&amp;").replace(/</g, "&lt;") + "</b>"
                              + (modelData.text ? " · " + String(modelData.text).replace(/&/g, "&amp;").replace(/</g, "&lt;") : "")
                        color: dialog.t.text; font.family: dialog.t.font; font.pixelSize: Theme.fs(13)
                    }
                }
            }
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
