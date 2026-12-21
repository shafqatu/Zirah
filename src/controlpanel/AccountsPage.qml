import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import Zirah.Pim
import "Paint.js" as Paint
import "AccountsParts.js" as P
import Zirah.Clouds

// Control Panel › Accounts (must-have B, the canvas board "Accounts"): one
// list of accounts for Mail, Calendar and Contacts. The picture at the top
// shows this computer and every account it reaches, with what each brings;
// each account's card has a switch for each part, says whether it's in step
// or needs you, and how much it holds. Adding one: the common services by
// name, any CalDAV/CardDAV server, a calendar by link, built-in holidays, or
// calendars and contacts kept only here. "Where it goes" and "How it works"
// draw what leaves this computer and how the pieces talk.
//
// Everything here is asked of zirah-pim (src/pim) over its socket; the list
// itself is ~/.config/zirah/accounts.json, which Mail reads too.
Column {
    id: page
    property var host
    spacing: 16
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#0EA5E9"

    // ---- what the service says --------------------------------------------------------------
    property var accounts: []
    property var calendars: []
    property var books: []
    property var traffic: ({})
    property string country: ""
    property bool loaded: false
    property real now: Date.now() / 1000
    readonly property bool up: Pim.connected

    // "accounts/where", "accounts/how": the two pictures
    property string view: host && (host.subPage === "where" || host.subPage === "how") ? host.subPage : ""
    function show(v) { view = v; if (host) host.scrollToItem(page) }

    property Component headerTools: view === "" ? addTool : backTool
    Component { id: addTool; PushButton { primary: true; implicitHeight: 30; fontSize: 12.5; text: qsTr("Add account…"); onClicked: addSheet.open = true } }
    Component { id: backTool; PushButton { implicitHeight: 30; fontSize: 12.5; text: qsTr("‹ Accounts"); onClicked: page.show("") } }

    function reload() {
        Pim.ask("state", {}, (r) => {
            if (r.error) return
            page.accounts = r.accounts || []
            page.calendars = r.calendars || []
            page.books = r.addressBooks || []
            page.country = r.country || ""
            page.loaded = true
        })
        Pim.ask("accounts", {}, (r) => { if (!r.error) page.traffic = r.traffic || ({}) })
    }
    Component.onCompleted: reload()
    Connections {
        target: Pim
        function onChanged(what) {
            if (["accounts", "calendars", "contacts", "connected", "settings"].indexOf(what) >= 0) refreshSoon.restart()
        }
    }
    Timer { id: refreshSoon; interval: 250; onTriggered: page.reload() }
    Timer { interval: 30000; repeat: true; running: page.visible; onTriggered: { page.now = Date.now() / 1000; page.reload() } }

    // ---- counts --------------------------------------------------------------------------------
    readonly property var remote: accounts.filter((a) => a.id !== "local")
    readonly property int mailCount: accounts.filter((a) => a.mail && a.mail.present && a.mail.on).length
    readonly property int calendarCount: calendars.length
    readonly property int peopleCount: books.reduce((n, b) => n + (b.count || 0), 0)

    function toast(text) { if (text && host) host.toast(text) }

    // ---- what a card asks for ------------------------------------------------------------------
    // Files' part (src/clouds): the account's drive in ~/Clouds
    function driveOf(a) { for (const d of Clouds.drives) if (d.account === a.id) return d; return null }
    function setFiles(a, on) {
        const d = driveOf(a)
        if (on && !d) { filesSheet.openFor(P.filesKind(a.kind), a); return }
        if (!d) return
        if (on) { Clouds.ask("setOn", { drive: d.id, on: true }, (r) => toast(r.error || qsTr("%1 is back in Files.").arg(d.name))); return }
        host.confirm.ask(qsTr("Turn off Files for %1?").arg(a.email || a.label),
                         qsTr("%1 leaves Files’ sidebar and ~/Clouds. Kept folders stay kept; nothing at the service changes. Turn it on again to bring it back.").arg(d.name),
                         qsTr("Turn off"), () => Clouds.ask("setOn", { drive: d.id, on: false }, (r) => { if (r.error) toast(r.error) }), { danger: false })
    }
    function setPart(a, part, on) {
        if (part === "files") { setFiles(a, on); return }
        const words = { mail: qsTr("Mail"), calendar: qsTr("Calendar"), contacts: qsTr("Contacts") }[part]
        if (part === "mail" && !(a.mail && a.mail.present)) {
            // Mail isn't set up for this address yet: its own sign-in brings it
            if (a.kind === "google" || a.kind === "microsoft") { signSheet.openFor(a.kind, a, ["mail"]); return }
            const why = ControlPanel.openAppWith("org.zirah.Mail", ["--add-account", "other"], "zirah-mail")
            toast(why || qsTr("Mail opened its Add account sheet for %1.").arg(a.email))
            return
        }
        if (!on && part !== "mail") {
            host.confirm.ask(qsTr("Turn off %1 for %2?").arg(words).arg(a.email || a.label),
                             part === "calendar" ? qsTr("Its calendars leave this computer. Nothing on the server changes; turn it on again to bring them back.")
                                                 : qsTr("Its contacts leave this computer. Nothing on the server changes; turn it on again to bring them back."),
                             qsTr("Turn off"), () => page.sendPart(a, part, false), { danger: false })
            return
        }
        sendPart(a, part, on)
    }
    function sendPart(a, part, on) {
        Pim.ask("setPart", { account: a.id, part: part, on: on }, (r) => {
            if (r.error) { toast(r.error); return }
            if (part === "mail") toast(on ? qsTr("Mail shows %1 again.").arg(a.email) : qsTr("Mail no longer shows %1. Nothing was deleted.").arg(a.email))
            page.reload()
        })
    }
    function fix(a) {
        if (a.kind === "google" || a.kind === "microsoft") {
            const parts = []
            if (a.mail && a.mail.on) parts.push("mail")
            if (a.calendar && a.calendar.on) parts.push("calendar")
            if (a.contacts && a.contacts.on) parts.push("contacts")
            signSheet.openFor(a.kind, a, parts)
        } else smallSheet.openFor("password", a)
    }
    function remove(a) {
        host.confirm.ask(qsTr("Remove %1?").arg(a.email || a.label),
                         qsTr("Its calendars and contacts leave this computer, and Mail stops showing it. Its passwords and sign-ins leave your keyring.") + "\n\n"
                         + qsTr("Nothing on the server changes: everything is still there, and you can add the account again."),
                         qsTr("Remove"), () => {
                             Pim.ask("removeAccount", { account: a.id }, (r) => {
                                 if (r.error) page.toast(r.error)
                                 else page.toast(qsTr("%1 is removed from this computer.").arg(a.email || a.label))
                                 page.reload()
                             })
                         })
    }
    property var menuFor: null
    function openMenu(a, item) {
        if (!host) return
        const p = item.mapToItem(host.menu, 0, item.height + 4)
        const list = []
        if (a.id !== "local") {
            list.push({ id: "sync", label: qsTr("Sync now") })
            if (a.kind === "google" || a.kind === "microsoft") list.push({ id: "fix", label: qsTr("Sign in again…") })
            else if (a.kind !== "mail" && a.kind !== "webcal") list.push({ id: "fix", label: qsTr("Type the password again…") })
            list.push({ id: "remove", label: qsTr("Remove…") })
        } else {
            list.push({ id: "newcal", label: qsTr("New calendar or address book…") })
            list.push({ id: "holidays", label: qsTr("Holidays…") })
        }
        menuFor = a
        host.menu.openAt(p.x, p.y, list)
    }
    Connections {
        target: page.host ? page.host.menu : null
        enabled: page.menuFor !== null
        function onChosen(id) {
            const a = page.menuFor
            page.menuFor = null
            if (!a) return
            if (id === "sync") Pim.ask("sync", { account: a.id }, () => page.toast(qsTr("Syncing %1…").arg(a.email || a.label)))
            else if (id === "fix") page.fix(a)
            else if (id === "remove") page.remove(a)
            else if (id === "newcal") smallSheet.openFor("local", null)
            else if (id === "holidays") smallSheet.openFor("holidays", null)
        }
        function onClosed() { Qt.callLater(() => page.menuFor = null) }
    }
    function pick(kind) {
        addSheet.open = false
        if (kind === "google" || kind === "microsoft") signSheet.openFor(kind, null, ["mail", "calendar", "contacts"])
        else if (kind === "dropbox" || kind === "webdav") filesSheet.openFor(kind, null)
        else if (kind === "icloud" || kind === "fastmail" || kind === "nextcloud") serverSheet.openFor(kind)
        else if (kind === "mail") {
            const why = ControlPanel.openAppWith("org.zirah.Mail", ["--add-account", "other"], "zirah-mail")
            toast(why || qsTr("Mail opened its Add account sheet. The account shows here once it’s added."))
        } else smallSheet.openFor(kind, null)
    }

    // ---- the two pictures ------------------------------------------------------------------------
    AccountsWhere {
        visible: page.view === "where"
        width: parent.width
        accounts: page.remote
        traffic: page.traffic
    }
    AccountsHow {
        visible: page.view === "how"
        width: parent.width
    }

    // ---- the page ------------------------------------------------------------------------------
    // The service isn't there (yet): say so, and what still works
    Rectangle {
        visible: page.view === "" && !page.up
        width: parent.width
        height: downText.implicitHeight + 28
        radius: page.c.radius
        color: page.c.mono ? page.c.bg : Paint.alpha(page.c.warn, page.t.dark ? 0.16 : 0.1)
        border.width: 1
        border.color: page.c.mono ? page.c.text : Paint.alpha(page.c.warn, 0.45)
        NetIconBox { id: downIcon; x: 14; y: 14; width: 30; hue: "#D97706"; path: P.icon.warn }
        Text {
            id: downText
            anchors.left: downIcon.right; anchors.leftMargin: 12; anchors.right: parent.right; anchors.rightMargin: 14
            y: 14
            wrapMode: Text.Wrap
            textFormat: Text.StyledText
            text: "<b>" + qsTr("Zirah’s calendars and contacts service isn’t answering.") + "</b><br>"
                  + qsTr("It starts with your session (zirah-pim). Mail keeps working; accounts show here as soon as it’s back.")
            color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }

    AccountsHero {
        visible: page.view === ""
        width: parent.width
        hue: page.hueColor
        accounts: page.remote
        mailCount: page.mailCount
        calendarCount: page.calendarCount
        peopleCount: page.peopleCount
        driveCount: Clouds.drives.length
        drives: Clouds.drives
        onWhere: page.show("where")
        onHow: page.show("how")
    }

    Flow {
        id: cards
        visible: page.view === ""
        width: parent.width
        spacing: 14
        readonly property real cardW: Math.floor((width - spacing) / 2)
        Repeater {
            model: page.accounts
            delegate: AccountCard {
                required property var modelData
                width: cards.cardW
                account: modelData
                now: page.now
                calendars: page.calendars
                books: page.books
                onPartToggled: (part, on) => page.setPart(modelData, part, on)
                onFixClicked: page.fix(modelData)
                onMenuClicked: (item) => page.openMenu(modelData, item)
            }
        }
        AccountCard {
            width: cards.cardW
            adding: true
            onAddClicked: addSheet.open = true
        }
    }

    Text {
        visible: page.view === ""
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("Mail, Calendar and Contacts share this list. Passwords and sign-ins stay in your keyring; nothing here goes to Zirah or anyone else.")
        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
    }

    // ---- the sheets ------------------------------------------------------------------------------
    AccountsAdd { id: addSheet; host: page.host; onPicked: (kind) => page.pick(kind) }
    AccountsSignIn { id: signSheet; host: page.host; onDone: (words) => { page.toast(words); page.reload() } }
    AccountsServer { id: serverSheet; host: page.host; onDone: (words) => { page.toast(words); page.reload() }; onBack: { serverSheet.open = false; addSheet.open = true } }
    AccountsSmall { id: smallSheet; host: page.host; country: page.country; onDone: (words) => { page.toast(words); page.reload() } }
    AccountsFiles { id: filesSheet; host: page.host; onDone: (words) => { page.toast(words); page.reload() }; onBack: { filesSheet.open = false; addSheet.open = true } }

    // Deep links (Control Panel --page accounts/add, …/google, …/server, …/webcal…): Mail's
    // Add account and the apps' "Add an account" open the right sheet here
    function openLink(what) {
        if (what === "add") addSheet.open = true
        else if (what === "google" || what === "microsoft") signSheet.openFor(what, null, ["mail", "calendar", "contacts"])
        else if (what === "server" || what === "nextcloud" || what === "icloud" || what === "fastmail")
            serverSheet.openFor(what === "server" ? "nextcloud" : what)
        else if (what === "webcal" || what === "holidays" || what === "local") smallSheet.openFor(what, null)
        else if (what === "dropbox" || what === "webdav" || what === "files") filesSheet.openFor(what === "files" ? "nextcloud" : what, null)
        else if (what === "icloud-drive") filesSheet.openFor("icloud", null)
    }
    onHostChanged: if (host && host.subPage) linkTimer.restart()
    Connections {
        target: page.host || null
        function onSubPageChanged() { if (page.host.subPage) linkTimer.restart() }
    }
    Timer { id: linkTimer; interval: 300; onTriggered: if (page.host) page.openLink(page.host.subPage) }
}
