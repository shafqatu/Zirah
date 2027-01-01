import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Mail
import Zirah.Print
import "Icons.js" as Icons

// Mail: mailboxes on the left, the messages in the middle, the open message
// (or a new one) on the right. Signed and encrypted mail says so plainly.
Window {
    id: win
    width: 1320; height: 860
    minimumWidth: 960; minimumHeight: 540
    // Started for another app's message ("Send by email"): only its New message shows
    visible: !Mail.startup.fromApp
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Mail")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    // The wallpaper: on the Basic level the window's backdrop shows a softened copy (WindowBackdrop)
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v         // the theme's own drawing: no picture
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }
    Binding { target: Mail; property: "quoteColour"; value: String(win.c.muted) }

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property bool solid: Theme.level === "Basic"

    // A message being written (a draft map from Mail.draftFor), or null
    property var draft: null
    // Bumped when certificates may have changed, so recipient chips look again
    property int certRevision: 0

    property string message: ""
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }

    function compose(d) {
        if (!d) return
        // Another app's message gets a window of its own, as the board draws it (ComposeWindow.qml)
        if (d.fromApp) {
            const w = composeWindow.createObject(null, { draft: d, mainWindow: win })
            if (w) {
                // Held here so it lives while open; let go when it closes
                win.composers = win.composers.concat([w])
                w.closing.connect(() => { win.composers = win.composers.filter((x) => x !== w) })
                w.show(); w.raise(); w.requestActivate()
            }
            return
        }
        if (win.draft && composer.dirty) composer.keepAsDraft(true)
        win.draft = d
        Qt.callLater(composer.focusFirst)
    }
    function closeCompose() { win.draft = null }
    function addAccount(provider) { accountSheet.openFor(provider || "") }
    function deleteMessage(key) {
        if (!key) return
        if (Mail.inTrash(key) && !key.startsWith("draft#"))
            confirmDialog.ask(qsTr("Delete this message for good?"), qsTr("It's in the Trash already, so it can't come back."),
                              qsTr("Delete"), () => Mail.remove(key))
        else Mail.remove(key)
    }

    Component { id: composeWindow; ComposeWindow {} }
    property var composers: []
    // Print the open message (Ctrl+P): Zirah's one print sheet; the message as text
    function printMessage() {
        if (Mail.currentKey === "" || Mail.current.loading) return
        printOverlay.open({ title: Mail.current.subject || qsTr("Message"), remakes: true })
    }

    Connections {
        target: Mail
        function onToast(text) { win.toast(text) }
        function onComposeRequested(d) { win.compose(d); if (!d.fromApp) { win.raise(); win.requestActivate() } }
        function onActivateRequested() { win.raise(); win.requestActivate() }
        function onCurrentChanged() { win.certRevision++ }
    }

    // ---- commands: one list (src/ui/CommandList.qml) for the menu button, F10,
    // the top bar's card and the check; every key and button runs run(id) ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Mail")
        helpAbout: "app:org.zirah.Mail"
        spelling: true     // Edit › Next Misspelt Word, Check Spelling Here (SpellCheck.qml)
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go"),
                { id: "message", title: qsTr("Message"), icon: Icons.inbox }, { id: "compose", title: qsTr("Compose"), icon: Icons.drafts }]
        entries: () => {
            const accounts = Mail.accounts
            const noAccount = qsTr("Add a mail account first")
            const cur = Mail.current
            const key = Mail.currentKey
            const reading = !win.draft && key !== ""
            const openFirst = qsTr("Open a message first")
            const sec = cur.security || {}
            const prot = cur.protection || null
            const inv = reader.invite
            const atts = reading ? (cur.attachments || []) : []
            const out = [
                { id: "newMessage", menu: "file", label: qsTr("New Message"), shortcut: "Ctrl+N", enabled: accounts.length > 0,
                  reason: noAccount, words: qsTr("write compose email") },
                { separator: true, menu: "file" },
                { id: "addAccount", menu: "file", label: qsTr("Add Account…"), words: qsTr("gmail outlook imap sign in") },
                { id: "accountSettings", menu: "file", label: qsTr("Account Settings"), enabled: accounts.length > 0, reason: noAccount,
                  submenu: accounts.slice(0, 60).map((a, i) => ({ id: "settings:" + i, label: qsTr("%1…").arg(a.email || a.name || "") })),
                  words: qsTr("password server signature remove") },
                { separator: true, menu: "file" },
                commands.std("print", { enabled: reading && !cur.loading, reason: win.draft ? qsTr("Close the new message first") : openFirst }),

                { id: "delete", menu: "edit", label: key !== "" && Mail.inTrash(key) && !key.startsWith("draft#") ? qsTr("Delete for Good…") : qsTr("Move to Trash"),
                  shortcut: "Del", enabled: key !== "" && !win.draft, reason: qsTr("Select a message first"), words: qsTr("delete remove bin") },
                { separator: true, menu: "edit" },
                commands.std("find", { label: qsTr("Search Mail") }),

                { id: "plainText", menu: "view", label: qsTr("Plain Text"), checked: reading && !!cur.plain, enabled: reading && !!cur.canSwitch,
                  reason: reading ? qsTr("This message has only one form") : openFirst, words: qsTr("formatted html") },
                { id: "loadImages", menu: "view", label: qsTr("Load Images"), enabled: reading && (cur.blocked || 0) > 0 && !cur.imagesLoaded,
                  reason: reading ? qsTr("No hidden pictures in this message") : openFirst, words: qsTr("pictures remote") },
                { id: "tryAgain", menu: "view", label: qsTr("Load the Message Again"), enabled: reading && !!cur.error,
                  reason: reading ? qsTr("The message came in fine") : openFirst, words: qsTr("try again retry error") },
                { separator: true, menu: "view" },
                { id: "refresh", menu: "view", label: qsTr("Check for Mail"), shortcut: "F5", words: qsTr("refresh reload new mail fetch") },

                { id: "previousMessage", menu: "go", label: qsTr("Previous Message"), shortcut: "Up", enabled: list.count > 0, reason: qsTr("No messages here") },
                { id: "nextMessage", menu: "go", label: qsTr("Next Message"), shortcut: "Down", enabled: list.count > 0, reason: qsTr("No messages here") },
                { separator: true, menu: "go" }
            ]
            // The mailboxes: the shared ones, then each account's in a submenu
            let group = null
            Mail.boxes.forEach((b, i) => {
                if (b.kind === "head") {
                    group = { id: "account:" + i, menu: "go", label: b.label || "", submenu: [] }
                    out.push(group)
                } else {
                    const one = { id: "box:" + i, menu: "go", label: b.label || "", checked: b.key === Mail.box }
                    if (group && group.submenu.length < 60) group.submenu.push(one)
                    else if (!group) out.push(one)
                }
            })
            out.push(
                { id: "reply", menu: "message", label: cur.replySecure ? qsTr("Reply, Signed and Encrypted") : qsTr("Reply"), shortcut: "Ctrl+R",
                  enabled: reading, reason: win.draft ? qsTr("Close the new message first") : openFirst, words: qsTr("answer respond") },
                { id: "replyAll", menu: "message", label: qsTr("Reply All"), shortcut: "Ctrl+Shift+R", enabled: reading && !!cur.canReplyAll,
                  reason: reading ? qsTr("Only for messages sent to several people") : openFirst, words: qsTr("answer everyone") },
                { id: "forward", menu: "message", label: qsTr("Forward", "send this mail on to someone else"), enabled: reading && !cur.loading, reason: openFirst, words: qsTr("send on") },
                { separator: true, menu: "message" },
                { id: "openAttachment", menu: "message", label: qsTr("Open Attachment"), enabled: reading && atts.length > 0,
                  reason: reading ? qsTr("This message has no attachments") : openFirst, words: qsTr("file"),
                  submenu: atts.slice(0, 60).map(a => ({ id: "openAttachment:" + a.index, label: a.name || "" })) },
                { id: "saveAttachment", menu: "message", label: qsTr("Save Attachment in Downloads"), enabled: reading && atts.length > 0,
                  reason: reading ? qsTr("This message has no attachments") : openFirst, words: qsTr("file download"),
                  submenu: atts.slice(0, 60).map(a => ({ id: "saveAttachment:" + a.index, label: a.name || "" })) },
                { separator: true, menu: "message" },
                { id: "markRead", menu: "message", label: key !== "" && !Mail.isRead(key) ? qsTr("Mark as Read") : qsTr("Mark as Unread"),
                  enabled: key !== "" && !key.startsWith("draft#") && !win.draft, reason: qsTr("Select a message first"), words: qsTr("unread seen") },
                { separator: true, menu: "message" },
                { id: "certificateDetails", menu: "message", label: qsTr("Certificate Details…"), enabled: reading && !!sec.details,
                  reason: reading ? qsTr("This message isn’t signed") : openFirst, words: qsTr("signature s/mime") },
                { id: "saveCertificate", menu: "message", label: qsTr("Save the Sender’s Certificate"), enabled: reading && !!sec.canSave,
                  reason: !reading ? openFirst : sec.saved ? qsTr("The certificate is kept already") : qsTr("This message isn’t signed"),
                  words: qsTr("signature s/mime encrypt keep") },
                { id: "openProtected", menu: "message", label: qsTr("Open the Protected Message in Firefox"), enabled: reading && !!prot && !!prot.canOpen,
                  reason: reading ? qsTr("Only for messages protected by Microsoft") : openFirst, words: qsTr("microsoft outlook encrypted") },
                { separator: true, menu: "message" },
                { id: "acceptInvite", menu: "message", label: inv && inv.myStatus === "ACCEPTED" ? qsTr("Still Going") : qsTr("Accept Invitation"),
                  enabled: reading && !!inv && inv.canAnswer && !inv.stranger, reason: reading ? qsTr("Open an invitation first") : openFirst,
                  words: qsTr("invitation meeting yes") },
                { id: "maybeInvite", menu: "message", label: qsTr("Maybe"), enabled: reading && !!inv && inv.canAnswer && !inv.stranger,
                  reason: reading ? qsTr("Open an invitation first") : openFirst, words: qsTr("invitation meeting tentative") },
                { id: "declineInvite", menu: "message", label: qsTr("Decline Invitation"), enabled: reading && !!inv && inv.canAnswer && !inv.stranger,
                  reason: reading ? qsTr("Open an invitation first") : openFirst, words: qsTr("invitation meeting no") },
                { id: "declineQuietly", menu: "message", label: qsTr("Decline Quietly"), enabled: reading && !!inv && inv.canAnswer && inv.stranger,
                  reason: reading ? qsTr("Only for invitations from strangers") : openFirst, words: qsTr("invitation stranger") },
                { id: "addAnyway", menu: "message", label: qsTr("Add Anyway…"), enabled: reading && !!inv && inv.canAnswer && inv.stranger,
                  reason: reading ? qsTr("Only for invitations from strangers") : openFirst, words: qsTr("invitation stranger calendar") },
                { id: "keepCancelled", menu: "message", label: qsTr("Keep It Anyway"), enabled: reading && !!inv && inv.canKeep,
                  reason: reading ? qsTr("Only for a cancelled event that was removed") : openFirst, words: qsTr("invitation cancelled calendar") })
            return out.concat(composer.commandEntries(!!win.draft))
        }
        onTriggered: (id) => win.run(id)
    }
    property alias commandList: commands
    function run(id) {
        const key = Mail.currentKey
        switch (id) {
        // (greyed with no account: Add Account… first; another app's message still waits in Drafts)
        case "newMessage": compose(Mail.draftFor("new", "")); break
        case "addAccount": addAccount(""); break
        case "print": printMessage(); break
        case "delete": deleteMessage(key); break
        case "find": searchInput.forceActiveFocus(); break
        case "refresh": Mail.refresh(); break
        case "previousMessage": list.openAt(Math.max(0, Mail.messages.indexOf(key) - 1)); list.focusList(); break
        case "nextMessage": list.openAt(Math.min(list.count - 1, Mail.messages.indexOf(key) + 1)); list.focusList(); break
        case "reply": case "replyAll": case "forward": compose(Mail.draftFor(id, key)); break
        // An open message is read: marked unread it closes, or opening it would read it again
        case "markRead": if (Mail.isRead(key)) { Mail.setRead(key, false); Mail.closeMessage() } else Mail.setRead(key, true); break
        default:
            if (id.startsWith("settings:")) { const a = Mail.accounts[Number(id.slice(9))]; if (a) accountSettings.openFor(a.id) }
            else if (id.startsWith("box:")) { const b = Mail.boxes[Number(id.slice(4))]; if (b && b.key) Mail.box = b.key }
            else if (!reader.act(id)) composer.act(id)
        }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+N"; onActivated: commands.run("newMessage") }
    Shortcut { sequence: "Ctrl+F"; onActivated: commands.run("find") }
    Shortcut { sequence: "F5"; onActivated: commands.run("refresh") }
    Shortcut { sequence: StandardKey.Print; enabled: !win.draft; onActivated: commands.run("print") }
    Shortcut { sequence: "Ctrl+R"; enabled: !win.draft && Mail.currentKey !== ""; onActivated: commands.run("reply") }
    Shortcut { sequence: "Ctrl+Shift+R"; enabled: !win.draft && Mail.currentKey !== ""; onActivated: commands.run("replyAll") }

    Component.onCompleted: startupTimer.start()
    // Command-line helpers (demo and pictures of the app)
    Timer {
        id: startupTimer
        interval: 50
        repeat: true
        property int tries: 0
        onTriggered: {
            const s = Mail.startup
            tries++
            if (s.mailto) {
                const d = Mail.draftFor("mailto", s.mailto)
                // An app's message whose note was already read: show Mail itself
                if (s.fromApp && !d.fromApp) win.visible = true
                win.compose(d)
                stop(); return
            }
            if (s.addAccount !== undefined) { win.addAccount(s.addAccount); stop(); return }
            if (s.settings && Mail.accounts.length) { accountSettings.openFor(Mail.accounts[0].id); stop(); return }
            if (s.compose) {
                if (s.compose === "new" || !s.open) { win.compose(Mail.draftFor("new", "")); stop(); return }
                if (Mail.currentKey !== "" && !Mail.current.loading) {
                    win.compose(Mail.draftFor(s.compose, Mail.currentKey))
                    // Demo test: send it, without encryption to anyone Mail has no certificate for
                    if (s.send) Qt.callLater(() => {
                        composer.plainFor = composer.missing.map(i => String(i.email).toLowerCase())
                        composer.send()
                    })
                    stop()
                    return
                }
                if (tries < 100) return
            }
            if (!s.open && Mail.accounts.length === 0 && !Mail.demo) win.addAccount("")
            stop()
        }
    }

    // The window as USB Maker draws it: the theme's backdrop, with the
    // mailboxes, the messages and the open message floating on it as panels
    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: Mail.boxTitle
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

        Item {
            id: body
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: parent.width - 2 * frame.gap; height: parent.height - y - frame.gap

            Panel {
                id: sidePanel
                kind: "side"
                width: 232; height: parent.height
                Sidebar {
                    id: side
                    anchors.fill: parent
                    host: win
                }
            }

            Panel {
                id: listPanel
                anchors.left: sidePanel.right; anchors.leftMargin: frame.gap
                width: Math.round(Math.min(380, Math.max(300, (body.width - sidePanel.width) * 0.34)))
                height: parent.height

                // The mailbox's name, how many are unread, and search
                Item {
                    id: listHead
                    width: parent.width
                    height: 98
                    readonly property var box: Mail.boxes.find(b => b.key === Mail.box) || ({})
                    Row {
                        x: 16; y: 14
                        width: parent.width - 32
                        spacing: 8
                        Text {
                            id: boxName
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, parent.width - unreadPill.width - 16)
                            elide: Text.ElideRight
                            text: Mail.boxTitle
                            color: win.c.text
                            font.family: win.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                            Accessible.role: Accessible.Heading
                            Accessible.name: text
                        }
                        Rectangle {
                            id: unreadPill
                            anchors.verticalCenter: parent.verticalCenter
                            visible: (listHead.box.count || 0) > 0
                            width: visible ? unreadText.implicitWidth + 14 : 0; height: unreadText.implicitHeight + 4
                            radius: win.c.square ? 0 : height / 2
                            color: win.c.mono ? "transparent" : Qt.rgba(Qt.color(win.c.accent).r, Qt.color(win.c.accent).g, Qt.color(win.c.accent).b, win.t.dark ? 0.24 : 0.13)
                            border.width: win.c.mono ? 1 : 0; border.color: win.t.cText
                            Text {
                                id: unreadText
                                anchors.centerIn: parent
                                text: (listHead.box.use === "drafts" ? qsTr("%1 drafts") : qsTr("%1 unread"))
                                      .arg((listHead.box.count || 0) > 999 ? "999+" : (listHead.box.count || 0))
                                color: win.c.mono ? win.t.cText : (win.t.dark ? Qt.lighter(win.c.accent, 1.3) : win.c.accent)
                                font.family: win.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                            }
                        }
                    }
                    // Search, in the page's field colours
                    Rectangle {
                        id: searchBox
                        x: 12; y: 50
                        width: parent.width - 24; height: 34
                        radius: win.c.fieldRadius
                        color: win.c.fieldBg
                        border.width: searchInput.activeFocus && !win.c.square ? 2 : 1
                        border.color: searchInput.activeFocus ? win.c.accent : win.c.fieldBorder
                        PathIcon { x: 10; anchors.verticalCenter: parent.verticalCenter; size: 14; path: Icons.search; color: win.c.muted }
                        TextInput {
                            id: searchInput
                            x: 31; width: parent.width - 31 - 28
                            anchors.verticalCenter: parent.verticalCenter
                            clip: true
                            color: win.c.fieldText
                            selectionColor: win.c.accent
                            selectedTextColor: "#FFFFFF"
                            selectByMouse: true
                            font.family: win.t.font; font.pixelSize: Theme.fs(13)
                            Accessible.name: qsTr("Search mail")
                            onTextEdited: searchDelay.restart()
                            Keys.onEscapePressed: { text = ""; Mail.search = "" }
                            Timer { id: searchDelay; interval: 200; onTriggered: Mail.search = searchInput.text }
                            // Words from the search box's "Search Mail for …" (zirah-mail --search)
                            Component.onCompleted: text = Mail.search
                            Connections { target: Mail; function onSearchChanged() { if (searchInput.text !== Mail.search) searchInput.text = Mail.search } }
                        }
                        Text {
                            x: 31; anchors.verticalCenter: parent.verticalCenter
                            visible: searchInput.text === "" && !searchInput.activeFocus
                            width: parent.width - 41; elide: Text.ElideRight   // (a hint that doesn't fit is cut short inside its box)
                            text: qsTr("Search mail")
                            color: win.c.muted
                            font.family: win.t.font; font.pixelSize: Theme.fs(13)
                        }
                        PathIcon {
                            visible: searchInput.text !== ""
                            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                            size: 12; lineWidth: 2.2
                            path: Icons.close
                            color: win.c.muted
                            MouseArea {
                                id: clearSearch
                                anchors.fill: parent; anchors.margins: -4
                                hoverEnabled: true
                                Accessible.role: Accessible.Button
                                Accessible.name: qsTr("Clear the search")
                                onClicked: { searchInput.text = ""; Mail.search = "" }
                            }
                            HoverTip { target: clearSearch; hovered: clearSearch.containsMouse; text: qsTr("Clear the search") }
                        }
                    }
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: win.c.divider }
                }

                MessageList {
                    id: list
                    anchors.top: listHead.bottom; anchors.bottom: parent.bottom
                    width: parent.width
                    host: win
                }
            }

            Panel {
                id: readerPanel
                anchors.left: listPanel.right; anchors.leftMargin: frame.gap
                anchors.right: parent.right
                height: parent.height

                Item {
                    id: mainPane
                    anchors.fill: parent
                    clip: true

                    Reader {
                        id: reader
                        anchors.fill: parent
                        visible: !win.draft
                        host: win
                    }
                    Compose {
                        id: composer
                        anchors.fill: parent
                        visible: !!win.draft
                        draft: win.draft
                        host: win
                    }
                }
            }
        }

        // Over the whole window, like the other sheets
        AccountSheet { id: accountSheet; host: win }
        AccountSettings { id: accountSettings; host: win }
        InfoSheet { id: infoSheet }
        AttachPicker { id: attachPicker; host: win }
        PrintOverlay {
            id: printOverlay
            anchors.fill: parent
            onWantDocument: (o, forPrint) => printOverlay.deliver(Mail.printPdf(o), forPrint)
            onDone: (r) => { if (r.printed) win.toast(qsTr("Sent to %1").arg(r.printerLabel || r.printer)); else if (r.saved) win.toast(qsTr("Saved as “%1”").arg(r.saved)) }
        }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 120
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 40
            width: Math.min(messageText.implicitWidth + 32, frame.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, frame.width - 72)
                wrapMode: Text.Wrap
                text: win.message
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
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
        ContextMenu { id: contextMenu }
        ConfirmDialog { id: confirmDialog }
    }
    property alias menu: contextMenu
    property alias confirm: confirmDialog
    property alias info: infoSheet
    property alias picker: attachPicker
    property alias settings: accountSettings
}
