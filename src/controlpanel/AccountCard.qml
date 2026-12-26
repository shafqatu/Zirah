import QtQuick
import Zirah.Ui
import "Paint.js" as Paint
import "AccountsParts.js" as P
import Zirah.Clouds

// One account on Control Panel › Accounts: who it is, whether it's in step,
// a switch for each part (Mail, Calendar, Contacts; a part the account can't
// bring is shown faded), how much it holds, and what to do when it needs you.
// `adding`: the dashed "Add an account" card at the end.
Rectangle {
    id: card
    property var account: ({})
    property bool adding: false
    property real now: Date.now() / 1000
    property var calendars: []
    property var books: []
    // The account's cloud drive in Files (zirah-clouds, src/clouds), or null
    readonly property var drive: { Clouds.state; for (const d of Clouds.drives) if (d.account === a.id) return d; return null }
    readonly property var filesInfo: ({ possible: P.hasFiles(a.kind), on: drive ? drive.on === true : false })
    signal partToggled(string part, bool on)
    signal fixClicked()
    signal menuClicked(Item item)
    signal addClicked()
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var a: account || ({})
    readonly property bool local: a.id === "local"
    readonly property bool needs: a.status === "needs" || a.status === "error"
    readonly property var k: adding ? P.kind("caldav") : P.kind(a.kind)
    readonly property var warnHue: Paint.hue("#D97706", t, c)

    height: Math.max(adding ? 0 : 150, col.implicitHeight + 28)
    radius: c.radius + 2
    color: adding ? "transparent" : needs ? (c.mono ? c.bg : warnHue.wash) : c.card
    border.width: c.mono && needs ? 2 : 1
    border.color: needs ? (c.mono ? c.text : warnHue.border) : adding ? (c.mono ? c.text : Paint.alpha(c.text, 0.25)) : c.cardBorder

    // What it says under the switches
    function countsLine() {
        if (adding) return ""
        const bits = []
        if (local) {
            const names = card.calendars.filter((x) => x.group === "local").map((x) => x.name)
            bits.push(P.andList(names) || qsTr("No calendars"))
            const people = card.books.filter((b) => b.group === "local").reduce((n, b) => n + (b.count || 0), 0)
            bits.push(P.plural(people, qsTr("person"), qsTr("people")))
            return bits.join(" · ")
        }
        const has = []
        if (a.calendar && a.calendar.on) has.push(P.plural(a.calendar.count || 0, qsTr("calendar"), qsTr("calendars")))
        if (a.contacts && a.contacts.on) has.push(P.plural(a.contacts.count || 0, qsTr("person"), qsTr("people")))
        if (a.mail && !a.mail.possible && a.kind !== "webcal") bits.push(qsTr("No mail on this server"))
        else if (a.mail && a.mail.present && !has.length) bits.push(a.mail.on ? qsTr("Mail only") : qsTr("Turned off"))
        if (has.length) bits.push(has.join(", "))
        // Its drive in Files: "Google Drive in Files · 12.4 of 15 GB · 2 folders kept here"
        if (drive && drive.on) {
            const q = drive.quota || {}
            const kept = (drive.kept || []).length
            let line = qsTr("%1 in Files").arg(drive.name)
            if (q.total > 0) line += " · " + qsTr("%1 of %2").arg(Clouds.sizeText(q.used || 0)).arg(Clouds.sizeText(q.total))
            if (kept) line += " · " + (kept === 1 ? qsTr("1 folder kept here") : qsTr("%1 folders kept here").arg(kept))
            if (drive.experimental) line += " · " + qsTr("experimental")
            bits.push(line)
        }
        if (a.status === "syncing") bits.push(qsTr("syncing now"))
        else if (a.synced && (has.length || a.kind === "webcal")) bits.push(qsTr("synced %1").arg(P.ago(a.synced)))
        return bits.join(" · ")
    }
    function kindLine() {
        if (adding) return qsTr("Google, Microsoft, iCloud, Fastmail, your server…")
        const kind = a.kind
        if (kind === "local") return qsTr("No account · never synced · in Backup")
        if (kind === "google") return qsTr("Google · signed in on Google’s page")
        if (kind === "microsoft") return qsTr("Microsoft 365 · signed in on Microsoft’s page")
        if (kind === "icloud") return qsTr("iCloud · app password")
        if (kind === "fastmail") return qsTr("Fastmail · app password")
        if (kind === "nextcloud" || kind === "caldav")
            return (kind === "nextcloud" ? qsTr("Nextcloud") : qsTr("Your server")) + ((a.username || (a.dav || {}).username) ? " · " + qsTr("user %1").arg(a.username || a.dav.username) : "") + " · " + qsTr("app password")
        if (kind === "webcal") return qsTr("A calendar from a link · read-only")
        // Files-only accounts (cloud drives, src/clouds)
        if (kind === "dropbox") return qsTr("Dropbox · signed in on Dropbox’s page")
        if (kind === "webdav") {
            const user = (a.dav || {}).username || ""
            return qsTr("WebDAV · Files only") + (user ? " · " + qsTr("user %1").arg(user) : "")
        }
        return qsTr("Mail only · set up in Mail")
    }
    function statusPill() {
        if (adding) return ["", ""]
        if (local) return [qsTr("Here only"), ""]
        // An account with only its drive in use: the drive's state
        const onlyFiles = !(a.mail && a.mail.present && a.mail.on) && !(a.calendar && a.calendar.on) && !(a.contacts && a.contacts.on)
        if (drive && (onlyFiles || a.kind === "dropbox" || a.kind === "webdav"))
            return ({ ok: [qsTr("In sync"), "ok"], syncing: [qsTr("Syncing…"), "info"], needs: [qsTr("Needs you"), "warn"], error: [qsTr("Needs you"), "warn"],
                      offline: [qsTr("Offline"), ""], off: [qsTr("Turned off"), ""] })[drive.status] || [qsTr("Opening…"), ""]
        return ({ ok: [qsTr("In sync"), "ok"], syncing: [qsTr("Syncing…"), "info"], needs: [qsTr("Needs you"), "warn"],
                  error: [qsTr("Didn’t sync"), "bad"], idle: [qsTr("Waiting"), ""] })[a.status] || [qsTr("Mail only"), ""]
    }

    Column {
        id: col
        x: 16; y: 14
        width: parent.width - 32
        spacing: 12

        // Who it is
        Item {
            width: parent.width
            height: Math.max(38, names.implicitHeight)
            NetIconBox {
                id: kindBox
                anchors.verticalCenter: parent.verticalCenter
                width: 36
                hue: card.adding ? card.c.accent : card.k.hue
                path: card.adding ? P.icon.plus : card.k.d
            }
            Column {
                id: names
                anchors.left: kindBox.right; anchors.leftMargin: 12
                anchors.right: tools.left; anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width
                    text: card.adding ? qsTr("Add an account") : card.local ? qsTr("On this computer") : P.accountTitle(card.a, card.drive)
                    elide: Text.ElideMiddle
                    color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    text: card.kindLine()
                    elide: Text.ElideRight
                    color: card.c.muted; font.family: card.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Row {
                id: tools
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                NetPill {
                    visible: !card.adding && text !== ""
                    anchors.verticalCenter: parent.verticalCenter
                    text: card.statusPill()[0]
                    tone: card.statusPill()[1]
                }
                Rectangle {
                    id: moreButton
                    visible: !card.adding
                    width: 28; height: 26
                    radius: card.c.square ? 0 : 6
                    color: moreMouse.containsMouse ? card.c.hover : "transparent"
                    PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 3; color: card.c.text; path: P.icon.more }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("More for %1").arg(card.a.email || card.a.label || "")
                    MouseArea { id: moreMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: card.menuClicked(moreButton) }
                    HoverTip { target: moreButton; hovered: moreMouse.containsMouse; text: qsTr("More") }
                }
                Text {
                    visible: card.adding
                    text: "+"
                    color: card.c.muted; font.family: card.t.font; font.pixelSize: 22
                }
            }
        }

        // A switch for each part
        Row {
            visible: !card.adding
            width: parent.width
            spacing: 8
            Repeater {
                model: P.parts
                delegate: Rectangle {
                    id: part
                    required property var modelData
                    readonly property var info: modelData.id === "files" ? card.filesInfo : (card.a[modelData.id] || ({}))
                    readonly property bool isMail: modelData.id === "mail"
                    readonly property bool possible: isMail ? info.possible === true : info.possible !== false
                    readonly property bool present: isMail ? info.present === true : true
                    readonly property bool on: present && info.on === true
                    width: Math.floor((parent.width - 8 * (P.parts.length - 1)) / P.parts.length)
                    height: 32
                    radius: card.c.square ? 0 : 8
                    opacity: possible ? 1 : 0.45
                    color: on ? (card.c.mono ? card.c.bg : Paint.alpha(card.c.accent, card.t.dark ? 0.16 : 0.08)) : "transparent"
                    border.width: 1
                    border.color: on ? (card.c.mono ? card.c.text : Paint.alpha(card.c.accent, 0.3)) : card.c.divider
                    PathIcon { id: partIcon; x: 9; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2; color: card.c.text; path: part.modelData.d }
                    Text {
                        anchors.left: partIcon.right; anchors.leftMargin: 6
                        anchors.right: partSwitch.left; anchors.rightMargin: 4
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTranslate("Accounts", part.modelData.label)
                        elide: Text.ElideRight
                        color: card.c.text; font.family: card.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                    }
                    Toggle {
                        id: partSwitch
                        anchors.right: parent.right; anchors.rightMargin: 6
                        anchors.verticalCenter: parent.verticalCenter
                        scale: 0.86
                        checked: part.on
                        enabled: part.possible && !card.local
                        name: qsTr("%1 for %2").arg(part.modelData.label).arg(card.a.email || card.a.label || "")
                        onToggled: (v) => card.partToggled(part.modelData.id, v)
                    }
                }
            }
        }

        // How much it holds, or what's wrong
        Item {
            width: parent.width
            height: Math.max(note.implicitHeight, fixButton.visible ? fixButton.height : 0)
            Text {
                id: note
                anchors.left: parent.left
                anchors.right: fixButton.visible ? fixButton.left : parent.right
                anchors.rightMargin: fixButton.visible ? 10 : 0
                anchors.verticalCenter: parent.verticalCenter
                wrapMode: Text.Wrap
                text: card.adding ? qsTr("Mail, calendars and contacts: pick the service, then what to use.")
                      : card.needs && card.a.problem ? card.a.problem : card.countsLine()
                color: card.needs ? (card.c.mono ? card.c.text : card.warnHue.ink) : card.c.muted
                font.family: card.t.font; font.pixelSize: Theme.fs(12)
            }
            PushButton {
                id: fixButton
                visible: card.needs && !card.adding && card.a.kind !== "webcal"
                anchors.right: parent.right
                anchors.verticalCenter: parent.verticalCenter
                implicitHeight: 28; fontSize: 12
                text: card.a.kind === "google" || card.a.kind === "microsoft" ? qsTr("Sign in again…") : qsTr("Type the password…")
                onClicked: card.fixClicked()
            }
        }
    }

    MouseArea {
        id: addMouse
        visible: card.adding
        anchors.fill: parent
        hoverEnabled: true
        cursorShape: Qt.PointingHandCursor
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("Add an account")
        onClicked: card.addClicked()
    }
    Rectangle {
        visible: card.adding
        anchors.fill: parent
        radius: parent.radius
        color: card.c.hover
        opacity: addMouse.containsMouse ? 1 : 0
    }
}
