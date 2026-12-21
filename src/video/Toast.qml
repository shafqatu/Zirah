import QtQuick
import Zirah.Ui
import Zirah.Video

// A short note over the video ("Saved to Pictures › Video frames"), with an
// optional action, gone after five seconds.
Rectangle {
    id: toast
    property string text: ""
    property string action: ""
    signal actionClicked()
    function show(message, actionText) { text = message; action = actionText || ""; timer.restart() }
    visible: timer.running && text !== ""
    width: Math.min(560, row.implicitWidth + 28); height: 36
    radius: Tokens.square ? 0 : 18
    color: Tokens.cardBg
    border.width: 1; border.color: Tokens.cardBorder
    Timer { id: timer; interval: 5000 }
    Row {
        id: row
        anchors.centerIn: parent
        spacing: 14
        Text { anchors.verticalCenter: parent.verticalCenter; text: toast.text; color: Tokens.cardInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5) }
        Text {
            visible: toast.action !== ""
            anchors.verticalCenter: parent.verticalCenter
            text: toast.action
            color: Tokens.accent
            font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold
            Accessible.role: Accessible.Button
            Accessible.name: toast.action
            Accessible.onPressAction: { timer.stop(); toast.actionClicked() }
            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { timer.stop(); toast.actionClicked() } }
        }
    }
}
