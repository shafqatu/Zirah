import QtQuick
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "PqTs.js" as P
import "VpnProviders.js" as V

// Adding a VPN (the boards "Any VPN", "VPN" and "Tailscale"): one question,
// who gives you the VPN? A provider by name (its three steps:
// NetVpnProvider), an address from work or school (Ferrix finds the kind:
// NetVpnWork), or five other ways: a file of any kind, a QR code, typed in,
// and Tailscale, a signed add-on fetched on first use, with its facts and its
// download. What was read is shown in plain words before anything is kept:
// the server, this computer's address, the names server, what goes through
// it, and anything left out (commands like PostUp, OpenVPN's up scripts) with
// why. The QR code is read on this computer (QrReader: the camera, part of
// the screen, or a picture) and its text read like a file. Files can be
// dropped on the sheet too.
Item {
    id: sh
    property var host
    property var page
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#4F46E5"
    readonly property var hue: Paint.hue(hueColor, t, c)
    // What was read: {text, fileName, preview: {…vpn…, ok, error}, error}
    property var result: null
    readonly property var preview: result && result.preview ? result.preview : null
    readonly property bool readOk: preview !== null && preview.ok === true
    property bool adding: false
    property bool allProviders: false
    readonly property bool many: result !== null && (result.places || []).length > 0
    property string certPass: ""          // given with the file, set once it's added
    property string qrTab: "camera"       // camera | screen | file
    property var qrResult: null           // the same as result, from a code
    readonly property var qrPreview: qrResult && qrResult.preview ? qrResult.preview : null
    // Tailscale, the fourth way: the add-on's facts and its download
    property bool tsPick: false
    property bool installing: false
    readonly property var teal: Paint.hue("#0F766E", t, c)
    readonly property var ts: NetExtras.tailscale || ({})
    readonly property var addon: NetExtras.tailscaleAddon || ({})
    readonly property bool downloading: installing || addon.state === "downloading" || NetExtras.busy === "ts-install"
    width: 0; height: 0
    visible: false

    function openAdd(sample) {
        result = null
        adding = false
        tsPick = false
        allProviders = false
        askField.text = ""
        certPassField.text = ""
        NetExtras.clearError()
        addSheet.open = true
        if (sample) showSample(false)
        else Qt.callLater(() => askField.input.forceActiveFocus())
    }
    // Another page was asked for (a search, Quick settings): no sheet stays over it
    function closeAll() { for (const s of [addSheet, qrSheet, providerSheet, workSheet]) s.close() }
    function openProvider(id) { addSheet.open = false; providerSheet.open(id) }
    function openWork(address, kind) {
        addSheet.open = false
        workSheet.open(address || "", null)
        if (kind) { workSheet.byHand = true; workSheet.picked = kind }
    }
    function sampleOf(what) { if (what === "work") workSheet.showSample(); else openProvider(what) }
    // Return in the one field: the provider it means, or the address
    function answerQuestion() {
        const q = askField.text.trim()
        if (q === "") return
        if (V.isAddress(q)) { openWork(q); return }
        const l = V.matching(q)
        if (l.length) openProvider(l[0].id)
    }
    function show(r) {
        tsPick = false
        result = r
        nameField.text = r.preview ? (r.places ? (V.list.find((p) => V.squeeze(r.fileName).indexOf(p.id) >= 0) || {}).name || r.preview.name || "" : r.preview.name || "") : ""
    }
    function openQr(sample) {
        qrResult = null
        adding = false
        qrTab = "camera"
        reader.reset()
        NetExtras.clearError()
        addSheet.open = false
        qrSheet.open = true
        if (sample) showSample(true)
    }
    // For pictures of the sheets without the service (--page network/vpn/add/sample,
    // …/qr/sample): the first VPN in the list, as if its file or code were read
    function showSample(fromQr) {
        const v = ((NetExtras.vpn || {}).list || [])[0]
        if (!v) return
        const r = { text: "", fileName: fromQr ? "qr" : "brightline-ams.conf", preview: Object.assign({ ok: true, error: "" }, v), error: "" }
        if (fromQr) qrResult = r
        else { result = r; nameField.text = v.name }
    }
    // Tailscale: here already (its page, and signing in), or the add-on to get
    function pickTailscale() {
        if (ts.present === true) {
            addSheet.open = false
            page.go("ts")
            if ((ts.user || "") === "") page.tsSignIn()
            return
        }
        result = null
        tsPick = true
    }
    function openTailscale() {
        openAdd(false)
        result = null
        tsPick = true
    }
    function getTailscale() {
        if (addon.available !== true || downloading) return
        installing = true
        NetExtras.installTailscale()
    }
    function chooseFile() {
        const files = reader.findFiles([".conf", ".ovpn", ".zip", ".mobileconfig", ".sswan", ".p12", ".pfx"])
        if (!files.length) {
            host.toast(qsTr("No VPN files in Downloads, Documents or on the Desktop. Save the file there, or drop it on this window."))
            return
        }
        host.picker.open(qsTr("Choose the VPN’s file"), files.map((f) => ({ value: f.path, label: f.name, sub: f.folder })), "", (path) => sh.readFile(path))
    }
    function readFile(path) {
        if (path.startsWith("file:")) path = decodeURIComponent(path.replace(/^file:\/\//, ""))
        const r = VpnFinder.read(path)
        // A certificate is for a server that isn't in it: Work or school asks for that
        if (r.p12) { addSheet.open = false; workSheet.open("", r); return }
        show(r)
    }
    function readCode(text) {
        qrResult = NetExtras.readVpnText(text, "qr")
    }
    function add(r, name) {
        if (!r || !r.preview || !r.preview.ok || NetExtras.busy === "vpn-add") return
        adding = true
        if (r.places) { VpnFinder.addPlaces({ name: name, place: r.places[0].i }, false); return }
        certPass = r.preview.certificate ? certPassField.text : ""
        NetExtras.addVpn(r.text, r.fileName || "", name, certPass === "")
    }
    Connections {
        target: NetExtras
        function onVpnAdded(id) {
            if (!sh.adding) return
            sh.adding = false
            const places = sh.many && addSheet.open
            addSheet.open = false
            qrSheet.open = false
            certPassField.text = ""
            if (places) { sh.page.go("vpn-places", id); return }
            if (sh.certPass !== "") { NetExtras.setVpn(id, { certPass: sh.certPass }); sh.certPass = ""; NetExtras.connectVpn(id) }
            sh.page.go("vpn")
        }
        function onErrorChanged() { if (NetExtras.error !== "") { sh.adding = false; sh.installing = false } }
        // The add-on is merged: on to signing in
        function onChanged() {
            if (sh.installing && sh.ts.present === true) {
                sh.installing = false
                addSheet.open = false
                sh.page.go("ts")
                sh.page.tsSignIn()
            } else if (sh.installing && NetExtras.busy !== "ts-install" && sh.addon.state === "failed") sh.installing = false
        }
    }
    // Not known yet whether there's a Tailscale to get (no internet when the
    // desktop started, say): looked again while the sheet waits
    Timer {
        running: addSheet.open && sh.tsPick && sh.addon.available !== true && (sh.addon.offer === "asking" || sh.addon.offer === "unreachable")
        interval: 6000; repeat: true
        onTriggered: NetExtras.refresh()
    }
    QrReader {
        id: reader
        onFound: (text, source) => sh.readCode(text)
    }

    // ---- pieces ----
    component Small: Text { color: sh.c.muted; font.family: sh.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Title: Text { color: sh.c.text; font.family: sh.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
    // A fact read from the file: what, the value, and a quieter word after it
    component FactRow: Item {
        id: fr
        property string label
        property string value
        property string hint
        property bool mono: false
        property bool line: true
        property real labelW: 136
        width: parent ? parent.width : 0
        height: visible ? Math.max(28, frValue.implicitHeight + 12) : 0
        Rectangle { visible: fr.line; width: parent.width; height: 1; color: sh.c.divider }
        Text { x: 0; y: 7; width: fr.labelW; text: fr.label; color: sh.c.muted; font.family: sh.t.font; font.pixelSize: Theme.fs(12.5) }
        Text {
            id: frValue
            x: fr.labelW + 8; y: 6
            width: parent.width - fr.labelW - 8
            wrapMode: Text.Wrap
            textFormat: Text.StyledText
            text: "<font face=\"" + (fr.mono ? sh.t.monoFont : sh.t.font) + "\">" + fr.value.replace(/&/g, "&amp;").replace(/</g, "&lt;") + "</font>"
                  + (fr.hint ? " <font color=\"" + sh.c.muted + "\">" + fr.hint.replace(/&/g, "&amp;").replace(/</g, "&lt;") + "</font>" : "")
            color: sh.c.text
            font.family: sh.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }
    // One of the three ways in
    component Way: Rectangle {
        id: way
        property string title
        property string sub
        property string icon
        property color hue
        property bool on: false
        signal clicked()
        width: ways.tileW; height: ways.tallest
        implicitHeight: wayCol.implicitHeight + 24
        radius: sh.c.square ? 0 : 10
        color: sh.c.mono ? sh.c.bg : on ? Paint.alpha(sh.c.accent, sh.t.dark ? 0.16 : 0.07) : wayMouse.containsMouse ? Paint.alpha(sh.c.text, 0.04) : sh.c.card
        border.width: on ? 2 : 1
        border.color: sh.c.mono ? sh.c.text : on ? sh.c.accent : sh.c.cardBorder
        Accessible.role: Accessible.Button
        Accessible.name: title
        Column {
            id: wayCol
            x: 12; y: 12
            width: parent.width - 24
            spacing: 8
            NetIconBox { width: 34; path: way.icon; hue: way.hue }
            Text { width: parent.width; text: way.title; color: sh.c.text; font.family: sh.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            Small { width: parent.width; text: way.sub }
        }
        MouseArea { id: wayMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: way.clicked() }
    }
    // The facts of a VPN as read: [label, value, hint, mono]
    function factsOf(p) {
        if (!p) return []
        const wg = p.kind === "wireguard", run = !wg && p.kind !== "openvpn"
        const rows = [[qsTr("Kind"), V.kindName(p), "", false]]
        if (run) {
            rows.push([qsTr("Server"), p.server || "", p.port && p.kind !== "ikev2" && p.kind !== "l2tp" ? qsTr("· port %1").arg(p.port) : "", false])
            rows.push([qsTr("Sign-in"), p.auth === "cert" || p.auth === "eap-tls" ? qsTr("This computer’s certificate") : p.auth === "psk" ? qsTr("A shared key") : qsTr("User name and password"),
                       p.user ? qsTr("as %1").arg(p.user) : p.certificate || p.auth === "psk" ? qsTr("from the file") : qsTr("asked when it connects"), false])
            rows.push([qsTr("Sends"), qsTr("What the server says"), qsTr("everything, or only your work’s addresses"), false])
            return rows
        }
        rows.push([qsTr("Server"), p.server || "", p.port ? (wg ? qsTr("· port %1").arg(p.port) : qsTr("· %1 %2").arg((p.proto || "udp").toUpperCase()).arg(p.port)) : "", false])
        if ((p.addresses || []).length) rows.push([qsTr("This computer"), p.addresses.map((a) => a.split("/")[0]).join(", "), "", true])
        else if (!wg) rows.push([qsTr("This computer"), qsTr("An address from the server"), qsTr("given when it connects"), false])
        if ((p.dns || []).length) rows.push([qsTr("Names (DNS)"), p.dns.join(", "), (p.domains || []).length && p.sends !== "all" ? qsTr("for %1").arg(p.domains.join(", ")) : qsTr("inside the tunnel"), true])
        else if (!wg) rows.push([qsTr("Names (DNS)"), qsTr("From the server"), qsTr("inside the tunnel"), false])
        rows.push([qsTr("Sends"), p.sends === "all" ? qsTr("Everything") : (p.allowedIps || []).length ? qsTr("Only these addresses") : qsTr("What the server says"),
                   p.sends === "all" ? qsTr("all of IPv4 and IPv6") : (p.allowedIps || []).join(", "), false])
        if (wg) rows.push([qsTr("Private key"), qsTr("Kept by the system"), qsTr("only the system can read it; never shown again"), false])
        if (p.psk) rows.push([qsTr("Pre-shared key"), qsTr("Kept by the system too"), qsTr("an extra lock"), false])
        if (p.signIn) rows.push([qsTr("Sign-in"), qsTr("User name and password"), p.challenge ? qsTr("and a %1, asked when it connects").arg(p.challenge.toLowerCase()) : qsTr("asked when it connects"), false])
        return rows
    }
    // What was left out, in plain words
    function leftOut(p, fromCode) {
        const w = (p && p.warnings) || []
        const out = []
        const cmds = w.filter((x) => /^(pre|post)(up|down)$/i.test(x))
        const what = fromCode ? qsTr("The code") : qsTr("The file")
        if (cmds.length) out.push(qsTr("%1 also has %2. Ferrix never runs commands from VPN files; the tunnel, the names and the kill switch work without them.").arg(what)
                                  .arg(cmds.length === 1 ? qsTr("a %1 command").arg(cmds[0]) : qsTr("%1 commands").arg(cmds.join(", "))))
        const scripts = w.filter((x) => ["up", "down", "down-pre", "route-up", "route-pre-down", "script-security", "plugin", "tls-verify", "ipchange", "learn-address"].indexOf(x) >= 0)
        if (scripts.length) out.push(qsTr("%1 asks to run programs (%2). Ferrix leaves them out and sets the names itself.").arg(what).arg(scripts.join(", ")))
        if (w.indexOf("peers") >= 0) out.push(qsTr("%1 names more than one server; Ferrix uses the first.").arg(what))
        return out
    }

    // ================= Add a VPN =================
    NetSheet {
        id: addSheet
        host: sh.host
        cardWidth: 760
        Accessible.name: qsTr("Add a VPN")
        acceptsFiles: true
        onFilesDropped: (urls) => sh.readFile(urls[0].toString())
        Column {
            width: parent.width
            spacing: 2
            Title { text: qsTr("Add a VPN") }
            Small { width: parent.width; text: qsTr("From a provider, your work or school, or a server of your own.") }
        }
        // ---- The one question ----
        Field {
            id: askField
            visible: sh.result === null && !sh.tsPick
            width: parent.width; height: 38
            name: qsTr("Who gives you the VPN?")
            placeholder: qsTr("A provider’s name, or the address your work gave you")
            input.activeFocusOnTab: true
            onAccepted: sh.answerQuestion()
        }
        // An address typed: which kind it is gets found out
        Rectangle {
            id: addressRow
            visible: askField.visible && V.isAddress(askField.text)
            width: parent.width; height: 52
            radius: sh.c.square ? 0 : 10
            color: sh.c.mono ? sh.c.bg : Paint.alpha(sh.hueColor, sh.t.dark ? 0.2 : 0.07)
            border.width: 1; border.color: sh.c.mono ? sh.c.text : sh.hue.line
            PathIcon { x: 14; anchors.verticalCenter: parent.verticalCenter; size: 20; color: sh.c.mono ? sh.c.text : sh.hue.ink; path: F.icons.server }
            Text { x: 46; width: parent.width - findButton.width - 70; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideMiddle; textFormat: Text.PlainText
                   text: qsTr("Ask %1 which kind of VPN it is").arg(askField.text.trim()); color: sh.c.text; font.family: sh.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            PushButton { id: findButton; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; primary: true; text: qsTr("Find it"); onClicked: sh.answerQuestion() }
        }
        Column {
            id: provs
            visible: askField.visible && !addressRow.visible
            width: parent.width
            spacing: 8
            readonly property bool searching: V.squeeze(askField.text) !== ""
            readonly property var shown: searching ? V.matching(askField.text) : sh.allProviders ? V.list : V.list.slice(0, 8)
            Text { text: qsTr("Providers"); color: sh.c.muted; font.family: sh.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Grid {
                id: provGrid
                width: parent.width
                columns: 4
                spacing: 9
                Repeater {
                    model: provs.shown
                    delegate: Rectangle {
                        id: prov
                        required property var modelData
                        width: (provGrid.width - 27) / 4; height: 54
                        radius: sh.c.square ? 0 : 11
                        color: sh.c.mono ? sh.c.bg : provArea.containsMouse ? Paint.alpha(sh.c.text, 0.05) : sh.c.card
                        border.width: activeFocus ? 2 : 1; border.color: activeFocus ? sh.c.accent : sh.c.mono ? sh.c.text : sh.c.cardBorder
                        activeFocusOnTab: true
                        Accessible.role: Accessible.Button; Accessible.name: modelData.name
                        Keys.onReturnPressed: sh.openProvider(modelData.id)
                        Keys.onSpacePressed: sh.openProvider(modelData.id)
                        VpnMark { x: 10; anchors.verticalCenter: parent.verticalCenter; text: prov.modelData.mark; hue: prov.modelData.hue }
                        Text { x: 54; width: parent.width - 62; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; lineHeight: 0.95
                               text: prov.modelData.name; color: sh.c.text; font.family: sh.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        MouseArea { id: provArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sh.openProvider(prov.modelData.id) }
                    }
                }
            }
            Small { visible: provs.searching && provs.shown.length === 0; width: parent.width; text: qsTr("Not one Ferrix knows by name. Their VPN works too if they give you a file: .ovpn, .conf or .zip.") }
            Text {
                visible: !provs.searching
                text: sh.allProviders ? qsTr("Any other provider with a .ovpn or .conf file works too: Open a file.") : qsTr("All %1, and any other provider with a file").arg(V.list.length)
                color: sh.allProviders ? sh.c.muted : sh.c.mono ? sh.c.text : sh.c.accent
                font.family: sh.t.font; font.pixelSize: Theme.fs(12.5); font.weight: sh.allProviders ? Font.Normal : Font.DemiBold
                activeFocusOnTab: !sh.allProviders
                font.underline: !sh.allProviders && (allArea.containsMouse || activeFocus)
                Accessible.role: Accessible.Button; Accessible.name: text
                Keys.onSpacePressed: sh.allProviders = true
                MouseArea { id: allArea; enabled: !sh.allProviders; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sh.allProviders = true }
            }
        }
        // Five other ways in
        Text { visible: askField.visible; text: qsTr("Or"); color: sh.c.muted; font.family: sh.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
        Row {
            id: ways
            width: parent.width
            spacing: 9
            readonly property real tileW: (width - 36) / 5
            readonly property real tallest: Math.max(w0.implicitHeight, w1.implicitHeight, w2.implicitHeight, w3.implicitHeight, w4.implicitHeight)
            Way { id: w0; icon: F.icons.server; hue: sh.hueColor; title: qsTr("Work or school")
                  sub: qsTr("Type its address: Ferrix finds out which kind it is"); onClicked: sh.openWork("") }
            Way { id: w1; on: sh.result !== null && !sh.tsPick; icon: F.icons.file; hue: "#0E7490"; title: qsTr("Open a file")
                  sub: ".conf, .ovpn, .zip, .mobileconfig, .sswan, .p12"; onClicked: { sh.tsPick = false; sh.chooseFile() } }
            Way { id: w2; icon: F.icons.qr; hue: "#15803D"; title: qsTr("Scan a code")
                  sub: qsTr("With the camera, the screen or a picture"); onClicked: sh.openQr(false) }
            Way { id: w3; icon: F.icons.type; hue: "#B45309"; title: qsTr("Type it in")
                  sub: qsTr("WireGuard, IKEv2, L2TP or SSTP, field by field"); onClicked: { addSheet.open = false; sh.page.go("vpn-new") } }
            Way { id: w4; on: sh.tsPick; icon: P.icons.mesh; hue: "#0F766E"; title: qsTr("Tailscale")
                  sub: sh.ts.present === true ? qsTr("Join your tailnet. The add-on is here") : qsTr("Your own devices as one network"); onClicked: sh.pickTailscale() }
        }

        // ---- Tailscale: what the add-on is, before it's fetched ----
        Rectangle {
            visible: sh.tsPick
            width: parent.width
            height: tsRow.implicitHeight + 28
            radius: sh.c.radius
            color: sh.c.card
            border.width: 1; border.color: sh.c.cardBorder
            Row {
                id: tsRow
                x: 14; y: 14
                width: parent.width - 28
                spacing: 18
                // Ferrix, sealed, and the add-on merged into it
                Column {
                    id: tsPic
                    width: 150
                    anchors.verticalCenter: parent.verticalCenter
                    Accessible.role: Accessible.Graphic
                    Accessible.name: qsTr("Tailscale, a signed add-on, merged into sealed Ferrix")
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 124; height: 50
                        radius: sh.c.square ? 0 : 8
                        color: sh.c.mono ? sh.c.bg : sh.t.dark ? Paint.alpha("#FFFFFF", 0.08) : sh.t.style === "unix" ? "#D3D6DE" : "#F1F5F9"
                        border.width: 1; border.color: sh.c.mono ? sh.c.text : sh.c.divider
                        Text { anchors.centerIn: parent; text: qsTr("Ferrix (sealed)"); color: sh.c.text; font.family: sh.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    }
                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 2; height: 14; color: sh.c.mono ? sh.c.text : sh.teal.mid }
                    Rectangle {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 96; height: 34
                        radius: sh.c.square ? 0 : 7
                        color: sh.c.mono ? sh.c.text : sh.teal.soft
                        border.width: 1; border.color: sh.c.mono ? sh.c.text : sh.teal.line
                        Row {
                            anchors.centerIn: parent
                            spacing: 5
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2.2; color: sh.c.mono ? sh.c.bg : sh.teal.ink; path: P.icons.mesh }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Tailscale"); color: sh.c.mono ? sh.c.bg : sh.teal.ink
                                   font.family: sh.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        }
                    }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; topPadding: 6; text: qsTr("a signed add-on"); color: sh.c.muted; font.family: sh.t.font; font.pixelSize: Theme.fs(11) }
                }
                Column {
                    width: parent.width - tsPic.width - 18
                    readonly property string arch: (ControlPanel.about.architecture || "").replace("x86_64", "x86-64").replace("aarch64", "arm64")
                    FactRow { line: false; labelW: 100; label: qsTr("What it is")
                              value: qsTr("Tailscale%1 for %2, made from Tailscale’s own Debian package (BSD-3)").arg((sh.ts.version || sh.addon.version) ? " " + (sh.ts.version || sh.addon.version) : "").arg(parent.arch || qsTr("this computer")) }
                    FactRow { labelW: 100; label: qsTr("Checked"); value: qsTr("With Tailscale’s signing key, then signed by Ferrix like every add-on") }
                    FactRow { labelW: 100; label: qsTr("Size")
                              value: sh.addon.size > 0 ? qsTr("%1 to download, %2 on disk").arg(P.mib(sh.addon.size)).arg(P.mib(sh.addon.installedSize || 0)) : qsTr("Shown once Ferrix’s updates list it") }
                    FactRow { labelW: 100; label: qsTr("Updates"); value: qsTr("With Ferrix’s updates; Tailscale’s own updater stays off") }
                    FactRow { labelW: 100; label: qsTr("Removing"); value: qsTr("Control Panel › Software, with the other add-ons; nothing of it stays behind") }
                }
            }
        }
        // The download, as it goes
        Column {
            visible: sh.tsPick && (sh.downloading || sh.addon.state === "failed")
            width: parent.width
            spacing: 5
            Item {
                width: parent.width; height: dlText.implicitHeight
                Text { id: dlText; text: sh.addon.state === "failed" ? qsTr("Tailscale didn’t arrive")
                                : NetExtras.busy === "ts-install" ? qsTr("Asking for an administrator’s password…")
                                : sh.addon.behind === true ? qsTr("Ferrix’s own update is being put in place; Tailscale comes right after.") : qsTr("Getting Tailscale…")
                       color: sh.addon.state === "failed" ? sh.c.bad : sh.c.text; font.family: sh.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text { anchors.right: parent.right; visible: sh.downloading && (sh.addon.progress || 0) > 0
                       text: qsTr("%1 of %2").arg(P.mib((sh.addon.size || 0) * (sh.addon.progress || 0) / 100)).arg(P.mib(sh.addon.size || 0))
                       color: sh.c.muted; font.family: sh.t.font; font.pixelSize: Theme.fs(12) }
            }
            Rectangle {
                visible: sh.addon.state !== "failed"
                width: parent.width; height: 8
                radius: sh.c.square ? 0 : 4
                color: sh.c.mono ? sh.c.bg : Paint.alpha(sh.c.text, sh.t.dark ? 0.12 : 0.08)
                border.width: sh.c.mono ? 1 : 0; border.color: sh.c.text
                Rectangle {
                    width: parent.width * Math.max(0.02, Math.min(1, (sh.addon.progress || 0) / 100)); height: parent.height
                    radius: parent.radius
                    color: sh.c.mono ? sh.c.text : "#0F766E"
                    Behavior on width { NumberAnimation { duration: Theme.dur } }
                }
            }
            Small { visible: sh.addon.state === "failed"; width: parent.width; color: sh.c.bad; text: sh.addon.error || qsTr("The download stopped. Trying again picks up where it left off.") }
        }

        // What was read
        Rectangle {
            visible: sh.result !== null
            width: parent.width
            height: readCol.implicitHeight + 24
            radius: sh.c.radius
            color: sh.c.card
            border.width: 1; border.color: sh.c.cardBorder
            Column {
                id: readCol
                x: 14; y: 12
                width: parent.width - 28
                spacing: 6
                Item {
                    width: parent.width; height: 24
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 8
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; color: sh.c.text; path: F.icons.file }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: sh.result ? (sh.result.fileName || "") : ""; color: sh.c.text
                               font.family: sh.t.monoFont; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    }
                    NetPill {
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        text: !sh.readOk ? qsTr("Can’t be used") : !sh.many ? qsTr("Read, nothing missing")
                            : sh.result.countries > 1 ? qsTr("%1 servers in %2 countries").arg(Number(sh.result.count).toLocaleString(Qt.locale(), "f", 0)).arg(sh.result.countries)
                            : qsTr("%1 servers").arg(Number(sh.result.count).toLocaleString(Qt.locale(), "f", 0))
                        tone: sh.readOk ? "ok" : "bad"
                    }
                }
                Text {
                    visible: !sh.readOk
                    width: parent.width; wrapMode: Text.Wrap
                    text: sh.result ? (sh.result.error || (sh.preview ? sh.preview.error : "") || qsTr("Ferrix couldn’t read it.")) : ""
                    color: sh.c.bad; font.family: sh.t.font; font.pixelSize: Theme.fs(12.5)
                }
                // The name, which can be changed now
                Item {
                    visible: sh.readOk
                    width: parent.width; height: 36
                    Text { y: 9; text: qsTr("Name"); color: sh.c.muted; font.family: sh.t.font; font.pixelSize: Theme.fs(12.5) }
                    Field { id: nameField; x: 144; y: 3; width: parent.width - 144; name: qsTr("The VPN’s name") }
                }
                // The certificate in it is locked with a password of its own
                Item {
                    visible: sh.readOk && sh.preview.certificate === true
                    width: parent.width; height: visible ? 36 : 0
                    Text { y: 9; width: 136; elide: Text.ElideRight; text: qsTr("Its password"); color: sh.c.muted; font.family: sh.t.font; font.pixelSize: Theme.fs(12.5) }
                    Field { id: certPassField; x: 144; y: 3; width: parent.width - 144; name: qsTr("The certificate’s password"); placeholder: qsTr("The certificate’s, if it has one"); input.echoMode: TextInput.Password }
                }
                Repeater {
                    model: sh.readOk ? (sh.many ? sh.factsOf(sh.preview).filter((f) => f[0] !== qsTr("Server") && f[0] !== qsTr("This computer")) : sh.factsOf(sh.preview)) : []
                    delegate: FactRow {
                        required property var modelData
                        label: modelData[0]; value: modelData[1]; hint: modelData[2]; mono: modelData[3]
                    }
                }
            }
        }
        // Left out, and why
        Repeater {
            model: sh.readOk ? sh.leftOut(sh.preview) : []
            delegate: Rectangle {
                required property string modelData
                width: parent.width
                height: warnText.implicitHeight + 20
                radius: sh.c.itemRadius
                color: sh.c.mono ? sh.c.bg : Paint.alpha(sh.c.warn, sh.t.dark ? 0.14 : 0.1)
                border.width: 1; border.color: sh.c.mono ? sh.c.text : Paint.alpha(sh.c.warn, 0.45)
                PathIcon { x: 12; y: 11; size: 16; lineWidth: 2.2; color: sh.c.mono ? sh.c.text : sh.c.warn; path: F.icons.warn }
                Text { id: warnText; x: 38; y: 10; width: parent.width - 50; wrapMode: Text.Wrap; text: modelData; color: sh.c.text
                       font.family: sh.t.font; font.pixelSize: Theme.fs(12.5) }
            }
        }
        Text {
            visible: NetExtras.error !== "" && addSheet.open
            width: parent.width; wrapMode: Text.Wrap
            text: NetExtras.error
            color: sh.c.bad; font.family: sh.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Item {
            width: parent.width
            height: Math.max(addNote.implicitHeight, addButtons.height)
            Small {
                id: addNote
                width: parent.width - addButtons.width - 20
                anchors.verticalCenter: parent.verticalCenter
                text: sh.tsPick ? (sh.addon.available === true ? qsTr("Needs an administrator’s password, like other add-ons. Ready in a minute, no restart.")
                                 : sh.addon.offer === "asking" ? qsTr("Asking Ferrix’s update server…")
                                 : sh.addon.offer === "unreachable" ? qsTr("Ferrix can’t reach its update server. Once this computer is online, this carries on by itself.")
                                                               : qsTr("Add-ons come with installed Ferrix, through its updates; this one doesn’t offer Tailscale."))
                    : sh.result === null ? qsTr("You can also drop a file on this window.")
                    : NetExtras.level === "strict" ? qsTr("Like Wi-Fi, anyone at this computer can use VPNs. Strict asks for an administrator’s password to add one.")
                                                   : qsTr("Like Wi-Fi, anyone at this computer can add and use VPNs. Strict asks for an administrator’s password.")
            }
            Row {
                id: addButtons
                anchors.right: parent.right
                spacing: 8
                PushButton { text: qsTr("Cancel"); onClicked: addSheet.close() }
                PushButton {
                    primary: true
                    visible: sh.tsPick
                    enabled: sh.addon.available === true && !sh.downloading
                    text: sh.downloading ? ((sh.addon.progress || 0) > 0 ? qsTr("Getting it… %1%").arg(sh.addon.progress) : qsTr("Getting it…"))
                        : sh.addon.state === "failed" ? qsTr("Try again")
                        : sh.addon.size > 0 ? qsTr("Get Tailscale · %1").arg(P.mib(sh.addon.size)) : qsTr("Get Tailscale")
                    onClicked: sh.getTailscale()
                }
                PushButton {
                    primary: true
                    visible: sh.result !== null && !sh.tsPick
                    enabled: sh.readOk && !sh.adding
                    text: sh.adding ? qsTr("Adding…") : sh.many ? qsTr("Choose a place") : qsTr("Add and connect")
                    onClicked: sh.add(sh.result, nameField.text)
                }
            }
        }
    }

    NetVpnProvider { id: providerSheet; host: sh.host; page: sh.page; sheets: sh }
    NetVpnWork { id: workSheet; host: sh.host; page: sh.page; sheets: sh }

    // ================= Scan a QR code =================
    NetSheet {
        id: qrSheet
        host: sh.host
        cardWidth: 720
        Accessible.name: qsTr("Scan a QR code")
        onOpenChanged: if (!open) sh.qrTab = "camera"
        Item {
            width: parent.width
            height: Math.max(qrHead.implicitHeight, tabs.height)
            Column {
                id: qrHead
                width: parent.width - tabs.width - 16
                spacing: 2
                Title { text: qsTr("Scan a QR code") }
                Small { width: parent.width; text: qsTr("The code your VPN provider shows for phone apps works here too.") }
            }
            Segmented {
                id: tabs
                anchors.right: parent.right
                options: [{ label: qsTr("Camera"), value: "camera" }, { label: qsTr("Part of the screen"), value: "screen" }, { label: qsTr("Picture file"), value: "file" }]
                current: sh.qrTab
                onPicked: (v) => { sh.qrTab = v; reader.reset() }
            }
        }
        Row {
            width: parent.width
            spacing: 18
            // ---- Where the code comes from ----
            Column {
                id: source
                width: Math.round((parent.width - 18) * 0.47)
                spacing: 6
                Rectangle {
                    id: viewer
                    width: parent.width
                    height: Math.round(width * 0.8)
                    radius: sh.c.square ? 0 : 12
                    color: sh.c.mono ? sh.c.bg : "#161A22"
                    border.width: sh.c.mono ? 1 : 0; border.color: sh.c.text
                    clip: true
                    // The camera, only while its tab shows and nothing has been read yet
                    Loader {
                        id: camLoader
                        anchors.fill: parent
                        active: qrSheet.open && sh.qrTab === "camera" && sh.qrResult === null
                        source: "NetQrCamera.qml"
                        onLoaded: item.reader = reader
                    }
                    // Read: a drawing of a code (the code itself holds a key, so it isn't shown again)
                    Rectangle {
                        visible: sh.qrResult !== null
                        anchors.centerIn: parent
                        width: Math.round(parent.height * 0.56); height: width
                        radius: sh.c.square ? 0 : 14
                        color: sh.c.mono ? sh.c.bg : "#FFFFFF"
                        border.width: sh.c.mono ? 2 : 0; border.color: sh.c.text
                        PathIcon { anchors.centerIn: parent; size: Math.round(parent.width * 0.72); lineWidth: 2.4; color: "#0F172A"; path: F.icons.qr }
                    }
                    // Screen and picture: what to do
                    Column {
                        visible: sh.qrTab !== "camera" && sh.qrResult === null
                        anchors.centerIn: parent
                        width: parent.width - 40
                        spacing: 10
                        PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 40; lineWidth: 1.6
                                   color: sh.c.mono ? sh.c.text : "#CBD5E1"; path: sh.qrTab === "screen" ? F.icons.area : F.icons.picture }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
                            text: sh.qrTab === "screen" ? qsTr("Draw a box round the code wherever it is on the screen: a web page, a PDF, a chat.")
                                                        : qsTr("A screenshot or a photo of the code, from Pictures, Downloads, Documents or the Desktop.")
                            color: sh.c.mono ? sh.c.text : "#E2E8F0"; font.family: sh.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        PushButton {
                            anchors.horizontalCenter: parent.horizontalCenter
                            primary: true
                            enabled: !reader.busy
                            text: reader.busy ? qsTr("Reading…") : sh.qrTab === "screen" ? qsTr("Pick the area…") : qsTr("Choose a picture…")
                            onClicked: {
                                if (sh.qrTab === "screen") { reader.readScreenArea(); return }
                                const files = reader.findFiles([".png", ".jpg", ".jpeg", ".webp", ".gif", ".bmp"])
                                if (!files.length) { sh.host.toast(qsTr("No pictures in Pictures, Downloads, Documents or on the Desktop.")); return }
                                sh.host.picker.open(qsTr("Choose a picture of the code"), files.map((f) => ({ value: f.path, label: f.name, sub: f.folder })), "",
                                                    (path) => reader.readFile(path))
                            }
                        }
                    }
                    // Corners, as a camera's finder
                    Repeater {
                        model: sh.qrTab === "camera" || sh.qrResult !== null ? 4 : 0
                        delegate: Item {
                            required property int index
                            readonly property real s: Math.round(viewer.height * 0.66)
                            x: (viewer.width - s) / 2 + (index % 2 ? s - 22 : 0)
                            y: (viewer.height - s) / 2 + (index > 1 ? s - 22 : 0)
                            width: 22; height: 22
                            Rectangle { x: index % 2 ? 19 : 0; width: 3; height: 22; color: sh.c.mono ? sh.c.text : "#FFFFFF" }
                            Rectangle { y: index > 1 ? 19 : 0; width: 22; height: 3; color: sh.c.mono ? sh.c.text : "#FFFFFF" }
                        }
                    }
                    Rectangle {
                        visible: sh.qrResult !== null
                        x: 10; y: parent.height - height - 10
                        width: badge.implicitWidth + 18; height: 24
                        radius: sh.c.square ? 0 : 12
                        color: sh.c.mono ? sh.c.bg : sh.qrPreview && sh.qrPreview.ok ? "#16A34A" : "#D97706"
                        border.width: sh.c.mono ? 1 : 0; border.color: sh.c.text
                        Row {
                            id: badge
                            anchors.centerIn: parent
                            spacing: 5
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.8; path: F.icons.check; color: sh.c.mono ? sh.c.text : "#FFFFFF" }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: sh.qrPreview && sh.qrPreview.ok ? qsTr("Read", "done") : qsTr("Read, but not a VPN")
                                   color: sh.c.mono ? sh.c.text : "#FFFFFF"; font.family: sh.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        }
                    }
                }
                Small {
                    width: parent.width
                    text: reader.error !== "" ? reader.error
                        : sh.qrResult !== null ? qsTr("Read. The camera is off.")
                        : sh.qrTab === "camera" ? (camLoader.item && camLoader.item.status !== "" ? camLoader.item.status : qsTr("Hold the code still in front of the camera for a moment."))
                        : sh.qrTab === "screen" ? qsTr("Ferrix Screenshot’s area picker opens; Esc cancels. Move this window aside first if it covers the code.")
                        : qsTr("The picture is read here and isn’t kept.")
                    color: reader.error !== "" ? sh.c.bad : sh.c.muted
                }
            }
            // ---- What was found ----
            Column {
                width: parent.width - source.width - 18
                spacing: 10
                Row {
                    visible: sh.qrResult !== null
                    spacing: 8
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2.6; path: sh.qrPreview && sh.qrPreview.ok ? F.icons.check : F.icons.warn
                               color: sh.c.mono ? sh.c.text : sh.qrPreview && sh.qrPreview.ok ? sh.c.ok : sh.c.warn }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: sh.qrPreview && sh.qrPreview.ok ? qsTr("Found a %1 VPN").arg(sh.qrPreview.kind === "openvpn" ? qsTr("OpenVPN") : qsTr("WireGuard"))
                                                              : qsTr("That code isn’t a VPN Ferrix can use")
                        color: sh.c.text; font.family: sh.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                    }
                }
                Text {
                    visible: sh.qrResult !== null && !(sh.qrPreview && sh.qrPreview.ok)
                    width: parent.width; wrapMode: Text.Wrap
                    text: sh.qrResult ? (sh.qrResult.error || (sh.qrPreview ? sh.qrPreview.error : "") || "") : ""
                    color: sh.c.bad; font.family: sh.t.font; font.pixelSize: Theme.fs(12.5)
                }
                // Before anything is read: what a code holds
                Column {
                    visible: sh.qrResult === null
                    width: parent.width
                    spacing: 8
                    Text { text: qsTr("Waiting for a code"); color: sh.c.text; font.family: sh.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Small { width: parent.width; text: qsTr("Providers show the code for their phone apps, usually beside a download link for the .conf file. Either works here.") }
                    // The three places a code can come from; the one in use lit
                    Repeater {
                        model: [["camera", F.icons.camera, qsTr("Camera"), qsTr("Hold it up; the camera turns off once it’s read")],
                                ["screen", F.icons.area, qsTr("Part of the screen"), qsTr("A box drawn round it on a web page or a PDF")],
                                ["file", F.icons.picture, qsTr("Picture file"), qsTr("A screenshot or a photo of it")]]
                        delegate: Rectangle {
                            required property var modelData
                            readonly property bool on: sh.qrTab === modelData[0]
                            width: parent.width
                            height: 44
                            radius: sh.c.itemRadius
                            color: on ? (sh.c.mono ? sh.c.bg : Paint.alpha(sh.c.accent, sh.t.dark ? 0.16 : 0.07)) : "transparent"
                            border.width: on ? 1 : 0; border.color: sh.c.mono ? sh.c.text : Paint.alpha(sh.c.accent, 0.4)
                            NetIconBox { x: 8; anchors.verticalCenter: parent.verticalCenter; width: 28; path: modelData[1]; hue: parent.on ? sh.hueColor : "#64748B" }
                            Column {
                                x: 46; anchors.verticalCenter: parent.verticalCenter
                                width: parent.width - 54
                                Text { text: modelData[2]; color: sh.c.text; font.family: sh.t.font; font.pixelSize: Theme.fs(12.5); font.weight: parent.parent.on ? Font.DemiBold : Font.Medium }
                                Text { width: parent.width; elide: Text.ElideRight; text: modelData[3]; color: sh.c.muted; font.family: sh.t.font; font.pixelSize: Theme.fs(11) }
                            }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { sh.qrTab = modelData[0]; reader.reset() } }
                        }
                    }
                }
                Rectangle {
                    visible: sh.qrPreview !== null && sh.qrPreview.ok === true
                    width: parent.width
                    height: qrFacts.implicitHeight + 14
                    radius: sh.c.radius
                    color: sh.c.card
                    border.width: 1; border.color: sh.c.cardBorder
                    Column {
                        id: qrFacts
                        x: 12; y: 7
                        width: parent.width - 24
                        FactRow { line: false; labelW: 66; label: qsTr("Name"); value: sh.qrPreview ? (sh.qrPreview.name || "") : "" }
                        FactRow { labelW: 66; label: qsTr("Server"); mono: true; value: sh.qrPreview ? (sh.qrPreview.server || "") + (sh.qrPreview.port ? ":" + sh.qrPreview.port : "") : "" }
                        FactRow { labelW: 66; label: qsTr("Sends"); value: sh.qrPreview && sh.qrPreview.sends === "all" ? qsTr("Everything (IPv4 and IPv6)") : sh.qrPreview ? (sh.qrPreview.allowedIps || []).join(", ") : "" }
                        FactRow { visible: sh.qrPreview !== null && (sh.qrPreview.dns || []).length > 0; labelW: 66; label: qsTr("Names"); mono: true
                                  value: sh.qrPreview ? (sh.qrPreview.dns || []).join(", ") : ""; hint: qsTr("in the tunnel") }
                    }
                }
                Repeater {
                    model: sh.qrPreview && sh.qrPreview.ok ? sh.leftOut(sh.qrPreview, true) : []
                    delegate: Small { required property string modelData; width: parent.width; text: modelData; color: sh.c.warn }
                }
                // The code holds a key: say so
                Rectangle {
                    visible: sh.qrPreview !== null && sh.qrPreview.ok === true && sh.qrPreview.kind !== "openvpn"
                    width: parent.width
                    height: keyNote.implicitHeight + 20
                    radius: sh.c.itemRadius
                    color: sh.c.mono ? sh.c.bg : Paint.alpha(sh.c.accent, sh.t.dark ? 0.14 : 0.07)
                    border.width: 1; border.color: sh.c.mono ? sh.c.text : Paint.alpha(sh.c.accent, 0.4)
                    PathIcon { x: 12; y: 11; size: 15; lineWidth: 2.2; color: sh.c.mono ? sh.c.text : sh.c.accent; path: F.icons.lock }
                    Text { id: keyNote; x: 36; y: 10; width: parent.width - 48; wrapMode: Text.Wrap; color: sh.c.text; font.family: sh.t.font; font.pixelSize: Theme.fs(12)
                           text: qsTr("The code holds this VPN’s private key: anyone who saw it can use the VPN as you. Ferrix keeps no picture, and the camera turns off as soon as the code is read.") }
                }
                Text {
                    visible: NetExtras.error !== "" && qrSheet.open
                    width: parent.width; wrapMode: Text.Wrap
                    text: NetExtras.error
                    color: sh.c.bad; font.family: sh.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { visible: sh.qrResult !== null; text: qsTr("Scan again"); onClicked: { sh.qrResult = null; reader.reset() } }
                    PushButton { text: qsTr("Cancel"); onClicked: qrSheet.close() }
                    PushButton {
                        primary: true
                        enabled: sh.qrPreview !== null && sh.qrPreview.ok === true && !sh.adding
                        text: sh.adding ? qsTr("Adding…") : qsTr("Add and connect")
                        onClicked: sh.add(sh.qrResult, sh.qrPreview.name || "")
                    }
                }
            }
        }
    }
}
