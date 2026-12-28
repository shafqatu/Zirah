import QtQuick
import Zirah.Ui
import Zirah.Chat

// The open chat, as on the board ChatMain: who it's with, the messages on
// Chat's soft backdrop, and the line to write in. A contact request (someone
// you haven't added wrote) waits for Accept before they learn you read it.
Item {
    id: view
    required property var store
    property var commands: null
    signal attach()
    signal showInfo()
    signal messageMenu(var msg, real x, real y)
    signal showPicture(var msg)
    signal moreMenu(real x, real y)
    readonly property var t: Theme.t
    readonly property var full: store.full
    readonly property bool isGroup: !!full && full.chatType === "Group"
    readonly property bool request: !!full && full.isContactRequest
    property int quoteId: 0
    property int editId: 0
    property string staged: ""          // a file waiting in the outbox to go with the next message

    function reply(msg) { editId = 0; quoteId = msg.id; input.forceActiveFocus() }
    function startEdit(msg) { quoteId = 0; editId = msg.id; input.text = msg.text || ""; input.cursorPosition = input.length; input.forceActiveFocus() }
    function stage(path) {
        const p = Chat.stage(path)
        if (p === "") { store.say(Chat.lastError()); return }
        staged = p
        input.forceActiveFocus()
    }
    function send() {
        const text = input.text.trim()
        if (editId) {
            if (text !== "") store.edit(editId, text)
            editId = 0; input.text = ""
            return
        }
        if (text === "" && staged === "") return
        store.send(text, staged, quoteId, (ok) => { if (ok) list.positionViewAtEnd() })
        input.text = ""; staged = ""; quoteId = 0
    }
    function focusInput() { input.forceActiveFocus() }
    Connections {
        target: view.store
        function onMessagesReset() { view.quoteId = 0; view.editId = 0; view.staged = ""; input.text = ""; list.stick = true }
    }

    // ---- Who it's with ----
    Item {
        id: head
        width: parent.width; height: 62
        Face {
            id: headFace
            x: 16; anchors.verticalCenter: parent.verticalCenter
            size: 40
            name: view.full ? view.full.name : ""
            picture: view.full ? (view.full.profileImage || "") : ""
            tint: view.full ? view.full.color : ""
            group: view.isGroup
        }
        Column {
            anchors.left: headFace.right; anchors.leftMargin: 12
            anchors.right: headBtns.left; anchors.rightMargin: 10
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text { width: parent.width; elide: Text.ElideRight; text: view.full ? view.full.name : ""; color: Theme.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.Bold }
            Row {
                spacing: 6
                PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.lock; size: 12; lineWidth: 2.4; color: Look.okInk; visible: !!view.full && !view.full.isDeviceChat }
                Text {
                    text: {
                        const f = view.full
                        if (!f) return ""
                        if (f.isDeviceChat) return qsTr("Messages from Delta Chat’s core on this computer")
                        if (f.isSelfTalk) return qsTr("Notes to yourself, on your devices")
                        if (view.isGroup) return qsTr("%n people · sealed end to end", "", (f.contactIds || []).length)
                        return qsTr("Sealed end to end")
                    }
                    color: Theme.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
        Row {
            id: headBtns
            anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 6
            IconBtn { icon: view.isGroup ? "people" : "person"; tip: view.isGroup ? qsTr("The group and its people") : qsTr("About this chat"); command: "chatInfo"; commands: view.commands; onClicked: view.showInfo() }
            IconBtn { id: moreBtn; icon: "more"; tip: qsTr("More"); onClicked: { const p = moreBtn.mapToItem(null, 0, moreBtn.height + 4); view.moreMenu(p.x, p.y) } }
        }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
    }

    // ---- The messages ----
    Rectangle {
        id: backdrop
        anchors.top: head.bottom; anchors.bottom: foot.top
        width: parent.width
        gradient: Gradient {
            orientation: Gradient.Horizontal
            GradientStop { position: 0; color: Look.wallA }
            GradientStop { position: 1; color: Look.wallB }
        }
        ListView {
            id: list
            anchors.fill: parent
            anchors.topMargin: 10; anchors.bottomMargin: 10
            clip: true
            spacing: 6
            model: view.store.items
            // Kept at the newest unless the person scrolled up to read
            property bool stick: true
            onMovementEnded: stick = atYEnd
            onCountChanged: if (stick) Qt.callLater(positionViewAtEnd)
            // a new message's size is known only once it's fetched (a picture): still the newest in view
            onContentHeightChanged: if (stick && !moving) Qt.callLater(positionViewAtEnd)
            onContentYChanged: if (contentY < 200 && !view.store.loadingOlder && view.store.shownFrom > 0 && moving) view.store.loadOlder()
            boundsBehavior: Flickable.StopAtBounds
            cacheBuffer: 1200
            Accessible.role: Accessible.List
            Accessible.name: qsTr("Messages")
            delegate: Bubble {
                required property var modelData
                item: modelData
                store: view.store
                group: view.isGroup
                maxBubble: Math.max(320, Math.min(560, list.width * 0.68))
                onMenu: (msg, x, y) => view.messageMenu(msg, x, y)
                onShowPicture: (msg) => view.showPicture(msg)
                onGoTo: (msgId) => {
                    for (let i = 0; i < view.store.items.length; ++i)
                        if (view.store.items[i].msg_id === msgId) { list.stick = false; list.positionViewAtIndex(i, ListView.Center); return }
                }
            }
        }
        ScrollBar { flickable: list }
        IconBtn {
            visible: !list.atYEnd && list.count > 0
            anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 16
            icon: "down"; tip: qsTr("To the newest")
            onClicked: { list.stick = true; list.positionViewAtEnd() }
        }
        // A chat with nothing in it yet
        Column {
            anchors.centerIn: parent
            visible: list.count === 0 && !!view.full
            width: Math.min(420, parent.width - 60)
            spacing: 8
            RelayArt { anchors.horizontalCenter: parent.horizontalCenter; size: 56 }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: qsTr("Messages here are sealed end to end: only you and %1 can open them.").arg(view.full ? view.full.name : "")
                color: Theme.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
            }
            Text {
                width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                text: qsTr("The relays only carry them, and delete them once fetched.")
                color: Theme.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    // ---- The foot: a contact request's answer, or the line to write in ----
    Rectangle {
        id: foot
        anchors.bottom: parent.bottom
        width: parent.width
        height: view.request ? requestCol.height + 24 : !view.full || view.full.canSend ? composer.height : cantSend.height + 24
        color: Look.composerBg
        Rectangle { width: parent.width; height: 1; color: Look.line }

        Column {
            id: requestCol
            visible: view.request
            x: 20; y: 12
            width: parent.width - 40
            spacing: 8
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: qsTr("%1 isn’t in your chats yet. They won’t know you read this until you accept.").arg(view.full ? view.full.name : "")
                color: Theme.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(13)
            }
            Row {
                spacing: 8
                IconBtn { primary: true; icon: "check"; text: qsTr("Accept"); onClicked: view.store.accept(view.store.current) }
                IconBtn { icon: "block"; text: qsTr("Block"); onClicked: view.store.block(view.store.current) }
                IconBtn { icon: "trash"; text: qsTr("Delete"); onClicked: view.store.removeChat(view.store.current) }
            }
        }
        Text {
            id: cantSend
            visible: !view.request && !!view.full && !view.full.canSend
            x: 20; y: 12; width: parent.width - 40; wrapMode: Text.Wrap
            text: view.full && view.full.isDeviceChat ? qsTr("This chat is only for messages from Chat itself.")
                : view.isGroup && view.full && !view.full.selfInGroup ? qsTr("You left this group, so you can’t write here any more.")
                : qsTr("You can’t write in this chat.")
            color: Theme.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12.5)
        }

        Column {
            id: composer
            visible: !view.request && (!view.full || view.full.canSend)
            width: parent.width
            topPadding: 1
            // Replying to, or editing
            Item {
                id: quoteBar
                visible: view.quoteId !== 0 || view.editId !== 0
                width: parent.width; height: visible ? 38 : 0
                readonly property var m: view.store.msgs[view.quoteId || view.editId] || null
                Rectangle { x: 18; y: 8; width: 3; height: 24; color: Look.quoteBar }
                Column {
                    x: 30; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 80
                    Text { text: view.editId ? qsTr("Editing your message") : qsTr("Replying to %1").arg(quoteBar.m ? (quoteBar.m.fromId === view.store.selfId ? qsTr("yourself") : (quoteBar.m.sender ? quoteBar.m.sender.displayName : "")) : ""); color: Theme.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Text { width: parent.width; elide: Text.ElideRight; text: quoteBar.m ? (quoteBar.m.text || quoteBar.m.fileName || "") : ""; color: Theme.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(12) }
                }
                IconBtn { anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; icon: "cross"; tip: qsTr("Cancel"); onClicked: { if (view.editId) input.text = ""; view.quoteId = 0; view.editId = 0 } }
            }
            // A file going with it
            Item {
                visible: view.staged !== ""
                width: parent.width; height: visible ? 40 : 0
                Rectangle {
                    x: 18; y: 6
                    width: Math.min(parent.width - 36, stagedRow.implicitWidth + 20); height: 30
                    radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                    Row {
                        id: stagedRow
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; path: view.store.kindOf(view.staged) === "Image" ? Look.icons.image : Look.icons.file; size: 14; color: Theme.c.text }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: view.staged.split("/").pop(); color: Theme.c.text; font.family: view.t.font; font.pixelSize: Theme.fs(12.5); elide: Text.ElideMiddle; width: Math.min(implicitWidth, 360) }
                        IconBtn { anchors.verticalCenter: parent.verticalCenter; icon: "cross"; tip: qsTr("Don’t send it"); width: 22; height: 22; onClicked: view.staged = "" }
                    }
                }
            }
            Item {
                width: parent.width
                height: Math.max(56, inputBox.height + 20)
                IconBtn { id: clipBtn; x: 14; anchors.verticalCenter: inputBox.verticalCenter; width: 34; height: 34; icon: "clip"; tip: qsTr("Send a file or a picture"); command: "attach"; commands: view.commands; onClicked: view.attach() }
                IconBtn { id: emojiBtn; anchors.left: clipBtn.right; anchors.leftMargin: 6; anchors.verticalCenter: inputBox.verticalCenter; width: 34; height: 34; icon: "smile"; tip: qsTr("Emoji"); onClicked: emojiPop.visible = !emojiPop.visible }
                Rectangle {
                    id: inputBox
                    anchors.left: emojiBtn.right; anchors.leftMargin: 8
                    anchors.right: sendBtn.left; anchors.rightMargin: 8
                    y: 10
                    height: Math.min(140, Math.max(36, input.contentHeight + 16))
                    radius: Math.min(Look.fieldR, height / 2)
                    color: Theme.c.fieldBg
                    border.width: 1; border.color: input.activeFocus ? Theme.c.accent : Theme.c.fieldBorder
                    Flickable {
                        id: inputFlick
                        anchors.fill: parent; anchors.leftMargin: 14; anchors.rightMargin: 14; anchors.topMargin: 8; anchors.bottomMargin: 8
                        contentHeight: input.contentHeight
                        clip: true
                        boundsBehavior: Flickable.StopAtBounds
                        TextEdit {
                            id: input
                            width: inputFlick.width
                            wrapMode: TextEdit.Wrap
                            textFormat: TextEdit.PlainText
                            selectByMouse: true
                            color: Theme.c.fieldText
                            selectionColor: Theme.c.accent
                            selectedTextColor: "#FFFFFF"
                            font.family: view.t.font; font.pixelSize: Theme.fs(13.5)
                            Accessible.role: Accessible.EditableText
                            Accessible.name: qsTr("Message")
                            onCursorRectangleChanged: {
                                if (cursorRectangle.y < inputFlick.contentY) inputFlick.contentY = cursorRectangle.y
                                else if (cursorRectangle.y + cursorRectangle.height > inputFlick.contentY + inputFlick.height)
                                    inputFlick.contentY = cursorRectangle.y + cursorRectangle.height - inputFlick.height
                            }
                            // Enter sends; Shift+Enter starts a new line
                            Keys.onReturnPressed: (e) => { if (e.modifiers & Qt.ShiftModifier) e.accepted = false; else view.send() }
                            Keys.onEnterPressed: (e) => { if (e.modifiers & Qt.ShiftModifier) e.accepted = false; else view.send() }
                            Keys.onEscapePressed: { if (view.editId) input.text = ""; view.quoteId = 0; view.editId = 0 }
                            Keys.onUpPressed: (e) => {
                                // Up in an empty line edits your last message
                                if (input.text !== "") { e.accepted = false; return }
                                for (let i = view.store.items.length - 1; i >= 0; --i) {
                                    const m = view.store.msgs[view.store.items[i].msg_id]
                                    if (m && m.fromId === view.store.selfId && !m.isInfo && m.text) { view.startEdit(m); return }
                                }
                                e.accepted = false
                            }
                            SpellCheck { field: "chat/message"; place: qsTr("Chat’s message"); app: "Zirah Chat"; ignoreLabel: qsTr("Ignore it in this chat") }
                        }
                    }
                    Text {
                        x: 14; anchors.verticalCenter: parent.verticalCenter
                        visible: input.text === "" && !input.preeditText
                        text: view.full ? (view.isGroup ? qsTr("Write to %1…").arg(view.full.name) : qsTr("Write to %1…").arg(view.full.name)) : ""
                        color: Theme.c.muted; font.family: view.t.font; font.pixelSize: Theme.fs(13.5)
                    }
                    MouseArea { anchors.fill: parent; z: -1; cursorShape: Qt.IBeamCursor; onClicked: input.forceActiveFocus() }
                }
                IconBtn {
                    id: sendBtn
                    anchors.right: parent.right; anchors.rightMargin: 14
                    anchors.verticalCenter: inputBox.verticalCenter
                    width: 34; height: 34
                    primary: true
                    enabled: input.text.trim() !== "" || view.staged !== ""
                    icon: view.editId ? "check" : "send"; tip: view.editId ? qsTr("Save the change (Enter)") : qsTr("Send (Enter)")
                    onClicked: view.send()
                }
            }
        }
        // A few emoji, for quick use (the keyboard's own picker has the rest)
        Glass {
            id: emojiPop
            kind: "menu"
            visible: false
            z: 30
            x: 54; anchors.bottom: parent.top; anchors.bottomMargin: 6
            width: 8 * 36 + 16; height: emojiGrid.height + 16
            Grid {
                id: emojiGrid
                x: 8; y: 8
                columns: 8
                Repeater {
                    model: ["😀", "😂", "🙂", "😉", "😍", "😘", "🤔", "😮", "😢", "😭", "😡", "🙏", "👍", "👎", "👏", "🙌",
                            "❤️", "🔥", "🎉", "✅", "👀", "💪", "🤝", "🌙", "☀️", "🌧️", "☕", "🍰", "🎂", "📎", "📷", "🚗"]
                    Rectangle {
                        required property string modelData
                        width: 36; height: 34; radius: Look.ir
                        color: em.containsMouse ? Theme.c.hover : "transparent"
                        Text { anchors.centerIn: parent; text: parent.modelData; font.pixelSize: 20 }
                        MouseArea { id: em; anchors.fill: parent; hoverEnabled: true; onClicked: { input.insert(input.cursorPosition, parent.modelData); emojiPop.visible = false; input.forceActiveFocus() } }
                    }
                }
            }
        }
    }
}
