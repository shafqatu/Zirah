import QtQuick
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F

// A WireGuard VPN typed in (the board "VPN", step "Type it in"): for a
// server you or your work run. Ferrix's security service makes this
// computer's key pair; the public half shows here, as text and as a QR code,
// to pass on to whoever runs the server; the private half never leaves the
// system. "Only these addresses" sends just those through the tunnel.
Column {
    id: nv
    property var page
    spacing: 14
    width: parent ? parent.width : 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#4F46E5"
    readonly property var hue: Paint.hue(hueColor, t, c)
    property var key: ({})                  // {token, public} or {error}
    property bool everything: true
    property bool saving: false

    Component.onCompleted: makeKey()
    function makeKey() { key = NetExtras.newVpnKey() }
    // For pictures of the page without the service (--page network/vpn/new/sample)
    function fillSample() {
        nameField.text = "Work"; serverField.text = "vpn.example.com:51820"
        serverKeyField.text = "Ac7bK2qVxW9mN4pE1tRz8LhY3sJ6uG0fD5iO2nB8vXc="
        addressField.text = "10.20.0.7/32"; dnsField.text = "10.20.0.1"; domainField.text = "corp.example.com"
        everything = false; routesField.text = "10.20.0.0/16"
        key = { token: "", "public": "hG3kW9pQ2vR7mX1zN8bT4cY6sL0dF5jA3eK9uP2wV7o=" }
    }

    // What's wrong with each field ("" when it's fine or still empty)
    readonly property bool serverOk: /^(\[[0-9a-fA-F:]+\]|[^\s:\[\]]+):\d{1,5}$/.test(serverField.text.trim())
    readonly property bool keyOk: /^[A-Za-z0-9+\/]{42}[AEIMQUYcgkosw048]=$/.test(serverKeyField.text.trim())
    readonly property bool addressOk: addressField.text.trim() !== "" && addressField.text.split(",").every((a) => /^[0-9a-fA-F:.]+(\/\d{1,3})?$/.test(a.trim()))
    readonly property bool routesOk: everything || (routesField.text.trim() !== "" && routesField.text.split(",").every((a) => /^[0-9a-fA-F:.]+\/\d{1,3}$/.test(a.trim())))
    readonly property bool ready: nameField.text.trim() !== "" && serverOk && keyOk && addressOk && routesOk && !!key.token && !saving
    function save() {
        if (!ready) return
        saving = true
        NetExtras.createVpn({ token: key.token, name: nameField.text.trim(), server: serverField.text.trim(), serverKey: serverKeyField.text.trim(),
                              address: addressField.text.trim(), dns: dnsField.text.trim(), domains: domainField.text.trim(),
                              routes: everything ? "all" : routesField.text.trim(), keepalive: parseInt(keepField.text) || 0, psk: pskField.text.trim() }, true)
    }
    Connections {
        target: NetExtras
        function onVpnAdded(id) { if (nv.saving) { nv.saving = false; nv.page.go("vpn") } }
        function onErrorChanged() { if (NetExtras.error !== "") nv.saving = false }
    }

    // ---- pieces ----
    component Small: Text { color: nv.c.muted; font.family: nv.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Label: Text { color: nv.c.text; font.family: nv.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; topPadding: 4 }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: nv.c.divider }

    NetHead {
        page: nv.page
        crumbs: [{ label: qsTr("Network"), view: "" }, { label: qsTr("VPN"), view: "vpn" }]
        title: qsTr("New WireGuard VPN")
        sub: qsTr("For a server you or your work run. Ask whoever runs it for these, and give them this computer’s public key.")
    }

    // The other kinds that can be typed in
    Row {
        spacing: 10
        Small { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Not WireGuard?") }
        Segmented { anchors.verticalCenter: parent.verticalCenter; options: [{ label: "WireGuard", value: "" }, { label: "IKEv2", value: "ikev2" }, { label: "L2TP", value: "l2tp" }, { label: "SSTP", value: "sstp" }]; current: ""; onPicked: (k) => { if (k !== "") nv.page.typeVpn(k) } }
    }

    Row {
        width: parent.width
        spacing: 14
        // ---- The server, and what goes through ----
        Card {
            id: form
            width: Math.round((parent.width - 14) * 0.56)
            padding: 14
            spacing: 6
            Label { text: qsTr("Name") }
            Field { id: nameField; width: parent.width; name: qsTr("Name"); placeholder: qsTr("Work, Home server…") }
            Label { text: qsTr("Server") }
            Field { id: serverField; width: parent.width; mono: true; name: qsTr("Server"); placeholder: "vpn.example.com:51820"
                    warn: text.trim() !== "" && !nv.serverOk }
            Label { text: qsTr("Server’s public key") }
            Field { id: serverKeyField; width: parent.width; mono: true; name: qsTr("Server’s public key"); placeholder: qsTr("44 letters, ending in =")
                    warn: text.trim() !== "" && !nv.keyOk }
            Label { text: qsTr("This computer’s address on the VPN") }
            Field { id: addressField; width: parent.width; mono: true; name: qsTr("This computer’s address on the VPN"); placeholder: "10.20.0.7/32"
                    warn: text.trim() !== "" && !nv.addressOk }
            Row {
                width: parent.width
                spacing: 10
                Column {
                    width: (parent.width - 10) / 2
                    spacing: 6
                    Label { text: qsTr("Names server (DNS)") }
                    Field { id: dnsField; width: parent.width; mono: true; name: qsTr("Names server"); placeholder: "10.20.0.1" }
                }
                Column {
                    width: (parent.width - 10) / 2
                    spacing: 6
                    Label { text: qsTr("Work domain (if any)") }
                    Field { id: domainField; width: parent.width; mono: true; name: qsTr("Work domain"); placeholder: "corp.example.com" }
                }
            }
            Label { text: qsTr("Send through the tunnel"); topPadding: 8 }
            Row {
                id: routes
                width: parent.width
                spacing: 10
                readonly property real tallest: Math.max(rAll.implicitHeight, rSome.implicitHeight)
                NetTile {
                    id: rAll
                    width: (parent.width - 10) / 2; height: routes.tallest
                    title: qsTr("Everything")
                    sub: qsTr("All sites go through the VPN")
                    on: nv.everything
                    onClicked: nv.everything = true
                    PathIcon { size: 40; lineWidth: 1.6; color: nv.c.mono ? nv.c.text : nv.everything ? nv.c.accent : nv.c.muted; path: F.icons.globe }
                }
                NetTile {
                    id: rSome
                    width: (parent.width - 10) / 2; height: routes.tallest
                    title: qsTr("Only these addresses")
                    sub: routesField.text.trim() !== "" ? qsTr("%1 · the rest goes straight out").arg(routesField.text.trim()) : qsTr("A work network; the rest goes straight out")
                    on: !nv.everything
                    onClicked: { nv.everything = false; routesField.input.forceActiveFocus() }
                    PathIcon { size: 40; lineWidth: 1.6; color: nv.c.mono ? nv.c.text : !nv.everything ? nv.c.accent : nv.c.muted; path: F.icons.server }
                }
            }
            Field {
                id: routesField
                visible: !nv.everything
                width: parent.width; mono: true
                name: qsTr("Addresses to send through the tunnel")
                placeholder: "10.20.0.0/16, 10.30.0.0/16"
                warn: text.trim() !== "" && !nv.routesOk
            }
        }

        Column {
            width: parent.width - form.width - 14
            spacing: 14
            // ---- This computer's key ----
            PageHero {
                width: parent.width
                hue: nv.hueColor
                padding: 14
                Column {
                    width: parent.width
                    spacing: 8
                    Row {
                        spacing: 8
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2.2; color: nv.c.mono ? nv.c.text : nv.hue.ink; path: F.icons.key }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("This computer’s key"); color: nv.c.text
                               font.family: nv.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                    }
                    Small {
                        width: parent.width
                        text: nv.key.error ? nv.key.error
                            : qsTr("Made here just now. Give the public key to whoever runs the server. The private key never leaves this computer, and only the system can read it.")
                        color: nv.key.error ? nv.c.bad : nv.c.muted
                    }
                    Row {
                        visible: !!nv.key["public"]
                        width: parent.width
                        spacing: 10
                        Rectangle {
                            width: parent.width - qrBox.width - 10
                            height: pubText.implicitHeight + 16
                            anchors.verticalCenter: parent.verticalCenter
                            radius: nv.c.itemRadius
                            color: nv.c.mono ? nv.c.bg : nv.c.fieldBg
                            border.width: 1; border.color: nv.c.mono ? nv.c.text : nv.c.fieldBorder
                            Text {
                                id: pubText
                                x: 10; y: 8; width: parent.width - 20
                                wrapMode: Text.WrapAnywhere
                                text: nv.key["public"] || ""
                                color: nv.c.fieldText; font.family: nv.t.monoFont; font.pixelSize: Theme.fs(11.5)
                                Accessible.name: qsTr("Public key: %1").arg(text)
                            }
                        }
                        Rectangle {
                            id: qrBox
                            width: 68; height: 68
                            radius: nv.c.square ? 0 : 6
                            color: "#FFFFFF"
                            border.width: 1; border.color: nv.c.mono ? nv.c.text : nv.c.cardBorder
                            QrCode { anchors.fill: parent; anchors.margins: 4; text: nv.key["public"] || ""; Accessible.name: qsTr("The public key as a QR code") }
                        }
                    }
                    Row {
                        spacing: 8
                        PushButton { visible: !!nv.key["public"]; fontSize: 12; text: qsTr("Copy")
                                     onClicked: { ControlPanel.copyText(nv.key["public"]); nv.page.host.toast(qsTr("The public key is copied. Paste it into a message to whoever runs the server.")) } }
                        PushButton { fontSize: 12; text: nv.key.error ? qsTr("Try again") : qsTr("Make a new key"); onClicked: nv.makeKey() }
                    }
                }
            }
            // ---- More ----
            Card {
                width: parent.width
                padding: 4
                Item {
                    x: 10; width: parent.width - 20; height: 46
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - keepField.width - secs.width - 18
                        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Keep the connection alive"); color: nv.c.text; font.family: nv.t.font; font.pixelSize: Theme.fs(12.5) }
                        Small { width: parent.width; elide: Text.ElideRight; wrapMode: Text.NoWrap; text: qsTr("0 turns it off") }
                    }
                    Field { id: keepField; anchors.right: secs.left; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter; width: 52; text: "25"; mono: true
                            name: qsTr("Seconds between keep-alives"); input.validator: NumberValidator { bottom: 0; top: 3600 } }
                    Small { id: secs; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("seconds") }
                }
                Item {
                    x: 10; width: parent.width - 20; height: 46
                    Line {}
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - pskField.width - 12
                        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Pre-shared key"); color: nv.c.text; font.family: nv.t.font; font.pixelSize: Theme.fs(12.5) }
                        Small { width: parent.width; elide: Text.ElideRight; wrapMode: Text.NoWrap; text: qsTr("an extra lock, if the server has one") }
                    }
                    Field { id: pskField; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; width: 120; mono: true
                            name: qsTr("Pre-shared key"); placeholder: qsTr("none") }
                }
                Item {
                    x: 10; width: parent.width - 20; height: startText.implicitHeight + 18
                    Line {}
                    Small { id: startText; y: 9; width: parent.width
                            text: qsTr("Which network starts it, the kill switch and names: on its own page once it’s saved.") }
                }
            }
            Text {
                visible: NetExtras.error !== ""
                width: parent.width; wrapMode: Text.Wrap
                text: NetExtras.error
                color: nv.c.bad; font.family: nv.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Row {
                anchors.right: parent.right
                spacing: 8
                PushButton { text: qsTr("Cancel"); onClicked: nv.page.go("vpn") }
                PushButton { primary: true; enabled: nv.ready; text: nv.saving ? qsTr("Saving…") : qsTr("Save and connect"); onClicked: nv.save() }
            }
        }
    }
}
