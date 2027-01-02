import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Passwords
import "Icons.js" as Icons

// Zirah Passwords: the groups on the left, the list, and the selected item.
// Until the login password is typed in the keyring's prompt, only the
// Locked view shows. Wayfire adds the theme's outline, shadow and resize
// margin around the window.
Window {
    id: win
    readonly property var saved: Passwords.windowState()
    width: saved.width; height: saved.height
    // (tall enough for the sidebar's seven tiles above the lock card's line and its Import and
    // Export: a small screen at 150 %, 960 × 566 between the top bar and the bottom; the card's
    // words under its line wait for a taller window)
    minimumWidth: 900; minimumHeight: 540
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Passwords")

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

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property bool open: Passwords.ready && Passwords.unlocked
    readonly property bool anySheet: itemSheet.visible || exportSheet.visible || importSheet.visible
                                     || fileDialog.visible || confirmDialog.visible

    property string message: ""
    function toast(text) { if (!text) return; message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }

    // ---- actions --------------------------------------------------------------------------------
    function newItem() {
        if (!win.open) { Passwords.unlock(); return }
        itemSheet.openNew(Passwords.group === "notes")
    }
    function detailAction(id) {
        const d = Passwords.detail
        if (!d.id) return
        if (id === "edit") itemSheet.openEdit(d, false)
        else if (id === "strong") itemSheet.openEdit(d, true)
        else if (id === "fill" || id === "site") Passwords.openSite((d.sites || [])[0] || "")
        else if (id === "deletePasskey")
            confirmDialog.ask(qsTr("Delete the passkey for %1?").arg(d.site || d.title),
                              qsTr("You can’t sign in to %1 with it from this computer anymore. %2 It waits in Recently deleted for 30 days.")
                                  .arg(d.site || d.title).arg(d.deleteNote || ""),
                              qsTr("Delete"), () => Passwords.remove(d.id))
        else if (id === "recover") Passwords.restore(d.id)
        else if (id === "purge")
            confirmDialog.ask(qsTr("Delete “%1” now?").arg(d.title),
                              qsTr("It’s removed from this computer at once, with its password, code and notes. This can’t be undone."),
                              qsTr("Delete now"), () => Passwords.purge(d.id))
    }
    function showView(view) {
        if (["all", "passkeys", "codes", "notes", "wifi", "security", "deleted"].indexOf(view) >= 0) Passwords.group = view
        else if (view === "new") pendingSheet = "new"
        else if (view === "edit") pendingSheet = "edit"
        else if (view === "export") exportSheet.open()
        else if (view === "export-file") { exportSheet.open(); exportSheet.choose() }   // for a picture of the dialog
        else if (view === "import") importSheet.open(Passwords.start.importFile || "")
        else if (view.startsWith("import:")) importSheet.open(view.slice(7))
        else if (view === "locked") Passwords.lock()
        openPending()
    }
    // A sheet asked for on the command line, once the list it needs is there
    property string pendingSheet: ""
    function openPending() {
        if (pendingSheet === "" || !win.open || !Passwords.listed) return
        if (pendingSheet === "edit" && !Passwords.detail.id) return
        const s = pendingSheet
        pendingSheet = ""
        if (s === "new") itemSheet.openNew(false)
        else itemSheet.openEdit(Passwords.detail, false)
    }

    // The start-up switches: --view, --select, --reveal
    property bool startSelectDone: Passwords.start.select === ""
    property bool startRevealDone: !Passwords.start.reveal
    function applyStart() {
        if (!startSelectDone && Passwords.rows.length) {
            const row = Passwords.rows.find(r => r.title === Passwords.start.select)
            if (row) Passwords.selectedId = row.id
            startSelectDone = true
        }
        if (startSelectDone && !startRevealDone && Passwords.detail.id) {
            startRevealDone = true
            Passwords.reveal(true)
        }
        openPending()
    }
    Connections {
        target: Passwords
        function onToast(text) { win.toast(text) }
        function onShowRequested(view) {
            win.raise()
            win.requestActivate()
            if (view) win.showView(view)
        }
        function onRowsChanged() { win.applyStart() }
        function onDetailChanged() { win.applyStart() }
        function onStateChanged() { win.applyStart() }
    }
    Component.onCompleted: {
        if (saved.maximized) win.showMaximized()
        const v = Passwords.start.view
        if (v && v !== "locked") win.showView(v)
        win.applyStart()
    }
    onClosing: Passwords.saveWindowState(win.width, win.height, win.maximized)

    // ---- commands: one list (src/ui/CommandList.qml) for the menu button, F10,
    // the top bar's card and the check; every key and button runs run(id) ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Passwords")
        helpAbout: "app:org.zirah.Passwords"
        spelling: true     // Edit › Next Misspelt Word, Check Spelling Here (SpellCheck.qml)
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go"),
                { id: "item", title: qsTr("Item"), icon: Icons.key }]
        entries: () => {
            const d = Passwords.detail
            const has = win.open && !!d.id
            const live = has && !d.deleted
            const passkey = d.kind === "passkey"
            const free = !win.anySheet
            const locked = qsTr("Unlock Passwords first")
            const pick = qsTr("Select an item first")
            const busy = qsTr("Close the open sheet first")
            // why an item's command can't be used: locked, nothing picked, deleted, or what's given
            const why = (own) => !win.open ? locked : !d.id ? pick : d.deleted ? qsTr("Recover it first") : own
            const sites = d.sites || []
            const fixes = ((d.note || {}).actions || []).map(a => a.id)
            const out = [
                { id: "newItem", menu: "file", label: Passwords.group === "notes" ? qsTr("New Note…") : qsTr("New Password…"), shortcut: "Ctrl+N",
                  enabled: win.open && free, reason: win.open ? busy : locked, words: qsTr("add login secure note") },
                { separator: true, menu: "file" },
                { id: "import", menu: "file", label: qsTr("Import…"), words: qsTr("csv firefox chrome bitwarden 1password") },
                { id: "export", menu: "file", label: qsTr("Export…"), words: qsTr("backup new install") },
                { separator: true, menu: "file" },
                { id: "lock", menu: "file", label: qsTr("Lock"), shortcut: "Ctrl+L", enabled: win.open && free,
                  reason: win.open ? busy : qsTr("Passwords is locked already") },
                { id: "unlock", menu: "file", label: qsTr("Unlock…"), enabled: !win.open && Passwords.ready && Passwords.available && !Passwords.asking,
                  reason: win.open ? qsTr("Passwords is open already") : Passwords.asking ? qsTr("Waiting for your password")
                                   : qsTr("The keyring isn’t answering"), words: qsTr("open login password") },

                { id: "copyUsername", menu: "edit", label: qsTr("Copy User Name"),
                  enabled: live && d.kind !== "note" && (d.username || "") !== "", reason: why(qsTr("This item has no user name")) },
                { id: "copyPassword", menu: "edit", label: qsTr("Copy Password"), shortcut: "Ctrl+Shift+C",
                  enabled: live && !!d.hasPassword && free, reason: !free ? busy : why(qsTr("This item has no password")) },
                { id: "copyCode", menu: "edit", label: qsTr("Copy Verification Code"),
                  enabled: live && !!d.hasCode && !!Passwords.codes[d.id], reason: why(qsTr("This item has no code")), words: qsTr("two-step totp") },
                { separator: true, menu: "edit" },
                { id: "edit", menu: "edit", label: qsTr("Edit…"), shortcut: "Ctrl+E", enabled: live && !passkey && free,
                  reason: !free ? busy : why(qsTr("Passkeys can’t be changed here")), words: qsTr("change") },
                { id: "delete", menu: "edit", label: d.deleted ? qsTr("Delete Now…") : passkey ? qsTr("Delete Passkey…") : qsTr("Delete"),
                  shortcut: "Del", enabled: has && free, reason: !win.open ? locked : !free ? busy : pick, words: qsTr("remove trash") },
                { separator: true, menu: "edit" },
                commands.std("find", { label: qsTr("Search…"), enabled: win.open && free, reason: win.open ? busy : locked }),

                { id: "reveal", menu: "view", label: qsTr("Show Password"), checked: Passwords.revealed !== "",
                  enabled: live && !!d.hasPassword, reason: why(qsTr("This item has no password")), words: qsTr("reveal hide see") }
            ]
            for (const g of Icons.groups)
                out.push({ id: g.id, menu: "go", label: qsTranslate("Groups", g.label), checked: win.open && Passwords.group === g.id,
                            enabled: win.open, reason: locked })
            out.push({ separator: true, menu: "go" },
                { id: "previousItem", menu: "go", label: qsTr("Previous Item"), shortcut: "Up",
                  enabled: win.open && Passwords.rows.length > 0, reason: win.open ? qsTr("Nothing in this list") : locked },
                { id: "nextItem", menu: "go", label: qsTr("Next Item"), shortcut: "Down",
                  enabled: win.open && Passwords.rows.length > 0, reason: win.open ? qsTr("Nothing in this list") : locked },

                { id: "fill", menu: "item", label: qsTr("Fill in Firefox…"),
                  enabled: live && d.kind === "login" && !!d.hasPassword && sites.length > 0,
                  reason: why(qsTr("Only for passwords with a website")), words: qsTr("autofill browser sign in") },
                { id: "site", menu: "item", label: qsTr("Go to the Site"), enabled: has && sites.length > 0 && sites[0] !== "",
                  reason: !win.open ? locked : !d.id ? pick : qsTr("This item has no website"), words: qsTr("website open browser change") },
                { id: "strong", menu: "item", label: qsTr("Make a Strong Password…"), enabled: live && fixes.indexOf("strong") >= 0,
                  reason: why(qsTr("Only for weak or reused passwords")), words: qsTr("generate new better") },
                { separator: true, menu: "item" },
                { id: "recover", menu: "item", label: qsTr("Recover"), enabled: has && !!d.deleted,
                  reason: !win.open ? locked : qsTr("Only for deleted items"), words: qsTr("restore undelete put back") })
            return out
        }
        onTriggered: (id) => win.run(id)
    }
    function tipOf(id) { return commands.tipOf(id) }        // the buttons' tips (HoverTip): a command's name and key
    function run(id) {
        const d = Passwords.detail
        switch (id) {
        case "newItem": newItem(); break
        case "import": importSheet.open(); break
        case "export": exportSheet.open(); break
        case "lock": Passwords.lock(); break
        case "unlock": Passwords.unlock(); break
        case "copyUsername": Passwords.copyText(d.username, qsTr("User name")); break
        case "copyPassword": Passwords.copyPassword(d.id); break
        case "copyCode": Passwords.copyCode(d.id); break
        case "edit": detailAction("edit"); break
        case "delete":
            if (d.deleted) detailAction("purge")
            else if (d.kind === "passkey") detailAction("deletePasskey")
            else Passwords.remove(d.id)
            break
        case "find": sidebar.searchField.forceActiveFocus(); break
        case "reveal": Passwords.reveal(Passwords.revealed === ""); break
        case "previousItem": list.move(-1); list.view.forceActiveFocus(); break
        case "nextItem": list.move(1); list.view.forceActiveFocus(); break
        case "fill": case "site": case "strong": case "recover": detailAction(id); break
        default:
            if (Icons.groups.some(g => g.id === id)) Passwords.group = id
        }
    }

    Shortcut { sequence: "Ctrl+F"; enabled: win.open && !win.anySheet; onActivated: win.run("find") }
    // (locked, New Password… is greyed, "Unlock Passwords first": the key does nothing either)
    Shortcut { sequence: "Ctrl+N"; enabled: !win.anySheet; onActivated: commands.run("newItem") }
    Shortcut { sequence: "Ctrl+L"; enabled: win.open && !win.anySheet; onActivated: win.run("lock") }
    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }
    Shortcut {
        sequence: "Ctrl+E"
        enabled: win.open && !win.anySheet && !!Passwords.detail.id && !Passwords.detail.deleted && Passwords.detail.kind !== "passkey"
        onActivated: win.run("edit")
    }
    Shortcut {
        sequence: "Ctrl+Shift+C"
        enabled: win.open && !win.anySheet && !!Passwords.detail.hasPassword && !Passwords.detail.deleted
        onActivated: win.run("copyPassword")
    }
    Shortcut {
        // The Delete key alone (StandardKey.Delete adds Ctrl+D on Linux, a surprise key for a delete)
        sequence: "Del"
        enabled: win.open && !win.anySheet && !!Passwords.detail.id && list.view.activeFocus
        onActivated: win.run("delete")
    }

    // ---- window ----------------------------------------------------------------------------------
    // As USB Maker draws its window: the theme's backdrop, with the sidebar,
    // the list and the selected item floating on it as panels.
    Item {
        id: frame
        anchors.fill: parent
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

        Item {
            id: body
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: parent.width - 2 * frame.gap; height: parent.height - y - frame.gap

            Panel {
                id: sidePanel
                kind: "side"
                width: 260; height: parent.height
                Sidebar {
                    id: sidebar
                    anchors.fill: parent
                    anchors.bottomMargin: awayNote.visible ? awayNote.height + 4 : 0
                    onCommand: (id) => win.run(id)
                    onDownFromSearch: { list.view.forceActiveFocus(); if (!Passwords.selectedId && Passwords.rows.length) Passwords.selectedId = Passwords.rows[0].id }
                }
                // Travelling: how many aren't here (src/travel)
                AwayNote { id: awayNote; anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 12 } }
            }

            // Locked (or the keyring still answering): one panel
            Panel {
                visible: !win.open
                anchors.left: sidePanel.right; anchors.leftMargin: frame.gap; anchors.right: parent.right
                height: parent.height
                LockedView {
                    visible: Passwords.ready
                    anchors.fill: parent
                    onCommand: (id) => win.run(id)
                }
            }

            Panel {
                id: listPanel
                visible: win.open
                anchors.left: sidePanel.right; anchors.leftMargin: frame.gap
                width: Math.round(Math.min(340, Math.max(280, (body.width - sidePanel.width - 2 * frame.gap) * 0.36)))
                height: parent.height
                ItemList {
                    id: list
                    anchors.fill: parent
                    commands: commands
                    onNewClicked: win.run("newItem")
                }
            }
            Panel {
                visible: win.open
                anchors.left: listPanel.right; anchors.leftMargin: frame.gap; anchors.right: parent.right
                height: parent.height
                Detail {
                    anchors.fill: parent
                    // (the item's own buttons: Delete now and a passkey's Delete… are Delete's)
                    onAction: (id) => win.run(id === "purge" || id === "deletePasskey" ? "delete" : id)
                }
            }
        }

        // Messages: what happened, or why not
        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 120
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 18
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

        // Outline for the rounded themes (the compositor draws the classic ones)
        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }

        ItemSheet { id: itemSheet; host: win }
        ExportSheet { id: exportSheet; host: win; files: fileDialog }
        ImportSheet {
            id: importSheet
            host: win
            files: fileDialog
            onCsvImported: (path) => confirmDialog.ask(
                qsTr("Move “%1” to the Trash?").arg(Passwords.fileName(path)),
                qsTr("It holds your passwords in plain text, and they’re safe in Passwords now. Empty the Trash afterwards to remove it for good."),
                qsTr("Move to Trash"),
                () => win.toast(Passwords.moveToTrash(path) || qsTr("Moved to the Trash. Empty it to remove the file for good.")),
                { danger: false })
        }
        FileDialog { id: fileDialog }
        ConfirmDialog { id: confirmDialog }
    }
}
