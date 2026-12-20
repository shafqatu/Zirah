import QtQuick
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "PqTs.js" as P

// Signing in to Tailscale (the board "Tailscale", step "Sign in"): on
// Tailscale's own page in the person's browser, so Ferrix never sees the password; or
// with a phone, from a QR code of the same page; or with an auth key from
// the admin console (computers without a screen). A control server of your
// own (Headscale) works the same way. tailscaleUp() asks tailscaled for the
// sign-in page; NetExtras.tailscale.authUrl is it.
Item {
    id: si
    property var host
    property var page
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var ts: NetExtras.tailscale || ({})
    readonly property string url: ts.authUrl || ""
    readonly property string st: ts.state || "off"
    readonly property string computer: (ts.self || {}).name || ControlPanel.about.hostName || qsTr("this computer")
    property bool firefoxWhenReady: false
    width: 0; height: 0
    visible: false

    function open() {
        NetExtras.clearError()
        keyField.text = ""
        serverField.text = ts.controlServer || ""
        firefoxWhenReady = false
        sheet.open = true
        // Ask for the sign-in page now, so the code is there to scan
        if (url === "" && ["login", "starting"].indexOf(st) < 0 && NetExtras.busy !== "ts-up") NetExtras.tailscaleUp(serverPart())
    }
    function serverPart() { const s = serverField.text.trim(); return s !== "" ? { server: s } : {} }
    function withFirefox() {
        if (url !== "") Qt.openUrlExternally(url)
        else { firefoxWhenReady = true; NetExtras.tailscaleUp(serverPart()) }
    }
    function withKey() {
        const k = keyField.text.trim()
        if (k === "") return
        NetExtras.tailscaleUp(Object.assign({ authKey: k }, serverPart()))
    }
    // A control server of your own: a new sign-in page from it
    function serverChanged() {
        const s = serverField.text.trim()
        if (s === (ts.controlServer || "")) return
        NetExtras.tailscaleUp(serverPart())
    }
    onUrlChanged: if (firefoxWhenReady && url !== "") { firefoxWhenReady = false; Qt.openUrlExternally(url) }
    // Signed in: done
    onStChanged: if (sheet.open && st === "on") { sheet.open = false; if (page) page.go("ts") }

    component Small: Text { color: si.c.muted; font.family: si.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Label: Text { color: si.c.text; font.family: si.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }

    NetSheet {
        id: sheet
        host: si.host
        cardWidth: 660
        Accessible.name: qsTr("Sign in to Tailscale")
        Column {
            width: parent.width
            spacing: 2
            Text { text: qsTr("Sign in to Tailscale"); color: si.c.text; font.family: si.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
                   Accessible.role: Accessible.Heading; Accessible.name: text }
            Small { width: parent.width; text: qsTr("You sign in on Tailscale’s own page, so Ferrix never sees your password. This computer joins your tailnet as “%1”.").arg(si.computer) }
        }
        Row {
            width: parent.width
            spacing: 20
            // ---- A phone: the same page, as a code ----
            Column {
                id: qrCol
                width: 168
                spacing: 6
                Rectangle {
                    width: 150; height: 150
                    anchors.horizontalCenter: parent.horizontalCenter
                    radius: si.c.square ? 0 : 8
                    color: "#FFFFFF"
                    border.width: 1; border.color: si.c.mono ? si.c.text : si.c.divider
                    QrCode {
                        id: qr
                        visible: si.url !== ""
                        anchors.fill: parent; anchors.margins: 8
                        text: si.url
                        dark: "#000000"; light: "#FFFFFF"
                    }
                    Column {
                        visible: si.url === ""
                        anchors.centerIn: parent
                        width: parent.width - 24
                        spacing: 6
                        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 40; lineWidth: 1.6; color: "#94A3B8"; path: F.icons.qr }
                        Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; color: "#64748B"; font.family: si.t.font; font.pixelSize: Theme.fs(11)
                               text: NetExtras.busy === "ts-up" || si.st === "starting" ? qsTr("Asking for the sign-in page…") : qsTr("The code shows once the sign-in page is ready") }
                    }
                }
                Small { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: qsTr("Or scan with your phone and sign in there") }
            }
            // ---- The browser, an auth key, a control server ----
            Column {
                width: parent.width - qrCol.width - 20
                spacing: 8
                PushButton {
                    width: parent.width
                    primary: true
                    text: qsTr("Sign in in your browser")
                    enabled: NetExtras.busy !== "ts-up" || si.url !== ""
                    onClicked: si.withFirefox()
                }
                Row {
                    spacing: 7
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: si.c.square ? 0 : 4
                                color: si.c.mono ? si.c.text : si.st === "error" ? si.c.bad : si.c.warn }
                    Text { anchors.verticalCenter: parent.verticalCenter; color: si.c.text; font.family: si.t.font; font.pixelSize: Theme.fs(12)
                           text: si.st === "error" ? (si.ts.error || qsTr("Tailscale stopped"))
                               : si.url !== "" ? qsTr("Waiting for you to sign in…")
                               : qsTr("Getting the sign-in page from %1…").arg(serverField.text.trim() || "controlplane.tailscale.com") }
                }
                Rectangle { width: parent.width; height: 1; color: si.c.divider }
                Label { text: qsTr("Or an auth key from the admin console") }
                Row {
                    width: parent.width
                    spacing: 8
                    Field { id: keyField; width: parent.width - (keyBtn.visible ? keyBtn.width + 8 : 0); mono: true; name: qsTr("Auth key"); placeholder: "tskey-auth-…"
                            onAccepted: si.withKey() }
                    PushButton { id: keyBtn; visible: keyField.text.trim() !== ""; text: qsTr("Join"); onClicked: si.withKey() }
                }
                Label { text: qsTr("Control server") }
                Field { id: serverField; width: parent.width; mono: serverField.text !== ""; name: qsTr("Control server"); placeholder: qsTr("Tailscale (controlplane.tailscale.com)")
                        onAccepted: si.serverChanged() }
                Connections { target: serverField.input; function onActiveFocusChanged() { if (!serverField.input.activeFocus && sheet.open) si.serverChanged() } }
                Small { width: parent.width; text: qsTr("Or your own, such as a Headscale server: https://headscale.example.com") }
            }
        }
        Text {
            visible: NetExtras.error !== "" && sheet.open
            width: parent.width; wrapMode: Text.Wrap
            text: NetExtras.error
            color: si.c.bad; font.family: si.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Item {
            width: parent.width; height: 30
            PushButton { anchors.right: parent.right; text: qsTr("Cancel"); onClicked: sheet.close() }
        }
    }
}
