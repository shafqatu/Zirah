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
    minimumWidth: 980; minimumHeight: 620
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
    function newCard() { mode = "new" }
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

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+N"; onActivated: win.newCard() }
    Shortcut { sequence: "Ctrl+F"; onActivated: sidebar.focusSearch() }
    Shortcut { sequence: "Ctrl+I"; onActivated: win.chooseImport() }
    Shortcut { sequence: "Ctrl+E"; enabled: win.mode === "view" && !!win.card.uid; onActivated: win.mode = "edit" }
    Shortcut { sequences: ["Delete"]; enabled: win.mode === "view" && !!win.card.uid && !win.sheetOpen; onActivated: win.askDelete() }
    readonly property bool sheetOpen: importSheet.visible || exportSheet.visible || dupSheet.visible || fileDlg.visible || confirm.visible
    Shortcut { sequences: ["Up"]; enabled: win.mode === "view" && !win.sheetOpen; onActivated: peopleList.moveBy(-1) }
    Shortcut { sequences: ["Down"]; enabled: win.mode === "view" && !win.sheetOpen; onActivated: peopleList.moveBy(1) }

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
        }

        Panel {
            id: sidePanel
            kind: "side"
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
                onPicked: (b) => { win.book = b; win.selected = ""; win.card = ({}); if (win.mode !== "view") win.mode = "view"; win.reload() }
                onNewContact: win.newCard()
                onSearched: (text) => { win.search = text; win.reload() }
                onDuplicates: { dupSheet.books = win.books; dupSheet.openWith(win.pairs) }
            }
        }

        Panel {
            id: contentPanel
            anchors.left: sidePanel.right; anchors.leftMargin: frame.gap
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
                onImportAsked: win.chooseImport()
                onExportAsked: win.chooseExport()
            }
            Rectangle { id: split; x: peopleList.width; width: 1; height: parent.height; color: Look.line }

            Item {
                id: detail
                anchors.left: split.right; anchors.right: parent.right
                anchors.top: parent.top; anchors.bottom: parent.bottom

                CardView {
                    anchors.fill: parent
                    visible: win.mode === "view" && !!win.card.uid
                    card: win.card
                    books: win.books
                    version: win.photoVersion
                    onEdit: win.mode = "edit"
                    onRemove: win.askDelete()
                    onExportCard: win.chooseExport()
                    onToast: (text) => win.toast(text)
                    onFavourite: (on) => Pim.ask("favourite", { uid: win.card.uid, on: on }, () => { win.reload() })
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
                        IconBtn { primary: true; icon: "plus"; text: qsTr("New contact"); onClicked: win.newCard() }
                        IconBtn { icon: "imp"; text: qsTr("Import…"); onClicked: win.chooseImport() }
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
