import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import Zirah.Clouds
import "Paint.js" as Paint
import "AccountsParts.js" as P

// Control Panel › Accounts' fourth part, Files: a cloud drive in Files for an
// account (the canvas board "Cloud drives in Accounts", v172). One sheet,
// three columns as Accounts' other sign-ins: 1 what Files will do, 2 what the
// service asks you (its own page, in Firefox), 3 what comes back.
//   google | microsoft | dropbox   the service's page in Firefox (PKCE; until
//                                  Zirah has its registrations it says so and
//                                  opens nothing)
//   nextcloud                      Login Flow v2: the server hands over an app
//                                  password made for Files
//   webdav                         any WebDAV server, with an app password
//   icloud                         iCloud Drive, experimental: the Apple ID
//                                  password and Apple's code, every 30 days
// The service behind it is zirah-clouds (src/clouds); tokens and passwords
// stay in the keyring.
NetSheet {
    id: sheet
    cardWidth: 960
    property string kind: "nextcloud"
    property var account: null
    property string flow: ""
    property string stage: ""          // "" | waiting (for the browser) | code (iCloud) | adding
    property string error: ""
    property bool sharedDrives: false
    property string codeHelp: ""
    signal done(string words)
    signal back()
    component Label: Text { color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; topPadding: 4 }
    component Small: Text { width: parent ? parent.width : 0; wrapMode: Text.Wrap; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
    component Step: Text { color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; font.letterSpacing: 0.4 }
    readonly property bool oauth: kind === "google" || kind === "microsoft" || kind === "dropbox"
    readonly property string who: kind === "google" ? "Google" : kind === "microsoft" ? "Microsoft" : kind === "dropbox" ? "Dropbox"
                                : kind === "icloud" ? "Apple" : kind === "nextcloud" ? qsTr("Your server") : qsTr("The server")
    readonly property string driveName: kind === "google" ? "Google Drive" : kind === "microsoft" ? "OneDrive" : kind === "dropbox" ? "Dropbox"
                                      : kind === "icloud" ? "iCloud Drive" : kind === "nextcloud" ? "Nextcloud" : (P.hostOf(serverField.text) || "nas.example.org")
    readonly property string hue: ({ google: "#16A34A", microsoft: "#2563EB", dropbox: "#4F46E5", nextcloud: "#0D9488", webdav: "#475569", icloud: "#0EA5E9" })[kind] || "#475569"
    readonly property string registration: oauth ? (((Clouds.state.registrations || {})[kind]) || "") : ""
    readonly property bool demo: AccountSignIn.demo()
    readonly property var warnHue: Paint.hue("#D97706", t, c)
    readonly property var okHue: Paint.hue("#16A34A", t, c)
    readonly property string server: P.hostOf(serverField.text) || "cloud.example.org"

    function openFor(k, acc) {
        kind = k
        account = acc || null
        flow = ""; stage = ""; error = ""; codeHelp = ""; sharedDrives = false
        serverField.text = acc && acc.dav ? (acc.dav.server || "") : ""
        userField.text = acc && acc.dav ? (acc.dav.username || "") : ""
        passwordField.text = ""; codeField.text = ""
        appleField.text = k === "icloud" && acc ? (acc.email || "") : ""
        open = true
        Clouds.wake()
        if (demo) showSample()
    }
    function showSample() {
        if (kind === "nextcloud") { serverField.text = "cloud.example.org"; stage = "waiting" }
        else if (kind === "webdav") { serverField.text = "https://nas.example.org/dav"; userField.text = "alex"; passwordField.text = "q7Kd-3xPa-Wm9e-Lr2T" }
        else if (kind === "icloud") { appleField.text = "alex@icloud.example"; stage = "code"; codeHelp = qsTr("Apple sent a six-digit code to your iPhone or Mac.") }
    }
    function finish(r) {
        stage = ""
        if (r.error) { error = r.error; return }
        open = false
        done(qsTr("%1 is in Files now: ~/Clouds/%2.").arg(sheet.driveName).arg(r.name || sheet.driveName))
    }
    function go() {
        error = ""
        if (demo) return
        if (oauth) {
            if (registration) { error = registration; return }
            stage = "waiting"
            Clouds.ask("oauthStart", { kind: kind, email: account ? account.email : "", account: account ? account.id : "", sharedDrives: sharedDrives }, (r) => {
                if (r.error) { stage = ""; error = r.error; return }
                flow = r.flow
            })
        } else if (kind === "nextcloud") {
            stage = "waiting"
            Clouds.ask("nextcloudStart", { server: serverField.text.trim(), account: account ? account.id : "" }, (r) => {
                if (r.error) { stage = ""; error = r.error; return }
                flow = r.flow
            })
        } else if (kind === "webdav") {
            stage = "adding"
            Clouds.ask("addWebdav", { kind: "webdav", url: serverField.text.trim(), user: userField.text.trim(), password: passwordField.text,
                                      account: account ? account.id : "" }, (r) => sheet.finish(r))
        } else if (kind === "icloud") {
            if (stage === "code") {
                stage = "adding"
                Clouds.ask("icloudCode", { flow: flow, code: codeField.text.trim() }, (r) => {
                    if (r.question) { stage = "code"; codeHelp = r.help || ""; error = qsTr("Apple asks again: type the newest code."); return }
                    sheet.finish(r)
                })
                return
            }
            stage = "adding"
            Clouds.ask("icloudStart", { appleId: appleField.text.trim(), password: passwordField.text, account: account ? account.id : "" }, (r) => {
                if (r.error) { stage = ""; error = r.error; return }
                if (r.question) { flow = r.flow; stage = "code"; codeHelp = r.help || ""; passwordField.text = ""; return }
                sheet.finish(r)
            })
        }
    }
    onClosing: if (flow && stage === "waiting") Clouds.ask("cancelSignIn", { flow: flow }, () => {})
    Connections {
        target: Clouds
        function onSignin(r) {
            if (!sheet.open || r.flow !== sheet.flow) return
            if (r.stage === "granted") { sheet.stage = "adding"; return }
            sheet.finish(r)
        }
    }

    // ---- the head
    Row {
        width: parent.width
        spacing: 12
        NetIconBox { width: 38; hue: sheet.hue; path: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z M9.5 16a2.2 2.2 0 0 1-.3-4.4 3.3 3.3 0 0 1 6.3.9 2 2 0 0 1 .2 3.5z" }
        Column {
            width: parent.width - 50
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Row {
                spacing: 8
                Text {
                    text: sheet.oauth && sheet.account ? qsTr("Turn on Files for %1").arg(sheet.account.email)
                        : sheet.kind === "nextcloud" ? qsTr("Add a Nextcloud or ownCloud server")
                        : sheet.kind === "webdav" ? qsTr("Add a WebDAV server")
                        : sheet.kind === "icloud" ? qsTr("Add iCloud Drive")
                        : qsTr("Sign in to %1").arg(sheet.driveName)
                    color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Rectangle {
                    visible: sheet.kind === "icloud"
                    anchors.verticalCenter: parent.verticalCenter
                    width: expText.implicitWidth + 14; height: expText.implicitHeight + 6
                    radius: sheet.c.chipRadius
                    color: sheet.c.mono ? sheet.c.bg : sheet.warnHue.wash
                    border.width: 1; border.color: sheet.c.mono ? sheet.c.text : sheet.warnHue.border
                    Text { id: expText; anchors.centerIn: parent; text: qsTr("Experimental"); color: sheet.c.mono ? sheet.c.text : sheet.warnHue.ink; font.family: sheet.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: sheet.kind === "dropbox" ? qsTr("Dropbox’s own page opens in Firefox. Zirah never sees your Dropbox password.")
                    : sheet.kind === "google" ? qsTr("Google asks once more, for Drive only. Docs, Sheets and Slides open in Firefox.")
                    : sheet.kind === "microsoft" ? qsTr("Microsoft asks once more, for OneDrive only.")
                    : sheet.kind === "nextcloud" ? qsTr("%1: its own sign-in page opens in Firefox, and the server hands Zirah a password just for this computer.").arg(sheet.server)
                    : sheet.kind === "webdav" ? qsTr("Synology, a NAS or a host’s storage: its address and an app password made there.")
                    : qsTr("Apple offers no door for other systems, so this uses rclone’s experimental iCloud Drive support.")
                color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }

    // ---- iCloud: said up front, before anything is typed
    Rectangle {
        visible: sheet.kind === "icloud"
        width: parent.width
        height: icloudCol.implicitHeight + 22
        radius: sheet.c.radius
        color: sheet.c.mono ? sheet.c.bg : sheet.warnHue.wash
        border.width: sheet.c.mono ? 2 : 1; border.color: sheet.c.mono ? sheet.c.text : sheet.warnHue.border
        Column {
            id: icloudCol
            x: 14; y: 11; width: parent.width - 28; spacing: 5
            Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Before you add it, honestly:"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Repeater {
                model: [qsTr("It needs your Apple ID’s own password (app passwords don’t work here) and Apple’s two-factor code."),
                        qsTr("Apple asks for both again every 30 days; Files tells you when."),
                        qsTr("Apple can change iCloud’s website at any time, and then syncing stops until rclone catches up. Keep a copy of anything important elsewhere."),
                        qsTr("No share links and no bin here: use icloud.com for those. The password goes to Apple only and stays in your keyring.")]
                delegate: Row {
                    required property var modelData
                    width: icloudCol.width; spacing: 8
                    Text { text: "•"; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                    Text { width: parent.width - 16; wrapMode: Text.Wrap; text: modelData; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
        }
    }

    Row {
        id: cols
        width: parent.width
        spacing: 16
        readonly property real colW: Math.floor((width - 32) / 3)

        // ---- 1: what Files will do / what you type
        Column {
            width: cols.colW
            spacing: 8
            Step { text: sheet.oauth ? qsTr("1 · WHAT FILES WILL DO") : sheet.kind === "nextcloud" ? qsTr("1 · YOUR SERVER") : sheet.kind === "icloud" ? qsTr("1 · YOUR APPLE ID") : qsTr("1 · THE SERVER") }
            Repeater {
                model: !sheet.oauth ? [] : sheet.kind === "dropbox"
                       ? [{ t: qsTr("Your files"), s: qsTr("See, add, change and delete files and folders in your Dropbox.") },
                          { t: qsTr("Sharing links"), s: qsTr("Make a link, and stop one. Only when you press Share a link.") },
                          { t: qsTr("Your name and space"), s: qsTr("Shown in Files’ sidebar, never sent anywhere else.") }]
                       : [{ t: sheet.kind === "google" ? qsTr("My Drive") : qsTr("Your OneDrive"), s: qsTr("Everything in your drive. Nothing is fetched until you open or keep it.") },
                          { t: qsTr("Shared with me"), s: qsTr("Files others shared with you, in their own folder.") }]
                delegate: Rectangle {
                    required property var modelData
                    width: cols.colW; height: tick.implicitHeight + 18
                    radius: sheet.c.itemRadius
                    color: sheet.c.mono ? sheet.c.bg : Qt.rgba(Qt.color(sheet.c.accent).r, Qt.color(sheet.c.accent).g, Qt.color(sheet.c.accent).b, 0.07)
                    border.width: 1; border.color: sheet.c.mono ? sheet.c.text : Qt.rgba(Qt.color(sheet.c.accent).r, Qt.color(sheet.c.accent).g, Qt.color(sheet.c.accent).b, 0.4)
                    Column {
                        id: tick
                        x: 10; y: 9; width: parent.width - 20; spacing: 2
                        Text { text: "✓  " + modelData.t; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.s; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
            Row {
                visible: sheet.kind === "google"
                spacing: 8
                Toggle { name: qsTr("Shared drives (Workspace)"); checked: sheet.sharedDrives; onToggled: (on) => sheet.sharedDrives = on }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Shared drives (Workspace)"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
            }
            Label { visible: sheet.kind === "nextcloud" || sheet.kind === "webdav"; text: sheet.kind === "nextcloud" ? qsTr("Server address") : qsTr("WebDAV address") }
            DialogField {
                id: serverField
                visible: sheet.kind === "nextcloud" || sheet.kind === "webdav"
                width: parent.width
                placeholder: sheet.kind === "nextcloud" ? "cloud.example.org" : "https://nas.example.org/dav"
                name: qsTr("Server address")
                onAccepted: sheet.go()
            }
            Label { visible: sheet.kind === "webdav"; text: qsTr("User name") }
            DialogField { id: userField; visible: sheet.kind === "webdav"; width: parent.width; placeholder: "alex"; name: qsTr("User name") }
            Label { visible: sheet.kind === "icloud" && sheet.stage !== "code"; text: qsTr("Apple ID") }
            DialogField { id: appleField; visible: sheet.kind === "icloud" && sheet.stage !== "code"; width: parent.width; placeholder: "alex@icloud.example"; name: qsTr("Apple ID") }
            Label { visible: (sheet.kind === "webdav" || sheet.kind === "icloud") && sheet.stage !== "code"; text: sheet.kind === "icloud" ? qsTr("Apple ID password") : qsTr("App password") }
            DialogField {
                id: passwordField
                visible: (sheet.kind === "webdav" || sheet.kind === "icloud") && sheet.stage !== "code"
                width: parent.width
                secret: !sheet.demo
                mono: true
                name: qsTr("Password")
                onAccepted: sheet.go()
            }
            Label { visible: sheet.stage === "code"; text: qsTr("The code from your iPhone or Mac") }
            DialogField { id: codeField; visible: sheet.stage === "code"; width: parent.width; placeholder: "123 456"; mono: true; name: qsTr("Code"); onAccepted: sheet.go() }
            Small {
                visible: !sheet.oauth
                text: sheet.kind === "nextcloud" ? qsTr("Nextcloud 16 or newer, or ownCloud. Other WebDAV servers ask for an app password here instead.")
                    : sheet.kind === "webdav" ? qsTr("Make an app password on the server if it can; it works only for files, and you can take it back there.")
                    : sheet.stage === "code" ? sheet.codeHelp || qsTr("Apple sent a six-digit code to your trusted devices.")
                    : qsTr("Never an app-specific password: Apple accepts only the real one for iCloud Drive.")
            }
        }

        // ---- 2: the service asks you (its own page)
        Rectangle {
            width: cols.colW
            height: Math.max(220, browser.implicitHeight + 50)
            radius: sheet.c.radius
            color: sheet.c.mono ? sheet.c.bg : sheet.t.dark ? Qt.rgba(1, 1, 1, 0.04) : "#F8FAFC"
            border.width: 1; border.color: sheet.c.mono ? sheet.c.text : sheet.c.cardBorder
            Step { x: 12; y: 10; text: sheet.kind === "icloud" ? qsTr("2 · APPLE ASKS YOU") : sheet.kind === "webdav" ? qsTr("2 · THE SERVER CHECKS IT") : qsTr("2 · %1 ASKS YOU, IN FIREFOX").arg(sheet.who.toUpperCase()) }
            Rectangle {
                x: 12; y: 32; width: parent.width - 24; height: parent.height - 44
                radius: sheet.c.itemRadius
                color: sheet.c.mono ? sheet.c.bg : "#FFFFFF"
                border.width: 1; border.color: sheet.c.mono ? sheet.c.text : "#CBD5E1"
                Rectangle {
                    width: parent.width; height: 24; color: sheet.c.mono ? sheet.c.bg : "#E2E8F0"; radius: parent.radius
                    Text {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        text: sheet.kind === "google" ? "accounts.google.com" : sheet.kind === "microsoft" ? "login.microsoftonline.com"
                            : sheet.kind === "dropbox" ? "www.dropbox.com/oauth2/authorize" : sheet.kind === "icloud" ? qsTr("your iPhone or Mac")
                            : sheet.server + (sheet.kind === "nextcloud" ? "/login/v2/flow" : "")
                        color: "#475569"; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5)
                    }
                }
                Column {
                    id: browser
                    x: 14; y: 36; width: parent.width - 28; spacing: 8
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: sheet.kind === "nextcloud" || sheet.kind === "webdav" ? qsTr("Connect to your account") : sheet.kind === "icloud" ? qsTr("Allow sign-in?") : qsTr("Zirah Files would like to:")
                        color: "#0F172A"; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Repeater {
                        model: sheet.kind === "dropbox" ? [qsTr("View and edit the files and folders in your Dropbox"), qsTr("View and manage your Dropbox sharing settings and links"), qsTr("View your basic account information")]
                             : sheet.kind === "google" ? [qsTr("See, edit, create and delete all of your Google Drive files")]
                             : sheet.kind === "microsoft" ? [qsTr("Have full access to all files you can access"), qsTr("Maintain access to data you have given it access to")]
                             : sheet.kind === "nextcloud" ? [qsTr("Zirah Files on Alex’s computer is asking for access to your account."), qsTr("Revoke it any time in Settings › Security › Devices & sessions.")]
                             : sheet.kind === "icloud" ? [qsTr("An Apple ID is being used to sign in on a new device near %1.").arg("Austin"), qsTr("Allow, then type the six-digit code it shows.")]
                             : [qsTr("The server checks the name and app password Files sends; nothing opens in Firefox.")]
                        delegate: Text { required property var modelData; width: browser.width; wrapMode: Text.Wrap; text: "▢  " + modelData; color: "#334155"; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    Row {
                        visible: sheet.kind !== "webdav"
                        spacing: 8
                        Rectangle { width: 60; height: 24; radius: 12; color: "#E2E8F0"; Text { anchors.centerIn: parent; text: qsTr("Cancel"); color: "#0F172A"; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) } }
                        Rectangle { width: 84; height: 24; radius: 12; color: "#0F172A"; Text { anchors.centerIn: parent; text: sheet.kind === "nextcloud" ? qsTr("Grant access") : qsTr("Allow"); color: "#FFFFFF"; font.family: sheet.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold } }
                    }
                }
            }
        }

        // ---- 3: what comes back
        Column {
            width: cols.colW
            spacing: 8
            Step { text: qsTr("3 · WHAT COMES BACK") }
            Repeater {
                model: [
                    { t: sheet.oauth ? qsTr("Kept in your keyring") : sheet.kind === "nextcloud" ? qsTr("An app password") : qsTr("Kept in your keyring"),
                      s: sheet.oauth ? qsTr("%1’s keys, sealed with your login password.").arg(sheet.who)
                                     : sheet.kind === "nextcloud" ? qsTr("Made by the server for this computer only. Kept in your keyring.")
                                     : sheet.kind === "icloud" ? qsTr("Apple’s sign-in, for 30 days. Your password isn’t kept after that.") : qsTr("The app password, sealed with your login password.") },
                    { t: qsTr("In Files at once"), s: qsTr("~/Clouds/%1: folders appear as they are; nothing is fetched until you open or keep it.").arg(sheet.driveName) },
                    { t: qsTr("Take it back any time"), s: sheet.kind === "nextcloud" ? qsTr("Removing it here tells the server to forget the app password.")
                                                     : sheet.kind === "webdav" ? qsTr("Remove it here, or take the app password back on the server.")
                                                     : qsTr("Remove it here, or under %1’s connected apps.").arg(sheet.who) }
                ]
                delegate: Row {
                    required property var modelData
                    width: cols.colW; spacing: 10
                    NetIconBox { width: 26; hue: sheet.hue; path: P.icon.check }
                    Column {
                        width: parent.width - 36; spacing: 1
                        Text { text: modelData.t; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.s; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
        }
    }

    // ---- before release: no registration yet (registration holds the problem;
    // empty once Zirah's app is registered with the service)
    Rectangle {
        visible: sheet.oauth && sheet.registration !== ""
        width: parent.width
        height: regText.implicitHeight + 22
        radius: sheet.c.radius
        color: sheet.c.mono ? sheet.c.bg : sheet.warnHue.wash
        border.width: 1; border.color: sheet.c.mono ? sheet.c.text : sheet.warnHue.border
        Text {
            id: regText
            x: 14; y: 11; width: parent.width - 28; wrapMode: Text.Wrap
            textFormat: Text.StyledText
            text: "<b>" + qsTr("Before release:") + "</b> " + (sheet.kind === "dropbox"
                  ? qsTr("Zirah must register its own app with Dropbox. A new app links up to 500 people, and once 50 have linked it, Dropbox must approve it within two weeks.")
                  : sheet.kind === "google" ? qsTr("Full Drive access is one of Google’s “restricted” permissions; Zirah’s registration needs Google’s yearly review for it.")
                  : qsTr("Zirah’s registration with Microsoft needs Files.ReadWrite.All and publisher verification."))
                  + (sheet.registration ? "<br>" + sheet.registration : "")
            color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    Text {
        visible: sheet.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: sheet.error
        color: sheet.t.danger; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5)
    }

    Item {
        width: parent.width; height: goBtn.height
        Text {
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 330; wrapMode: Text.Wrap
            text: sheet.oauth ? qsTr("Sign-in uses PKCE: no secret is kept in Zirah.") : qsTr("Every sign-in happens on the service’s own page, or with an app password. Never your main password, except Apple’s.")
            color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
        }
        Row {
            anchors.right: parent.right
            spacing: 8
            PushButton { fontSize: 12.5; text: qsTr("Back"); onClicked: { sheet.open = false; sheet.back() } }
            PushButton {
                id: goBtn
                primary: true; fontSize: 12.5
                enabled: sheet.stage === "" || sheet.stage === "code"
                text: sheet.stage === "waiting" ? qsTr("Waiting for Firefox…") : sheet.stage === "adding" ? qsTr("Adding…")
                    : sheet.stage === "code" ? qsTr("Use this code")
                    : sheet.oauth || sheet.kind === "nextcloud" ? qsTr("Continue in Firefox") : qsTr("Add")
                onClicked: sheet.go()
            }
        }
    }
}
