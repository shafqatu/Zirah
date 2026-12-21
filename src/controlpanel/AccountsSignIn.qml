import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "AccountsParts.js" as P

// Signing in with Google or Microsoft (the board "Accounts", step "Google"):
// 1 what to use, ticked; 2 the provider's own page, in Firefox, asking for
// just that; 3 back in Zirah, where the tokens go. Until Zirah has its own
// registration with them (/etc/zirah/mail-oauth.conf), it says so plainly
// and opens nothing (AccountSignIn).
NetSheet {
    id: sheet
    cardWidth: 960
    property string kind: "google"
    property var account: null           // signing in again to this one
    property var ticked: ({ mail: true, calendar: true, contacts: true })
    property string error: ""
    signal done(string words)
    readonly property bool google: kind === "google"
    readonly property string who: google ? "Google" : "Microsoft"
    readonly property var ready: AccountSignIn.provider(kind)
    readonly property bool configured: ready.configured === true
    readonly property var chosen: ["mail", "calendar", "contacts"].filter((p) => ticked[p])
    readonly property var warnHue: Paint.hue("#D97706", t, c)

    function openFor(k, acc, parts, email) {
        kind = k
        account = acc
        const tick = { mail: false, calendar: false, contacts: false }
        for (const p of (parts || [])) tick[p] = true
        ticked = tick
        error = ""
        addressField.text = acc ? (acc.email || "") : (email || "")
        open = true
    }
    function toggle(p) { const x = Object.assign({}, ticked); x[p] = !x[p]; ticked = x }
    function go() {
        error = ""
        const why = AccountSignIn.start(kind, addressField.text.trim(), chosen, account ? account.id : "")
        if (why) error = why
    }
    onClosing: if (AccountSignIn.busy) AccountSignIn.cancel()
    Connections {
        target: AccountSignIn
        function onFinished(ok, words, id) {
            if (!sheet.open) return
            if (ok) { sheet.open = false; sheet.done(words) }
            else sheet.error = words || qsTr("Signing in stopped. Nothing was kept.")
        }
    }

    // ---- the head
    Row {
        width: parent.width
        spacing: 12
        NetIconBox { width: 38; hue: sheet.google ? "#2563EB" : "#7C3AED"; path: sheet.google ? P.icon.globe : P.icon.briefcase }
        Column {
            width: parent.width - 50
            anchors.verticalCenter: parent.verticalCenter
            spacing: 2
            Text {
                text: sheet.account ? qsTr("Sign in to %1 again").arg(sheet.who) : qsTr("Sign in with %1").arg(sheet.who)
                color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Text {
                width: parent.width
                wrapMode: Text.Wrap
                text: qsTr("%1’s own page opens in Firefox. Zirah never sees your password.").arg(sheet.who)
                color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
    }
    Row {
        spacing: 10
        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Your address"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
        DialogField {
            id: addressField
            width: 300
            enabled: sheet.account === null
            placeholder: sheet.google ? "alex@gmail.com" : "alex@outlook.com"
            name: qsTr("Your address")
            onAccepted: if (sheet.configured) sheet.go()
        }
    }

    // ---- the three steps
    Row {
        id: steps
        width: parent.width
        spacing: 14
        readonly property real colW: Math.floor((width - 2 * spacing) / 3)

        // 1 · What to use
        Column {
            width: steps.colW
            spacing: 8
            Text { text: qsTr("1 · WHAT TO USE"); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6 }
            Repeater {
                model: [
                    { id: "mail", title: qsTr("Mail"), text: sheet.google ? qsTr("Read, send and delete your mail. Gmail’s IMAP takes only Google’s widest mail permission.")
                                                                         : qsTr("Read, send and delete your mail, over Outlook’s IMAP and SMTP.") },
                    { id: "calendar", title: qsTr("Calendar"), text: qsTr("See and change your calendars and answer invitations.") },
                    { id: "contacts", title: qsTr("Contacts"), text: qsTr("See and change your contacts.") }
                ]
                delegate: Rectangle {
                    id: pick
                    required property var modelData
                    readonly property bool on: sheet.ticked[modelData.id] === true
                    width: parent.width
                    height: pickText.implicitHeight + 20
                    radius: sheet.c.radius
                    color: on ? (sheet.c.mono ? sheet.c.bg : Paint.alpha(sheet.c.accent, sheet.t.dark ? 0.16 : 0.07)) : "transparent"
                    border.width: on ? (sheet.c.mono ? 2 : 1.5) : 1
                    border.color: on ? (sheet.c.mono ? sheet.c.text : Paint.alpha(sheet.c.accent, 0.6)) : sheet.c.divider
                    Rectangle {
                        id: box
                        x: 10; y: 11
                        width: 18; height: 18
                        radius: sheet.c.square ? 0 : 4
                        color: pick.on ? (sheet.c.mono ? sheet.c.text : sheet.c.accent) : "transparent"
                        border.width: pick.on && !sheet.c.mono ? 0 : 1.5
                        border.color: sheet.c.mono ? sheet.c.text : sheet.c.muted
                        PathIcon { anchors.centerIn: parent; visible: pick.on; size: 14; lineWidth: 3; color: sheet.c.mono ? sheet.c.bg : "#FFFFFF"; path: P.icon.check }
                    }
                    Column {
                        id: pickText
                        anchors.left: box.right; anchors.leftMargin: 10; anchors.right: parent.right; anchors.rightMargin: 10
                        y: 10
                        spacing: 2
                        Text { text: pick.modelData.title; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: pick.modelData.text; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    MouseArea {
                        anchors.fill: parent
                        enabled: !AccountSignIn.busy
                        cursorShape: Qt.PointingHandCursor
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: pick.modelData.title
                        Accessible.checked: pick.on
                        onClicked: sheet.toggle(pick.modelData.id)
                    }
                }
            }
        }

        // 2 · The provider's page, as it will look (drawn, not fetched)
        Column {
            width: steps.colW
            spacing: 8
            Text { text: qsTr("2 · %1 ASKS YOU, IN FIREFOX").arg(sheet.who.toUpperCase()); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6 }
            Rectangle {
                width: parent.width
                height: web.implicitHeight + 34
                radius: sheet.c.square ? 0 : 10
                color: "#FFFFFF"
                border.width: 1
                border.color: sheet.c.mono ? "#000000" : "#D1D5DB"
                clip: true
                Rectangle {
                    width: parent.width; height: 24
                    color: sheet.c.mono ? "#FFFFFF" : "#F3F4F6"
                    border.width: sheet.c.mono ? 1 : 0; border.color: "#000000"
                    Row {
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.4; color: "#6B7280"; path: P.icon.lock }
                        Text { text: sheet.google ? "accounts.google.com" : "login.microsoftonline.com"; color: "#4B5563"; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                }
                Column {
                    id: web
                    x: 14; y: 34
                    width: parent.width - 28
                    spacing: 8
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Zirah wants access to your %1 Account").arg(sheet.who); color: "#1F2937"; font.family: sheet.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                    Text { text: addressField.text || (sheet.google ? "alex@gmail.com" : "alex@outlook.com"); color: "#6B7280"; font.family: sheet.t.font; font.pixelSize: 11 }
                    Repeater {
                        model: [["mail", sheet.google ? qsTr("Read, compose, send and delete your Gmail mail") : qsTr("Read and send your Outlook mail")],
                                ["calendar", qsTr("See, edit, share and delete your calendars")],
                                ["contacts", qsTr("See, edit and delete your contacts")]]
                        delegate: Row {
                            required property var modelData
                            spacing: 7
                            opacity: sheet.ticked[modelData[0]] ? 1 : 0.3
                            Rectangle {
                                anchors.verticalCenter: parent.verticalCenter
                                width: 12; height: 12; radius: 2
                                color: "transparent"; border.width: 1.5; border.color: sheet.c.mono ? "#000000" : "#9CA3AF"
                            }
                            Text { width: web.width - 19; wrapMode: Text.Wrap; text: modelData[1]; color: "#374151"; font.family: sheet.t.font; font.pixelSize: 11 }
                        }
                    }
                    Row {
                        anchors.right: parent.right
                        spacing: 8
                        Rectangle { width: 56; height: 24; radius: 4; color: "transparent"; border.width: 1; border.color: "#D1D5DB"; Text { anchors.centerIn: parent; text: qsTr("Cancel"); color: "#374151"; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5) } }
                        Rectangle { width: 66; height: 24; radius: 4; color: sheet.c.mono ? "#000000" : "#374151"; Text { anchors.centerIn: parent; text: qsTr("Continue"); color: "#FFFFFF"; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5) } }
                    }
                }
            }
        }

        // 3 · Back to Zirah
        Column {
            width: steps.colW
            spacing: 8
            Text { text: qsTr("3 · BACK TO ZIRAH"); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6 }
            Repeater {
                model: [
                    { title: qsTr("Kept in your keyring"), text: qsTr("%1’s tokens, sealed with your login password. Never your %1 password.").arg(sheet.who), hue: "#6366F1", d: P.icon.lock },
                    { title: qsTr("Asked once more, later"), text: qsTr("Turning on a part you left off asks %1 for just that part.").arg(sheet.who), hue: "#0EA5E9", d: P.icon.refresh },
                    { title: qsTr("Take it back any time"), text: qsTr("Remove the account here, or at %1’s security page.").arg(sheet.who), hue: "#DC2626", d: P.icon.undo }
                ]
                delegate: Rectangle {
                    required property var modelData
                    width: parent.width
                    height: Math.max(52, afterText.implicitHeight + 18)
                    radius: sheet.c.radius
                    color: sheet.c.card
                    border.width: 1; border.color: sheet.c.cardBorder
                    NetIconBox { id: afterBox; x: 10; y: 10; width: 28; hue: modelData.hue; path: modelData.d }
                    Column {
                        id: afterText
                        anchors.left: afterBox.right; anchors.leftMargin: 10; anchors.right: parent.right; anchors.rightMargin: 10
                        y: 9
                        spacing: 1
                        Text { text: modelData.title; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.text; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
        }
    }

    // ---- before release, or what went wrong
    Rectangle {
        visible: !sheet.configured || sheet.error !== "" || (!sheet.google && sheet.ticked.mail && (sheet.ticked.calendar || sheet.ticked.contacts))
        width: parent.width
        height: noteText.implicitHeight + 20
        radius: sheet.c.radius
        color: sheet.c.mono ? sheet.c.bg : sheet.warnHue.wash
        border.width: 1
        border.color: sheet.c.mono ? sheet.c.text : sheet.warnHue.border
        PathIcon { id: noteIcon; x: 12; y: 11; size: 16; lineWidth: 2; color: sheet.c.mono ? sheet.c.text : sheet.warnHue.ink; path: P.icon.warn }
        Text {
            id: noteText
            anchors.left: noteIcon.right; anchors.leftMargin: 10; anchors.right: parent.right; anchors.rightMargin: 12
            y: 10
            wrapMode: Text.Wrap
            textFormat: Text.StyledText
            color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
            text: sheet.error !== "" ? sheet.error
                  : !sheet.configured ? "<b>" + qsTr("Before release:") + "</b> " + (sheet.ready.why || "")
                    + (sheet.google ? " " + qsTr("Calendar and contacts add Google’s “sensitive” permissions (a review of Zirah’s app). Unlike mail, there is no app-password way round: Google’s calendar and contacts servers take only this sign-in.") : "")
                  : qsTr("Microsoft keeps Outlook mail and calendars behind different doors, so this is two short sign-ins, one after the other.")
        }
    }

    // ---- going on, and the buttons
    Item {
        width: parent.width
        height: goButton.height
        Text {
            anchors.left: parent.left; anchors.right: buttons.left; anchors.rightMargin: 12
            anchors.verticalCenter: parent.verticalCenter
            visible: AccountSignIn.busy
            wrapMode: Text.Wrap
            text: AccountSignIn.step === "saving" ? qsTr("Keeping the sign-in in your keyring…")
                  : AccountSignIn.rounds > 1 ? qsTr("Waiting for %1’s page in Firefox (sign-in %2 of %3)…").arg(sheet.who).arg(AccountSignIn.round + 1).arg(AccountSignIn.rounds)
                  : qsTr("Waiting for %1’s page in Firefox…").arg(sheet.who)
            color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            id: buttons
            anchors.right: parent.right
            spacing: 8
            DialogButton { text: AccountSignIn.busy ? qsTr("Stop") : qsTr("Cancel"); onClicked: AccountSignIn.busy ? AccountSignIn.cancel() : sheet.close() }
            DialogButton {
                id: goButton
                primary: true
                enabled: sheet.configured && sheet.chosen.length > 0 && !AccountSignIn.busy
                text: qsTr("Continue in Firefox")
                onClicked: sheet.go()
            }
        }
    }
}
