import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Chat

// Zirah Chat, as on the design's boards ChatStart, ChatMain and ChatAdd (layout
// A, picked 28 Dec 2026): your chats on the left with the relay at their foot,
// the open chat on the right, floating as panels on the theme's backdrop like
// USB Maker. Adding someone, groups, settings and pictures are sheets over it.
Window {
    id: win
    width: 1120; height: 760
    minimumWidth: 860; minimumHeight: 560
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: store.freshTotal > 0 ? qsTr("Zirah Chat (%1)").arg(store.freshTotal) : qsTr("Zirah Chat")
    // For pages made by a Loader, where "commands" meets their buttons' own property first
    readonly property alias commandList: commands

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property bool sheetOpen: addSheet.visible || settingsSheet.visible || infoSheet.visible || peopleSheet.visible || picker.visible || pictureView.visible || backupAsk.visible

    property string message: ""
    function toast(text) { if (!text) return; message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }

    Store {
        id: store
        active: win.active
        onSay: (text) => win.toast(text)
        onCurrentChanged: Chat.focus(current, win.active)
    }
    onActiveChanged: Chat.focus(store.current, active)
    Connections {
        target: Chat
        function onEvent(kind, ev) { store.onEvent(kind, ev) }
        function onAccountChanged() { store.close(); store.reloadChats(); store.reloadRelay() }
        function onOpenChat(chat) { win.bringForward(); store.open(chat) }
    }
    function bringForward() {
        if (!visible) visible = true
        if (visibility === Window.Minimized) showNormal()
        raise(); requestActivate()
    }

    // ---- commands: one list (src/ui/CommandList.qml) for the menu button, F10,
    // the top bar's card and the check; every key and button runs run(id) ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Chat", "the app's name")
        helpAbout: "app:org.zirah.Chat"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"),
                { id: "chat", title: qsTr("Chat"), icon: Look.icons.people }]
        entries: () => {
            const ready = Chat.ready
            const notReady = qsTr("Set up Chat first")
            const open = store.current !== 0 && !!store.full
            const noChat = qsTr("Open a chat first")
            const out = [
                { id: "newChat", menu: "file", label: qsTr("Add Someone…"), shortcut: "Ctrl+N", enabled: ready, reason: notReady, words: qsTr("new contact invite invitation code qr link friend") },
                { id: "newGroup", menu: "file", label: qsTr("New Group…"), shortcut: "Ctrl+Shift+N", enabled: ready, reason: notReady, words: qsTr("group people several") },
                { separator: true, menu: "file" },
                { id: "attach", menu: "file", label: qsTr("Send a File…"), shortcut: "Ctrl+O", enabled: open && store.full.canSend, reason: noChat, words: qsTr("attach picture photo document") },
                commands.std("preferences", { words: qsTr("settings name picture relays notifications backup phone") }),
                { id: "search", menu: "edit", label: qsTr("Find a Chat"), shortcut: "Ctrl+F", enabled: ready, reason: notReady, words: qsTr("search look for") },
                { id: "archived", menu: "view", label: qsTr("Archived Chats"), checked: store.archived, enabled: ready, reason: notReady },
                { id: "relays", menu: "view", label: qsTr("Relays…"), enabled: ready, reason: notReady, words: qsTr("server relay connection") },
                { id: "chatInfo", menu: "chat", label: qsTr("About This Chat"), shortcut: "Ctrl+I", enabled: open, reason: noChat, words: qsTr("info people members group keys") },
                { id: "invite", menu: "chat", label: qsTr("Invite to the Group…"), enabled: open && store.full.chatType === "Group" && store.full.selfInGroup,
                  reason: qsTr("Open a group first") },
                { id: "mute", menu: "chat", label: open && store.full.isMuted ? qsTr("Unmute") : qsTr("Mute"), enabled: open, reason: noChat, words: qsTr("quiet silence notifications") },
                { id: "archive", menu: "chat", label: open && store.full.archived ? qsTr("Take Out of the Archive") : qsTr("Archive"), enabled: open, reason: noChat },
                { separator: true, menu: "chat" },
                { id: "phone", menu: "chat", label: qsTr("Chat on Your Phone Too…"), enabled: ready, reason: notReady, words: qsTr("phone second device delta chat mobile") },
                { id: "deleteChat", menu: "chat", label: qsTr("Delete the Chat…"), enabled: open, reason: noChat, danger: true }
            ]
            return win.sheetOpen ? out.map(e => e.separator ? e : Object.assign({}, e, { enabled: false, reason: qsTr("Close the open sheet first") })) : out
        }
        onTriggered: (id) => win.run(id)
    }
    function run(id) {
        switch (id) {
        case "newChat": addSheet.open(0, ""); break
        case "newGroup": peopleSheet.open(0); break
        case "attach": attachFile(); break
        case "preferences": settingsSheet.open("you"); break
        case "relays": settingsSheet.open("relays"); break
        case "phone": settingsSheet.open("phone"); break
        case "search": side.focusSearch(); break
        case "archived": store.archived = !store.archived; break
        case "chatInfo": infoSheet.open(); break
        case "invite": addSheet.open(store.current, store.full.name); break
        case "mute": store.mute(store.current, !store.full.isMuted); break
        case "archive": store.setVisibility(store.current, store.full.archived ? "Normal" : "Archived"); break
        case "deleteChat": confirm.ask(qsTr("Delete the chat with %1?").arg(store.full.name), qsTr("It goes from this computer and your other devices. The others keep their copy."), qsTr("Delete"), () => store.removeChat(store.current)); break
        }
    }
    function attachFile() {
        picker.open((files) => view.stage(files[0]))
    }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+N"; enabled: !win.sheetOpen; onActivated: commands.run("newChat") }
    Shortcut { sequence: "Ctrl+Shift+N"; enabled: !win.sheetOpen; onActivated: commands.run("newGroup") }
    Shortcut { sequence: "Ctrl+O"; enabled: !win.sheetOpen; onActivated: commands.run("attach") }
    Shortcut { sequence: "Ctrl+,"; enabled: !win.sheetOpen; onActivated: commands.run("preferences") }
    Shortcut { sequence: "Ctrl+F"; enabled: !win.sheetOpen; onActivated: commands.run("search") }
    Shortcut { sequence: "Ctrl+I"; enabled: !win.sheetOpen; onActivated: commands.run("chatInfo") }

    // Menus for a message and a chat
    function messageEntries(m) {
        const mine = m.fromId === store.selfId
        const out = [{ id: "m:reply", label: qsTr("Reply"), icon: Look.icons.reply, enabled: !!store.full && store.full.canSend },
                     { id: "m:react", label: qsTr("React"), icon: Look.icons.smile,
                       submenu: [["👍", qsTr("Thumbs up")], ["❤️", qsTr("Love", "a reaction")], ["😂", qsTr("Laughing")], ["😮", qsTr("Surprised")], ["😢", qsTr("Sad")], ["🙏", qsTr("Thank you")]]
                                .map(e => ({ id: "m:react:" + e[0], label: e[0] + "   " + e[1] })) }]
        if (m.text) out.push({ id: "m:copy", label: qsTr("Copy the Text"), icon: Look.icons.copy })
        if (mine && m.text && !m.isInfo) out.push({ id: "m:edit", label: qsTr("Edit"), icon: Look.icons.edit })
        out.push({ id: "m:pin", label: m.isPinned ? qsTr("Unpin") : qsTr("Pin"), icon: Look.icons.pin })
        if (m.file) out.push({ id: "m:save", label: qsTr("Save in Downloads"), icon: Look.icons.save })
        out.push({ separator: true },
                 { id: "m:delete", label: qsTr("Delete for Me"), icon: Look.icons.trash, danger: true })
        if (mine) out.push({ id: "m:deleteAll", label: qsTr("Delete for Everyone"), icon: Look.icons.trash, danger: true })
        return out
    }
    property var menuMsg: null
    property var menuChat: null
    function messageChosen(id) {
        const m = menuMsg
        if (!m) return
        if (id === "m:reply") view.reply(m)
        else if (id.indexOf("m:react:") === 0) store.react(m.id, id.slice(8))
        else if (id === "m:copy") Chat.copyText(m.text)
        else if (id === "m:edit") view.startEdit(m)
        else if (id === "m:pin") store.pin(m.id, !m.isPinned)
        else if (id === "m:save") { const p = Chat.saveCopy(m.file, m.fileName); toast(p === "" ? Chat.lastError() : qsTr("Saved as %1 in Downloads.").arg(p.split("/").pop())) }
        else if (id === "m:delete") store.remove([m.id], false)
        else if (id === "m:deleteAll") confirm.ask(qsTr("Delete it for everyone?"), qsTr("It goes from everyone’s devices that are on a recent Delta Chat or Zirah Chat; others may have read it already."), qsTr("Delete"), () => store.remove([m.id], true))
    }
    function chatChosen(id) {
        const c = menuChat
        if (!c) return
        if (id === "c:pin") store.setVisibility(c.id, c.pinned ? "Normal" : "Pinned")
        else if (id === "c:mute") store.mute(c.id, !c.isMuted)
        else if (id === "c:archive") store.setVisibility(c.id, c.archived ? "Normal" : "Archived")
        else if (id === "c:read") Chat.call("marknoticed_chat", [Chat.account, c.id], () => store.chatsLater())
        else if (id === "c:delete") confirm.ask(qsTr("Delete the chat with %1?").arg(c.name), qsTr("It goes from this computer and your other devices. The others keep their copy."), qsTr("Delete"), () => store.removeChat(c.id))
    }

    Item {
        id: frame
        anchors.fill: parent
        focus: true
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
            commands: commands
        }

        Panel {
            id: sidePanel
            kind: "side"
            visible: Chat.ready
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: visible ? 300 : 0
            height: frame.height - y - frame.gap
            ChatList {
                id: side
                anchors.fill: parent
                store: store
                commands: commands
                onAdd: {
                    const p = mapToItem(frame, width - 40, 50)
                    win.menuChat = null
                    menu.openAt(p.x, p.y, [{ id: "newChat", label: qsTr("Add someone…"), icon: Look.icons.person, shortcut: "Ctrl+N" },
                                           { id: "newGroup", label: qsTr("New group…"), icon: Look.icons.people, shortcut: "Ctrl+Shift+N" }])
                }
                onOpenRelays: settingsSheet.open("relays")
                onOpenSettings: settingsSheet.open("you")
                onRowMenu: (item, x, y) => {
                    win.menuChat = item; win.menuMsg = null
                    menu.openAt(x, y, [{ id: "c:pin", label: item.pinned ? qsTr("Unpin") : qsTr("Pin to the Top"), icon: Look.icons.pin },
                                       { id: "c:mute", label: item.isMuted ? qsTr("Unmute") : qsTr("Mute"), icon: item.isMuted ? Look.icons.bell : Look.icons.belloff },
                                       { id: "c:read", label: qsTr("Mark as Read"), icon: Look.icons.checks, enabled: (item.freshMessageCounter || 0) > 0 },
                                       { id: "c:archive", label: item.archived ? qsTr("Take Out of the Archive") : qsTr("Archive"), icon: Look.icons.archive },
                                       { separator: true },
                                       { id: "c:delete", label: qsTr("Delete the Chat…"), icon: Look.icons.trash, danger: true }])
                }
            }
        }

        Panel {
            id: contentPanel
            anchors.left: sidePanel.visible ? sidePanel.right : parent.left
            anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            height: frame.height - y - frame.gap
            clip: true

            Loader {
                anchors.fill: parent
                sourceComponent: Chat.link === "gone" || Chat.engine === "missing" || Chat.engine === "stopped" ? noService
                               : Chat.account === 0 ? waiting
                               : !Chat.ready ? firstStart
                               : store.current !== 0 ? null : welcome
            }
            ChatView {
                id: view
                anchors.fill: parent
                visible: Chat.ready && store.current !== 0 && Chat.link === "ready"
                store: store
                commands: commands
                onAttach: win.attachFile()
                onShowInfo: infoSheet.open()
                onShowPicture: (m) => pictureView.open(m)
                onMessageMenu: (m, x, y) => { win.menuMsg = m; win.menuChat = null; menu.openAt(x, y, win.messageEntries(m)) }
                onMoreMenu: (x, y) => { win.menuChat = store.chatItem(store.current) || { id: store.current, name: store.full.name, pinned: store.full.pinned, isMuted: store.full.isMuted, archived: store.full.archived }; win.menuMsg = null
                    menu.openAt(x - 200, y, [{ id: "c:pin", label: store.full.pinned ? qsTr("Unpin") : qsTr("Pin to the Top"), icon: Look.icons.pin },
                                             { id: "c:mute", label: store.full.isMuted ? qsTr("Unmute") : qsTr("Mute"), icon: Look.icons.belloff },
                                             { id: "c:archive", label: store.full.archived ? qsTr("Take Out of the Archive") : qsTr("Archive"), icon: Look.icons.archive },
                                             { separator: true },
                                             { id: "c:delete", label: qsTr("Delete the Chat…"), icon: Look.icons.trash, danger: true }]) }
            }
            Component {
                id: firstStart
                FirstStart { onPickBackup: picker.open((files) => backupAsk.open(files[0]), qsTr("Bring back a backup file"), qsTr("Use it")) }
            }
            Component {
                id: waiting
                Item {
                    Text { anchors.centerIn: parent; text: qsTr("Starting Chat…"); color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(13) }
                }
            }
            Component {
                id: welcome
                Item {
                    Column {
                        anchors.centerIn: parent
                        width: Math.min(440, parent.width - 60)
                        spacing: 12
                        Row {
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: 16
                            FxIcon { iconId: "chat"; size: 64; anchors.verticalCenter: parent.verticalCenter }
                            RelayArt { size: 56; anchors.verticalCenter: parent.verticalCenter; lit: store.connectivity >= 3000 }
                        }
                        Text {
                            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: store.chats.length ? qsTr("Pick a chat on the left") : qsTr("Add the first person to chat with")
                            color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: qsTr("Send them your invitation, or paste theirs. They can use Zirah Chat, or Delta Chat on a phone or another computer.")
                            color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        Row {
                            anchors.horizontalCenter: parent.horizontalCenter
                            spacing: 8
                            IconBtn { primary: true; icon: "person"; text: qsTr("Add someone"); command: "newChat"; commands: win.commandList; onClicked: win.run("newChat") }
                            IconBtn { icon: "people"; text: qsTr("New group"); command: "newGroup"; commands: win.commandList; onClicked: win.run("newGroup") }
                        }
                    }
                }
            }
            Component {
                id: noService
                Item {
                    Column {
                        anchors.centerIn: parent
                        width: Math.min(460, parent.width - 60)
                        spacing: 10
                        RelayArt { anchors.horizontalCenter: parent.horizontalCenter; size: 64; lit: false }
                        Text {
                            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: Chat.engine === "missing" ? qsTr("Chat’s engine isn’t on this computer") : Chat.link === "gone" ? qsTr("Chat’s service isn’t answering") : qsTr("Chat’s engine stopped")
                            color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                            text: Chat.engine === "missing" ? qsTr("Delta Chat’s core comes with Zirah; an update brings it back.")
                                : Chat.link === "gone" ? qsTr("Chat tries again every few seconds. Your messages are safe; they wait on the relays.")
                                : qsTr("It stopped a few times in a row. Try again, or report the problem (Help › Report a Problem).")
                            color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        IconBtn { visible: Chat.engine === "stopped" && Chat.link === "ready"; anchors.horizontalCenter: parent.horizontalCenter; icon: "refresh"; text: qsTr("Try again"); onClicked: Chat.restartEngine() }
                    }
                }
            }
        }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 95
            anchors.horizontalCenter: contentPanel.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 90
            width: Math.min(messageText.implicitWidth + 32, contentPanel.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, contentPanel.width - 72)
                wrapMode: Text.Wrap
                text: win.message
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            MouseArea { anchors.fill: parent; onClicked: win.message = "" }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: win.message
        }

        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }

        AddSheet { id: addSheet; onOpened: (chatId) => store.open(chatId) }
        PeopleSheet { id: peopleSheet; onMade: (chatId) => store.open(chatId) }
        SettingsSheet {
            id: settingsSheet
            store: store
            onPickPicture: picker.open((files) => { const p = Chat.stage(files[0]); if (p === "") win.toast(Chat.lastError()); else settingsSheet.setPicture(p) }, qsTr("Choose your picture"), qsTr("Use it"))
        }
        ChatInfoSheet {
            id: infoSheet
            store: store
            onInvite: (chatId, name) => { infoSheet.close(); addSheet.open(chatId, name) }
            onAddPeople: (chatId) => peopleSheet.open(chatId)
        }
        PictureView { id: pictureView; onSaid: (text) => win.toast(text) }
        AttachPicker { id: picker; host: win }
        // Bringing back a backup file: its password, if it has one
        Item {
            id: backupAsk
            visible: false
            anchors.fill: parent
            z: 88
            property string file: ""
            property string why: ""
            property bool busy: false
            function open(path) { file = path; why = ""; busy = false; pass.text = ""; visible = true }
            function go() {
                const staged = Chat.stage(file)
                if (staged === "") { why = Chat.lastError(); return }
                busy = true; why = ""
                Chat.call("import_backup", [Chat.account, staged, pass.text === "" ? null : pass.text], (r, err) => {
                    busy = false
                    Chat.dropStaged(staged)
                    if (err) { why = qsTr("That didn’t work: %1").arg(err); return }
                    backupAsk.visible = false
                    Chat.refreshMe()
                })
            }
            Rectangle { anchors.fill: parent; color: Look.dark ? Qt.rgba(0, 0, 0, 0.55) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.32); MouseArea { anchors.fill: parent; onClicked: if (!backupAsk.busy) backupAsk.visible = false } }
            Glass {
                kind: "menu"
                anchors.centerIn: parent
                width: Math.min(460, parent.width - 60); height: askCol.height + 40
                MouseArea { anchors.fill: parent }
                Column {
                    id: askCol
                    x: 20; y: 20; width: parent.width - 40
                    spacing: 10
                    Text { text: qsTr("Bring back %1").arg(backupAsk.file.split("/").pop()); width: parent.width; elide: Text.ElideMiddle; color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Its password, if it was saved with one:"); color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5) }
                    Field { id: pass; width: parent.width; input.echoMode: TextInput.Password; placeholder: qsTr("No password"); onAccepted: backupAsk.go() }
                    Text { visible: backupAsk.why !== ""; width: parent.width; wrapMode: Text.Wrap; text: backupAsk.why; color: Look.badInk; font.family: win.t.font; font.pixelSize: Theme.fs(12) }
                    Row {
                        anchors.right: parent.right
                        spacing: 8
                        IconBtn { text: qsTr("Cancel"); enabled: !backupAsk.busy; onClicked: backupAsk.visible = false }
                        IconBtn { primary: true; icon: "archive"; text: backupAsk.busy ? qsTr("Bringing it back…") : qsTr("Bring it back"); enabled: !backupAsk.busy; onClicked: backupAsk.go() }
                    }
                }
            }
        }
        ConfirmDialog { id: confirm; anchors.fill: parent; z: 92 }
        ContextMenu {
            id: menu
            z: 96
            menuWidth: 230
            onChosen: (id) => {
                if (id.indexOf("m:") === 0) win.messageChosen(id)
                else if (id.indexOf("c:") === 0) win.chatChosen(id)
                else win.run(id)
            }
            onClosed: view.focusInput()
        }
    }
}
