import QtQuick
import Ferrix.Ui

// A note at the bottom of the window ("Moved to Trash · Undo", "Saved"), gone in 5 s
Item {
    id: toast
    property string title: ""
    property string text: ""
    property string action: ""          // "undo", "show" …
    property string actionText: action === "undo" ? qsTr("Undo") : action === "show" ? qsTr("Show in Files") : ""
    signal actionClicked(string action)
    function show(t, x, a) { title = t; text = x; action = a || ""; visible = true; timer.restart() }
    visible: false
    width: Math.min(parent ? parent.width - 40 : 560, row.implicitWidth + 30)
    height: 38
    Timer { id: timer; interval: 6000; onTriggered: toast.visible = false }
    Rectangle {
        anchors.fill: parent
        radius: Tokens.square ? 0 : 19
        color: Tokens.hud
        border.width: Tokens.mono || Tokens.classic ? 1 : 0; border.color: Tokens.ink
    }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 12
        Text {
            anchors.verticalCenter: parent.verticalCenter
            text: toast.title + (toast.text !== "" ? "  ·  " + toast.text : "")
            elide: Text.ElideMiddle
            width: Math.min(implicitWidth, 460)
            font.family: Tokens.font; font.pixelSize: Theme.fs(13)
            color: Tokens.hudInk
        }
        Rectangle {
            visible: toast.actionText !== ""
            anchors.verticalCenter: parent.verticalCenter
            width: actionLabel.implicitWidth + 20; height: 24
            radius: Tokens.square ? 0 : 12
            color: Tokens.mono || Tokens.classic ? "transparent" : Qt.rgba(1, 1, 1, 0.18)
            border.width: Tokens.mono || Tokens.classic ? 1 : 0; border.color: Tokens.ink
            Text { id: actionLabel; anchors.centerIn: parent; text: toast.actionText; font.family: Tokens.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; color: Tokens.hudInk }
            MouseArea { anchors.fill: parent; onClicked: { toast.visible = false; toast.actionClicked(toast.action) } }
            Accessible.role: Accessible.Button
            Accessible.name: toast.actionText
        }
    }
}
