import QtQuick
import Zirah.Ui
import Zirah.Chat

// About the open chat: who's in it (a group: its people, add and remove),
// how it's sealed, and what you can do with it (mute, pin, archive, invite,
// leave, block, delete).
Item {
    id: sheet
    visible: false
    anchors.fill: parent
    z: 80
    required property var store
    signal invite(int chatId, string name)
    signal addPeople(int chatId)
    readonly property var t: Theme.t
    readonly property var full: store.full
    readonly property bool isGroup: !!full && full.chatType === "Group"
    property var people: []
    property string sealing: ""
    property bool showSealing: false

    function open() {
        if (!full) return
        people = []; sealing = ""; showSealing = false
        groupName.text = full.name
        Chat.call("get_contacts_by_ids", [Chat.account, full.contactIds || []], (map, err) => {
            if (err || !map) return
            const list = []
            for (const k in map) list.push(map[k])
            list.sort((a, b) => (a.id === 1 ? -1 : b.id === 1 ? 1 : String(a.displayName).localeCompare(String(b.displayName))))
            people = list
        })
        Chat.call("get_chat_encryption_info", [Chat.account, full.id], (s) => sealing = s || "")
        visible = true
    }
    function close() { visible = false }
    Connections { target: sheet.store; function onFullChanged() { if (sheet.visible && sheet.store.full) sheet.open() } }

    Keys.onEscapePressed: close()
    Rectangle { anchors.fill: parent; color: Look.mono ? Qt.rgba(1, 1, 1, 0.6) : (Look.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32)); MouseArea { anchors.fill: parent; onClicked: sheet.close() } }
    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(560, parent.width - 60)
        height: Math.min(parent.height - 60, 600)
        MouseArea { anchors.fill: parent }
        IconBtn { anchors.right: parent.right; anchors.rightMargin: 16; y: 16; z: 2; icon: "cross"; tip: qsTr("Close"); onClicked: sheet.close() }
        Flickable {
            id: flick
            anchors.fill: parent; anchors.margins: 22
            contentHeight: col.height
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            Column {
                id: col
                width: flick.width
                spacing: 12
                Row {
                    spacing: 14
                    Face { size: 64; name: sheet.full ? sheet.full.name : ""; picture: sheet.full ? (sheet.full.profileImage || "") : ""; tint: sheet.full ? sheet.full.color : ""; group: sheet.isGroup }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 4
                        Text { visible: !sheet.isGroup; text: sheet.full ? sheet.full.name : ""; color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold }
                        Field { id: groupName; visible: sheet.isGroup; width: 280; onAccepted: if (text.trim() !== "" && text !== sheet.full.name) Chat.call("set_chat_name", [Chat.account, sheet.full.id, text.trim()]) }
                        Text {
                            text: sheet.isGroup ? qsTr("%n people", "", sheet.people.length) : (sheet.people.length > 1 ? sheet.people[1].address : (sheet.people.length ? sheet.people[0].address : ""))
                            color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                // How it's sealed
                Rectangle {
                    width: parent.width; height: sealCol.height + 20; radius: Look.ir
                    color: Look.noteBg; border.width: 1; border.color: Look.noteLine
                    Column {
                        id: sealCol
                        x: 12; y: 10; width: parent.width - 24
                        spacing: 6
                        Row {
                            spacing: 8
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.lock; size: 14; lineWidth: 2.2; color: Look.okInk }
                            Text { text: qsTr("Sealed end to end"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Only the people in this chat can open its messages. The relays carry them sealed."); color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                        Text {
                            text: sheet.showSealing ? qsTr("Hide the keys") : qsTr("Show the keys")
                            color: Look.accent; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: sheet.showSealing = !sheet.showSealing }
                        }
                        TextEdit {
                            visible: sheet.showSealing
                            width: parent.width; wrapMode: TextEdit.Wrap; readOnly: true; selectByMouse: true
                            text: sheet.sealing
                            color: Theme.c.text; font.family: Theme.monoFont || sheet.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                }
                // The people (a group)
                Column {
                    visible: sheet.isGroup
                    width: parent.width
                    spacing: 4
                    Row {
                        width: parent.width
                        Text { width: parent.width - addBtns.width; anchors.verticalCenter: parent.verticalCenter; text: qsTr("People"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Row {
                            id: addBtns
                            spacing: 6
                            visible: !!sheet.full && sheet.full.selfInGroup
                            IconBtn { icon: "plus"; text: qsTr("Add"); onClicked: sheet.addPeople(sheet.full.id) }
                            IconBtn { icon: "qr"; text: qsTr("Invite"); onClicked: sheet.invite(sheet.full.id, sheet.full.name) }
                        }
                    }
                    Repeater {
                        model: sheet.people
                        Item {
                            required property var modelData
                            width: col.width; height: 44
                            Face { id: pf; x: 2; anchors.verticalCenter: parent.verticalCenter; size: 32; name: modelData.displayName; picture: modelData.profileImage || ""; tint: modelData.color }
                            Column {
                                anchors.left: pf.right; anchors.leftMargin: 10; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 100
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.id === 1 ? qsTr("You") : modelData.displayName; color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13) }
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData.address; color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) }
                            }
                            IconBtn {
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                visible: modelData.id !== 1 && !!sheet.full && sheet.full.selfInGroup
                                icon: "cross"; tip: qsTr("Remove %1 from the group").arg(modelData.displayName)
                                onClicked: Chat.call("remove_contact_from_chat", [Chat.account, sheet.full.id, modelData.id], (r, err) => { if (err) sheet.store.say(err); sheet.store.reloadFull() })
                            }
                        }
                    }
                }
                // What you can do
                Flow {
                    width: parent.width
                    spacing: 8
                    IconBtn { icon: sheet.full && sheet.full.isMuted ? "bell" : "belloff"; text: sheet.full && sheet.full.isMuted ? qsTr("Unmute") : qsTr("Mute"); onClicked: sheet.store.mute(sheet.full.id, !sheet.full.isMuted) }
                    IconBtn { icon: "pin"; text: sheet.full && sheet.full.pinned ? qsTr("Unpin") : qsTr("Pin to the top"); onClicked: sheet.store.setVisibility(sheet.full.id, sheet.full.pinned ? "Normal" : "Pinned") }
                    IconBtn { icon: "archive"; text: sheet.full && sheet.full.archived ? qsTr("Take out of the archive") : qsTr("Archive"); onClicked: { sheet.store.setVisibility(sheet.full.id, sheet.full.archived ? "Normal" : "Archived"); sheet.close() } }
                    IconBtn { visible: sheet.isGroup && !!sheet.full && sheet.full.selfInGroup; icon: "leave"; text: qsTr("Leave the group"); onClicked: { sheet.store.leave(sheet.full.id); sheet.close() } }
                    IconBtn { visible: !sheet.isGroup && !!sheet.full && !sheet.full.isSelfTalk && !sheet.full.isDeviceChat; icon: "block"; danger: true; text: qsTr("Block"); onClicked: { sheet.store.block(sheet.full.id); sheet.close() } }
                    IconBtn { icon: "trash"; danger: true; text: qsTr("Delete the chat"); onClicked: { sheet.store.removeChat(sheet.full.id); sheet.close() } }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Deleting removes the chat from your devices only. Blocking: their messages don’t reach you any more.")
                    color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
    }
}
