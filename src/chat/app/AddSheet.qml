import QtQuick
import Zirah.Ui
import Zirah.Chat

// Adding someone, as on the board ChatAdd: your invitation (a QR code and the
// same as a link) on the left for them to scan or open; theirs on the right,
// pasted. Either way the two computers check each other's keys before the
// chat starts (Delta Chat's "Secure-Join"), so no one in between can stand in.
// For a group (chat != 0) it's the group's invitation instead.
Item {
    id: sheet
    visible: false
    anchors.fill: parent
    z: 80
    readonly property var t: Theme.t
    property int chat: 0                // a group's invitation, or 0 for yours
    property string chatName: ""
    property string code: ""
    property var theirs: null           // check_qr's answer for what was pasted (its fields keep underscores: contact_id)
    property string why: ""
    property bool joining: false
    signal opened(int chatId)

    function open(chatId, name) {
        chat = chatId || 0; chatName = name || ""
        code = ""; theirs = null; why = ""; joining = false
        pasted.text = ""
        visible = true
        Chat.call("get_chat_securejoin_qr_code", [Chat.account, chat ? chat : null], (c, err) => {
            if (err) why = err
            else code = c
        })
    }
    function close() { visible = false }
    function check() {
        theirs = null; why = ""
        const s = pasted.text.trim()
        if (s === "") return
        Chat.call("check_qr", [Chat.account, s], (q, err) => {
            if (err) { why = qsTr("That isn’t an invitation Chat can read."); return }
            if (["askVerifyContact", "askVerifyGroup", "askJoinBroadcast"].indexOf(q.kind) < 0) {
                why = q.kind === "account" || q.kind === "login" ? qsTr("That’s a relay’s code: add it in Settings › Relays.")
                    : q.kind === "backup2" ? qsTr("That’s a code for moving a profile between devices: it’s used when Chat starts for the first time.")
                    : q.kind === "withdrawVerifyContact" || q.kind === "withdrawVerifyGroup" ? qsTr("That’s your own invitation.")
                    : qsTr("That isn’t an invitation Chat can read.")
                return
            }
            theirs = q
            if (q.contact_id) Chat.call("get_contact", [Chat.account, q.contact_id], (c) => { if (c && theirs) theirs = Object.assign({}, theirs, { who: c.displayName || c.address }) })
        })
    }
    function join() {
        if (!theirs) return
        joining = true
        Chat.call("secure_join", [Chat.account, pasted.text.trim()], (chatId, err) => {
            joining = false
            if (err) { why = err; return }
            close()
            sheet.opened(chatId)
        })
    }
    // A new invitation: the old one stops working
    function renew() {
        // The core withdraws an invitation it reads back as its own; asked again, it makes a new one
        const old = code
        Chat.call("check_qr", [Chat.account, old], (q, err) => {
            if (err || !q || String(q.kind).indexOf("withdraw") !== 0) { open(chat, chatName); return }
            Chat.call("set_config_from_qr", [Chat.account, old], () => open(chat, chatName))
        })
    }

    Keys.onEscapePressed: close()
    Rectangle { anchors.fill: parent; color: Look.mono ? Qt.rgba(1, 1, 1, 0.6) : (Look.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32)); MouseArea { anchors.fill: parent; onClicked: sheet.close() } }
    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(780, parent.width - 60)
        height: Math.min(parent.height - 60, 520)
        MouseArea { anchors.fill: parent }
        Row {
            x: 22; y: 18
            spacing: 12
            Rectangle {
                width: 40; height: 40; radius: Look.ir
                color: Look.hueSoft
                PathIcon { anchors.centerIn: parent; path: sheet.chat ? Look.icons.people : Look.icons.person; size: 22; color: Look.hueInk }
            }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                Text { text: sheet.chat ? qsTr("Invite people to %1").arg(sheet.chatName) : qsTr("Add someone"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                Text { text: qsTr("Your computers check each other’s keys first, so no one in between can pretend to be either of you."); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
            }
        }
        IconBtn { anchors.right: parent.right; anchors.rightMargin: 16; y: 18; icon: "cross"; tip: qsTr("Close"); onClicked: sheet.close() }

        // Yours
        Rectangle {
            id: mine
            x: 22; y: 80
            width: (parent.width - 44 - 18) / 2; height: parent.height - 80 - 22
            radius: Look.ir
            color: Look.card; border.width: 1; border.color: Look.cardBorder
            Column {
                x: 18; y: 16
                width: parent.width - 36
                spacing: 10
                Text { text: sheet.chat ? qsTr("The group’s invitation") : qsTr("Your invitation"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Let them scan it with Delta Chat on their phone, or send them the link another way."); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 184; height: 184; radius: Look.square ? 0 : 8
                    color: "#FFFFFF"; border.width: 1; border.color: Look.mono ? "#000000" : Look.rgba("#0F172A", 0.15)
                    QrCode { anchors.fill: parent; anchors.margins: 8; text: sheet.code; Accessible.name: qsTr("Your invitation as a QR code") }
                }
                Rectangle {
                    width: parent.width; height: 30; radius: Look.square ? 0 : 6
                    color: Theme.c.fieldBg; border.width: 1; border.color: Theme.c.fieldBorder
                    Text { x: 10; width: parent.width - 20; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideMiddle; text: sheet.code; color: Theme.c.fieldText; font.family: Theme.t.monoFont || sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Row {
                    spacing: 8
                    IconBtn { primary: true; icon: "copy"; text: qsTr("Copy the link"); enabled: sheet.code !== ""; onClicked: { Chat.copyText(sheet.code); copied.visible = true } }
                    IconBtn { visible: !sheet.chat; icon: "refresh"; text: qsTr("New invitation"); tip: qsTr("Makes a new invitation; the old one stops working"); onClicked: sheet.renew() }
                }
                Text { id: copied; visible: false; text: qsTr("Copied. Anyone with it can write to you."); color: Look.okInk; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
            }
        }
        // Theirs
        Rectangle {
            x: mine.x + mine.width + 18; y: mine.y
            width: mine.width; height: mine.height
            radius: Look.ir
            color: Look.card; border.width: 1; border.color: Look.cardBorder
            visible: !sheet.chat
            Column {
                x: 18; y: 16
                width: parent.width - 36
                spacing: 10
                Text { text: qsTr("Their invitation"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Paste the link they sent you. A QR code on paper or a screen: Zirah Camera reads it and copies the link."); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                Row {
                    width: parent.width
                    spacing: 8
                    Field { id: pasted; width: parent.width - pasteBtn.width - 8; placeholder: "https://i.delta.chat/#…"; onEdited: sheet.check(); onAccepted: sheet.join() }
                    IconBtn { id: pasteBtn; icon: "copy"; text: qsTr("Paste"); onClicked: { pasted.text = Chat.pasteText().trim(); sheet.check() } }
                }
                // Who it is
                Rectangle {
                    visible: sheet.theirs !== null
                    width: parent.width; height: 62; radius: Look.ir
                    color: Look.noteBg; border.width: 1; border.color: Look.noteLine
                    Face {
                        id: whoFace
                        x: 12; anchors.verticalCenter: parent.verticalCenter
                        size: 38
                        group: !!sheet.theirs && sheet.theirs.kind !== "askVerifyContact"
                        name: sheet.theirs ? (sheet.theirs.grpname || sheet.theirs.name || sheet.theirs.who || "") : ""
                    }
                    Column {
                        anchors.left: whoFace.right; anchors.leftMargin: 10
                        anchors.right: parent.right; anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            text: !sheet.theirs ? "" : sheet.theirs.kind === "askVerifyContact" ? (sheet.theirs.who ? qsTr("Chat with %1").arg(sheet.theirs.who) : qsTr("Start the chat"))
                                : sheet.theirs.kind === "askVerifyGroup" ? qsTr("Join the group %1").arg(sheet.theirs.grpname || "")
                                : qsTr("Follow %1").arg(sheet.theirs.name || "")
                            color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        }
                        Row {
                            spacing: 5
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.shield; size: 12; lineWidth: 2.2; color: Look.okInk }
                            Text { text: qsTr("Keys checked when they answer"); color: Look.okInk; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                    }
                }
                Text { visible: sheet.why !== ""; width: parent.width; wrapMode: Text.Wrap; text: sheet.why; color: Look.badInk; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                IconBtn { primary: true; icon: "check"; text: sheet.joining ? qsTr("Asking them…") : qsTr("Start the chat"); enabled: sheet.theirs !== null && !sheet.joining; onClicked: sheet.join() }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("They need to be online for the keys to be checked; your first message waits until then."); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
            }
        }
    }
}
