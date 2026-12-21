import QtQuick
import Zirah.Ui
import Zirah.Recorder

// A short note over the stage ("Trimmed to 9:00. The old version is in the
// Trash."), with an optional action, gone after six seconds.
Rectangle {
    id: toast
    property string text: ""
    property string action: ""
    signal actionClicked()
    function show(message, actionText) { text = message; action = actionText || ""; timer.restart() }
    visible: timer.running && text !== ""
    width: Math.min(parent ? parent.width - 40 : 560, row.implicitWidth + 28); height: 36
    radius: Tokens.square ? 0 : 18
    color: Tokens.toastBg
    border.width: 1; border.color: Tokens.barBorder
    Timer { id: timer; interval: 6000 }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 14
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, toast.parent ? toast.parent.width - 140 : 500)
            elide: Text.ElideRight
            text: toast.text; color: Tokens.toastInk
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Text {
            visible: toast.action !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: toast.action
            color: Tokens.accent
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { timer.stop(); toast.actionClicked() } }
        }
    }
}
