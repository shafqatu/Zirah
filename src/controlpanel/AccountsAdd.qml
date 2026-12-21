import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "AccountsParts.js" as P
import Zirah.Clouds

// Add an account (the board "Accounts", step "Add"): the common services by
// name, any IMAP or CalDAV server, a calendar by link, calendars and contacts
// kept only here, and built-in holidays. Each tile says what it brings and
// how it signs in; Google and Microsoft say plainly that they wait for
// Zirah's registration with them (a pre-release item).
NetSheet {
    id: sheet
    cardWidth: 920
    signal picked(string kind)
    readonly property bool googleReady: AccountSignIn.provider("google").configured === true
    readonly property bool microsoftReady: AccountSignIn.provider("microsoft").configured === true
    readonly property string pre: qsTr("Before release: needs Zirah’s registration with this company")
    readonly property bool dropboxReady: ((Clouds.state.registrations || {}).dropbox || "x") === ""
    readonly property var tiles: [
        { kind: "google", title: qsTr("Google"), sub: qsTr("Gmail, Calendar, Contacts, Drive"), hue: "#2563EB", d: P.icon.globe, brings: ["mail", "calendar", "contacts", "files"],
          how: qsTr("Sign in on Google’s page, in Firefox"), howD: P.icon.browser, flag: googleReady ? "" : pre },
        { kind: "microsoft", title: qsTr("Microsoft"), sub: qsTr("Outlook.com, Microsoft 365, OneDrive"), hue: "#7C3AED", d: P.icon.briefcase, brings: ["mail", "calendar", "contacts", "files"],
          how: qsTr("Sign in on Microsoft’s page, in Firefox"), howD: P.icon.browser, flag: microsoftReady ? "" : pre },
        { kind: "icloud", title: qsTr("iCloud"), sub: qsTr("Apple’s mail, calendars, contacts"), hue: "#64748B", d: P.icon.cloud, brings: ["mail", "calendar", "contacts", "files"],
          how: qsTr("An app password made at Apple"), howD: P.icon.key, flag: qsTr("iCloud Drive in Files: experimental, add it from the card") },
        { kind: "fastmail", title: qsTr("Fastmail"), sub: qsTr("Mail, calendars, contacts"), hue: "#0EA5E9", d: P.icon.mail, brings: ["mail", "calendar", "contacts"],
          how: qsTr("An app password made at Fastmail"), howD: P.icon.key },
        { kind: "nextcloud", title: qsTr("Nextcloud or another server"), sub: qsTr("CalDAV, CardDAV and files"), hue: "#16A34A", d: P.icon.cloud, brings: ["calendar", "contacts", "files"],
          how: qsTr("The server’s address and an app password"), howD: P.icon.key },
        { kind: "dropbox", title: qsTr("Dropbox"), sub: qsTr("Your Dropbox, Basic to Business"), hue: "#4F46E5", d: P.icon.folder, brings: ["files"],
          how: qsTr("Dropbox’s page, in Firefox"), howD: P.icon.browser, flag: dropboxReady ? "" : pre },
        { kind: "webdav", title: qsTr("A WebDAV server"), sub: qsTr("Synology, a NAS, a host’s storage"), hue: "#475569", d: P.icon.folder, brings: ["files"],
          how: qsTr("Its address and an app password"), howD: P.icon.key },
        { kind: "mail", title: qsTr("Other mail"), sub: qsTr("Any IMAP and SMTP mail"), hue: "#0EA5E9", d: P.icon.mail, brings: ["mail"],
          how: qsTr("Your mail password or an app password, in Mail"), howD: P.icon.key },
        { kind: "webcal", title: qsTr("A calendar on the web"), sub: qsTr("Holidays, a school, a team"), hue: "#E11D48", d: P.icon.calendar, brings: ["calendar", "readonly"],
          how: qsTr("Its link (webcal or .ics), checked twice a day"), howD: P.icon.refresh },
        { kind: "local", title: qsTr("On this computer only"), sub: qsTr("No account, nothing synced"), hue: "#0F766E", d: P.icon.computer, brings: ["calendar", "contacts"],
          how: qsTr("Nothing to sign in to; kept in Backup"), howD: P.icon.lock },
        { kind: "holidays", title: qsTr("Holidays"), sub: qsTr("Public holidays, worked out here"), hue: "#D97706", d: P.icon.star, brings: ["calendar", "readonly"],
          how: qsTr("Built in: nothing goes online"), howD: P.icon.lock }
    ]
    readonly property var bringWords: ({ mail: [qsTr("Mail"), P.icon.mail], calendar: [qsTr("Calendar"), P.icon.calendar],
                                         contacts: [qsTr("Contacts"), P.icon.person], files: [qsTr("Files"), P.icon.folder], readonly: [qsTr("Read-only"), P.icon.hidden] })

    Text {
        text: qsTr("Add an account")
        color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading
    }
    Text {
        width: parent.width
        wrapMode: Text.Wrap
        text: qsTr("Each brings mail, calendars or contacts, or all three. You pick which after signing in.")
        color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(13)
    }

    Grid {
        id: grid
        width: parent.width
        columns: 3
        columnSpacing: 12; rowSpacing: 12
        readonly property real tileW: Math.floor((width - 2 * columnSpacing) / 3)
        Repeater {
            model: sheet.tiles
            delegate: Rectangle {
                id: tile
                required property var modelData
                readonly property var x_: modelData
                width: grid.tileW
                height: Math.max(118, tileCol.implicitHeight + 24)
                radius: sheet.c.radius
                color: tileMouse.containsMouse ? (sheet.c.mono ? sheet.c.bg : Paint.mix(sheet.c.card, sheet.c.accent, 0.06)) : sheet.c.card
                border.width: tileMouse.containsMouse && sheet.c.mono ? 2 : 1
                border.color: tileMouse.containsMouse && !sheet.c.mono ? Paint.alpha(sheet.c.accent, 0.5) : sheet.c.cardBorder
                Column {
                    id: tileCol
                    x: 12; y: 12
                    width: parent.width - 24
                    spacing: 7
                    Row {
                        spacing: 10
                        width: parent.width
                        NetIconBox { width: 32; hue: tile.x_.hue; path: tile.x_.d }
                        Column {
                            width: parent.width - 42
                            anchors.verticalCenter: parent.verticalCenter
                            Text { width: parent.width; text: tile.x_.title; elide: Text.ElideRight; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; text: tile.x_.sub; elide: Text.ElideRight; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                    }
                    Flow {
                        width: parent.width
                        spacing: 5
                        Repeater {
                            model: tile.x_.brings
                            delegate: Rectangle {
                                required property var modelData
                                width: bringRow.implicitWidth + 12; height: 20
                                radius: sheet.c.square ? 0 : 10
                                color: sheet.c.mono ? sheet.c.bg : Paint.alpha(sheet.c.text, sheet.t.dark ? 0.12 : 0.06)
                                border.width: sheet.c.mono ? 1 : 0
                                border.color: sheet.c.text
                                Row {
                                    id: bringRow
                                    anchors.centerIn: parent
                                    spacing: 4
                                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.2; color: sheet.c.text; path: sheet.bringWords[modelData][1] }
                                    Text { anchors.verticalCenter: parent.verticalCenter; text: sheet.bringWords[modelData][0]; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Medium }
                                }
                            }
                        }
                    }
                    Row {
                        width: parent.width
                        spacing: 6
                        PathIcon { id: howIcon; anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; color: sheet.c.muted; path: tile.x_.howD }
                        Text { width: parent.width - 19; text: tile.x_.how; wrapMode: Text.Wrap; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    Rectangle {
                        visible: tile.x_.flag !== undefined && tile.x_.flag !== ""
                        width: parent.width
                        height: flagText.implicitHeight + 10
                        radius: sheet.c.square ? 0 : 6
                        color: sheet.c.mono ? sheet.c.bg : Paint.alpha(sheet.c.warn, sheet.t.dark ? 0.18 : 0.12)
                        border.width: sheet.c.mono ? 1 : 0
                        border.color: sheet.c.text
                        Text {
                            id: flagText
                            x: 8; y: 5
                            width: parent.width - 16
                            wrapMode: Text.Wrap
                            text: tile.x_.flag || ""
                            color: sheet.c.mono ? sheet.c.text : Paint.hue("#D97706", sheet.t, sheet.c).ink
                            font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Medium
                        }
                    }
                }
                MouseArea {
                    id: tileMouse
                    anchors.fill: parent
                    hoverEnabled: true
                    cursorShape: Qt.PointingHandCursor
                    Accessible.role: Accessible.Button
                    Accessible.name: tile.x_.title + ": " + tile.x_.sub
                    onClicked: sheet.picked(tile.x_.kind)
                }
            }
        }
    }

    Item {
        width: parent.width
        height: cancelButton.height
        Text {
            anchors.left: parent.left; anchors.right: cancelButton.left; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            wrapMode: Text.Wrap
            text: qsTr("Mail’s accounts are here already: Mail, Calendar and Contacts now share one list.")
            color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
        }
        DialogButton { id: cancelButton; anchors.right: parent.right; text: qsTr("Cancel"); onClicked: sheet.close() }
    }
}
