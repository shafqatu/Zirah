import QtQuick
import Zirah.Ui
import Zirah.Chat

// The first start, as on the board ChatStart (way A, picked 28 Dec 2026): your
// name, and the relays picked for you. Chat asks the community's chatmail
// relays which answers fastest, makes an address there (no phone number, no
// e-mail of yours) and two spares elsewhere, so a relay that goes away doesn't
// take your chats with it. An invitation someone gave you can come along: Chat
// then also tries their relays and starts the chat with them at once.
Item {
    id: page
    signal pickBackup()                 // Main.qml: a backup file, through the picker
    readonly property var t: Theme.t
    property bool busy: false
    property int progress: 0
    property string why: ""
    readonly property string invite: inviteField.text
    property bool ownRelay: false

    function setUp() {
        const name = nameField.text.trim()
        if (name === "") { why = qsTr("Write the name people will see."); nameField.input.forceActiveFocus(); return }
        busy = true; why = ""; progress = 0
        const inv = invite.trim()
        const relay = ownRelay ? relayCode(relayField.text) : ""
        if (ownRelay && relay === "") { busy = false; why = qsTr("Write the relay’s address, like chat.example.org."); return }
        Chat.call("set_config", [Chat.account, "displayname", name], () => {
            const done = (r, err) => {
                if (err) { busy = false; why = qsTr("Chat couldn’t get an address: %1").arg(err); return }
                Chat.refreshMe()
                if (inv !== "") Chat.call("secure_join", [Chat.account, inv], (chatId, e2) => {
                    busy = false
                    if (e2) why = qsTr("You’re set up, but the invitation didn’t work: %1").arg(e2)
                    else if (chatId) Chat.openChat(chatId)
                })
                else busy = false
            }
            if (relay !== "") Chat.call("add_transport_from_qr", [Chat.account, relay], done)
            else Chat.call("init_transports", [Chat.account, inv !== "" ? inv : null], done)
        })
    }
    // A relay's address as a relay code the core reads
    function relayCode(s) {
        s = String(s).trim()
        if (s === "") return ""
        if (/^dcaccount:/i.test(s) || /^dclogin:/i.test(s)) return s
        s = s.replace(/^https?:\/\//i, "").replace(/\/.*$/, "")
        return /^[a-z0-9.-]+\.[a-z]{2,}$/i.test(s) ? "dcaccount:" + s : ""
    }
    Connections {
        target: Chat
        function onEvent(kind, ev) {
            if (kind === "ConfigureProgress" && page.busy) page.progress = ev.progress || 0
            if (kind === "ImexProgress" && page.busy) page.progress = ev.progress || 0
        }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.height + 60
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            width: Math.min(560, flick.width - 60)
            x: (flick.width - width) / 2
            y: 36
            spacing: 14
            // The picture: a sealed letter going through a relay
            Item {
                width: parent.width; height: 96
                Row {
                    anchors.centerIn: parent
                    spacing: 18
                    FxIcon { iconId: "chat"; size: 64; anchors.verticalCenter: parent.verticalCenter }
                    Repeater { model: 3; Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 6; height: 6; radius: Look.square ? 0 : 3; color: Look.line } }
                    RelayArt { size: 64; anchors.verticalCenter: parent.verticalCenter }
                    Repeater { model: 3; Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 6; height: 6; radius: Look.square ? 0 : 3; color: Look.line } }
                    Face { size: 56; name: qsTr("Friend"); tint: "#0EA5E9"; anchors.verticalCenter: parent.verticalCenter }
                }
            }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: qsTr("Chat with messages sealed end to end")
                color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold
            }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: qsTr("No phone number and no e-mail address of yours. People reach you with your invitation code, and only they can open what you send.")
                color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(13); lineHeight: 1.15
            }
            // Your name
            Column {
                width: parent.width
                spacing: 6
                Text { text: qsTr("Your name, as people see it"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Field { id: nameField; width: parent.width; text: Chat.realName(); placeholder: qsTr("Your name"); onAccepted: page.setUp() }
            }
            // An invitation, if someone gave you one
            Column {
                width: parent.width
                spacing: 6
                Text { text: qsTr("An invitation link someone gave you (if you have one)"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Row {
                    width: parent.width
                    spacing: 8
                    Field { id: inviteField; width: parent.width - pasteBtn.width - 8; placeholder: "https://i.delta.chat/#…" }
                    IconBtn { id: pasteBtn; icon: "copy"; text: qsTr("Paste"); onClicked: inviteField.text = Chat.pasteText().trim() }
                }
            }
            // The relays
            Rectangle {
                width: parent.width
                height: relayCol.height + 28
                radius: Look.ir
                color: Look.card
                border.width: 1; border.color: Look.cardBorder
                RelayArt { id: relayPic; x: 14; y: 14; size: 40 }
                Column {
                    id: relayCol
                    anchors.left: relayPic.right; anchors.leftMargin: 12
                    anchors.right: parent.right; anchors.rightMargin: 14
                    y: 14
                    spacing: 6
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: page.ownRelay ? qsTr("A relay you choose") : qsTr("Relays are picked for you")
                        color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: page.ownRelay ? qsTr("Chat makes your address on this relay. Its owners keep it running; read what they keep about you on its web page first.")
                            : qsTr("Chat makes your address on the community’s chatmail relay that answers fastest, and two spares on others. Relays carry sealed messages they can’t open, keep them until your devices fetch them, and delete them after a few weeks at most. Each relay’s web page says what it keeps.")
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15
                    }
                    Field { id: relayField; visible: page.ownRelay; width: parent.width; placeholder: qsTr("The relay’s address, like chat.example.org"); onAccepted: page.setUp() }
                    Text {
                        text: page.ownRelay ? qsTr("Let Chat pick instead") : qsTr("Use a relay you choose…")
                        color: Look.accent; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.underline: relayLink.containsMouse
                        MouseArea { id: relayLink; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.ownRelay = !page.ownRelay }
                    }
                }
            }
            Text {
                visible: page.why !== ""
                width: parent.width; wrapMode: Text.Wrap
                text: page.why
                color: Look.badInk; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
            }
            // Progress
            Column {
                visible: page.busy
                width: parent.width
                spacing: 6
                Rectangle {
                    width: parent.width; height: 6; radius: Look.square ? 0 : 3
                    color: Look.line
                    Rectangle { width: parent.width * Math.max(0.04, page.progress / 1000); height: parent.height; radius: parent.radius; color: Look.accent; Behavior on width { NumberAnimation { duration: 200 } } }
                }
                Text { text: qsTr("Asking the relays which one answers fastest…"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            }
            Row {
                anchors.horizontalCenter: parent.horizontalCenter
                spacing: 10
                IconBtn { primary: true; enabled: !page.busy; icon: "check"; text: page.invite.trim() !== "" ? qsTr("Start, and open the invitation") : qsTr("Start chatting"); fontSize: 13.5; height: 36; onClicked: page.setUp() }
                IconBtn { enabled: !page.busy; icon: "archive"; text: qsTr("Bring back a backup file…"); height: 36; onClicked: page.pickBackup() }
            }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: qsTr("Zirah Chat speaks the same language as Delta Chat, so friends can use Delta Chat on their phones and other computers.")
                color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }
    ScrollBar { flickable: flick }
    Component.onCompleted: nameField.input.forceActiveFocus()
}
