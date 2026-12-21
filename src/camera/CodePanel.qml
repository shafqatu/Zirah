import QtQuick
import Zirah.Ui
import Zirah.Camera
import "CamIcons.js" as Icons

// What a code holds, beside the picture: its kind, the address in large
// letters (a link), the card (a contact), the text, the checks, and what can
// be done, each only on a click. "Not now" goes back to looking.
Item {
    id: cp
    readonly property var code: CameraApp.code
    readonly property string kind: code.kind || ""

    WallNote {
        id: wall
        x: 12; width: parent.width - 24
        anchors.bottom: parent.bottom; anchors.bottomMargin: 12
        icon: Icons.shield
        text: ({ wifi: qsTr("Zirah Camera can't join networks. It hands the code to the top bar, which asks you, and Wi-Fi keeps the password."),
                 url: qsTr("Nothing opens until you choose. Zirah Camera has no network, so reading a code never visits the address."),
                 contact: qsTr("Contacts opens with the card to check. Nothing is saved until you say so there."),
                 event: qsTr("Zirah Calendar opens with the event to check. Nothing is added until you say so there."),
                 secret: qsTr("Sign-in secrets are copied only when you ask, and kept out of clipboard history.") })[cp.kind]
              || qsTr("Text is only shown, never opened or run. A copy goes to the clipboard like any other.")
    }

    Flickable {
        x: 12; y: 12
        width: parent.width - 24
        height: wall.y - 22
        contentHeight: col.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            width: parent.width
            spacing: 10

            Row {
                spacing: 10
                Rectangle {
                    width: 36; height: 36; radius: Tokens.r
                    color: Tokens.mono ? Tokens.monoBg : Qt.rgba(Qt.color(Tokens.accent).r, Qt.color(Tokens.accent).g, Qt.color(Tokens.accent).b, 0.12)
                    border.width: Tokens.mono ? 1 : 0; border.color: Tokens.monoInk
                    PathIcon {
                        anchors.centerIn: parent; size: 18; lineWidth: 2
                        path: ({ wifi: Icons.wifi, url: Icons.globe, contact: Icons.person, event: Icons.calendar, phone: Icons.phone, sms: Icons.phone,
                                 email: Icons.mail, place: Icons.pin, secret: Icons.key, barcode: Icons.barcode })[cp.kind] || Icons.text
                        color: Tokens.accent
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: col.width - 46
                    Text { text: cp.code.kindLabel || ""; color: Tokens.sideMuted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                    Text {
                        width: parent.width
                        text: cp.kind === "url" ? qsTr("Open this page?") : cp.kind === "text" ? qsTr("Just words") : (cp.code.title || "")
                        elide: Text.ElideRight
                        color: Tokens.sideInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold
                    }
                }
            }

            // A link: the whole address first
            Card {
                visible: cp.kind === "url"
                Column {
                    x: 10; y: 10; width: parent.width - 20
                    spacing: 4
                    Text { text: qsTr("It goes to"); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                    Text { width: parent.width; wrapMode: Text.WrapAnywhere; text: cp.code.host || ""; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold }
                    Text { width: parent.width; wrapMode: Text.WrapAnywhere; text: cp.code.full || ""; color: Theme.c.muted; font.family: Theme.t.monoFont || "monospace"; font.pixelSize: Theme.fs(11) }
                }
            }
            // A contact: the card
            Card {
                visible: cp.kind === "contact"
                Column {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 12
                    spacing: 6
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 54; height: 54; radius: Tokens.square ? 0 : 27
                        color: Tokens.mono ? Tokens.monoInk : "#C2410C"
                        Text { anchors.centerIn: parent; text: cp.code.initials || "?"; color: Tokens.mono ? Tokens.monoBg : "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold }
                    }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: cp.code.name || ""; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; visible: text !== ""; text: cp.code.org || ""; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
            // Text: in large letters
            Card {
                visible: cp.kind === "text" || cp.kind === "barcode"
                Text {
                    x: 12; y: 12; width: parent.width - 24
                    wrapMode: Text.Wrap
                    text: cp.code.text || cp.code.title || ""
                    color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Medium; lineHeight: 1.2
                }
            }

            // The checks and details
            Rectangle {
                width: parent.width; height: lines.implicitHeight
                radius: Tokens.r; clip: true
                color: Tokens.card
                border.width: 1; border.color: Tokens.cardBorder
                Column {
                    id: lines
                    width: parent.width
                    Repeater {
                        model: cp.code.lines || []
                        delegate: Item {
                            required property var modelData
                            required property int index
                            width: lines.width; height: lineCol.implicitHeight + 14
                            Rectangle { visible: index > 0; width: parent.width; height: 1; color: Tokens.line }
                            Rectangle {
                                x: 10; y: 9
                                width: 16; height: 16; radius: 8
                                readonly property bool known: modelData.good !== undefined && modelData.good !== null
                                color: !known ? Tokens.card : modelData.good ? Tokens.onSoft : Qt.rgba(245 / 255, 158 / 255, 11 / 255, 0.18)
                                border.width: known ? 0 : 1; border.color: Tokens.cardBorder
                                PathIcon { anchors.centerIn: parent; size: 10; lineWidth: 3; visible: parent.known; path: modelData.good ? Icons.check : "M12 6v8 M12 18h0.01"; color: modelData.good ? Tokens.good : Tokens.warn }
                            }
                            Column {
                                id: lineCol
                                x: 34; y: 7; width: parent.width - 44
                                Text { text: modelData.k; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(10.5) }
                                Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.v; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                            }
                        }
                    }
                }
            }

            // What can be done
            Column {
                width: parent.width
                spacing: 6
                Repeater {
                    model: ({
                        wifi: [{ a: "join", l: qsTr("Join…"), p: true }],
                        url: [{ a: "open", l: qsTr("Open in Firefox"), p: true }, { a: "copyAddress", l: qsTr("Copy the address") }],
                        contact: [{ a: "contact", l: qsTr("Add to Contacts…"), p: true }, { a: "copy", l: qsTr("Copy as text") }],
                        event: [{ a: "event", l: qsTr("Add to Calendar…"), p: true }, { a: "copy", l: qsTr("Copy as text") }],
                        email: [{ a: "mail", l: qsTr("Write in Mail…"), p: true }, { a: "copy", l: qsTr("Copy the address") }],
                        place: [{ a: "map", l: qsTr("Show on a map in Firefox"), p: true }, { a: "copy", l: qsTr("Copy the place") }],
                        secret: [{ a: "copy", l: qsTr("Copy the secret"), p: true }]
                    })[cp.kind] || [{ a: "copy", l: qsTr("Copy"), p: true }]
                    delegate: FButton {
                        required property var modelData
                        width: col.width
                        text: modelData.l
                        primary: modelData.p === true
                        onClicked: CameraApp.codeAction(modelData.a)
                    }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    topPadding: 4
                    text: qsTr("Not now"); color: Tokens.accent
                    font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: CameraApp.dismissCode() }
                }
            }
        }
    }

    component Card: Rectangle {
        default property alias inner: holder.data
        width: col.width
        height: holder.childrenRect.height + 24
        radius: Tokens.r
        color: Tokens.card
        border.width: 1; border.color: Tokens.cardBorder
        Item { id: holder; anchors.fill: parent }
    }
}
