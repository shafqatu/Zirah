import QtQuick
import Zirah.Ui
import Zirah.Mail
import "Icons.js" as Icons

// One account: where it connects, how it signs in, where its password or
// sign-in is kept, which certificate signs its mail. Fix a refused password
// or sign in again; remove the account from Mail.
Item {
    id: sheet
    required property var host
    anchors.fill: parent
    visible: false
    z: 70
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    property string accountId: ""
    property var d: ({})
    property string problem: ""

    function openFor(id) {
        accountId = id
        problem = ""
        d = Mail.accountDetails(id)
        if (!d.id) return
        passwordField.text = ""
        visible = true
    }
    function close() { visible = false }

    Connections {
        target: Mail
        enabled: sheet.visible
        function onAccountResult(ok, text) {
            if (ok) { sheet.host.toast(text); sheet.d = Mail.accountDetails(sheet.accountId); sheet.problem = "" }
            else sheet.problem = text
        }
        function onBoxesChanged() { if (sheet.visible) sheet.d = Mail.accountDetails(sheet.accountId) }
    }

    Rectangle {
        anchors.fill: parent
        color: sheet.t.ovBg
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons; onClicked: sheet.close() }
    }

    Glass {
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(480, parent.width - 40)
        height: Math.min(col.implicitHeight + 44, parent.height - 60)
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Account settings")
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
                Column {
                    width: parent.width
                    spacing: 2
                    Text { width: parent.width; text: sheet.d.label || ""; elide: Text.ElideRight; color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                    Text { width: parent.width; text: (sheet.d.name ? sheet.d.name + " · " : "") + (sheet.d.email || ""); elide: Text.ElideRight; color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                }

                Banner {
                    width: parent.width
                    visible: !!sheet.d.problem
                    kind: "warn"
                    icon: Icons.alert
                    title: sheet.d.signIn ? qsTr("Mail needs to sign in again") : qsTr("Mail couldn't check this account")
                    body: sheet.d.problem || ""
                }
                // A new password, when the old one was refused
                Column {
                    width: parent.width
                    spacing: 8
                    visible: !sheet.d.oauth && sheet.d.provider !== "demo"
                    Text { text: sheet.d.provider === "google" ? qsTr("New app password") : qsTr("New password"); color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(12) }
                    Row {
                        spacing: 8
                        Field { id: passwordField; width: col.width - 8 - 84; name: qsTr("New password"); input.echoMode: TextInput.Password; onAccepted: usePw.clicked() }
                        PushButton { id: usePw; width: 84; text: qsTr("Use it"); enabled: passwordField.text !== ""; onClicked: Mail.updatePassword(sheet.accountId, passwordField.text) }
                    }
                }
                PushButton {
                    visible: !!sheet.d.oauth
                    text: Mail.signingIn ? qsTr("Waiting for Firefox…") : qsTr("Sign in again")
                    enabled: !Mail.signingIn
                    onClicked: Mail.signIn({ provider: sheet.d.provider, id: sheet.d.id, email: sheet.d.email, name: sheet.d.name })
                }
                Text {
                    width: parent.width
                    visible: sheet.problem !== ""
                    text: sheet.problem
                    wrapMode: Text.Wrap
                    color: sheet.t.danger
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                }

                Repeater {
                    model: [
                        { label: qsTr("Incoming mail"), value: sheet.d.imap || "" },
                        { label: qsTr("Outgoing mail"), value: sheet.d.smtp || "" },
                        { label: qsTr("Signing in"), value: sheet.d.auth || "" },
                        { label: qsTr("Password or sign-in kept in"), value: sheet.d.secrets || "" },
                        { label: qsTr("Certificate for signing"), value: sheet.d.certificate ? "“" + sheet.d.certificate + "”" : (sheet.d.certificateProblem || "") },
                        { label: qsTr("Last checked"), value: sheet.d.checked || qsTr("Not yet") }
                    ]
                    delegate: Column {
                        required property var modelData
                        width: col.width
                        spacing: 2
                        Text { text: modelData.label; color: sheet.t.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11) }
                        Text { width: parent.width; text: modelData.value; wrapMode: Text.Wrap; color: sheet.t.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13) }
                    }
                }
                Row {
                    spacing: 10
                    visible: sheet.d.provider !== "demo"
                    Toggle {
                        anchors.verticalCenter: parent.verticalCenter
                        name: qsTr("Put a copy in Sent")
                        checked: !!sheet.d.saveSent
                        onToggled: (on) => { Mail.setSaveSent(sheet.accountId, on); sheet.d = Mail.accountDetails(sheet.accountId) }
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: col.width - 48
                        text: qsTr("Put a copy of sent mail in Sent (Gmail does this by itself)")
                        wrapMode: Text.Wrap
                        color: sheet.t.text
                        font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Item {
                    width: parent.width
                    height: 34
                    PushButton {
                        visible: sheet.d.provider !== "demo"
                        anchors.verticalCenter: parent.verticalCenter
                        danger: true
                        text: qsTr("Remove account…")
                        onClicked: sheet.host.confirm.ask(qsTr("Remove %1 from Mail?").arg(sheet.d.email),
                                                          qsTr("Mail forgets the account, its password or sign-in and the mail it keeps on this computer. Nothing on the server changes."),
                                                          qsTr("Remove"), () => { Mail.removeAccount(sheet.accountId); sheet.close() })
                    }
                    PushButton { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; primary: true; text: qsTr("Close"); onClicked: sheet.close() }
                }
            }
        }
    }
}
