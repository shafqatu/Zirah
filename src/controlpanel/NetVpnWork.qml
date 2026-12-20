import QtQuick
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "VpnProviders.js" as V

// A VPN from work or school (the board "Any VPN", step 3): its address, and
// Ferrix asks the server which kind it is and shows what answered, before
// anyone signs in. Signing in is on their own web page, in the person's
// browser, or here with a name and password, a code, a shared key or a
// certificate file. The kind can be chosen by hand too.
Item {
    id: wk
    property var host
    property var page
    property var sheets
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    property var answer: null           // VpnFinder.probed's
    property string picked: ""          // a kind from V.kinds, found or chosen
    property bool byHand: false
    property string asked: ""           // the address the answer is for
    property var certificate: null      // {fileName, p12}
    property bool viaPage: false         // sign in on their web page
    property bool adding: false
    readonly property var kind: V.kinds.find((k) => k.id === picked) || null
    readonly property var found: ((answer || {}).found || []).map((f) => Object.assign({}, f, { id: (V.kinds.find((k) => k.kind === f.kind && (f.kind !== "openconnect" || k.proto === f.proto)) || {}).id || "" })).filter((f) => f.id !== "")
    readonly property bool accessServer: ((answer || {}).found || []).some((f) => f.kind === "openvpn-as")
    readonly property var foundPicked: found.find((f) => f.id === picked) || null
    // Kinds that can sign in on a page of their own
    readonly property bool webKind: kind !== null && kind.kind === "openconnect"
    // FortiGate, F5, Ivanti and Juniper are told to; AnyConnect and GlobalProtect say so themselves when they want it
    readonly property bool webChoice: webKind && ["fortinet", "pulse", "f5", "nc"].indexOf(kind.proto) >= 0
    readonly property bool webAsked: foundPicked !== null && foundPicked.web === true
    readonly property bool needsSecret: kind !== null && kind.kind === "l2tp"
    readonly property bool addressOk: V.isAddress(addressField.text)
    readonly property bool ready: addressOk && kind !== null && !adding && !VpnFinder.probing && (!needsSecret || secretField.text.trim() !== "")
    width: 0; height: 0
    visible: false

    function close() { if (sheet.open) sheet.close() }
    function open(address, cert) {
        answer = null
        picked = ""
        byHand = false
        asked = ""
        certificate = cert || null
        viaPage = false
        adding = false
        for (const f of [userField, passField, secretField, certPassField]) f.text = ""
        addressField.text = address || ""
        NetExtras.clearError()
        sheet.open = true
        if (addressOk) look()
        else Qt.callLater(() => addressField.input.forceActiveFocus())
    }
    // For pictures of the sheet without a server (--page network/vpn/work/sample)
    function showSample() {
        open("", null)
        addressField.text = "vpn.brightline.example"
        asked = addressField.text
        answer = { host: "vpn.brightline.example", ip: "198.51.100.7", port: 443, path: "", found: [{ kind: "openconnect", proto: "anyconnect", web: true }], tls: true, certOk: true, certWhy: "", error: "" }
        picked = "anyconnect"
    }
    function look() {
        if (!addressOk || VpnFinder.probing) return
        asked = addressField.text.trim()
        answer = null
        if (!byHand) picked = ""
        VpnFinder.probe(asked)
    }
    function chooseCertificate() {
        const files = finder.findFiles([".p12", ".pfx"])
        if (!files.length) { host.toast(qsTr("No .p12 or .pfx files in Downloads, Documents or on the Desktop. Save yours there, or drop it on this window.")); return }
        host.picker.open(qsTr("Choose your certificate"), files.map((f) => ({ value: f.path, label: f.name, sub: f.folder })), "", (path) => wk.takeFile(path))
    }
    function takeFile(path) {
        if (path.startsWith("file:")) path = decodeURIComponent(path.replace(/^file:\/\//, ""))
        const r = VpnFinder.read(path)
        if (r.p12) certificate = r
        else if (r.error) host.toast(r.error)
        else { sheet.close(); sheets.openAdd(false); sheets.show(r) }
    }
    function add() {
        if (!ready) return
        adding = true
        const o = { kind: kind.kind, proto: kind.proto, server: asked !== "" && asked === addressField.text.trim() && answer && answer.host ? answer.host : addressField.text.trim().replace(/^https?:\/\//i, "").replace(/\/.*$/, ""),
                    port: answer && answer.port && (kind.kind === "openconnect" || kind.kind === "sstp") ? answer.port : 0,
                    path: answer ? answer.path || "" : addressField.text.trim().replace(/^https?:\/\//i, "").replace(/^[^\/]*\/?/, ""),
                    user: userField.text.trim(), password: viaPage ? "" : passField.text, web: webChoice && viaPage }
        if (kind.kind === "ikev2") o.auth = certificate ? "cert" : secretField.text.trim() !== "" ? "psk" : "eap"
        if (secretField.visible && secretField.text.trim() !== "") o.secret = secretField.text.trim()
        if (certificate) { o.p12 = certificate.p12; o.p12pass = certPassField.text }
        NetExtras.createVpn(o, true)
    }
    Connections {
        target: NetExtras
        function onVpnAdded(id) {
            if (!wk.adding) return
            wk.adding = false
            passField.text = ""
            certPassField.text = ""
            sheet.open = false
            wk.page.go("vpn")
        }
        function onErrorChanged() { if (NetExtras.error !== "") wk.adding = false }
    }
    Connections {
        target: VpnFinder
        function onProbed(r) {
            if (!sheet.open) return
            wk.answer = r
            // The gateways of companies first; a plain IPsec answer last
            if (!wk.byHand && wk.found.length) wk.picked = wk.found[0].id
            wk.viaPage = wk.webChoice && wk.webAsked
        }
    }
    QrReader { id: finder }

    component Small: Text { color: wk.c.muted; font.family: wk.t.font; font.pixelSize: Theme.fs(12.5); wrapMode: Text.Wrap }
    component Head: Text { width: parent ? parent.width : 0; wrapMode: Text.Wrap; color: wk.c.text; font.family: wk.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
    component Box: Rectangle {
        property bool on: false
        signal clicked()
        property bool pick: false
        radius: wk.c.radius
        color: wk.c.mono ? wk.c.bg : on ? Paint.alpha("#4F46E5", wk.t.dark ? 0.22 : 0.08) : wk.c.card
        border.width: on ? 2 : 1
        border.color: wk.c.mono ? wk.c.text : on ? Paint.hue("#4F46E5", wk.t, wk.c).line : wk.c.cardBorder
        MouseArea { anchors.fill: parent; enabled: parent.pick; cursorShape: Qt.PointingHandCursor; onClicked: parent.clicked() }
    }

    NetSheet {
        id: sheet
        host: wk.host
        cardWidth: 680
        Accessible.name: qsTr("Your work’s VPN")
        acceptsFiles: true
        onFilesDropped: (urls) => wk.takeFile(urls[0].toString())
        onOpenChanged: if (!open) VpnFinder.stopProbe()
        Column {
            width: parent.width
            spacing: 2
            Text { text: qsTr("Your work’s VPN"); color: wk.c.text; font.family: wk.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
            Small { width: parent.width; text: qsTr("Type the address your work or school gave you. Ferrix asks the server which kind of VPN it is.") }
        }
        Row {
            width: parent.width
            spacing: 8
            Field {
                id: addressField
                width: parent.width - lookButton.width - 8
                name: qsTr("The VPN’s address")
                placeholder: "vpn.example.com"
                warn: text.trim() !== "" && !wk.addressOk && !input.activeFocus
                input.activeFocusOnTab: true
                input.inputMethodHints: Qt.ImhUrlCharactersOnly
                onAccepted: wk.look()
                onEdited: if (text.trim() !== wk.asked) { wk.answer = null; if (!wk.byHand) wk.picked = "" }
            }
            PushButton { id: lookButton; primary: wk.answer === null; enabled: wk.addressOk && !VpnFinder.probing; text: VpnFinder.probing ? qsTr("Asking…") : qsTr("Find it"); onClicked: wk.look() }
        }

        // ---- What answered ----
        Box {
            visible: VpnFinder.probing || wk.answer !== null || wk.byHand
            width: parent.width
            height: ansCol.implicitHeight + 30
            Column {
                id: ansCol
                x: 16; y: 15
                width: parent.width - 32
                spacing: 12
                Row {
                    visible: VpnFinder.probing || wk.answer !== null
                    width: parent.width
                    spacing: 13
                    Rectangle {
                        id: badge
                        width: 38; height: 38; radius: wk.c.square ? 0 : 19
                        readonly property bool good: wk.found.length > 0
                        readonly property color hue: VpnFinder.probing ? wk.c.accent : !good ? wk.c.warn : wk.answer && wk.answer.tls && !wk.answer.certOk ? wk.c.warn : wk.c.ok
                        color: wk.c.mono ? wk.c.bg : Paint.alpha(hue, 0.14)
                        border.width: wk.c.mono ? 1 : 0; border.color: wk.c.text
                        PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 2.4; color: wk.c.mono ? wk.c.text : badge.hue
                                   path: VpnFinder.probing ? F.icons.server : badge.good ? F.icons.check : F.icons.warn }
                    }
                    Column {
                        width: parent.width - 51
                        spacing: 2
                        Head {
                            text: VpnFinder.probing ? qsTr("Asking %1…").arg(wk.asked)
                                : wk.answer === null ? ""
                                : wk.answer.error === "name" ? qsTr("There’s no server by that name")
                                : wk.answer.error ? qsTr("Ferrix couldn’t ask it")
                                : wk.found.length === 1 ? qsTr("It’s a %1 VPN").arg((V.kinds.find((k) => k.id === wk.found[0].id) || {}).name)
                                : wk.found.length > 1 ? qsTr("It answers as more than one kind")
                                : wk.accessServer ? qsTr("It’s an OpenVPN Access Server")
                                : qsTr("No VPN answered there")
                        }
                        Small {
                            width: parent.width
                            text: VpnFinder.probing ? qsTr("Each kind’s first question, and nothing about you.")
                                : wk.answer === null ? ""
                                : wk.answer.error === "name" ? qsTr("Check the spelling. Some addresses only work on your company’s own network.")
                                : wk.answer.error ? wk.answer.error
                                : wk.accessServer && !wk.found.length ? qsTr("Sign in at https://%1 in your browser, save its profile (.ovpn) there, then open that file here.").arg(wk.answer.host)
                                : !wk.found.length ? qsTr("It may be switched off, or only answer on some networks. If you know the kind, choose it below.")
                                : !wk.answer.tls ? qsTr("Ferrix asks for its proof of who it is when it connects.")
                                : wk.answer.certOk ? qsTr("Its certificate is valid, for %1.").arg(wk.answer.host)
                                : qsTr("Its certificate isn’t vouched for (%1). Ferrix shows you its fingerprint when it connects, and asks.").arg(wk.answer.certWhy || "")
                        }
                    }
                }
                // Every kind, to choose by hand
                Flow {
                    visible: wk.byHand || wk.found.length > 1 || (wk.answer !== null && !wk.found.length && !wk.accessServer)
                    width: parent.width
                    spacing: 7
                    Repeater {
                        model: wk.byHand || !wk.found.length ? V.kinds : V.kinds.filter((k) => wk.found.some((f) => f.id === k.id))
                        delegate: Rectangle {
                            id: chip
                            required property var modelData
                            readonly property bool on: wk.picked === modelData.id
                            width: chipText.implicitWidth + 22; height: 30
                            radius: Math.min(wk.t.pRadius, 8)
                            color: on ? (wk.c.mono ? wk.c.text : "#4F46E5") : chipArea.containsMouse ? wk.c.hover : "transparent"
                            border.width: on ? 0 : 1; border.color: wk.c.mono ? wk.c.text : wk.c.cardBorder
                            activeFocusOnTab: true
                            Accessible.role: Accessible.RadioButton
                            Accessible.name: modelData.name
                            Accessible.checked: on
                            Keys.onSpacePressed: wk.picked = modelData.id
                            Text { id: chipText; anchors.centerIn: parent; text: chip.modelData.name; color: chip.on ? (wk.c.mono ? wk.c.bg : "#FFFFFF") : wk.c.text; font.family: wk.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
                            MouseArea { id: chipArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { wk.picked = chip.modelData.id; wk.viaPage = wk.webChoice && wk.webAsked } }
                        }
                    }
                }
            }
        }
        Text {
            visible: !wk.byHand && !VpnFinder.probing && (wk.answer === null || wk.found.length > 0)
            text: qsTr("Choose the kind myself")
            color: wk.c.mono ? wk.c.text : wk.c.accent
            font.family: wk.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold; font.underline: handArea.containsMouse || activeFocus
            activeFocusOnTab: true
            Accessible.role: Accessible.Button; Accessible.name: text
            Keys.onSpacePressed: wk.byHand = true
            MouseArea { id: handArea; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: wk.byHand = true }
        }

        // ---- Signing in: on their page, or here ----
        Row {
            id: ways
            visible: wk.kind !== null && !VpnFinder.probing
            width: parent.width
            spacing: 12
            readonly property bool two: wk.webKind
            readonly property real tall: Math.max(two ? pageCol.implicitHeight : 0, hereCol.implicitHeight) + 30
            Box {
                visible: ways.two
                width: (parent.width - 12) / 2; height: ways.tall
                on: wk.webChoice ? wk.viaPage : wk.webAsked
                pick: wk.webChoice
                onClicked: wk.viaPage = true
                Column {
                    id: pageCol
                    x: 15; y: 15; width: parent.width - 30
                    spacing: 5
                    Head { text: wk.webAsked ? qsTr("Your work signs in on its own page") : qsTr("On your work’s own page") }
                    Small {
                        width: parent.width
                        text: wk.webChoice || wk.webAsked
                              ? qsTr("It opens in your browser, where you may be signed in with Google or Microsoft already. Your phone’s approval works there too. Ferrix never sees the password.")
                              : qsTr("If it wants that, the page opens in your browser by itself, with your Google or Microsoft sign-in there. Ferrix never sees the password.")
                    }
                }
            }
            Box {
                width: ways.two ? (parent.width - 12) / 2 : parent.width; height: ways.tall
                on: ways.two && (wk.webChoice ? !wk.viaPage : !wk.webAsked)
                pick: wk.webChoice
                onClicked: wk.viaPage = false
                Column {
                    id: hereCol
                    x: 15; y: 15; width: parent.width - 30
                    spacing: 8
                    Head { text: ways.two ? qsTr("Or here") : qsTr("Sign in") }
                    Small { width: parent.width; text: ways.two ? qsTr("Name and password. A one-time code is asked for when it’s wanted.") : qsTr("Leave them empty to be asked when it connects.") }
                    Row {
                        width: parent.width
                        spacing: 8
                        Field { id: userField; width: (parent.width - 8) / 2; name: placeholder; placeholder: qsTr("User name"); input.activeFocusOnTab: true; onAccepted: passField.input.forceActiveFocus(); input.onActiveFocusChanged: if (input.activeFocus) wk.viaPage = false }
                        Field { id: passField; width: (parent.width - 8) / 2; name: placeholder; placeholder: qsTr("Password"); input.echoMode: TextInput.Password; input.activeFocusOnTab: true; onAccepted: wk.add(); input.onActiveFocusChanged: if (input.activeFocus) wk.viaPage = false }
                    }
                    Field {
                        id: secretField
                        visible: wk.kind !== null && (wk.kind.kind === "l2tp" || (wk.kind.kind === "ikev2" && !wk.certificate))
                        width: parent.width
                        name: placeholder
                        placeholder: wk.needsSecret ? qsTr("Shared key (your work gives it to you)") : qsTr("Shared key, if it uses one instead")
                        input.echoMode: TextInput.Password
                        input.activeFocusOnTab: true
                        onAccepted: wk.add()
                    }
                    Row {
                        visible: wk.kind !== null && wk.kind.kind !== "l2tp" && wk.kind.kind !== "sstp"
                        width: parent.width
                        spacing: 8
                        PushButton { id: certButton; fontSize: 12.5; text: wk.certificate ? qsTr("Another certificate…") : qsTr("With a certificate (.p12)…"); onClicked: wk.chooseCertificate() }
                        Text { visible: wk.certificate !== null; width: parent.width - certButton.width - 8; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideMiddle
                               text: wk.certificate ? wk.certificate.fileName : ""; color: wk.c.text; font.family: wk.t.font; font.pixelSize: Theme.fs(12.5) }
                    }
                    Field { id: certPassField; visible: wk.certificate !== null; width: parent.width; name: placeholder; placeholder: qsTr("The certificate’s password"); input.echoMode: TextInput.Password; input.activeFocusOnTab: true; onAccepted: wk.add() }
                }
            }
        }
        Text {
            visible: NetExtras.error !== "" && sheet.open
            width: parent.width; wrapMode: Text.Wrap
            text: NetExtras.error
            color: wk.c.bad; font.family: wk.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Item {
            width: parent.width
            height: Math.max(foot.implicitHeight, acts.height)
            Small { id: foot; width: parent.width - acts.width - 20; anchors.verticalCenter: parent.verticalCenter
                    text: wk.kind !== null ? qsTr("If your work sends only its own addresses through it, your own browsing stays out of it.") : "" }
            Row {
                id: acts
                anchors.right: parent.right
                spacing: 8
                PushButton { text: qsTr("Back"); onClicked: { sheet.close(); wk.sheets.openAdd(false) } }
                PushButton { primary: wk.kind !== null; enabled: wk.ready; text: wk.adding ? qsTr("Adding…") : qsTr("Connect"); onClicked: wk.add() }
            }
        }
    }
}
