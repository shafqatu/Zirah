import QtQuick
import Zirah.Ui
import Zirah.Shell

// One of Zirah Phone's cards (PhoneLink, phone.h), top right with the
// security questions (canvas board PhoneDesktop, steps "New text", "iPhone
// alerts", "Call", "Clipboard"):
//   text      a new text: who, the words, Reply (the reply box takes the keyboard only once clicked)
//   note      another app's notification: its buttons, Reply where the app allows
//   call      who's calling: Mute ringer (Android) or Decline / Answer (iPhone)
//   missed    a missed call
//   pair      a phone asks to link: the key, Don't pair / Pair
//   hotspot   on a linked phone's own hotspot: trust it for the phone link?
//   clipboard text from the phone is on the clipboard (never shown here): Undo
//   file      a file from the KDE Connect app in Downloads › Nearby: Show in Files
//   link | shared-text   shared from the phone: Open / Copy (never opened by itself)
// The surface never takes the keyboard, so typing elsewhere answers nothing.
Rectangle {
    id: card
    property var item: ({})
    readonly property var t: Theme.t
    readonly property string kind: item.kind || ""
    readonly property bool mono: t.style === "mono"
    readonly property bool square: t.popRadius === 0
    readonly property color teal: mono ? t.text : t.dark ? "#2DD4BF" : "#0D9488"
    readonly property bool iphone: String(item.phone || "").startsWith("bt:")
    radius: t.popRadius
    color: t.popSolid
    border.width: 1
    border.color: kind === "call" || kind === "pair" ? Qt.alpha(teal, 0.6) : t.popBorder
    height: body.implicitHeight + 28
    Accessible.role: Accessible.AlertMessage
    Accessible.name: head.text + ": " + title.text

    // Words from the phone: never rich text
    function initials(s) { const w = String(s || "").trim().split(/\s+/); return w[0] ? (w[0][0] + (w.length > 1 ? w[w.length - 1][0] : "")).toUpperCase() : "#" }
    readonly property string what: kind === "text" ? (iphone ? qsTr("iMessage or text") : qsTr("Text", "a text message"))
                                 : kind === "note" ? (item.app || qsTr("Notification"))
                                 : kind === "call" ? qsTr("Call") : kind === "missed" ? qsTr("Missed call")
                                 : kind === "pair" ? qsTr("Link a phone") : kind === "hotspot" ? qsTr("Phone’s hotspot")
                                 : kind === "clipboard" ? qsTr("Clipboard") : kind === "file" ? qsTr("From the phone")
                                 : qsTr("Shared")

    Column {
        id: body
        x: 14; y: 14
        width: parent.width - 28
        spacing: 9

        Item {
            width: parent.width; height: head.implicitHeight
            Row {
                spacing: 6
                PathIcon { size: 12; lineWidth: 2.2; color: card.teal; anchors.verticalCenter: parent.verticalCenter
                           path: "M8 2.5h8a2 2 0 0 1 2 2v15a2 2 0 0 1-2 2H8a2 2 0 0 1-2-2v-15a2 2 0 0 1 2-2z M11 18.5h2" }
                Text { id: head; text: card.what + " · " + (card.item.phoneName || card.item.name || ""); color: card.t.muted
                       font.family: card.t.font; font.pixelSize: Theme.fs(11); textFormat: Text.PlainText }
            }
            PathIcon {
                id: closeIcon
                anchors.right: parent.right; size: 11; lineWidth: 2.4; color: card.t.muted; path: "M6 6l12 12 M18 6L6 18"
                visible: card.kind !== "pair"
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Close")
                MouseArea { id: closeMouse; anchors.fill: parent; anchors.margins: -6; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: PhoneLink.dismiss(card.item.id) }
                HoverTip { target: closeIcon; hovered: closeMouse.containsMouse; text: qsTr("Close") }
            }
        }

        Row {
            width: parent.width; spacing: 10
            Rectangle {
                id: av
                visible: card.kind === "text" || card.kind === "call" || card.kind === "missed"
                width: visible ? 34 : 0; height: 34; radius: card.square ? 0 : 17
                color: card.mono ? "transparent" : "#0EA5E9"; border.width: card.mono ? 1 : 0; border.color: card.t.text
                Text { anchors.centerIn: parent; text: card.initials(card.item.fromName || card.item.name || card.item.from || card.item.number)
                       color: card.mono ? card.t.text : "#FFFFFF"; font.family: card.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
            }
            Column {
                width: parent.width - (av.visible ? av.width + 10 : 0); spacing: 2
                Text {
                    id: title
                    width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText
                    color: card.t.text; font.family: card.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    text: card.kind === "text" ? (card.item.fromName || card.item.from || "")
                        : card.kind === "note" ? (card.item.title || card.item.app || "")
                        : card.kind === "call" ? qsTr("%1 is calling").arg(card.item.name || card.item.number || qsTr("Someone"))
                        : card.kind === "missed" ? (card.item.name || card.item.number || qsTr("Unknown number"))
                        : card.kind === "pair" ? qsTr("Link %1?").arg(card.item.name || qsTr("a phone"))
                        : card.kind === "hotspot" ? qsTr("Is %1 your phone’s hotspot?").arg(card.item.networkName || qsTr("this network"))
                        : card.kind === "clipboard" ? qsTr("Text from %1 is on the clipboard").arg(card.item.phoneName || qsTr("the phone"))
                        : card.kind === "file" ? (card.item.name || "")
                        : card.kind === "link" ? qsTr("A link from %1").arg(card.item.phoneName || "")
                        : qsTr("Text from %1").arg(card.item.phoneName || "")
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 4; elide: Text.ElideRight; textFormat: Text.PlainText
                    visible: text !== ""
                    color: card.kind === "note" && card.item.hidden ? (card.mono ? card.t.text : "#B45309") : card.t.text
                    font.family: card.t.font; font.pixelSize: Theme.fs(12)
                    text: card.kind === "text" || card.kind === "note" ? (card.item.hidden ? qsTr("Hidden by Android: one-time codes stay on the phone") : (card.item.text || ""))
                        : card.kind === "call" ? (card.item.number && card.item.name ? card.item.number : "")
                        : card.kind === "missed" ? qsTr("Missed call")
                        : card.kind === "pair" ? qsTr("Check the phone shows the same key:")
                        : card.kind === "hotspot" ? qsTr("%1 answered at this network’s router with its own key. Trusting it opens the phone link’s door here, nothing else.").arg(card.item.phoneName || qsTr("Your phone"))
                        : card.kind === "clipboard" ? qsTr("%n characters. Paste it anywhere; it isn’t shown here.", "", card.item.chars || 0)
                        : card.kind === "file" ? qsTr("In Downloads › Nearby")
                        : card.kind === "link" ? (card.item.url || "")
                        : (card.item.text || "")
                }
                // The key both screens show
                Text {
                    visible: card.kind === "pair"
                    text: String(card.item.key || "").substring(0, 4) + " " + String(card.item.key || "").substring(4)
                    color: card.teal; font.family: card.t.monoFont || "monospace"; font.pixelSize: Theme.fs(22); font.weight: Font.Bold
                }
            }
        }

        // What can be done
        Row {
            anchors.right: parent.right
            spacing: 8
            readonly property bool replyable: card.kind === "text" || (card.kind === "note" && !!card.item.canReply)
            PushButton { visible: parent.replyable; text: qsTr("Reply…"); primary: true; onClicked: PhoneLink.startReply(card.item.id) }
            Repeater {
                model: card.kind === "note" && !card.item.iphone ? (card.item.actions || []).slice(0, 2) : []
                PushButton { required property string modelData; text: modelData; onClicked: PhoneLink.act(card.item.id, modelData) }
            }
            PushButton { visible: card.kind === "note" && !!card.item.iphone && !!card.item.negativeLabel; text: card.item.negativeLabel || ""; onClicked: PhoneLink.act(card.item.id, "negative") }
            PushButton { visible: card.kind === "note" && !!card.item.iphone && !!card.item.positiveLabel; text: card.item.positiveLabel || ""; onClicked: PhoneLink.act(card.item.id, "positive") }
            PushButton { visible: card.kind === "call" && !!card.item.canMute; text: qsTr("Mute ringer"); onClicked: PhoneLink.mute(card.item.phone) }
            PushButton { visible: card.kind === "call" && !!card.item.decline; text: qsTr("Decline"); onClicked: PhoneLink.act(card.item.id, "negative") }
            PushButton { visible: card.kind === "call" && !!card.item.answer; primary: true; text: qsTr("Answer", "a phone call"); onClicked: PhoneLink.act(card.item.id, "positive") }
            PushButton { visible: card.kind === "missed" || card.kind === "text"; text: qsTr("Open Phone"); onClicked: { PhoneLink.openApp(card.kind === "missed" ? "calls" : "messages", card.item.phone); PhoneLink.dismiss(card.item.id) } }
            PushButton { visible: card.kind === "pair"; text: qsTr("Don’t pair"); onClicked: PhoneLink.answerPair(card.item.id, false) }
            PushButton { visible: card.kind === "pair"; primary: true; text: qsTr("Pair"); onClicked: PhoneLink.answerPair(card.item.id, true) }
            PushButton { visible: card.kind === "hotspot"; text: qsTr("No"); onClicked: PhoneLink.answerHotspot(card.item.id, false) }
            PushButton { visible: card.kind === "hotspot"; primary: true; text: qsTr("Yes, it’s mine"); onClicked: PhoneLink.answerHotspot(card.item.id, true) }
            PushButton { visible: card.kind === "clipboard"; text: qsTr("Undo"); onClicked: PhoneLink.undoClipboard(card.item.id) }
            PushButton { visible: card.kind === "file"; primary: true; text: qsTr("Show in Files"); onClicked: { PhoneLink.showFile(card.item.path); PhoneLink.dismiss(card.item.id) } }
            PushButton { visible: card.kind === "link"; text: qsTr("Copy"); onClicked: { PhoneLink.copy(card.item.url); PhoneLink.dismiss(card.item.id) } }
            PushButton { visible: card.kind === "link"; primary: true; text: qsTr("Open"); onClicked: { PhoneLink.openLink(card.item.url); PhoneLink.dismiss(card.item.id) } }
            PushButton { visible: card.kind === "shared-text"; primary: true; text: qsTr("Copy"); onClicked: { PhoneLink.copy(card.item.text); PhoneLink.dismiss(card.item.id) } }
        }
        Text {
            visible: card.kind === "text" || card.kind === "call"
            width: parent.width; wrapMode: Text.Wrap
            color: card.t.muted; font.family: card.t.font; font.pixelSize: Theme.fs(10.5)
            text: card.kind === "call" ? (card.iphone ? qsTr("The two buttons come from the iPhone; the sound stays there.") : qsTr("The call itself stays on the phone."))
                : card.iphone ? qsTr("Replies go out through the iPhone; it picks iMessage or a text.") : qsTr("Sent from the phone, on its SIM.")
        }
    }
}
