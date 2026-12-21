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
    minimumWidth: 960; minimumHeight: 560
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

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+N"; onActivated: win.compose(Mail.draftFor("new", "")) }
    Shortcut { sequence: "Ctrl+F"; onActivated: searchInput.forceActiveFocus() }
    Shortcut { sequence: "F5"; onActivated: Mail.refresh() }
    Shortcut { sequence: StandardKey.Print; enabled: !win.draft; onActivated: win.printMessage() }
    Shortcut { sequence: "Ctrl+R"; enabled: !win.draft && Mail.currentKey !== ""; onActivated: win.compose(Mail.draftFor("reply", Mail.currentKey)) }
    Shortcut { sequence: "Ctrl+Shift+R"; enabled: !win.draft && Mail.currentKey !== ""; onActivated: win.compose(Mail.draftFor("replyAll", Mail.currentKey)) }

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
                            MouseArea { anchors.fill: parent; anchors.margins: -4; onClicked: { searchInput.text = ""; Mail.search = "" } }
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
