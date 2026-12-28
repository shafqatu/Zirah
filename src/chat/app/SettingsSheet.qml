import QtQuick
import Zirah.Ui
import Zirah.Chat

// Chat's settings, as on the boards: you (name, picture), the relays your
// address is on, notifications, Chat on your phone too, and a backup file.
Item {
    id: sheet
    visible: false
    anchors.fill: parent
    z: 80
    required property var store
    signal pickPicture()                // Main.qml: the picker, for a picture
    readonly property var t: Theme.t
    property string page: "you"
    property string why: ""
    onWhyChanged: good = false          // a line that says it worked sets good after it
    property bool good: false
    // Relays
    property bool adding: false
    // Your phone: the code a phone scans (the core waits for it, on this network)
    property string phoneCode: ""
    property bool phoneBusy: false
    property int phoneProgress: 0
    // A backup file
    property bool exporting: false
    property string exported: ""
    property bool wantFile: false

    function open(p) {
        page = p || "you"; why = ""; exported = ""
        nameField.text = Chat.me.displayName || ""
        readReceipts = true
        Chat.call("get_config", [Chat.account, "mdns_enabled"], (v) => readReceipts = v !== "0")
        store.reloadRelay()
        visible = true
    }
    function close() {
        if (phoneBusy) stopPhone()
        visible = false
    }
    property bool readReceipts: true

    function saveName() {
        const n = nameField.text.trim()
        if (n === "" || n === Chat.me.displayName) return
        Chat.call("set_config", [Chat.account, "displayname", n], () => Chat.refreshMe())
    }
    function setPicture(staged) {
        Chat.call("set_config", [Chat.account, "selfavatar", staged], (r, err) => { if (err) why = err; Chat.refreshMe() })
    }
    function addRelay() {
        let s = relayField.text.trim()
        if (s === "") return
        if (!/^dc(account|login):/i.test(s)) s = "dcaccount:" + s.replace(/^https?:\/\//i, "").replace(/\/.*$/, "")
        adding = true; why = ""
        Chat.call("add_transport_from_qr", [Chat.account, s], (r, err) => {
            adding = false
            if (err) why = qsTr("That relay didn’t take: %1").arg(err)
            else relayField.text = ""
            store.reloadRelay()
        })
    }
    function removeRelay(addr) {
        Chat.call("delete_transport", [Chat.account, addr], (r, err) => { if (err) why = err; store.reloadRelay() })
    }
    function startPhone() {
        phoneBusy = true; phoneCode = ""; phoneProgress = 0; why = ""
        // provide_backup answers once the phone has everything (or it was stopped)
        Chat.call("provide_backup", [Chat.account], (r, err) => {
            phoneBusy = false; phoneCode = ""
            if (err && err.indexOf("cancel") < 0) why = qsTr("Your phone didn’t get it: %1").arg(err)
            else if (!err) { why = qsTr("Done: your chats are on your phone too."); good = true }
        })
        Chat.call("get_backup_qr", [Chat.account], (code, err) => { if (!err) phoneCode = code })
    }
    function stopPhone() {
        Chat.call("stop_ongoing_process", [Chat.account])
        phoneBusy = false; phoneCode = ""
    }
    function exportFile() {
        exporting = true; exported = ""; why = ""
        // The core is walled into Chat's own folder: it writes there, and the window moves it
        wantFile = true
        Chat.call("export_backup", [Chat.account, Chat.outboxFolder("export"), backupPass.text === "" ? null : backupPass.text], (r, err) => {
            exporting = false
            if (err) why = qsTr("No backup file: %1").arg(err)
        })
    }
    Connections {
        target: Chat
        function onEvent(kind, ev) {
            if (kind === "ImexProgress" && sheet.phoneBusy) sheet.phoneProgress = ev.progress || 0
            if (kind === "ImexFileWritten" && sheet.wantFile && ev.path) {
                sheet.wantFile = false
                const docs = Chat.places().filter(p => p.path.endsWith("/Documents"))
                const saved = Chat.saveAs(ev.path, docs.length ? docs[0].path : Chat.places()[0].path, "")
                Chat.dropStaged(ev.path)
                sheet.exported = saved
                if (saved === "") sheet.why = Chat.lastError()
            }
        }
    }

    Keys.onEscapePressed: close()
    Rectangle { anchors.fill: parent; color: Look.mono ? Qt.rgba(1, 1, 1, 0.6) : (Look.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32)); MouseArea { anchors.fill: parent; onClicked: sheet.close() } }
    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(720, parent.width - 60)
        height: Math.min(parent.height - 60, 560)
        MouseArea { anchors.fill: parent }
        Text { x: 22; y: 20; text: qsTr("Chat settings"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
        IconBtn { anchors.right: parent.right; anchors.rightMargin: 16; y: 16; icon: "cross"; tip: qsTr("Close"); onClicked: sheet.close() }
        Segmented {
            id: seg
            x: 22; y: 54
            options: [{ label: qsTr("You"), value: "you" }, { label: qsTr("Relays"), value: "relays" }, { label: qsTr("Notifications"), value: "notes" },
                      { label: qsTr("Your phone too"), value: "phone" }, { label: qsTr("Backup file"), value: "backup" }]
            current: sheet.page
            onPicked: (v) => { sheet.page = v; sheet.why = "" }
        }
        Flickable {
            id: flick
            x: 22; y: 96
            width: parent.width - 44; height: parent.height - 96 - 18
            contentHeight: pages.height + 10
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: pages
                width: flick.width
                spacing: 12

                // ---- You ----
                Column {
                    visible: sheet.page === "you"
                    width: parent.width
                    spacing: 12
                    Row {
                        spacing: 16
                        Face { size: 72; name: Chat.me.displayName || ""; picture: Chat.me.profileImage || ""; tint: Chat.me.color || "" }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            IconBtn { icon: "image"; text: qsTr("Choose a picture…"); onClicked: sheet.pickPicture() }
                            IconBtn { visible: !!Chat.me.profileImage; icon: "trash"; text: qsTr("No picture"); onClicked: Chat.call("set_config", [Chat.account, "selfavatar", null], () => Chat.refreshMe()) }
                        }
                    }
                    Text { text: qsTr("Your name, as people see it"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Field { id: nameField; width: Math.min(360, parent.width); onAccepted: sheet.saveName(); onEdited: saveTimer.restart() }
                    Timer { id: saveTimer; interval: 800; onTriggered: sheet.saveName() }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Your address: %1. People never need it: they reach you through your invitation.").arg(Chat.me.address || "")
                        color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                    }
                }

                // ---- Relays ----
                Column {
                    visible: sheet.page === "relays"
                    width: parent.width
                    spacing: 10
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Your messages wait on these relays until your devices fetch them. Your key carries the list, so people keep reaching you when you add or remove one.")
                        color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.15
                    }
                    Repeater {
                        model: sheet.store.transports
                        Rectangle {
                            required property var modelData
                            required property int index
                            width: pages.width; height: 54; radius: Look.ir
                            color: Look.card; border.width: 1; border.color: Look.cardBorder
                            RelayArt { id: rt; x: 12; anchors.verticalCenter: parent.verticalCenter; size: 30; lit: index === 0 && sheet.store.connectivity >= 3000 }
                            Column {
                                anchors.left: rt.right; anchors.leftMargin: 10
                                anchors.right: rmBtn.left; anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                Text { width: parent.width; elide: Text.ElideRight; text: String(modelData.addr || "").split("@").pop(); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                Text { width: parent.width; elide: Text.ElideRight; text: index === 0 ? qsTr("Your address here: %1").arg(modelData.addr) : qsTr("A spare: %1").arg(modelData.addr); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                            }
                            IconBtn {
                                id: rmBtn
                                anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                                visible: sheet.store.transports.length > 1
                                icon: "trash"; tip: qsTr("Stop using this relay (people learn the new list from your next message)")
                                onClicked: sheet.removeRelay(modelData.addr)
                            }
                        }
                    }
                    Row {
                        width: parent.width
                        spacing: 8
                        Field { id: relayField; width: parent.width - addRelayBtn.width - 8; placeholder: qsTr("Another relay’s address, like chat.example.org"); onAccepted: sheet.addRelay() }
                        IconBtn { id: addRelayBtn; icon: "plus"; text: sheet.adding ? qsTr("Adding…") : qsTr("Add"); enabled: !sheet.adding && relayField.text.trim() !== ""; onClicked: sheet.addRelay() }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Relays are run by volunteers and small companies; each one’s web page says what it keeps. All of them only see sealed messages.")
                        color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }

                // ---- Notifications ----
                Rectangle {
                    visible: sheet.page === "notes"
                    width: parent.width; height: notesCol.height; radius: Look.ir
                    color: Look.card; border.width: 1; border.color: Look.cardBorder
                    Column {
                        id: notesCol
                        width: parent.width
                        SettingRow {
                            title: qsTr("Notifications for new messages")
                            subtitle: qsTr("Also while Chat’s window is closed. Muted chats stay quiet.")
                            Toggle { checked: Chat.settings.notifications !== false; onToggled: (on) => Chat.setSetting("notifications", on) }
                        }
                        SettingRow {
                            title: qsTr("Show what they wrote")
                            subtitle: qsTr("Off: notifications only say who wrote. The lock screen never shows it.")
                            dimmed: Chat.settings.notifications === false
                            Toggle { checked: Chat.settings.previews !== false; onToggled: (on) => Chat.setSetting("previews", on) }
                        }
                        SettingRow {
                            title: qsTr("Tell people when you’ve read their messages")
                            subtitle: qsTr("Off: you don’t see when they read yours either. Groups never say.")
                            divider: false
                            Toggle { checked: sheet.readReceipts; onToggled: (on) => { sheet.readReceipts = on; Chat.call("set_config", [Chat.account, "mdns_enabled", on ? "1" : "0"]) } }
                        }
                    }
                }

                // ---- Your phone too ----
                Column {
                    visible: sheet.page === "phone"
                    width: parent.width
                    spacing: 12
                    Row {
                        width: parent.width
                        spacing: 18
                        Column {
                            width: parent.width - qrBox.width - 18
                            spacing: 8
                            Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Chat on your phone too, with the same chats"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                            Repeater {
                                model: [qsTr("Get Delta Chat on your phone (its app stores, or F-Droid)."),
                                        qsTr("Have the phone on the same network as this computer."),
                                        qsTr("In Delta Chat, choose “I already have a profile”, then “Add as second device”."),
                                        qsTr("Scan the code here. Your chats and keys go straight across, sealed; no server keeps them.")]
                                Row {
                                    required property string modelData
                                    required property int index
                                    width: parent.width
                                    spacing: 8
                                    Rectangle { width: 20; height: 20; radius: Look.square ? 0 : 10; color: Look.hueSoft; Text { anchors.centerIn: parent; text: String(index + 1); color: Look.hueInk; font.family: sheet.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold } }
                                    Text { width: parent.width - 28; wrapMode: Text.Wrap; text: modelData; color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5) }
                                }
                            }
                            Row {
                                spacing: 8
                                IconBtn { visible: !sheet.phoneBusy; primary: true; icon: "mobile"; text: qsTr("Show the code"); onClicked: sheet.startPhone() }
                                IconBtn { visible: sheet.phoneBusy; icon: "cross"; text: qsTr("Stop"); onClicked: sheet.stopPhone() }
                            }
                            Text {
                                visible: sheet.phoneBusy && sheet.phoneProgress > 0
                                text: qsTr("Sending… %1%").arg(Math.round(sheet.phoneProgress / 10))
                                color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                            }
                        }
                        Rectangle {
                            id: qrBox
                            width: 196; height: 196; radius: Look.square ? 0 : 8
                            color: sheet.phoneCode !== "" ? "#FFFFFF" : Look.dayBg
                            border.width: 1; border.color: Look.cardBorder
                            QrCode { anchors.fill: parent; anchors.margins: 8; visible: sheet.phoneCode !== ""; text: sheet.phoneCode; Accessible.name: qsTr("The code for your phone") }
                            Text {
                                anchors.centerIn: parent; width: parent.width - 30; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                                visible: sheet.phoneCode === ""
                                text: sheet.phoneBusy ? qsTr("Getting the code ready…") : qsTr("The code shows here")
                                color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                            }
                        }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("While the code shows, this computer waits for your phone on the network (the firewall lets the phone in for this only). Anyone who scans the code gets your chats: show it only to your own phone.")
                        color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }

                // ---- A backup file ----
                Column {
                    visible: sheet.page === "backup"
                    width: parent.width
                    spacing: 10
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Zirah Backup keeps your chats already, with the rest of your files. A backup file is for taking them elsewhere: another computer, or Delta Chat somewhere.")
                        color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.15
                    }
                    Text { text: qsTr("A password for the file (if you want one)"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Field { id: backupPass; width: Math.min(360, parent.width); input.echoMode: TextInput.Password; placeholder: qsTr("No password") }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("The file holds your keys: without a password, whoever has it can read your chats. With one, don’t lose it: no one can open the file without it.")
                        color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Row {
                        spacing: 8
                        IconBtn { primary: true; icon: "save"; text: sheet.exporting ? qsTr("Saving…") : qsTr("Save a backup file in Documents"); enabled: !sheet.exporting; onClicked: sheet.exportFile() }
                        IconBtn { visible: sheet.exported !== ""; icon: "open"; text: qsTr("Show it"); onClicked: Chat.showInFolder(sheet.exported) }
                    }
                    Text { visible: sheet.exported !== ""; text: qsTr("Saved as %1.").arg(sheet.exported.split("/").pop()); color: Look.okInk; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                }

                Text { visible: sheet.why !== ""; width: parent.width; wrapMode: Text.Wrap; text: sheet.why; color: sheet.good ? Look.okInk : Look.badInk; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5) }
            }
        }
        ScrollBar { flickable: flick }
    }
}
