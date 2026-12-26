import QtQuick
import Zirah.Ui

// What just happened, in a word, with Undo when it can be undone: at the foot
// of the folder, or of both when there are two.
Glass {
    id: toast
    required property var host
    property real most: 600            // no wider than this
    kind: "menu"
    visible: host.message !== ""
    readonly property real undoWidth: host.messageUndo ? undoButton.implicitWidth + 10 : 0
    width: Math.min(messageText.implicitWidth + 32 + undoWidth, most)
    height: messageText.implicitHeight + 18
    Text {
        id: messageText
        x: 16; anchors.verticalCenter: parent.verticalCenter
        width: parent.width - 32 - toast.undoWidth
        wrapMode: Text.Wrap
        text: toast.host.message
        textFormat: Text.PlainText
        color: toast.host.t.text
        font.family: toast.host.t.font; font.pixelSize: Theme.fs(13)
    }
    Item {
        id: undoButton
        visible: toast.host.messageUndo
        anchors.right: parent.right; anchors.rightMargin: 8
        anchors.verticalCenter: parent.verticalCenter
        implicitWidth: undoText.implicitWidth + 16
        width: implicitWidth; height: undoText.implicitHeight + 10
        Rectangle {
            anchors.fill: parent
            radius: toast.host.square ? 0 : 6
            color: undoMouse.containsMouse ? toast.host.t.hover : "transparent"
        }
        Text {
            id: undoText
            anchors.centerIn: parent
            text: qsTr("Undo")
            color: toast.host.mono ? toast.host.t.text : toast.host.t.accent
            font.family: toast.host.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            font.underline: toast.host.mono
        }
        MouseArea {
            id: undoMouse
            anchors.fill: parent
            hoverEnabled: true
            cursorShape: Qt.PointingHandCursor
            onClicked: toast.host.undo()
        }
        // (the window's Undo: what it undoes, and its key)
        HoverTip { target: undoButton; hovered: undoMouse.containsMouse; command: "undo"; text: qsTr("Undo") + " (Ctrl+Z)" }
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Undo")
    }
    Accessible.role: Accessible.AlertMessage
    Accessible.name: host.message
}
