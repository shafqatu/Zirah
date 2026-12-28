import QtQuick
import Zirah.Ui
import Zirah.Chat

// The side panel, as on the board ChatMain (layout A): the app and you, a
// search, your chats (unread counts, pinned first, contact requests marked),
// the archived ones behind one row, and at the foot the relay your messages
// go through, with whether it's reachable.
Item {
    id: side
    required property var store
    property var commands: null
    signal add()                       // the + button: a menu (add someone, new group)
    signal openRelays()
    signal openSettings()
    signal rowMenu(var item, real x, real y)
    readonly property var t: Theme.t
    function focusSearch() { search.input.forceActiveFocus() }

    Column {
        id: head
        anchors.left: parent.left; anchors.right: parent.right; anchors.top: parent.top
        anchors.margins: 10
        spacing: 8
        Item {
            width: parent.width; height: 44
            FxIcon { id: appIcon; iconId: "chat"; size: 36; anchors.verticalCenter: parent.verticalCenter; x: 4 }
            Column {
                anchors.left: appIcon.right; anchors.leftMargin: 10
                anchors.right: gearBtn.left; anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text { text: side.store.archived ? qsTr("Archived chats") : qsTr("Chat", "the app's name"); color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: (Chat.me.displayName || Chat.realName() || qsTr("You")) + " · " + qsTr("on this computer")
                    color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            IconBtn {
                id: gearBtn
                anchors.right: addBtn.left; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                icon: "gear"; tip: qsTr("Settings"); command: "preferences"; commands: side.commands
                onClicked: side.openSettings()
            }
            IconBtn {
                id: addBtn
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                visible: !side.store.archived
                icon: "plus"; tip: qsTr("Add someone or make a group"); command: "newChat"; commands: side.commands
                onClicked: side.add()
            }
            IconBtn {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                visible: side.store.archived
                icon: "back"; tip: qsTr("Back to your chats")
                onClicked: side.store.archived = false
            }
        }
        Field {
            id: search
            width: parent.width
            placeholder: qsTr("Search chats")
            onEdited: side.store.query = text
            Keys.onEscapePressed: { text = ""; side.store.query = "" }
        }
    }

    ListView {
        id: list
        anchors.left: parent.left; anchors.right: parent.right
        anchors.top: head.bottom; anchors.topMargin: 6
        anchors.bottom: relay.top; anchors.bottomMargin: 6
        anchors.leftMargin: 8; anchors.rightMargin: 8
        clip: true
        spacing: 2
        model: side.store.chats
        boundsBehavior: Flickable.StopAtBounds
        keyNavigationEnabled: true
        Accessible.role: Accessible.List
        Accessible.name: qsTr("Chats")
        delegate: Rectangle {
            id: row
            required property var modelData
            required property int index
            readonly property bool link: modelData.kind === "ArchiveLink"
            readonly property bool on: !link && modelData.id === side.store.current
            readonly property color fg: on ? Look.selText : side.t.sideText
            readonly property color sub: on ? Look.selMuted : side.t.sideMuted
            readonly property int fresh: modelData.freshMessageCounter || 0
            width: ListView.view.width; height: link ? 40 : 56
            radius: Look.ir
            color: on ? Look.selBg : (mouse.containsMouse ? side.t.sideHover : "transparent")
            Accessible.role: Accessible.ListItem
            Accessible.name: link ? qsTr("Archived chats") : (modelData.name + (fresh ? ", " + qsTr("%n unread", "", fresh) : "") + ", " + modelData.summaryText2)
            Accessible.selected: on

            // The archive's row
            Row {
                visible: row.link
                x: 12; anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.archive; size: 18; color: row.sub }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Archived chats"); color: row.fg; font.family: side.t.font; font.pixelSize: Theme.fs(13) }
            }
            Face {
                id: rowFace
                visible: !row.link
                x: 8; anchors.verticalCenter: parent.verticalCenter
                size: 38
                name: row.modelData.name || ""
                picture: row.modelData.profileImage || ""
                tint: row.modelData.color || ""
                group: row.modelData.chatType === "Group"
            }
            Column {
                visible: !row.link
                anchors.left: rowFace.right; anchors.leftMargin: 10
                anchors.right: parent.right; anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Item {
                    width: parent.width; height: nameText.implicitHeight
                    Row {
                        spacing: 5
                        width: parent.width - timeText.implicitWidth - 8
                        Text {
                            id: nameText
                            width: Math.min(implicitWidth, parent.width - (pinIcon.visible ? 16 : 0) - (muteIcon.visible ? 16 : 0))
                            text: row.modelData.name || ""
                            elide: Text.ElideRight
                            color: row.fg; font.family: side.t.font; font.pixelSize: Theme.fs(13.5)
                            font.weight: row.fresh ? Font.Bold : Font.DemiBold
                        }
                        PathIcon { id: pinIcon; visible: !!row.modelData.pinned; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.pin; size: 11; lineWidth: 2.4; color: row.sub }
                        PathIcon { id: muteIcon; visible: !!row.modelData.isMuted; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.belloff; size: 11; lineWidth: 2.4; color: row.sub }
                    }
                    Text {
                        id: timeText
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        text: row.modelData.lastUpdated ? Chat.when(Math.floor(row.modelData.lastUpdated / 1000), true) : ""
                        color: row.sub; font.family: side.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                Item {
                    width: parent.width; height: Math.max(lastText.implicitHeight, 18)
                    Text {
                        id: lastText
                        anchors.left: parent.left; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - (count.visible ? count.width + 6 : 0) - (reqChip.visible ? reqChip.width + 6 : 0)
                        elide: Text.ElideRight
                        text: {
                            const a = row.modelData.summaryText1 || "", b = row.modelData.summaryText2 || ""
                            return a !== "" && b !== "" ? a + ": " + b : a + b
                        }
                        color: row.sub; font.family: side.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Rectangle {
                        id: reqChip
                        visible: !!row.modelData.isContactRequest
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: reqText.implicitWidth + 12; height: 18; radius: Look.square ? 0 : 9
                        color: Look.hueSoft
                        Text { id: reqText; anchors.centerIn: parent; text: qsTr("New"); color: Look.hueInk; font.family: side.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                    }
                    Rectangle {
                        id: count
                        visible: row.fresh > 0 && !reqChip.visible
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: Math.max(18, countText.implicitWidth + 10); height: 18; radius: Look.square ? 0 : 9
                        color: row.modelData.isMuted ? Look.line : Look.unreadBg
                        Text { id: countText; anchors.centerIn: parent; text: row.fresh > 99 ? "99+" : String(row.fresh); color: row.modelData.isMuted ? row.fg : Look.unreadInk; font.family: side.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                    }
                }
            }
            MouseArea {
                id: mouse
                anchors.fill: parent
                hoverEnabled: true
                acceptedButtons: Qt.LeftButton | Qt.RightButton
                cursorShape: Qt.PointingHandCursor
                onClicked: (e) => {
                    if (e.button === Qt.RightButton && !row.link) { const p = mapToItem(null, e.x, e.y); side.rowMenu(row.modelData, p.x, p.y); return }
                    side.store.open(row.link ? side.store.archivedLink : row.modelData.id)
                }
            }
        }
        // Nothing yet
        Column {
            anchors.centerIn: parent
            width: parent.width - 30
            visible: list.count === 0
            spacing: 6
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: side.store.query !== "" ? qsTr("No chat has “%1” in its name.").arg(side.store.query)
                    : side.store.archived ? qsTr("No archived chats.") : qsTr("No chats yet.")
                color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
            }
            Text {
                visible: side.store.query === "" && !side.store.archived
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: qsTr("Add someone with your invitation code, or with theirs.")
                color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }
    ScrollBar { flickable: list }

    // The relay, at the foot
    Rectangle {
        id: relay
        anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
        anchors.margins: 10
        height: 50
        radius: Look.ir
        color: relayMouse.containsMouse ? Qt.darker(Look.sideCard, Look.dark ? 0.85 : 1.04) : Look.sideCard
        border.width: 1; border.color: Look.cardBorder
        readonly property int con: side.store.connectivity
        readonly property string state: con >= 4000 ? "ok" : con >= 3000 ? "busy" : con >= 2000 ? "connecting" : "offline"
        Accessible.role: Accessible.Button
        Accessible.name: stateText.text + ", " + whereText.text
        RelayArt { id: tower; x: 10; anchors.verticalCenter: parent.verticalCenter; size: 28; lit: relay.state === "ok" || relay.state === "busy" }
        Column {
            anchors.left: tower.right; anchors.leftMargin: 9
            anchors.right: chev.left; anchors.rightMargin: 6
            anchors.verticalCenter: parent.verticalCenter
            spacing: 1
            Row {
                spacing: 6
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 7; height: 7; radius: Look.square ? 0 : 3.5
                    color: relay.state === "ok" ? Theme.c.ok : relay.state === "offline" ? Theme.c.bad : Theme.c.warn
                }
                Text {
                    id: stateText
                    text: relay.state === "ok" ? qsTr("Connected") : relay.state === "busy" ? qsTr("Fetching messages…")
                        : relay.state === "connecting" ? qsTr("Connecting…") : qsTr("Not connected: messages wait")
                    color: side.t.sideText; font.family: side.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                }
            }
            Text {
                id: whereText
                width: parent.width; elide: Text.ElideRight
                text: side.store.relayName !== "" ? qsTr("via %1").arg(side.store.relayName) : qsTr("Relays")
                color: side.t.sideMuted; font.family: side.t.font; font.pixelSize: Theme.fs(11)
            }
        }
        PathIcon { id: chev; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.chev; size: 14; color: side.t.sideMuted }
        MouseArea { id: relayMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: side.openRelays() }
    }
}
