import QtQuick
import Zirah.Ui
import Zirah.Shell

// After a choice made on a notification: what changed, with Undo for a few
// seconds (the canvas board "NotifyAccess", step "After a choice";
// Notifications.lastChange, notifications.h).
Rectangle {
    id: card
    readonly property var t: Theme.t
    readonly property var c: Notifications.lastChange
    readonly property bool shown: (c.key || "") !== ""
    visible: shown
    height: shown ? 52 : 0
    radius: t.popRadius > 0 ? 8 : 0
    color: t.popSolid
    border.width: 1
    border.color: t.popBorder
    Accessible.role: Accessible.AlertMessage
    Accessible.name: words.text
    Item {
        id: icon
        x: 12; anchors.verticalCenter: parent.verticalCenter
        width: 28; height: 28
        AppTile { anchors.fill: parent; size: 28; appId: card.c.key && card.c.key.indexOf(".") > 0 ? card.c.key : ""; visible: appId !== "" }
        Rectangle {
            anchors.fill: parent
            visible: !(card.c.key && card.c.key.indexOf(".") > 0)
            radius: card.t.popRadius > 0 ? 7 : 0
            color: Qt.alpha(card.t.accent, 0.14)
            PathIcon { anchors.centerIn: parent; size: 16; color: card.t.accent; path: "M18 16v-5a6 6 0 0 0-12 0v5l-2 2h16z M10 20.4a2 2 0 0 0 4 0" }
        }
    }
    Text {
        id: words
        x: 50; anchors.verticalCenter: parent.verticalCenter
        width: parent.width - x - undo.width - 20
        text: card.c.mode === "off" ? qsTr("%1 may no longer notify you.").arg(card.c.name || "")
            : card.c.mode === "list" ? qsTr("%1 now goes only to the list.").arg(card.c.name || "")
            : qsTr("%1 shows banners again.").arg(card.c.name || "")
        color: card.t.text
        font.family: card.t.font; font.pixelSize: Theme.fs(12.5)
        wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
    }
    PushButton {
        id: undo
        anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
        text: qsTr("Undo")
        fontSize: 12
        padding: 12
        onClicked: Notifications.undoChoice()
    }
}
