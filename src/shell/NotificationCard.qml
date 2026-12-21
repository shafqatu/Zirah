import QtQuick
import Zirah.Ui
import Zirah.Shell

// One notification, as in the desktop mockup's clock panel: the app's icon on
// a small tile, the title in bold, the text, and the app's buttons. Clicking
// it does the app's main action (if it has one); × dismisses it. Used in the
// clock panel's list and for the banners at the top right (banner: true).
Rectangle {
    id: card
    property var note: ({})
    property bool banner: false
    // One of the helper's warnings instead (Warnings' id): its buttons and × go there
    property string warningId: ""
    readonly property var t: Theme.t
    readonly property bool urgent: note.urgency === 2
    height: body.implicitHeight + 24
    radius: t.popRadius > 0 ? 8 : 0
    color: banner ? t.popSolid : t.cardBg
    border.width: 1
    border.color: urgent ? t.danger : (banner ? t.popBorder : t.cardBorder)
    Accessible.role: Accessible.AlertMessage
    Accessible.name: (note.summary || "") + ". " + (note.body || "")

    MouseArea {
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: card.note.hasDefault ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: if (card.warningId === "") Notifications.activate(card.note.id)
    }

    Row {
        id: body
        x: 12; y: 12
        width: parent.width - 24
        spacing: 12
        // The app's icon (Zirah's own illustrated for the theme), a picture, or a bell
        Item {
            width: 32; height: 32
            readonly property bool hasApp: (card.note.appId || "") !== ""
            readonly property bool hasFile: (card.note.icon || "").startsWith("/")
            AppTile {
                anchors.fill: parent
                visible: parent.hasApp || (!parent.hasFile && (card.note.icon || "") !== "")
                size: 32
                appId: card.note.appId || ""
                icon: parent.hasFile ? "" : (card.note.icon || "")
            }
            Image {
                anchors.fill: parent
                visible: !parent.hasApp && parent.hasFile
                source: parent.hasFile ? "file://" + card.note.icon : ""
                sourceSize: Qt.size(64, 64)
                fillMode: Image.PreserveAspectFit
            }
            Rectangle {
                anchors.fill: parent
                visible: !parent.hasApp && !parent.hasFile && (card.note.icon || "") === ""
                radius: card.t.popRadius > 0 ? 7 : 0
                color: Qt.alpha(card.t.accent, 0.14)
                PathIcon { anchors.centerIn: parent; size: 18; color: card.t.accent; path: "M18 16v-5a6 6 0 0 0-12 0v5l-2 2h16z M10 20.4a2 2 0 0 0 4 0" }
            }
        }
        Column {
            width: parent.width - 44 - 20
            spacing: 3
            Row {
                width: parent.width
                spacing: 6
                Text { width: parent.width - when.width - 6; elide: Text.ElideRight; text: card.note.summary || card.note.app || ""
                       color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { id: when; text: card.note.time || ""; color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11) }
            }
            Text {
                visible: (card.note.body || "") !== ""
                width: parent.width; wrapMode: Text.Wrap; maximumLineCount: card.banner ? 3 : 6; elide: Text.ElideRight
                text: card.note.body || ""
                color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12)
            }
            Text {
                visible: (card.note.app || "") !== "" && (card.note.summary || "") !== ""
                text: card.note.app || ""
                color: card.t.muted; opacity: 0.8; font.family: card.t.font; font.pixelSize: Theme.fs(10.5)
            }
            Flow {
                visible: (card.note.actions || []).length > 0
                width: parent.width
                spacing: 8
                topPadding: 4
                Repeater {
                    model: card.note.actions || []
                    delegate: PushButton {
                        required property var modelData
                        required property int index
                        primary: index === 0
                        fontSize: 12
                        padding: 12
                        text: modelData.label
                        onClicked: card.warningId !== "" ? Warnings.press(card.warningId, modelData.key) : Notifications.invoke(card.note.id, modelData.key)
                    }
                }
            }
        }
    }
    // ×: dismiss
    Rectangle {
        anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 6
        width: 20; height: 20; radius: card.t.popRadius > 0 ? 4 : 0
        color: closeMouse.containsMouse ? card.t.hover : "transparent"
        PathIcon { anchors.centerIn: parent; size: 12; color: card.t.muted; path: "M6 6l12 12 M18 6L6 18" }
        MouseArea {
            id: closeMouse
            anchors.fill: parent
            hoverEnabled: true
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Dismiss")
            onClicked: card.warningId !== "" ? Warnings.dismiss(card.warningId) : card.banner ? Notifications.hideBanner(card.note.id) : Notifications.dismiss(card.note.id)
        }
    }
}
