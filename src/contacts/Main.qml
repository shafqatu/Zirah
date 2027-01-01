import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Pim
import Zirah.Contacts

// Zirah Contacts, as on the design's boards: the sidebar (All people,
// Favourites, each account's address books, the ones kept only here, smart
// groups), the list in the middle, and the person on the right, floating as
// panels on the theme's backdrop like USB Maker. The people live in
// zirah-pim; every change comes back from it (Pim.changed).
Window {
    id: win
    width: 1240; height: 800
    // (a small screen at 150 %, 1440 × 900: 960 × 566 between the top bar and
    // the bottom; under 980 the sidebar floats over the list and the person)
    minimumWidth: 740; minimumHeight: 540
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Contacts")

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

    // ---- what's shown
    property string book: "all"
    property string search: ""
    // Under 980 wide the sidebar isn't beside the list: the Sidebar button in the
    // window's row floats it over the list (Control Panel's way); a pick, Esc or
    // a click outside puts it away (the search in it keeps it while it's written in)
    readonly property bool narrow: width < 980
    property bool sideOpen: false
    onNarrowChanged: sideOpen = false
    property var people: []
    property var counts: ({})
    property var books: []
    property var accounts: []
    property var pairs: []
    property string selected: ""
    property var card: ({})
    property string mode: "view"          // view | edit | new
    property int photoVersion: 0
    property bool loaded: false
    property string pendingImport: ""

    readonly property string listTitle: {
        const fixed = { all: qsTr("All people"), favourites: qsTr("Favourites"), birthdays: qsTr("Birthdays this month"),
                        encrypted: qsTr("Can get encrypted mail"), noemail: qsTr("No email address") }
        if (fixed[book]) return fixed[book]
        const b = books.find(x => x.id === book)
        return b ? b.name : qsTr("People")
    }
    readonly property string status: {
        const n = counts.all ?? 0
        const people = Look.plural(n, qsTr("1 person"), qsTr("%1 people"))
        if (!Pim.connected) return people + " · " + qsTr("waiting for the service")
        const remote = accounts.filter(a => a.id !== "local" && a.contacts && a.contacts.on)
        if (remote.some(a => a.status === "syncing")) return people + " · " + qsTr("syncing…")
        const needs = remote.filter(a => a.status === "needs" || a.status === "error")
        if (needs.length) return people + " · " + Look.plural(needs.length, qsTr("1 account needs you"), qsTr("%1 accounts need you"))
        return people + (remote.length ? " · " + qsTr("in sync") : "")
    }

    function reload() {
        Pim.ask("people", { book: book, text: search }, (r) => {
            if (r.error) return
            win.people = r.people || []
            win.counts = r.counts || {}
            win.loaded = true
            if (win.selected === "" && win.mode === "view" && win.people.length) win.openCard(win.people[0].uid, true)
        })
        Pim.ask("addressBooks", {}, (r) => { if (r.addressBooks) win.books = r.addressBooks })
        Pim.ask("accounts", {}, (r) => { if (r.accounts) win.accounts = r.accounts })
        Pim.ask("duplicates", {}, (r) => { if (r.pairs) win.pairs = r.pairs })
        if (selected) loadCard()
    }
    function loadCard() {
        const uid = selected
        if (!uid) { card = ({}); return }
        Pim.ask("card", { uid: uid }, (r) => {
            if (win.selected !== uid) return
            if (r.error) { win.card = ({}); if (win.mode === "view") win.selected = ""; return }
            win.card = r.card
        })
    }
    // Asked from outside (Calendar's Open in Contacts, zirah-contacts --card): one
    // argument, as Qt calls it; a card being written stays
    function showCard(uid) {
        if (mode !== "view") { toast(qsTr("Finish or cancel the change first")); return }
        openCard(uid, false)
    }
    function openCard(uid, quiet) {
        if (!uid) return
        if (mode !== "view" && !quiet) mode = "view"
        selected = uid
        loadCard()
    }
    function showPage(p) {
        if (!p) return
        const known = ["all", "favourites", "birthdays", "encrypted", "noemail"]
        book = known.includes(p) || books.some(b => b.id === p) ? p : "all"
        reload()
    }
    // (asked from outside while a card is being written: that one stays)
    function newCard(arg) {
        if (mode !== "view") { toast(qsTr("Finish or cancel the change first")); return }
        mode = "new"
    }
    function importFile(path) {
        if (!path) return
        if (!books.length) { pendingImport = path; return }
        importSheet.books = books
        importSheet.openFile(path)
    }
    function bringForward() {
        if (!visible) visible = true
        if (visibility === Window.Minimized) showNormal()
        raise(); requestActivate()
    }
    function askDelete() {
        const c = card
        if (!c.uid) return
        const b = books.find(x => x.id === c.book)
        const remote = b && b.group !== "local"
        confirm.ask(qsTr("Delete %1?").arg(c.name || qsTr("this card")),
                    remote ? qsTr("The card goes from %1 too, and from every phone and computer that syncs with it.").arg((b.groupWords || "").split(" · ").pop())
                           : qsTr("The card goes from this computer. Backup still has it."),
                    qsTr("Delete"), () => {
                        Pim.ask("deleteCard", { uid: c.uid }, (r) => {
                            if (r.error) { win.toast(r.error); return }
                            win.toast(qsTr("%1 was deleted.").arg(c.name || qsTr("The card")))
                            win.selected = ""; win.card = ({})
                            win.reload()
                        })
                    })
    }

    Connections {
        target: Pim
        function onChanged(what) {
            if (what === "contacts" || what === "accounts" || what === "connected") reloadSoon.restart()
        }
    }
    Timer { id: reloadSoon; interval: 120; onTriggered: win.reload() }
    onBooksChanged: if (pendingImport && books.length) { const p = pendingImport; pendingImport = ""; importFile(p) }
    Component.onCompleted: reload()

    // Messages at the bottom
    property string message: ""
    function toast(text) { if (!text) return; message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 5000; onTriggered: win.message = "" }

    // ---- commands: one list (src/ui/CommandList.qml) for the menu button, F10,
    // the top bar's card and the check; every key and button runs run(id) ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Contacts")
        helpAbout: "app:org.zirah.Contacts"
        spelling: true     // Edit › Next Misspelt Word, Check Spelling Here (SpellCheck.qml)
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("insert"), commands.stdMenu("go"),
                { id: "contact", title: qsTr("Contact"), icon: Look.icons.person }, commands.stdMenu("tools")]
        entries: () => {
            const shown = win.mode === "view" && !!win.card.uid
            const canChange = shown && win.card.readOnly !== true
            const pick = qsTr("Pick someone first")
            const fixed = qsTr("This card can’t be changed here")
            const ed = editor.item
            const editing = !!ed
            const notEditing = qsTr("Edit a card first")
            const email = (win.card.emails && win.card.emails.length) ? win.card.emails[0].value : ""
            const out = [
                { id: "newContact", menu: "file", label: qsTr("New Contact"), shortcut: "Ctrl+N", enabled: win.mode === "view" && !win.sheetOpen,
                  reason: win.mode !== "view" ? qsTr("Only while not editing") : qsTr("Close the open sheet first"), words: qsTr("add person card") },
                { separator: true, menu: "file" },
                { id: "import", menu: "file", label: qsTr("Import…"), shortcut: "Ctrl+I", words: qsTr("vcf vcard csv phone google outlook") },
                { id: "export", menu: "file", label: qsTr("Export…"), words: qsTr("vcf vcard save") },
                { id: "exportCard", menu: "file", label: qsTr("Export This Card…"), enabled: shown, reason: pick, words: qsTr("vcf vcard share") },

                { id: "edit", menu: "edit", label: qsTr("Edit Card"), shortcut: "Ctrl+E", enabled: canChange, reason: shown ? fixed : pick, words: qsTr("change") },
                { id: "delete", menu: "edit", label: qsTr("Delete…"), shortcut: "Del", enabled: canChange && !win.sheetOpen,
                  reason: !shown ? pick : win.card.readOnly === true ? fixed : qsTr("Close the open sheet first"), words: qsTr("remove") },
                { id: "favourite", menu: "edit", label: qsTr("Favourite"), checked: shown && win.card.favourite === true, enabled: shown, reason: pick,
                  words: qsTr("star favorite") },
                { separator: true, menu: "edit" },
                { id: "save", menu: "edit", label: editing && ed.saving ? qsTr("Saving…") : qsTr("Save Card"), shortcut: "Ctrl+S",
                  enabled: editing && !ed.saving, reason: qsTr("Only while editing a card") },
                { id: "cancelEdit", menu: "edit", label: qsTr("Cancel Editing"), shortcut: "Esc", enabled: editing, reason: qsTr("Only while editing a card") },
                { separator: true, menu: "edit" },
                commands.std("find", { label: qsTr("Search People"), words: qsTr("find look for") }),

                { id: "insertPhone", menu: "insert", label: qsTr("Phone Number"), enabled: editing, reason: notEditing, words: qsTr("add mobile") },
                { id: "insertEmail", menu: "insert", label: qsTr("Email Address"), enabled: editing, reason: notEditing, words: qsTr("add mail") },
                { id: "insertAddress", menu: "insert", label: qsTr("Address"), enabled: editing, reason: notEditing, words: qsTr("add street home") },
                { id: "insertBirthday", menu: "insert", label: qsTr("Birthday"), enabled: editing && !ed.showBirthday,
                  reason: editing ? qsTr("The card has one already") : notEditing },
                { id: "insertNickname", menu: "insert", label: qsTr("Nickname"), enabled: editing && !ed.showNickname,
                  reason: editing ? qsTr("The card has one already") : notEditing },
                { id: "insertUrl", menu: "insert", label: qsTr("Web Page"), enabled: editing, reason: notEditing, words: qsTr("website link url") },
                { id: "insertNote", menu: "insert", label: qsTr("Notes"), enabled: editing && !ed.showNote,
                  reason: editing ? qsTr("The card has one already") : notEditing },
                { separator: true, menu: "insert" },
                { id: "choosePicture", menu: "insert", label: qsTr("Choose a Picture…"), enabled: editing, reason: notEditing, words: qsTr("photo face") },
                { id: "takePicture", menu: "insert", label: qsTr("Take a Picture…"), enabled: editing, reason: notEditing, words: qsTr("photo camera") },
                { id: "removePicture", menu: "insert",
                  label: editing && ed.photoState === "remove" && ed.photoData !== "" ? qsTr("Put the Picture Back") : qsTr("Remove Picture"),
                  enabled: editing && (ed.hasPicture || (ed.photoState === "remove" && ed.photoData !== "")),
                  reason: editing ? qsTr("No picture to remove") : notEditing, words: qsTr("photo") }
            ]
            // Go: the sidebar's places, in its order (a heading is a line)
            for (const it of sidebar.items) {
                if (it.head !== undefined) { out.push({ separator: true, menu: "go" }); continue }
                const i = win.books.findIndex(b => b.id === it.book)
                out.push({ id: i >= 0 ? "book:" + i : it.book, menu: "go", label: it.label, checked: win.book === it.book })
            }
            out.push({ separator: true, menu: "go" },
                { id: "previousPerson", menu: "go", label: qsTr("Previous Person"), shortcut: "Up", enabled: win.mode === "view" && win.people.length > 0,
                  reason: win.mode === "view" ? qsTr("No one here") : qsTr("Only while not editing") },
                { id: "nextPerson", menu: "go", label: qsTr("Next Person"), shortcut: "Down", enabled: win.mode === "view" && win.people.length > 0,
                  reason: win.mode === "view" ? qsTr("No one here") : qsTr("Only while not editing") },
                { separator: true, menu: "go" },
                { id: "sidebar", menu: "go", label: qsTr("Sidebar"), checked: !win.narrow || win.sideOpen, enabled: win.narrow,
                  reason: qsTr("Shown beside the page") },

                { id: "write", menu: "contact", label: qsTr("Write an Email"), enabled: shown && email !== "",
                  reason: shown ? qsTr("No email address for this person") : pick, words: qsTr("mail send message") },
                { id: "sendFiles", menu: "contact", label: qsTr("Send Files…"), enabled: shown, reason: pick, words: qsTr("nearby share") },
                { id: "invite", menu: "contact", label: qsTr("Invite…"), enabled: shown && email !== "",
                  reason: shown ? qsTr("No email address for this person") : pick, words: qsTr("calendar event meeting") },

                { id: "duplicates", menu: "tools", label: qsTr("Find Duplicates…"), enabled: win.pairs.length > 0,
                  reason: qsTr("No one is listed twice"), words: qsTr("same person twice merge link") })
            return out
        }
        onTriggered: (id) => win.run(id)
    }
    function tipOf(id) { return commands.tipOf(id) }        // the buttons' tips (HoverTip): a command's name and key
    function run(id) {
        switch (id) {
        case "sidebar": sideOpen = narrow && !sideOpen; break
        case "newContact": newCard(); break
        case "import": chooseImport(); break
        case "export": case "exportCard": chooseExport(); break
        case "edit": mode = "edit"; break
        case "delete": askDelete(); break
        case "favourite": Pim.ask("favourite", { uid: card.uid, on: card.favourite !== true }, () => { win.reload() }); break
        case "find": if (narrow) sideOpen = true; Qt.callLater(sidebar.focusSearch); break
        case "previousPerson": peopleList.moveBy(-1); break
        case "nextPerson": peopleList.moveBy(1); break
        case "write": case "sendFiles": case "invite": cardView.act(id); break
        case "duplicates": dupSheet.books = books; dupSheet.openWith(pairs); break
        default:
            if (id.startsWith("book:")) { const b = books[Number(id.slice(5))]; if (b) pick(b.id) }
            else if (["all", "favourites", "birthdays", "encrypted", "noemail"].includes(id)) pick(id)
            // the editor's own: save, cancelEdit, insert…, the picture
            else if (editor.item) editor.item.act(id)
        }
    }
    function pick(b) {
        book = b; selected = ""; card = ({})
        if (mode !== "view") mode = "view"
        reload()
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+N"; onActivated: commands.run("newContact") }
    Shortcut { sequence: "Ctrl+F"; onActivated: win.run("find") }
    Shortcut { sequence: "Ctrl+I"; onActivated: win.run("import") }
    Shortcut { sequence: "Ctrl+E"; enabled: win.mode === "view" && !!win.card.uid; onActivated: commands.run("edit") }
    Shortcut { sequences: ["Delete"]; enabled: win.mode === "view" && !!win.card.uid && !win.sheetOpen; onActivated: commands.run("delete") }
    readonly property bool sheetOpen: importSheet.visible || exportSheet.visible || dupSheet.visible || fileDlg.visible || confirm.visible
    Shortcut { sequences: ["Up"]; enabled: win.mode === "view" && !win.sheetOpen; onActivated: win.run("previousPerson") }
    Shortcut { sequences: ["Down"]; enabled: win.mode === "view" && !win.sheetOpen; onActivated: win.run("nextPerson") }

    function chooseImport() {
        fileDlg.openIn("open", Contacts.lastFolder, "", (path) => win.importFile(path), ["vcf", "vcard", "csv"], qsTr("Choose a .vcf or .csv file"))
    }
    function chooseExport() {
        exportSheet.openFor(book, listTitle, people.map(p => p.uid), card.name || "", mode === "view" ? (card.uid || "") : "")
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
            leading: [
                SideButton {
                    visible: win.narrow
                    ink: titleBar.ink
                    checked: win.sideOpen
                    commands: commands
                    onClicked: win.run("sidebar")
                }
            ]
        }

        Panel {
            id: sidePanel
            kind: "side"
            visible: !win.narrow || win.sideOpen
            z: win.narrow ? 61 : 0
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 236
            height: frame.height - y - frame.gap
            Sidebar {
                id: sidebar
                anchors.fill: parent
                current: win.book
                books: win.books
                accounts: win.accounts
                counts: win.counts
                status: win.status
                pairs: win.pairs.length
                onPicked: (b) => { win.sideOpen = false; win.pick(b) }
                onNewContact: { win.sideOpen = false; win.run("newContact") }
                onSearched: (text) => { win.search = text; win.reload() }
                onDuplicates: { win.sideOpen = false; win.run("duplicates") }
            }
        }

        SideShade { panel: sidePanel; shown: win.narrow && win.sideOpen; onDismissed: win.sideOpen = false }

        Panel {
            id: contentPanel
            anchors.left: win.narrow ? parent.left : sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height

            PeopleList {
                id: peopleList
                width: 256
                anchors.top: parent.top; anchors.bottom: parent.bottom
                people: win.people
                title: win.listTitle
                total: win.people.length
                selected: win.mode === "new" ? "" : win.selected
                searching: win.search
                version: win.photoVersion
                onChosen: (uid) => win.openCard(uid)
                commands: commands
                onImportAsked: win.run("import")
                onExportAsked: win.run("export")
            }
            Rectangle { id: split; x: peopleList.width; width: 1; height: parent.height; color: Look.line }

            Item {
                id: detail
                anchors.left: split.right; anchors.right: parent.right
                anchors.top: parent.top; anchors.bottom: parent.bottom

                CardView {
                    id: cardView
                    anchors.fill: parent
                    visible: win.mode === "view" && !!win.card.uid
                    card: win.card
                    books: win.books
                    version: win.photoVersion
                    commands: commands
                    onCommand: (id) => win.run(id)
                    onToast: (text) => win.toast(text)
                }
                Loader {
                    id: editor
                    anchors.fill: parent
                    active: win.mode === "edit" || win.mode === "new"
                    sourceComponent: Component {
                        EditView {
                            card: win.mode === "new" ? ({}) : win.card
                            books: win.books
                            startBook: ["all", "favourites", "birthdays", "encrypted", "noemail"].includes(win.book) ? "" : win.book
                            menu: ctxMenu
                            fileDialog: fileDlg
                            onCommand: (id) => win.run(id)
                            onCancelled: win.mode = "view"
                            onToast: (text) => win.toast(text)
                            onDone: (uid) => {
                                win.photoVersion++
                                win.toast(win.mode === "new" ? qsTr("Added.") : qsTr("Saved."))
                                win.mode = "view"
                                win.selected = uid
                                win.reload()
                            }
                        }
                    }
                }
                Column {
                    anchors.centerIn: parent
                    visible: win.mode === "view" && !win.card.uid
                    spacing: 10
                    width: Math.min(360, parent.width - 40)
                    PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 44; lineWidth: 1.6; path: Look.icons.people; color: Theme.c.muted }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: !win.loaded ? qsTr("Reading your contacts…")
                              : (win.people.length ? qsTr("Pick someone on the left.") : qsTr("No one here yet. Add someone, or import a .vcf or .csv file from a phone, Google or Outlook."))
                        color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                    }
                    Row {
                        visible: win.loaded && !win.people.length
                        anchors.horizontalCenter: parent.horizontalCenter
                        spacing: 8
                        IconBtn { primary: true; icon: "plus"; command: "newContact"; keyTip: true; text: qsTr("New contact"); onClicked: win.run(command) }
                        IconBtn { icon: "imp"; command: "import"; keyTip: true; text: qsTr("Import…"); onClicked: win.run(command) }
                    }
                }
            }
        }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 60
            anchors.horizontalCenter: contentPanel.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 30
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

        ImportSheet {
            id: importSheet
            books: win.books
            onImported: (words, b) => { win.toast(words); win.reload() }
        }
        ExportSheet { id: exportSheet; fileDialog: fileDlg; onExported: (words) => win.toast(words) }
        DuplicatesSheet { id: dupSheet; books: win.books; onChangedSomething: (words) => { win.toast(words); win.reload() } }
        FileDialog { id: fileDlg }
        ContextMenu { id: ctxMenu; z: 90 }
        ConfirmDialog { id: confirm; z: 80 }
    }

    // Pictures of each state (zirah-contacts --demo WHAT): people, card:NAME, edit:NAME, new, import:FILE, export, duplicates
    function demo(what) {
        const [kind, arg] = String(what).split("=")
        const pick = (name) => { const p = people.find(x => x.name === name); if (p) openCard(p.uid) }
        if (kind === "people" || kind === "card") { if (arg) pick(arg) }
        else if (kind === "edit") { if (arg) pick(arg); demoTimer.then = () => { win.mode = "edit" }; demoTimer.start() }
        else if (kind === "new") newCard()
        else if (kind === "import") importFile(arg)
        else if (kind === "export") { if (arg) pick(arg); demoTimer.then = () => win.chooseExport(); demoTimer.start() }
        else if (kind === "duplicates") { dupSheet.books = books; dupSheet.openWith(pairs) }
        else if (kind === "birthdays" || kind === "favourites" || kind === "encrypted" || kind === "noemail") { book = kind; selected = ""; reload() }
    }
    Timer { id: demoTimer; interval: 250; property var then: null; onTriggered: if (then) then() }
}
