import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import Zirah.Pim
import "Paint.js" as Paint
import "AccountsParts.js" as P

// A calendar and contacts server (the board "Accounts", step "Own server"):
// iCloud, Fastmail, Nextcloud or any CalDAV/CardDAV server, with an app
// password. Zirah asks the server where its calendars and address books are
// (zirah-pim's discover: .well-known, the principal, the home sets) and
// shows what it found, ticked. The certificate is checked like any site's;
// a home-made one shows its fingerprint and is trusted only when you say so.
NetSheet {
    id: sheet
    cardWidth: 960
    property string kind: "nextcloud"
    property bool finding: false
    property bool adding: false
    property var found: null              // the service's discover answer
    property var skip: ({})               // url → true for the unticked ones
    property string pin: ""               // a home-made certificate's SHA-256, once trusted
    property string error: ""
    signal done(string words)
    signal back()
    component Label: Text { color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; topPadding: 4 }
    readonly property bool fixedServer: kind === "icloud" || kind === "fastmail"
    readonly property string title: kind === "icloud" ? qsTr("iCloud") : kind === "fastmail" ? qsTr("Fastmail") : qsTr("A calendar and contacts server")
    readonly property var cert: found && found.certificateInfo ? found.certificateInfo : null
    readonly property bool untrusted: found !== null && (found.certificate || "") !== "" && pin === ""
    readonly property var collections: found && found.collections ? found.collections : []
    readonly property bool anyTicked: collections.some((x) => x.events !== false && !skip[x.url])
    readonly property var okHue: Paint.hue("#16A34A", t, c)
    readonly property var warnHue: Paint.hue("#D97706", t, c)
    readonly property string serverName: fixedServer ? (kind === "icloud" ? "icloud.com" : "fastmail.com") : P.hostOf(serverField.text)

    function openFor(k, sample) {
        kind = k
        found = null; skip = ({}); pin = ""; error = ""; finding = false; adding = false
        serverField.text = ""; userField.text = ""; passwordField.text = ""; emailField.text = ""
        open = true
        if (AccountSignIn.demo()) showSample()
    }
    // Pictures of the sheet (ZIRAH_ACCOUNTS_DEMO): the board's made-up server
    function showSample() {
        serverField.text = "cloud.example.org"; userField.text = "alex"; passwordField.text = "q7Kd-3xPa-Wm9e-Lr2T"
        found = { ok: true, scheduling: true, trustedByAuthority: true, principalEmail: "alex@cloud.example.org",
                  calendarHome: "https://cloud.example.org/remote.php/dav/calendars/alex/",
                  contactsHome: "https://cloud.example.org/remote.php/dav/addressbooks/users/alex/",
                  collections: [
                      { url: "f", kind: "calendar", name: "Family", description: qsTr("shared with Rose and Leo"), color: "#16A34A", events: true },
                      { url: "w", kind: "calendar", name: "Work shifts", description: qsTr("yours"), color: "#7C3AED", events: true },
                      { url: "t", kind: "calendar", name: "Tasks", description: "", color: "", events: false },
                      { url: "c", kind: "contacts", name: "Contacts", description: qsTr("12 people"), color: "#B45309" },
                      { url: "r", kind: "contacts", name: "Recently contacted", description: qsTr("Made by Nextcloud from mail you sent"), color: "" }] }
        skip = ({ r: true })
    }
    // Nextcloud or any server: first as typed (with .well-known), then at Nextcloud's own path
    function find(attempt) {
        error = ""
        finding = true
        found = null
        const asKind = kind === "nextcloud" ? (attempt === 1 ? "nextcloud" : "caldav") : kind
        const req = { kind: asKind, server: serverField.text.trim(), username: userField.text.trim() || emailField.text.trim(),
                      email: emailField.text.trim(), password: passwordField.text, pin: pin }
        Pim.ask("discover", req, (r) => {
            if (r.error && !r.certificate && kind === "nextcloud" && attempt !== 1 && !/401|password/i.test(r.error)) { sheet.find(1); return }
            sheet.finding = false
            if (r.error && !r.certificate) { sheet.error = r.error; return }
            sheet.found = r
            // Nextcloud makes "Recently contacted" by itself: left out unless ticked
            const s = {}
            for (const x of (r.collections || [])) if (/recently contacted/i.test(x.name || "")) s[x.url] = true
            sheet.skip = s
        })
    }
    function trust() {
        if (!found || !found.certificate) return
        pin = found.certificate
        find()
    }
    function add() {
        if (!found || untrusted) return
        adding = true
        error = ""
        const skipped = collections.filter((x) => skip[x.url] || x.events === false).map((x) => x.url)
        const req = { kind: kind === "nextcloud" && !/remote\.php/.test(String(found.calendarHome || "") + String(found.contactsHome || "")) ? "caldav" : kind,
                      email: emailField.text.trim() || found.principalEmail || (userField.text.trim() + "@" + serverName),
                      server: fixedServer ? "" : serverField.text.trim(), username: userField.text.trim() || emailField.text.trim(),
                      password: passwordField.text, pin: pin, calendarHome: found.calendarHome || "", contactsHome: found.contactsHome || "",
                      scheduling: found.scheduling === true, principalEmail: found.principalEmail || "", skip: skipped,
                      calendar: collections.some((x) => x.kind === "calendar" && x.events !== false && !skip[x.url]),
                      contacts: collections.some((x) => x.kind === "contacts" && !skip[x.url]) }
        if (AccountSignIn.demo()) { adding = false; return }
        Pim.ask("addAccount", req, (r) => {
            sheet.adding = false
            if (r.error) { sheet.error = r.error; return }
            sheet.open = false
            sheet.done(qsTr("%1 is added. Its calendars and contacts are coming in.").arg(sheet.serverName))
        })
    }

    // ---- the head
    Row {
        width: parent.width
        spacing: 12
        NetIconBox { width: 38; hue: sheet.kind === "icloud" ? "#64748B" : sheet.kind === "fastmail" ? "#0EA5E9" : "#16A34A"; path: sheet.kind === "fastmail" ? P.icon.mail : P.icon.cloud }
        Column {
            width: parent.width - 50
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text { text: sheet.title; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: sheet.kind === "icloud" ? qsTr("Apple’s calendars and contacts (CalDAV and CardDAV), with an app password made at Apple")
                      : sheet.kind === "fastmail" ? qsTr("Fastmail’s calendars and contacts (CalDAV and CardDAV), with an app password made at Fastmail")
                      : qsTr("Nextcloud, Radicale, or any CalDAV and CardDAV server")
                color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }

    Row {
        id: halves
        width: parent.width
        spacing: 18
        readonly property real leftW: Math.floor(width * 0.42)

        // ---- what you type
        Column {
            width: halves.leftW
            spacing: 6
            Label { visible: !sheet.fixedServer; text: qsTr("Server") }
            DialogField {
                id: serverField
                visible: !sheet.fixedServer
                width: parent.width
                placeholder: "cloud.example.org"
                name: qsTr("Server")
                onEdited: sheet.found = null
            }
            Label { visible: sheet.fixedServer; text: qsTr("Your address") }
            DialogField {
                id: emailField
                visible: sheet.fixedServer
                width: parent.width
                placeholder: sheet.kind === "icloud" ? "alex@icloud.com" : "alex@fastmail.com"
                name: qsTr("Your address")
                onEdited: sheet.found = null
            }
            Label { visible: !sheet.fixedServer; text: qsTr("User name") }
            DialogField {
                id: userField
                visible: !sheet.fixedServer
                width: parent.width
                placeholder: "alex"
                name: qsTr("User name")
                onEdited: sheet.found = null
            }
            Label { text: qsTr("App password") }
            DialogField {
                id: passwordField
                width: parent.width
                secret: !AccountSignIn.demo()
                mono: true
                name: qsTr("App password")
                onEdited: sheet.found = null
                onAccepted: sheet.find()
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: sheet.kind === "icloud" ? qsTr("Make one at account.apple.com: Sign-In and Security › App-Specific Passwords. Never your Apple Account password.")
                      : sheet.kind === "fastmail" ? qsTr("Make one in Fastmail: Settings › Privacy & Security › App passwords, for calendars and contacts.")
                      : qsTr("Make one in Nextcloud: Settings › Security › Devices & sessions. It works only for calendars and contacts, and you can turn it off there.")
                color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
            }
            DialogButton {
                text: sheet.finding ? qsTr("Asking the server…") : qsTr("Find calendars and contacts")
                enabled: !sheet.finding && passwordField.text !== "" && (sheet.fixedServer ? emailField.text.trim() !== "" : serverField.text.trim() !== "")
                onClicked: sheet.find()
            }

            // The certificate: proved, or home-made with its fingerprint
            Rectangle {
                id: certBox
                visible: sheet.found !== null
                width: parent.width
                height: certCol.implicitHeight + 20
                radius: sheet.c.radius
                readonly property bool good: sheet.found !== null && (sheet.found.trustedByAuthority === true && !sheet.found.certificate)
                color: sheet.c.mono ? sheet.c.bg : (good || sheet.pin !== "" ? sheet.okHue.wash : sheet.warnHue.wash)
                border.width: 1
                border.color: sheet.c.mono ? sheet.c.text : (good || sheet.pin !== "" ? sheet.okHue.border : sheet.warnHue.border)
                PathIcon { id: certIcon; x: 12; y: 12; size: 18; lineWidth: 2; color: sheet.c.mono ? sheet.c.text : (certBox.good || sheet.pin !== "" ? sheet.okHue.ink : sheet.warnHue.ink); path: P.icon.shield }
                Column {
                    id: certCol
                    anchors.left: certIcon.right; anchors.leftMargin: 10; anchors.right: parent.right; anchors.rightMargin: 12
                    y: 10
                    spacing: 4
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: certBox.good ? qsTr("The server proved who it is") : sheet.pin !== "" ? qsTr("You trust this server’s own certificate") : qsTr("A home-made certificate")
                        color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: certBox.good
                              ? qsTr("Its certificate is from a known authority and names %1. A server with a home-made certificate shows its fingerprint first (Certificates).").arg(sheet.serverName)
                              : qsTr("No known authority vouches for %1. Trust it only if this is the fingerprint your server shows (ask whoever runs it).").arg(sheet.serverName)
                        color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                    Text {
                        visible: !certBox.good && sheet.cert !== null
                        width: parent.width; wrapMode: Text.WrapAnywhere
                        text: sheet.cert ? (qsTr("Names: %1").arg(sheet.cert.subject || "") + "\n" + qsTr("Until: %1").arg(sheet.cert.until || "")
                                            + "\n" + qsTr("SHA-256: %1").arg(String(sheet.cert.sha256 || sheet.found.certificate || "").replace(/(..)(?=.)/g, "$1:"))) : ""
                        color: sheet.c.text; font.family: sheet.t.monoFont; font.pixelSize: Theme.fs(10.5)
                    }
                    DialogButton {
                        visible: sheet.untrusted
                        text: qsTr("Trust this certificate")
                        onClicked: sheet.trust()
                    }
                }
            }
        }

        // ---- what the server has
        Column {
            width: parent.width - halves.leftW - halves.spacing
            spacing: 8
            Row {
                spacing: 6
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.4; color: sheet.found ? sheet.okHue.ink : sheet.c.muted; path: sheet.found ? P.icon.check : P.icon.refresh }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: sheet.found ? qsTr("Found by asking the server where they are") : qsTr("What the server has shows here, ticked")
                    color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
            }
            Text {
                visible: sheet.found !== null && (sheet.found.calendarHome || "") !== ""
                width: parent.width; elide: Text.ElideMiddle
                text: sheet.found ? "/.well-known/caldav → " + String(sheet.found.calendarHome || "").replace(/^https?:\/\/[^\/]+/, "") : ""
                color: sheet.c.muted; font.family: sheet.t.monoFont; font.pixelSize: Theme.fs(10.5)
            }
            Rectangle {
                width: parent.width
                height: Math.max(170, list.implicitHeight + 8)
                radius: sheet.c.radius
                color: sheet.c.card
                border.width: 1; border.color: sheet.c.cardBorder
                Text {
                    visible: sheet.found === null
                    anchors.centerIn: parent
                    width: parent.width - 40
                    horizontalAlignment: Text.AlignHCenter
                    wrapMode: Text.Wrap
                    text: sheet.finding ? qsTr("Asking %1…").arg(sheet.serverName) : qsTr("Type the server’s address, your user name and an app password, then Find. Zirah asks the server; nothing is added until you say so.")
                    color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                }
                Column {
                    id: list
                    x: 4; y: 4
                    width: parent.width - 8
                    Repeater {
                        model: sheet.collections
                        delegate: Item {
                            id: row
                            required property var modelData
                            required property int index
                            readonly property bool tasks: modelData.kind === "calendar" && modelData.events === false
                            readonly property bool on: !tasks && !sheet.skip[modelData.url]
                            width: list.width
                            height: 46
                            opacity: tasks ? 0.55 : 1
                            Rectangle { visible: row.index > 0; width: parent.width - 16; x: 8; height: 1; color: sheet.c.divider }
                            Rectangle {
                                id: tick
                                x: 10; anchors.verticalCenter: parent.verticalCenter
                                width: 18; height: 18
                                radius: sheet.c.square ? 0 : 4
                                color: row.on ? (sheet.c.mono ? sheet.c.text : sheet.c.accent) : "transparent"
                                border.width: row.on && !sheet.c.mono ? 0 : 1.5
                                border.color: sheet.c.mono ? sheet.c.text : sheet.c.muted
                                PathIcon { anchors.centerIn: parent; visible: row.on; size: 14; lineWidth: 3; color: sheet.c.mono ? sheet.c.bg : "#FFFFFF"; path: P.icon.check }
                            }
                            Rectangle {
                                id: dot
                                anchors.left: tick.right; anchors.leftMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                width: 10; height: 10; radius: sheet.c.square ? 0 : 5
                                visible: (row.modelData.color || "") !== ""
                                color: sheet.c.mono ? sheet.c.text : (row.modelData.color || "transparent")
                            }
                            Column {
                                anchors.left: dot.visible ? dot.right : tick.right; anchors.leftMargin: 10
                                anchors.right: kindText.left; anchors.rightMargin: 8
                                anchors.verticalCenter: parent.verticalCenter
                                Text { width: parent.width; elide: Text.ElideRight; text: row.modelData.name; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text {
                                    width: parent.width; elide: Text.ElideRight
                                    text: row.tasks ? qsTr("Tasks only: Zirah has no task list yet")
                                          : (row.modelData.kind === "calendar" ? qsTr("Calendar") : qsTr("Address book")) + (row.modelData.description ? " · " + row.modelData.description : "")
                                          + (row.modelData.readOnly ? " · " + qsTr("read-only") : "")
                                    color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                                }
                            }
                            Text {
                                id: kindText
                                anchors.right: parent.right; anchors.rightMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                text: row.tasks ? qsTr("tasks") : row.modelData.kind === "calendar" ? qsTr("calendar") : qsTr("address book")
                                color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5)
                            }
                            MouseArea {
                                anchors.fill: parent
                                enabled: !row.tasks
                                cursorShape: Qt.PointingHandCursor
                                Accessible.role: Accessible.CheckBox
                                Accessible.name: row.modelData.name
                                Accessible.checked: row.on
                                onClicked: { const s = Object.assign({}, sheet.skip); s[row.modelData.url] = row.on; sheet.skip = s }
                            }
                        }
                    }
                }
            }
            Text {
                visible: sheet.found !== null
                width: parent.width; wrapMode: Text.Wrap
                text: sheet.found && sheet.found.scheduling ? qsTr("This server sends invitations and answers itself (CalDAV scheduling), so Mail won’t send a second one.")
                                                            : qsTr("This server doesn’t send invitations itself: Mail sends them, and your answers, as e-mail.")
                color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
            }
        }
    }

    Text {
        visible: sheet.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: sheet.error
        color: sheet.c.mono ? sheet.c.text : sheet.warnHue.ink
        font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
    }

    Item {
        width: parent.width
        height: addButton.height
        Row {
            anchors.right: parent.right
            spacing: 8
            DialogButton { text: qsTr("Back"); onClicked: sheet.back() }
            DialogButton {
                id: addButton
                primary: true
                enabled: sheet.found !== null && !sheet.untrusted && sheet.collections.some((x) => !sheet.skip[x.url] && x.events !== false) && !sheet.adding
                text: sheet.adding ? qsTr("Adding…") : sheet.serverName ? qsTr("Add %1").arg(sheet.serverName) : qsTr("Add")
                onClicked: sheet.add()
            }
        }
    }
}
