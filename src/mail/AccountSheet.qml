import QtQuick
import Zirah.Ui
import Zirah.Mail
import "Icons.js" as Icons

// Adding an account: Google, Microsoft or any other provider. Signing in on
// the provider's own page where Zirah is registered; an app password for
// Gmail until then; servers for the rest, guessed from the address.
Item {
    id: sheet
    required property var host
    anchors.fill: parent
    visible: false
    z: 60
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    property string step: "choose"        // choose, google, microsoft, other
    property string problem: ""
    property bool working: false
    property bool serversTouched: false
    readonly property var info: step !== "choose" ? Mail.providerInfo(step) : ({})

    function openFor(provider) {
        problem = ""
        working = false
        serversTouched = false
        step = provider === "google" || provider === "microsoft" || provider === "other" ? provider : "choose"
        nameField.text = ""
        emailField.text = ""
        passwordField.text = ""
        imapHost.text = ""; imapPort.text = "993"; imapSec.current = "tls"
        smtpHost.text = ""; smtpPort.text = "465"; smtpSec.current = "tls"
        userField.text = ""
        visible = true
        if (step !== "choose") Qt.callLater(() => nameField.input.forceActiveFocus())
    }
    function close() {
        if (Mail.signingIn) Mail.cancelSignIn()
        visible = false
    }
    function guess() {
        if (serversTouched || step !== "other") return
        const g = Mail.guessServers(emailField.text)
        imapHost.text = g.imapHost; imapPort.text = String(g.imapPort); imapSec.current = g.imapSecurity
        smtpHost.text = g.smtpHost; smtpPort.text = String(g.smtpPort); smtpSec.current = g.smtpSecurity
    }
    function settings() {
        return { provider: step, name: nameField.text, email: emailField.text.trim(), username: userField.text.trim(),
                 imapHost: imapHost.text, imapPort: parseInt(imapPort.text) || 0, imapSecurity: imapSec.current,
                 smtpHost: smtpHost.text, smtpPort: parseInt(smtpPort.text) || 0, smtpSecurity: smtpSec.current }
    }
    function go() {
        problem = ""
        if (info.oauth) { Mail.signIn(settings()); return }
        working = true
        Mail.addAccount(settings(), passwordField.text)
    }

    Connections {
        target: Mail
        enabled: sheet.visible
        function onAccountResult(ok, text) {
            sheet.working = false
            if (ok) { sheet.visible = false; sheet.host.toast(text) }
            else sheet.problem = text
        }
    }

    Rectangle {
        anchors.fill: parent
        color: sheet.t.ovBg
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onClicked: if (!sheet.working && !Mail.signingIn) sheet.close() }
    }

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(sheet.step === "other" ? 500 : 420, parent.width - 40)
        height: Math.min(col.implicitHeight + 44, parent.height - 40)
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Add a mail account")
        Keys.onEscapePressed: sheet.close()
        MouseArea { anchors.fill: parent }

        Flickable {
            id: flick
            anchors.fill: parent
            anchors.margins: 22
            contentHeight: col.implicitHeight
            clip: true
            boundsBehavior: Flickable.StopAtBounds

            Column {
                id: col
                width: flick.width
                spacing: 12

                Text {
                    width: parent.width
                    text: sheet.step === "choose" ? qsTr("Add a mail account")
                          : sheet.step === "google" ? qsTr("Google") : sheet.step === "microsoft" ? qsTr("Microsoft") : qsTr("Other mail")
                    color: sheet.t.text
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width
                    text: sheet.step === "choose"
                          ? qsTr("Sign-in happens in a window from your mail provider where Zirah is registered with it. Mail gets permission to read and send your mail, never your password.")
                          : (sheet.info.note || "")
                    wrapMode: Text.Wrap
                    lineHeight: 1.2
                    color: sheet.t.muted
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                }

                // ---- the three kinds ----
                Repeater {
                    model: sheet.step === "choose" ? [
                        { id: "google", name: qsTr("Google"), note: qsTr("Gmail and Google Workspace"), letter: "G", bg: "#2563EB" },
                        { id: "microsoft", name: qsTr("Microsoft"), note: qsTr("Outlook.com, Hotmail and Microsoft 365"), letter: "M", bg: "#0F766E" },
                        { id: "other", name: qsTr("Other mail"), note: qsTr("Any provider with IMAP and SMTP"), letter: "@", bg: "#475569" }
                    ] : []
                    delegate: Rectangle {
                        id: provider
                        required property var modelData
                        width: col.width; height: 46
                        radius: sheet.c.itemRadius
                        border.width: 1
                        border.color: sheet.c.sBorder
                        gradient: Gradient {
                            GradientStop { position: 0; color: sheet.c.sBg }
                            GradientStop { position: 1; color: sheet.c.sBg2 }
                        }
                        Accessible.role: Accessible.Button
                        Accessible.name: modelData.name + ", " + modelData.note
                        Rectangle { anchors.fill: parent; radius: parent.radius; color: pMouse.containsMouse ? sheet.c.hover : "transparent" }
                        Rectangle {
                            x: 14; anchors.verticalCenter: parent.verticalCenter
                            width: 26; height: 26
                            radius: sheet.c.itemRadius
                            color: sheet.c.mono ? "#000000" : provider.modelData.bg
                            Text { anchors.centerIn: parent; text: provider.modelData.letter; color: "#FFFFFF"; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        }
                        Column {
                            x: 52; anchors.verticalCenter: parent.verticalCenter
                            Text { text: provider.modelData.name; color: sheet.c.sText; font.family: sheet.t.font; font.pixelSize: Theme.fs(14) }
                            Text { text: provider.modelData.note; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) }
                        }
                        MouseArea { id: pMouse; anchors.fill: parent; hoverEnabled: true; onClicked: sheet.openFor(provider.modelData.id) }
                    }
                }

                // ---- details ----
                Column {
                    width: parent.width
                    spacing: 8
                    visible: sheet.step !== "choose" && (sheet.step !== "microsoft" || !!sheet.info.oauth)
                    Text { text: qsTr("Your name, as people see it"); color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                    Field { id: nameField; width: parent.width; name: qsTr("Your name"); placeholder: qsTr("Alex Example") }
                    Text { text: qsTr("Email address"); color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                    Field {
                        id: emailField
                        width: parent.width
                        name: qsTr("Email address")
                        placeholder: sheet.step === "google" ? "name@gmail.com" : "name@example.com"
                        input.inputMethodHints: Qt.ImhEmailCharactersOnly | Qt.ImhNoAutoUppercase
                        onEdited: sheet.guess()
                    }
                    Text {
                        visible: !sheet.info.oauth
                        text: sheet.step === "google" ? qsTr("App password") : qsTr("Password")
                        color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Field {
                        id: passwordField
                        visible: !sheet.info.oauth
                        width: parent.width
                        name: sheet.step === "google" ? qsTr("App password") : qsTr("Password")
                        input.echoMode: TextInput.Password
                        onAccepted: if (sheet.step !== "other") sheet.go()
                    }
                }

                // Servers, for other providers
                Column {
                    width: parent.width
                    spacing: 8
                    visible: sheet.step === "other"
                    Text { topPadding: 6; text: qsTr("Incoming mail (IMAP)"); color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Row {
                        spacing: 8
                        Field { id: imapHost; width: col.width - 8 - imapPort.width; name: qsTr("Incoming server"); placeholder: "imap.example.com"; onEdited: sheet.serversTouched = true }
                        Field { id: imapPort; width: 64; name: qsTr("Incoming port"); input.inputMethodHints: Qt.ImhDigitsOnly; input.maximumLength: 5; onEdited: sheet.serversTouched = true }
                    }
                    Segmented {
                        id: imapSec
                        options: [{ label: qsTr("SSL/TLS"), value: "tls" }, { label: qsTr("STARTTLS"), value: "starttls" }]
                        current: "tls"
                        onPicked: (v) => { current = v; imapPort.text = v === "tls" ? "993" : "143"; sheet.serversTouched = true }
                    }
                    Text { topPadding: 6; text: qsTr("Outgoing mail (SMTP)"); color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Row {
                        spacing: 8
                        Field { id: smtpHost; width: col.width - 8 - smtpPort.width; name: qsTr("Outgoing server"); placeholder: "smtp.example.com"; onEdited: sheet.serversTouched = true }
                        Field { id: smtpPort; width: 64; name: qsTr("Outgoing port"); input.inputMethodHints: Qt.ImhDigitsOnly; input.maximumLength: 5; onEdited: sheet.serversTouched = true }
                    }
                    Segmented {
                        id: smtpSec
                        options: [{ label: qsTr("SSL/TLS"), value: "tls" }, { label: qsTr("STARTTLS"), value: "starttls" }]
                        current: "tls"
                        onPicked: (v) => { current = v; smtpPort.text = v === "tls" ? "465" : "587"; sheet.serversTouched = true }
                    }
                    Text { topPadding: 6; text: qsTr("User name, if it isn't the address"); color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                    Field { id: userField; width: parent.width; name: qsTr("User name"); placeholder: emailField.text }
                    Text {
                        width: parent.width
                        text: qsTr("Mail always uses an encrypted connection and checks the server's certificate.")
                        wrapMode: Text.Wrap
                        color: sheet.t.muted
                        font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                    }
                }

                Text {
                    width: parent.width
                    visible: Mail.signingIn
                    text: qsTr("Finish signing in on the page that opened in Firefox. Mail is waiting.")
                    wrapMode: Text.Wrap
                    color: sheet.t.text
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                }
                Text {
                    width: parent.width
                    visible: sheet.working
                    text: qsTr("Checking the account…")
                    color: sheet.t.text
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                }
                Text {
                    width: parent.width
                    visible: sheet.problem !== ""
                    text: sheet.problem
                    wrapMode: Text.Wrap
                    color: sheet.t.danger
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                }

                Item {
                    width: parent.width
                    height: 34
                    visible: sheet.step !== "choose"
                    PushButton {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Back")
                        enabled: !sheet.working
                        onClicked: { if (Mail.signingIn) Mail.cancelSignIn(); sheet.step = "choose"; sheet.problem = "" }
                    }
                    Row {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        PushButton { text: qsTr("Cancel"); onClicked: sheet.close() }
                        PushButton {
                            visible: sheet.step === "microsoft" && !sheet.info.oauth
                            text: qsTr("Outlook on the web")
                            onClicked: Mail.openLink("https://outlook.office.com/mail/")
                        }
                        PushButton {
                            visible: sheet.step !== "microsoft" || !!sheet.info.oauth
                            primary: true
                            enabled: !sheet.working && !Mail.signingIn && emailField.text.indexOf("@") > 0
                            text: sheet.info.oauth ? (sheet.step === "google" ? qsTr("Sign in with Google") : qsTr("Sign in with Microsoft"))
                                                   : qsTr("Add account")
                            onClicked: sheet.go()
                        }
                    }
                }
                PushButton {
                    visible: sheet.step === "choose"
                    anchors.right: parent.right
                    text: qsTr("Cancel")
                    onClicked: sheet.close()
                }
            }
        }
    }
}
