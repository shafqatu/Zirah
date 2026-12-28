import QtQuick
import Zirah.Ui
import Zirah.Chat

// Picking people you chat with already: for a new group (its name too), or to
// add to a group.
Item {
    id: sheet
    visible: false
    anchors.fill: parent
    z: 82
    readonly property var t: Theme.t
    property int chat: 0                // adding to this group; 0: a new group
    property var people: []
    property var picked: ({})
    property string why: ""
    signal made(int chatId)
    readonly property int count: Object.keys(picked).filter(k => picked[k]).length

    function open(chatId) {
        chat = chatId || 0; picked = ({}); why = ""; nameField.text = ""; search.text = ""
        load("")
        visible = true
        if (!chat) nameField.input.forceActiveFocus()
    }
    function load(q) {
        Chat.call("get_contacts", [Chat.account, 0, q === "" ? null : q], (list, err) => { if (!err && list) people = list.filter(p => p.id > 9) })
    }
    function close() { visible = false }
    function done() {
        const ids = Object.keys(picked).filter(k => picked[k]).map(Number)
        if (chat) {
            let left = ids.length
            for (const id of ids) Chat.call("add_contact_to_chat", [Chat.account, chat, id], (r, err) => { if (err) why = err; if (--left === 0 && why === "") close() })
            return
        }
        const name = nameField.text.trim()
        if (name === "") { why = qsTr("Give the group a name."); return }
        Chat.call("create_group_chat", [Chat.account, name, false], (gid, err) => {
            if (err) { why = err; return }
            let left = ids.length
            if (!left) { close(); sheet.made(gid); return }
            for (const id of ids) Chat.call("add_contact_to_chat", [Chat.account, gid, id], () => { if (--left === 0) { close(); sheet.made(gid) } })
        })
    }

    Keys.onEscapePressed: close()
    Rectangle { anchors.fill: parent; color: Look.mono ? Qt.rgba(1, 1, 1, 0.6) : (Look.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32)); MouseArea { anchors.fill: parent; onClicked: sheet.close() } }
    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(520, parent.width - 60)
        height: Math.min(parent.height - 60, 560)
        MouseArea { anchors.fill: parent }
        Column {
            id: top
            x: 22; y: 20
            width: parent.width - 44
            spacing: 10
            Text { text: sheet.chat ? qsTr("Add people to the group") : qsTr("A new group"); color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
            Field { id: nameField; visible: !sheet.chat; width: parent.width; placeholder: qsTr("The group’s name"); onAccepted: sheet.done() }
            Field { id: search; width: parent.width; placeholder: qsTr("Find someone you chat with"); onEdited: sheet.load(text.trim()) }
        }
        ListView {
            id: list
            anchors.top: top.bottom; anchors.topMargin: 10
            anchors.bottom: bottom.top; anchors.bottomMargin: 10
            x: 22; width: parent.width - 44
            clip: true
            model: sheet.people
            delegate: Rectangle {
                required property var modelData
                width: ListView.view.width; height: 46; radius: Look.ir
                readonly property bool on: !!sheet.picked[modelData.id]
                color: on ? Look.hueSoft : (pm.containsMouse ? Theme.c.hover : "transparent")
                Face { id: pf; x: 8; anchors.verticalCenter: parent.verticalCenter; size: 32; name: modelData.displayName; picture: modelData.profileImage || ""; tint: modelData.color }
                Column {
                    anchors.left: pf.right; anchors.leftMargin: 10; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 100
                    Text { width: parent.width; elide: Text.ElideRight; text: modelData.displayName; color: Theme.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13) }
                    Text { width: parent.width; elide: Text.ElideRight; text: modelData.address; color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) }
                }
                PathIcon { visible: parent.on; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.check; size: 16; lineWidth: 2.4; color: Look.hueInk }
                MouseArea { id: pm; anchors.fill: parent; hoverEnabled: true; onClicked: { const p = Object.assign({}, sheet.picked); p[modelData.id] = !p[modelData.id]; sheet.picked = p } }
            }
            Text {
                anchors.centerIn: parent; width: parent.width - 40; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                visible: list.count === 0
                text: qsTr("People show here once you chat with them. Add someone with an invitation first.")
                color: Theme.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
        Row {
            id: bottom
            anchors.bottom: parent.bottom; anchors.bottomMargin: 18
            anchors.right: parent.right; anchors.rightMargin: 22
            spacing: 8
            Text { anchors.verticalCenter: parent.verticalCenter; visible: sheet.why !== ""; text: sheet.why; color: Look.badInk; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
            IconBtn { text: qsTr("Cancel"); onClicked: sheet.close() }
            IconBtn { primary: true; icon: "check"; text: sheet.chat ? qsTr("Add %n", "", sheet.count) : qsTr("Make the group"); enabled: sheet.chat ? sheet.count > 0 : true; onClicked: sheet.done() }
        }
    }
}
