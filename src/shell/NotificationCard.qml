import QtQuick
import Zirah.Ui
import Zirah.Shell

// One notification, as in the desktop mockup's clock panel: the app's icon on
// a small tile, the title in bold, the text, and the app's buttons. Clicking
// it does the app's main action (if it has one); × dismisses it; "⋯" (or a
// right click) asks for how its app may notify (NotifyMenu.qml: the signal
// menu). An app's first banner asks that under it, once (the canvas board
// "NotifyAccess"). Used in the clock panel's list and for the banners at the
// top right (banner: true).
Rectangle {
    id: card
    property var note: ({})
    property bool banner: false
    // One of the helper's warnings instead (Warnings' id): its buttons and × go there
    property string warningId: ""
    // A warning's crash report (warnings.cpp offerReport): {mode: ask, own, itself} or {mode: sent, line}
    property var report: ({})
    // "⋯" or a right click: the place to hang the menu from is `from`
    signal menu(Item from)
    readonly property bool canChoose: warningId === "" && (note.key || "") !== ""
    readonly property bool asks: banner && canChoose && note.first === true
    readonly property var t: Theme.t
    readonly property bool urgent: note.urgency === 2
    readonly property bool mono: t.style === "mono"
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
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        cursorShape: card.note.hasDefault ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: (mouse) => {
            if (mouse.button === Qt.RightButton) { if (card.canChoose) card.menu(more) }
            else if (card.warningId === "") Notifications.activate(card.note.id)
        }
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
            width: parent.width - 44 - (card.canChoose ? 42 : 20)
            spacing: 3
            Row {
                width: parent.width
                spacing: 6
                Text { width: parent.width - when.width - 6; elide: Text.ElideRight; textFormat: Text.PlainText; text: card.note.summary || card.note.app || ""
                       color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { id: when; text: card.note.time || ""; color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(11) }
            }
            Text {
                visible: (card.note.body || "") !== ""
                width: parent.width; wrapMode: Text.Wrap; maximumLineCount: card.banner ? 3 : 6; elide: Text.ElideRight
                // (plain: what an app sends is never markup here, even made of &lt; and &gt;)
                textFormat: Text.PlainText
                text: card.note.body || ""
                color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12)
            }
            Text {
                visible: (card.note.app || "") !== "" && (card.note.summary || "") !== ""
                textFormat: Text.PlainText
                text: card.note.app || ""
                color: card.t.muted; opacity: 0.8; font.family: card.t.font; font.pixelSize: Theme.fs(10.5)
            }
            // The first time an app notifies: how may it? Ignoring it keeps banners
            Column {
                visible: card.asks
                width: parent.width
                spacing: 6
                topPadding: 6
                Rectangle { width: parent.width; height: 1; color: card.t.divider }
                Text {
                    width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: qsTr("The first time %1 notifies you. Keep it this way?").arg(card.note.app || card.note.summary || "")
                    color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(12)
                }
                Flow {
                    width: parent.width
                    spacing: 8
                    PushButton { primary: true; fontSize: 12; padding: 12; text: qsTr("Keep banners"); onClicked: Notifications.keep(card.note.id) }
                    PushButton { fontSize: 12; padding: 12; text: qsTr("Only the list"); onClicked: Notifications.choose(card.note.key, "list") }
                    PushButton { fontSize: 12; padding: 12; text: qsTr("Don’t allow"); onClicked: Notifications.choose(card.note.key, "off") }
                }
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
            // A crash's report, as on the helper's card (WarningCard.qml), so one that waited here
            // (at night, or nobody was looking) is still offered: nothing goes without Look and
            // send… and that window's Send; one going by itself says whether it waits or was sent
            Column {
                id: reportPart
                readonly property bool asks: card.report.mode === "ask"
                readonly property bool line: card.report.mode === "sent" || card.report.mode === "waiting"
                visible: card.warningId !== "" && (asks || line)
                width: parent.width
                spacing: 6
                topPadding: 6
                Rectangle { width: parent.width; height: 1; color: card.t.divider }
                Text {
                    visible: reportPart.line
                    width: parent.width; wrapMode: Text.Wrap
                    text: card.report.line || ""
                    color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(12)
                }
                Text {
                    visible: reportPart.asks
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Send a report so it can be fixed?")
                    color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
                Text {
                    visible: reportPart.asks
                    width: parent.width; wrapMode: Text.Wrap
                    textFormat: Text.StyledText
                    linkColor: card.mono ? card.t.text : card.t.accent
                    text: qsTr("Goes only to Zirah’s report server and is deleted after 90 days.") + " <a href=\"privacy\"><b>" + qsTr("Privacy") + "</b></a>"
                    color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12)
                    onLinkActivated: { Shell.closePanels(); Warnings.press(card.warningId, "report-privacy") }
                    HoverHandler { cursorShape: parent.hoveredLink ? Qt.PointingHandCursor : Qt.ArrowCursor }
                }
                // The box: only Zirah's own programs may send by themselves
                Row {
                    visible: reportPart.asks && card.report.own === true
                    width: parent.width
                    spacing: 8
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 16; height: 16; radius: card.t.popRadius > 0 ? 4 : 0
                        color: card.report.itself && !card.mono ? card.t.accent : card.t.popSolid
                        border.width: card.report.itself && !card.mono ? 0 : 1.5
                        border.color: card.mono ? card.t.text : Qt.alpha(card.t.text, 0.45)
                        PathIcon { anchors.centerIn: parent; visible: card.report.itself === true; size: 11; lineWidth: 2.6; path: "M5 12l5 5l9-10"; color: card.mono ? card.t.text : "#FFFFFF" }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; width: parent.width - 24; wrapMode: Text.Wrap; text: qsTr("Send these by themselves from now on"); color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(12) }
                    TapHandler { onTapped: Warnings.press(card.warningId, "report-itself") }
                    Accessible.role: Accessible.CheckBox
                    Accessible.name: qsTr("Send these by themselves from now on")
                    Accessible.checked: card.report.itself === true
                    Accessible.onToggleAction: Warnings.press(card.warningId, "report-itself")
                    Accessible.onPressAction: Warnings.press(card.warningId, "report-itself")
                }
                Flow {
                    visible: reportPart.asks
                    width: parent.width
                    spacing: 8
                    // Its yes opens the report, cleaned, in its window (over the panel, which closes)
                    PushButton { primary: true; fontSize: 12; padding: 12; text: qsTr("Look and send…"); onClicked: { Shell.closePanels(); Warnings.press(card.warningId, "report-look") } }
                    PushButton { fontSize: 12; padding: 12; text: qsTr("Don’t send"); onClicked: Warnings.press(card.warningId, "report-no") }
                }
            }
        }
    }
    // ⋯: how its app may notify (NotifyMenu.qml)
    Rectangle {
        id: more
        visible: card.canChoose
        anchors.right: close.left; anchors.rightMargin: 2; anchors.top: parent.top; anchors.topMargin: 6
        width: 20; height: 20; radius: card.t.popRadius > 0 ? 4 : 0
        color: moreMouse.containsMouse ? card.t.hover : "transparent"
        PathIcon { anchors.centerIn: parent; size: 14; color: card.t.muted; lineWidth: 2.6; path: "M5.5 12h.01 M12 12h.01 M18.5 12h.01" }
        MouseArea {
            id: moreMouse
            anchors.fill: parent
            hoverEnabled: true
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("How %1 may notify you").arg(card.note.app || "")
            onClicked: card.menu(more)
        }
        HoverTip { target: more; hovered: moreMouse.containsMouse; text: qsTr("How %1 may notify you").arg(card.note.app || "") }
    }
    // ×: dismiss
    Rectangle {
        id: close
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
        HoverTip { target: close; hovered: closeMouse.containsMouse; text: qsTr("Dismiss") }
    }
}
