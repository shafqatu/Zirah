import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Network (the canvas board "Connectivity"): the Wi-Fi
// network you're on, with its signal, band and speed, and the others nearby
// on a radar (nearer the middle, stronger); every network with its signal
// and security; one network's details, with whether it's metered; the wired
// network; and live cards for VPN, Hotspot, Metered networks and Data used,
// each opening its own page here (NetVpnPage.qml, NetHotspotPage.qml…; the
// boards "VPN", "Hotspot" and "Metered networks"). Built on iwd and
// systemd-networkd; VPNs, the hotspot and metered networks are run by
// Zirah's security service (NetExtras). Passwords are asked by the shell's
// card, whichever app started the joining, and iwd keeps them.
//
// Its own pages open from the command line too: --page network/vpn,
// network/vpn/<id>, network/vpn/new, network/vpn/add, network/vpn/qr,
// network/hotspot, network/hotspot/settings, network/metered,
// network/metered/guesses, network/data, network/details, network/saved
// (the list of saved networks open); a WireGuard VPN's
// post-quantum keys (the board "Rosenpass"): network/vpn/<id>/pq, and its
// sheets network/vpn/<id>/pq-setup, …/pq-server, …/pq-keys; Tailscale (the
// board "Tailscale"): network/vpn/add/tailscale, network/tailscale,
// network/tailscale/signin, network/tailscale/exit, network/tailscale/reach.
// For pictures of the pages without the security service (ZIRAH_NET_SAMPLE): "…/add/sample",
// "…/qr/sample" and "…/new/sample" show what was read or typed from the
// sample, and "…@600" scrolls the page down that far.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#06B6D4"
    readonly property var hue: Paint.hue(hueColor, t, c)
    // Which of the Network pages: "" (this one), details, vpn, vpn-one,
    // vpn-pq, vpn-new, vpn-places, hotspot, hotspot-settings, metered, data, ts, ts-exit, ts-reach
    property string view: ""
    property string vpnId: ""                 // vpn-one: which VPN
    property string anchor: ""                // a part of a page to show first (metered: "guesses")
    readonly property bool showDetails: view === "details"
    property var info: ({})
    property bool showAll: false
    property bool askingHidden: false
    property bool showSaved: false            // the saved networks, in range or not, each with Forget
    // What the network services say (one place to read them)
    readonly property bool wifi: Network.wifiPresent
    readonly property bool powered: Network.powered
    readonly property var nets: Network.networks
    readonly property var current: Network.current
    readonly property var wired: Network.wired
    readonly property string hereName: current.name || ""
    readonly property var trust: Sharing.network || ({})
    // The network you're on, as iwd describes it (band, speed): read now and then
    property var live: ({})
    readonly property var liveWords: (live.signalWords || "").split(", ").filter((w) => w !== "")

    Component.onCompleted: if (Network.wifiPresent && Network.powered) Network.scan()
    onHostChanged: if (host && host.subPage) Qt.callLater(() => page.openSub(host.subPage))
    // Asked again while this page shows (the shell's Quick settings and notes:
    // Shell.openSettingsPage("network/vpn"), "network/hotspot", "network/data"…)
    Connections {
        target: ControlPanel
        function onPageRequested(p) {
            if (p === "network") page.go("")
            else if (p.startsWith("network/")) page.openSub(p.slice(8))
        }
    }
    // The network this computer goes out over, by name (for the VPN and hotspot drawings)
    // (a var of its own: Qt 6.8's compiled lookups crash on a map read in place, in a typed block)
    readonly property var net: NetExtras.network || ({})
    // (the security service's words for one without a name are English)
    readonly property string uplinkGiven: net.name === "this wired network" || net.name === "this Wi-Fi network" ? "" : net.name || ""
    readonly property string uplinkName: uplinkGiven || hereName
                                         || (wired.connected ? qsTr("the wired network") : qsTr("this network"))
    // A sentence that may begin with "the wired network"; a network's own name stays as it's written
    function sentence(s) { return uplinkGiven || hereName ? s : s.charAt(0).toUpperCase() + s.slice(1) }

    // ---- the pages ----
    function go(v, id) {
        if (id !== undefined) vpnId = id
        if (v !== "metered") anchor = ""
        if (v === "details") info = Network.details()
        view = v || ""
        scrollTop()
    }
    function scrollTop() {
        let p = page.parent
        while (p && p.contentY === undefined) p = p.parent
        if (p) p.contentY = 0
    }
    // "vpn", "vpn/<id>", "vpn/add", "hotspot/settings"… (Control Panel's --page network/…)
    function openSub(s) {
        // "…@600": then scrolled down that far (pictures of a page's lower half)
        const down = s.match(/@(\d+)$/)
        if (down) { s = s.slice(0, down.index); scrollLater.y = parseInt(down[1]); scrollLater.restart() }
        const parts = s.split("/")
        vpnSheets.closeAll()
        if (parts[0] === "vpn") {
            if (parts[1] === "new") { go("vpn-new"); if (parts[2] === "sample") Qt.callLater(() => subLoader.item && subLoader.item.fillSample()) }
            else if (parts[1] === "add" && parts[2] === "tailscale") { go("vpn"); vpnSheets.openTailscale() }
            else if (parts[1] === "add") { go("vpn"); vpnSheets.openAdd(parts[2] === "sample") }
            else if (parts[1] === "work") { go("vpn"); if (parts[2] === "sample") vpnSheets.sampleOf("work"); else vpnSheets.openWork("") }
            else if (parts[1] === "provider") { go("vpn"); vpnSheets.openProvider(parts[2] || "nordvpn") }
            else if (parts[1] === "places" && parts[2] === "sample") { go("vpn-places", ""); Qt.callLater(() => subLoader.item && subLoader.item.fillSample()) }
            else if (parts[1] && parts[2] === "places") go("vpn-places", parts[1])
            else if (parts[1] === "qr") { go("vpn"); vpnSheets.openQr(parts[2] === "sample") }
            else if (parts[1] && parts[2] === "pq") go("vpn-pq", parts[1])
            else if (parts[1] && (parts[2] || "").startsWith("pq-")) { go("vpn-one", parts[1]); const what = parts[2].slice(3); Qt.callLater(() => page.openPq(what)) }
            else if (parts[1]) go("vpn-one", parts[1])
            else go("vpn")
        } else if (parts[0] === "tailscale") {
            if (parts[1] === "exit") go("ts-exit")
            else if (parts[1] === "reach") go("ts-reach")
            else { go("ts"); if (parts[1] === "signin") tsSignIn() }
        } else if (parts[0] === "hotspot") go(parts[1] === "settings" ? "hotspot-settings" : "hotspot")
        else if (parts[0] === "metered") { anchor = parts[1] || ""; go("metered") }
        else if (parts[0] === "data") go("data")
        else if (parts[0] === "details") go("details")
        else if (parts[0] === "saved") { showSaved = true; go("") }
    }
    function addVpn() { vpnSheets.openAdd(false) }
    // A kind that isn't WireGuard, typed in ("ikev2", "l2tp", "sstp")
    function typeVpn(kind) { vpnSheets.openWork("", kind) }
    // Tailscale: Add a VPN with its add-on picked; signing in
    function addTailscale() { vpnSheets.openTailscale() }
    function tsSignIn() { tsSignInSheet.open() }
    // A WireGuard VPN's post-quantum sheets ("setup", "server", "keys"), on its own page
    function openPq(what) { if (view === "vpn-one" && subLoader.item && subLoader.item.openPq) subLoader.item.openPq(what) }
    function pqSetup(id) { go("vpn-one", id); Qt.callLater(() => page.openPq("setup")) }
    Timer {
        id: scrollLater
        property int y: 0
        interval: 400
        onTriggered: {
            let p = page.parent
            while (p && p.contentY === undefined) p = p.parent
            if (p) p.contentY = Math.max(0, Math.min(p.contentHeight - p.height, y))
        }
    }
    // The security service names the network this computer is on: read it
    // again when that changes
    onHereNameChanged: {
        Sharing.refresh()
        if (showDetails && hereName === "") view = ""
        else if (showDetails) info = Network.details()
        liveRead.restart()
    }
    Timer { interval: 5000; repeat: true; running: page.showDetails; onTriggered: page.info = Network.details() }
    Timer { id: liveRead; interval: 300; onTriggered: page.live = page.hereName !== "" ? Network.details() : ({}) }
    Timer { interval: 20000; repeat: true; running: !page.showDetails && page.hereName !== ""; onTriggered: page.live = Network.details() }

    function openDetails() { go("details") }
    function strength(bars) { return bars >= 4 ? qsTr("strong signal") : bars === 3 ? qsTr("good signal") : bars === 2 ? qsTr("fair signal") : qsTr("weak signal") }
    function subFor(n) {
        if (Network.joining === n.path) return qsTr("Joining…")
        if (n.connected) return qsTr("Connected · %1").arg(n.security)
        if (n.known) return qsTr("Saved · %1").arg(n.autoConnect ? qsTr("joins by itself") : qsTr("joins when you choose it"))
        return n.security + (n.bars <= 1 ? " · " + qsTr("weak signal") : "")
    }
    // "Connected", "In range", "Last used 3 Dec 2026", then how it joins
    function subForSaved(n) {
        const where = n.connected ? qsTr("Connected") : n.inRange ? qsTr("In range")
                    : n.lastUsed > 0 ? qsTr("Last used %1").arg(new Date(n.lastUsed).toLocaleDateString(Qt.locale(), "d MMM yyyy")) : qsTr("Not used yet")
        return where + (n.type === "open" ? " · " + qsTr("no password") : "") + " · " + (n.autoConnect ? qsTr("joins by itself") : qsTr("joins when you choose it"))
    }
    function forgetSaved(n) {
        host.confirm.ask(qsTr("Forget %1?").arg(n.name),
                         n.type === "open" ? qsTr("This computer won’t join it by itself any more.") : qsTr("Removes the saved password. Joining again asks for it."),
                         qsTr("Forget"), () => Network.forgetSaved(n.path))
    }
    function speed(mbps) { return mbps >= 1000 ? qsTr("%1 Gb/s").arg(mbps / 1000) : qsTr("%1 Mb/s").arg(mbps) }
    // Where a network sits on the radar: nearer the middle, stronger (the
    // direction only spreads them out: Wi-Fi doesn't say where they are)
    function reach(n) {
        const dbm = n.dbm !== undefined && n.dbm < 0 ? n.dbm : -30 - (4 - (n.bars || 0)) * 15
        return Math.max(0, Math.min(1, (-dbm - 30) / 62))
    }

    // ---- pieces ----
    component Small: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component IconBox: Rectangle {
        property string path
        property bool tinted: true
        width: 40; height: 40; radius: page.c.square ? 0 : 10
        color: page.c.mono ? "transparent" : tinted ? page.hue.soft : Paint.alpha(page.c.text, 0.06)
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 2; color: parent.tinted ? page.hue.ink : page.c.text; path: parent.path }
    }
    // Wi-Fi's fan, lit as far as the signal reaches
    component Fan: Item {
        id: fan
        property int bars: 0
        property int size: 24
        property color lit: page.hue.ink
        property color dim: Paint.alpha(page.c.text, 0.18)
        width: size; height: size
        Repeater {
            model: [{ d: "M12 19.5h.01", need: 1, w: 3.4 }, { d: "M8.5 16a5 5 0 0 1 7 0", need: 2, w: 2.2 },
                    { d: "M5 12.5a10 10 0 0 1 14 0", need: 3, w: 2.2 }, { d: "M2 9a15 15 0 0 1 20 0", need: 4, w: 2.2 }]
            delegate: PathIcon {
                required property var modelData
                anchors.fill: parent
                size: fan.size; lineWidth: modelData.w
                path: modelData.d
                color: fan.bars >= modelData.need ? fan.lit : fan.dim
            }
        }
    }
    component Pill: Rectangle {
        property string text
        property string tone: ""          // ok, warn, or plain
        property bool monoFace: false
        readonly property color ink: page.c.mono ? page.c.text : tone === "ok" ? page.c.ok : tone === "warn" ? page.c.warn : page.c.text
        width: pillText.implicitWidth + 18; height: 22; radius: page.c.square ? 0 : 11
        color: page.c.mono ? page.c.bg : tone !== "" ? Paint.alpha(ink, page.t.dark ? 0.2 : 0.12) : (page.c.mono ? page.c.bg : page.c.card)
        border.width: page.c.mono || tone === "" ? 1 : 0; border.color: page.c.mono ? page.c.text : page.c.cardBorder
        Text { id: pillText; anchors.centerIn: parent; text: parent.text; color: parent.tone !== "" ? parent.ink : page.c.text
               font.family: parent.monoFace ? page.t.monoFont : page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium }
    }
    component LinkText: Text {
        id: lt
        property bool danger: false
        signal clicked()
        color: danger ? page.c.bad : page.c.accent
        font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
        font.underline: page.c.mono || ltMouse.containsMouse
        Accessible.role: Accessible.Button
        Accessible.name: text
        MouseArea { id: ltMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lt.clicked() }
    }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: page.c.divider }
    component SwitchRow: Item {
        id: sr
        property string title
        property string sub
        property bool checked
        property bool enabled: true
        property bool line: true
        signal toggled(bool on)
        width: parent ? parent.width : 0
        height: srCol.implicitHeight + 22
        Line { visible: sr.line }
        Column {
            id: srCol
            y: 11
            width: parent.width - srSwitch.width - 16
            spacing: 2
            Text { width: parent.width; text: sr.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
            Text { visible: sr.sub !== ""; width: parent.width; wrapMode: Text.Wrap; text: sr.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
        }
        Toggle { id: srSwitch; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: sr.title; checked: sr.checked; enabled: sr.enabled; onToggled: (on) => sr.toggled(on) }
    }
    component Fact: Item {
        id: f
        property string label
        property string value
        property string hint
        property bool mono: false
        property bool line: true
        width: parent ? parent.width : 0
        height: visible ? fCol.implicitHeight + 18 : 0
        Line { visible: f.line }
        Text { x: 10; y: 10; width: 140; text: f.label; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
        Column {
            id: fCol
            x: 160; y: 9
            width: parent.width - 170
            spacing: 2
            Text { width: parent.width; wrapMode: Text.WrapAnywhere; text: f.value; color: page.c.text
                   font.family: f.mono ? page.t.monoFont : page.t.font; font.pixelSize: Theme.fs(13) }
            Text { visible: f.hint !== ""; width: parent.width; wrapMode: Text.Wrap; text: f.hint; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
    }
    readonly property string wifiPath: "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01"
    readonly property string cablePath: "M7 3v5 M17 3v5 M5 8h14v5a7 7 0 0 1-14 0z M12 20v2"

    // ================= The list =================
    Column {
        visible: page.view === ""
        width: parent.width
        spacing: 14

        // ---- Wi-Fi: the network you're on, and the radar ----
        PageHero {
            visible: page.wifi
            width: parent.width
            hue: page.hueColor
            padding: 18
            Row {
                width: parent.width
                spacing: 20
                Column {
                    width: parent.width - radar.width - 20
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 12
                    Item {
                        width: parent.width; height: Math.max(64, wifiWords.implicitHeight)
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 64; height: 64; radius: page.c.square ? 0 : 32
                            color: page.c.mono ? page.c.bg : page.c.card
                            border.width: page.c.mono ? 1 : 2; border.color: page.c.mono ? page.c.text : page.hue.line
                            Fan { anchors.centerIn: parent; anchors.verticalCenterOffset: -2; size: 38; bars: page.powered ? (page.hereName ? (page.current.bars || 0) : 0) : 0 }
                        }
                        Column {
                            id: wifiWords
                            x: 80; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 80 - wifiSwitch.width - 12
                            spacing: 2
                            Text { text: qsTr("WI-FI"); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: !page.powered ? qsTr("Off") : page.hereName ? page.hereName : Network.state === "connecting" ? qsTr("Joining…") : qsTr("Not connected")
                                color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.DemiBold
                            }
                            // Off: a card being restarted, or the computer's own key to press (Fn+F3), says so
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                wrapMode: Text.Wrap; maximumLineCount: 3
                                text: !page.powered ? (Network.busy || Network.blockedWords || qsTr("Turn it on to see the networks nearby"))
                                    : page.hereName ? qsTr("Connected · %1").arg(page.strength(page.current.bars || 0))
                                    : qsTr("On · %1 networks nearby").arg(page.nets.length)
                                color: page.hereName ? page.c.ok : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium
                            }
                        }
                        Toggle { id: wifiSwitch; anchors.right: parent.right; anchors.top: parent.top; anchors.topMargin: 4; name: qsTr("Wi-Fi"); checked: page.powered; onToggled: (on) => Network.setPowered(on) }
                    }
                    // Band, speed, security and address of the network you're on
                    Flow {
                        visible: page.hereName !== ""
                        width: parent.width
                        spacing: 6
                        Repeater { model: page.liveWords; delegate: Pill { required property string modelData; text: modelData } }
                        Pill { visible: !!(page.live.securityName || page.current.security); text: page.live.securityName || page.current.security || ""
                               tone: page.current.type === "open" || page.current.type === "wep" ? "warn" : "" }
                        Pill { visible: !!page.live.address; text: page.live.address || ""; monoFace: true }
                    }
                    Row {
                        visible: page.hereName !== ""
                        spacing: 10
                        PushButton { fontSize: 12; text: qsTr("Details…"); onClicked: page.openDetails() }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: page.current.autoConnect !== false ? qsTr("Joins by itself when it’s in range") : qsTr("Joins when you choose it")
                               color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    Small {
                        visible: page.hereName === "" && page.powered
                        width: parent.width
                        text: qsTr("Pick a network below to join it. Saved networks join by themselves.")
                    }
                }
                // The radar: this computer in the middle, the networks around it
                Item {
                    id: radar
                    width: 236; height: 236
                    anchors.verticalCenter: parent.verticalCenter
                    readonly property real r: width / 2
                    Accessible.role: Accessible.Graphic
                    Accessible.name: qsTr("%1 networks nearby; nearer the middle, stronger").arg(page.nets.length)
                    opacity: page.powered ? 1 : 0.5
                    Rectangle { anchors.fill: parent; radius: width / 2; color: page.c.mono ? page.c.bg : page.c.card; border.width: 1; border.color: page.c.mono ? page.c.text : page.hue.line }
                    Repeater {
                        model: [0.75, 0.5, 0.25]
                        delegate: Rectangle {
                            required property real modelData
                            anchors.centerIn: parent
                            width: radar.width * modelData; height: width; radius: width / 2
                            color: "transparent"; border.width: 1; border.color: page.c.mono ? page.c.text : page.hue.line
                            opacity: page.c.mono ? 1 : 0.8
                        }
                    }
                    Rectangle { x: radar.r - 0.5; y: 8; width: 1; height: radar.height - 16; color: page.c.mono ? page.c.text : page.hue.line; opacity: 0.5 }
                    Rectangle { y: radar.r - 0.5; x: 8; height: 1; width: radar.width - 16; color: page.c.mono ? page.c.text : page.hue.line; opacity: 0.5 }
                    // The sweep
                    Shape {
                        visible: !page.c.mono && page.powered
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: "transparent"
                            fillGradient: LinearGradient {
                                x1: radar.r; y1: radar.r; x2: radar.r * 1.7; y2: radar.r * 0.2
                                GradientStop { position: 0; color: Paint.alpha(page.hue.mid, 0.28) }
                                GradientStop { position: 1; color: Paint.alpha(page.hue.mid, 0.02) }
                            }
                            startX: radar.r; startY: radar.r
                            PathLine { x: radar.r; y: 1 }
                            PathArc { x: radar.r + radar.r * Math.sin(Math.PI / 3.2); y: radar.r - radar.r * Math.cos(Math.PI / 3.2); radiusX: radar.r - 1; radiusY: radar.r - 1 }
                            PathLine { x: radar.r; y: radar.r }
                        }
                    }
                    // The networks: the one you're on lit, saved ones ringed
                    Repeater {
                        model: page.powered ? page.nets.slice(0, 14) : []
                        delegate: Item {
                            id: blip
                            required property var modelData
                            required property int index
                            readonly property real d: 30 + page.reach(modelData) * (radar.r - 42)
                            // Spread round the circle (the golden angle), the network you're on up and to the right
                            readonly property real a: -0.6 + index * 2.39996
                            readonly property int size: modelData.connected === true ? 14 : modelData.known === true ? 10 : 8
                            x: radar.r + d * Math.cos(a) - size / 2
                            y: radar.r + d * Math.sin(a) - size / 2
                            width: size; height: size
                            Rectangle {
                                visible: blip.modelData.connected === true && !page.c.mono
                                anchors.centerIn: parent; width: parent.width + 10; height: width; radius: width / 2
                                color: Paint.alpha(page.c.accent, 0.22)
                            }
                            Rectangle {
                                anchors.fill: parent; radius: width / 2
                                color: blip.modelData.connected ? (page.c.mono ? page.c.text : page.c.accent)
                                     : blip.modelData.known ? (page.c.mono ? page.c.bg : page.c.card) : (page.c.mono ? page.c.text : page.hue.mid)
                                border.width: blip.modelData.known && !blip.modelData.connected ? 2 : page.c.mono ? 0 : 1.5
                                border.color: blip.modelData.known && !blip.modelData.connected ? (page.c.mono ? page.c.text : page.hue.ink) : (page.c.mono ? page.c.bg : page.c.card)
                            }
                            Text {
                                visible: blip.index < 4
                                readonly property bool leftSide: blip.x + blip.width / 2 > radar.r
                                x: leftSide ? -width - 4 : parent.width + 4
                                anchors.verticalCenter: parent.verticalCenter
                                width: Math.min(implicitWidth, 92); elide: Text.ElideRight
                                text: blip.modelData.name
                                color: blip.modelData.connected ? page.c.text : page.c.muted
                                font.family: page.t.font; font.pixelSize: Theme.fs(10); font.weight: blip.modelData.connected ? Font.DemiBold : Font.Normal
                            }
                        }
                    }
                    // This computer
                    Rectangle {
                        anchors.centerIn: parent
                        width: 26; height: 26; radius: 13
                        color: page.c.mono ? page.c.text : page.hue.deep
                        PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.2; color: page.c.mono ? page.c.bg : "#FFFFFF"; path: "M4 6h16v10H4z M2 19h20" }
                    }
                    Text {
                        visible: !page.powered
                        anchors.horizontalCenter: parent.horizontalCenter; y: parent.height * 0.66
                        text: qsTr("Wi-Fi is off"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
            }
        }

        // ---- No Wi-Fi: the wired network leads ----
        PageHero {
            visible: !page.wifi
            width: parent.width
            hue: page.hueColor
            padding: 18
            Column {
                width: parent.width
                spacing: 10
                Item {
                    width: parent.width; height: 64
                    Rectangle {
                        width: 64; height: 64; radius: page.c.square ? 0 : 32
                        color: page.c.mono ? page.c.bg : page.c.card
                        border.width: page.c.mono ? 1 : 2; border.color: page.c.mono ? page.c.text : page.hue.line
                        PathIcon { anchors.centerIn: parent; size: 34; lineWidth: 1.8; color: page.wired.connected ? page.hue.ink : page.c.muted; path: page.cablePath }
                    }
                    Column {
                        x: 80; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 80
                        spacing: 2
                        Text { text: qsTr("WIRED"); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                        Text { width: parent.width; elide: Text.ElideRight
                               text: !page.wired.present ? qsTr("No network") : page.wired.connected ? qsTr("Connected by cable") : qsTr("Not connected")
                               color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight
                               text: !page.wired.present ? qsTr("No wired port on this computer") : page.wired.connected ? qsTr("Online") : qsTr("Plug in a cable and it joins by itself")
                               color: page.wired.connected ? page.c.ok : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Medium }
                    }
                }
                Flow {
                    visible: page.wired.connected === true
                    width: parent.width
                    spacing: 6
                    Pill { visible: page.wired.speed > 0; text: page.speed(page.wired.speed || 0) }
                    Pill { visible: !!page.wired.iface; text: page.wired.iface || ""; monoFace: true }
                    Pill { visible: !!page.wired.address; text: page.wired.address || ""; monoFace: true }
                }
                Small { width: parent.width; text: qsTr("This computer has no Wi-Fi, or the Wi-Fi service isn’t running. Virtual machines show only the wired network.") }
                // On the cable (and not on Wi-Fi): trust it here
                Rectangle {
                    visible: page.wired.connected === true && page.hereName === "" && Sharing.service
                    width: parent.width; height: heroTrust.height
                    radius: page.c.itemRadius
                    color: page.c.mono ? page.c.bg : page.c.card
                    border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
                    SwitchRow {
                        id: heroTrust
                        x: 14; width: parent.width - 28
                        line: false
                        title: qsTr("Trust this network")
                        sub: qsTr("Remote access and apps you let accept connections can be reached here (Security Center)")
                        checked: page.trust.trusted === true
                        enabled: !Sharing.busy
                        onToggled: (on) => Sharing.setTrusted(on)
                    }
                }
            }
        }

        // ---- Every network ----
        Card {
            visible: page.wifi && page.powered
            width: parent.width
            padding: 12
            Item {
                width: parent.width; height: 34
                Row {
                    x: 4; anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    Text { id: netsTitle; text: qsTr("Networks"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                           Accessible.role: Accessible.Heading; Accessible.name: text }
                    Text { anchors.baseline: netsTitle.baseline; text: Network.scanning ? qsTr("Looking…") : page.nets.length === 1 ? qsTr("1 in range") : qsTr("%1 in range").arg(page.nets.length)
                           color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
            Text {
                visible: page.nets.length === 0
                width: parent.width; height: 40; verticalAlignment: Text.AlignVCenter; leftPadding: 4
                text: Network.scanning ? qsTr("Looking for networks…") : qsTr("No networks nearby.")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
            }
            Repeater {
                model: page.showAll ? page.nets : page.nets.slice(0, 8)
                delegate: Rectangle {
                    id: netRow
                    required property var modelData
                    required property int index
                    readonly property var n: modelData
                    width: parent.width
                    height: 54
                    radius: page.c.itemRadius
                    color: n.connected ? (page.c.mono ? Qt.rgba(0, 0, 0, 0.06) : Paint.alpha(page.c.accent, page.t.dark ? 0.16 : 0.08))
                                       : rowMouse.containsMouse ? Paint.alpha(page.c.text, 0.03) : "transparent"
                    MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.NoButton }
                    Line { visible: netRow.index > 0 && !netRow.n.connected && !(netRow.index === 1 && page.nets[0].connected); opacity: 0.7 }
                    Rectangle {
                        x: 8; anchors.verticalCenter: parent.verticalCenter
                        width: 36; height: 36; radius: page.c.square ? 0 : 18
                        color: page.c.mono ? page.c.bg : netRow.n.connected ? page.hue.soft : Paint.alpha(page.c.text, 0.05)
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        Fan { id: rowFan; anchors.centerIn: parent; anchors.verticalCenterOffset: -1; size: 20; bars: netRow.n.bars
                              lit: netRow.n.connected ? page.hue.ink : page.c.text
                              Accessible.role: Accessible.Indicator
                              Accessible.name: qsTr("%1 of 4 bars").arg(netRow.n.bars)
                              HoverHandler { id: fanHover } }
                        HoverTip { target: rowFan; hovered: fanHover.hovered; text: qsTr("%1 of 4 bars").arg(netRow.n.bars) }
                    }
                    Column {
                        x: 56; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 56 - lock.width - act.width - 40
                        spacing: 1
                        Text { width: parent.width; elide: Text.ElideRight; text: netRow.n.name; color: page.c.text
                               font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: netRow.n.connected ? Font.DemiBold : Font.Medium }
                        Text { width: parent.width; elide: Text.ElideRight; text: page.subFor(netRow.n)
                               color: netRow.n.connected ? page.c.ok : (netRow.n.type === "open" || netRow.n.type === "wep") && !netRow.n.known ? page.c.warn : page.c.muted
                               font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    }
                    PathIcon {
                        id: lock
                        visible: netRow.n.type !== "open"
                        anchors.right: act.left; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                        size: 14; color: page.c.muted
                        path: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3"
                        Accessible.role: Accessible.Indicator
                        Accessible.name: qsTr("Needs a password")
                        HoverHandler { id: lockHover }
                        HoverTip { target: lock; hovered: lockHover.hovered; text: qsTr("Needs a password") }
                    }
                    LinkText {
                        id: act
                        anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                        visible: Network.joining !== netRow.n.path && (netRow.n.connected || netRow.n.canJoin !== false)
                        text: netRow.n.connected ? qsTr("Details") : qsTr("Join")
                        onClicked: netRow.n.connected ? page.openDetails() : Network.join(netRow.n.path)
                    }
                }
            }
            LinkText {
                visible: !page.showAll && page.nets.length > 8
                x: 10; height: 28; verticalAlignment: Text.AlignVCenter
                text: qsTr("Show all %1 networks").arg(page.nets.length)
                onClicked: page.showAll = true
            }
            Text {
                visible: Network.error !== ""
                x: 10; width: parent.width - 20; wrapMode: Text.Wrap
                topPadding: 6; bottomPadding: 6
                text: Network.error
                color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
            }
            // A network that doesn't show its name
            Row {
                visible: page.askingHidden
                x: 10; width: parent.width - 20
                topPadding: 8; bottomPadding: 4
                spacing: 8
                Field {
                    id: hiddenName
                    width: parent.width - hiddenJoin.width - hiddenCancel.width - 16
                    placeholder: qsTr("The network’s name, exactly")
                    name: qsTr("Network name")
                    onAccepted: if (text.trim() !== "") { Network.joinHidden(text.trim()); page.askingHidden = false }
                }
                PushButton { id: hiddenCancel; fontSize: 12; text: qsTr("Cancel"); onClicked: page.askingHidden = false }
                PushButton { id: hiddenJoin; fontSize: 12; primary: true; enabled: hiddenName.text.trim() !== ""; text: qsTr("Join")
                             onClicked: { Network.joinHidden(hiddenName.text.trim()); page.askingHidden = false } }
            }
            Item {
                width: parent.width; height: 38
                Line {}
                Row {
                    x: 10; anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 4
                    spacing: 18
                    LinkText { text: qsTr("Other network…"); onClicked: { page.askingHidden = true; hiddenName.text = ""; hiddenName.input.forceActiveFocus() } }
                    LinkText { text: Network.scanning ? qsTr("Looking…") : qsTr("Scan again"); onClicked: Network.scan() }
                }
                LinkText { anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; anchors.verticalCenterOffset: 4
                           visible: Network.saved.length > 0
                           text: page.showSaved ? qsTr("Hide saved networks") : qsTr("Saved networks (%1)").arg(Network.saved.length)
                           onClicked: page.showSaved = !page.showSaved }
            }
            // Every network this computer keeps, also the ones far away
            Column {
                visible: page.showSaved && Network.saved.length > 0
                width: parent.width
                topPadding: 4
                Small { x: 10; width: parent.width - 20; bottomPadding: 6
                        text: qsTr("This computer keeps these networks and their passwords. Forget the ones you don’t use any more.") }
                Repeater {
                    model: Network.saved
                    delegate: Item {
                        id: savedRow
                        required property var modelData
                        width: parent.width; height: 48
                        Line { opacity: 0.7 }
                        PathIcon {
                            x: 18; anchors.verticalCenter: parent.verticalCenter
                            size: 16; lineWidth: 2; path: page.wifiPath
                            color: savedRow.modelData.inRange ? page.hue.ink : page.c.muted
                        }
                        Column {
                            x: 56; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 56 - savedForget.width - 32
                            spacing: 1
                            Text { width: parent.width; elide: Text.ElideRight; text: savedRow.modelData.name; color: page.c.text
                                   font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                            Text { width: parent.width; elide: Text.ElideRight; text: page.subForSaved(savedRow.modelData)
                                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                        LinkText {
                            id: savedForget
                            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                            danger: true
                            text: qsTr("Forget")
                            Accessible.name: qsTr("Forget %1").arg(savedRow.modelData.name)
                            onClicked: page.forgetSaved(savedRow.modelData)
                        }
                    }
                }
            }
        }

        // ---- Wired (beside Wi-Fi) ----
        Card {
            visible: page.wifi
            width: parent.width
            padding: 16
            Row {
                width: parent.width
                spacing: 14
                IconBox { path: page.cablePath; tinted: page.wired.connected === true }
                Column {
                    width: parent.width - 54 - wiredPill.width - 14
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    Text { text: qsTr("Wired"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: !page.wired.present ? qsTr("No wired port on this computer")
                            : page.wired.connected ? [qsTr("Connected"), page.wired.speed > 0 ? page.speed(page.wired.speed) : "", page.wired.address || ""].filter((s) => s !== "").join(" · ")
                            : qsTr("Not connected · plug in a cable and it joins by itself")
                        color: page.wired.connected ? page.c.ok : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Pill { id: wiredPill; anchors.verticalCenter: parent.verticalCenter; visible: page.wired.present === true
                       text: page.wired.connected ? qsTr("Connected") : qsTr("Not connected"); tone: page.wired.connected ? "ok" : "" }
            }
            // On the cable (and not on Wi-Fi): trust it here
            Item {
                visible: page.wired.connected === true && page.hereName === "" && Sharing.service
                x: 54; width: parent.width - 54; height: visible ? wiredTrust.height + 8 : 0
                SwitchRow {
                    id: wiredTrust
                    y: 8
                    title: qsTr("Trust this network")
                    sub: qsTr("Remote access and apps you let accept connections can be reached here (Security Center)")
                    checked: page.trust.trusted === true
                    enabled: !Sharing.busy
                    onToggled: (on) => Sharing.setTrusted(on)
                }
            }
        }

        // ---- VPN, Hotspot, Metered networks and Data used: each live, each opens its page ----
        NetSummary { page: page; width: parent.width }
    }

    // ================= One network's details =================
    Column {
        visible: page.showDetails
        width: parent.width
        spacing: 14

        LinkText { text: qsTr("‹ Network"); onClicked: page.go("") }
        PageHero {
            width: parent.width
            hue: page.hueColor
            padding: 18
            Column {
                width: parent.width
                spacing: 10
                Row {
                    spacing: 16
                    Rectangle {
                        width: 56; height: 56; radius: page.c.square ? 0 : 28
                        color: page.c.mono ? page.c.bg : page.c.card
                        border.width: page.c.mono ? 1 : 2; border.color: page.c.mono ? page.c.text : page.hue.line
                        Fan { anchors.centerIn: parent; anchors.verticalCenterOffset: -2; size: 32; bars: page.info.bars || 0 }
                    }
                    Column {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Text { text: page.info.name || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
                        Text { text: qsTr("Connected · %1").arg(page.strength(page.info.bars || 0)); color: page.c.ok; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium }
                    }
                }
                Flow {
                    width: parent.width
                    spacing: 6
                    Repeater { model: (page.info.signalWords || "").split(", ").filter((w) => w !== ""); delegate: Pill { required property string modelData; text: modelData } }
                }
            }
        }
        // Metered or not: plan or data used, the choice, and what waits here
        NetThisNetwork { page: page; width: parent.width }
        Card {
            width: parent.width
            padding: 6
            Fact { line: false; label: qsTr("Signal"); value: [page.strength(page.info.bars || 0)].concat(page.info.signalWords ? [page.info.signalWords] : []).join(" · ") }
            Fact { label: qsTr("Security"); value: page.info.securityName || page.info.security || ""
                   hint: page.info.type === "open" ? qsTr("Others nearby can see what you send. Websites with a lock are still private.") : page.info.type === "wep" ? qsTr("Old and easy to break: use it only if there’s nothing else") : "" }
            Fact { label: qsTr("Address"); value: page.info.address || qsTr("None yet"); mono: !!page.info.address
                   hint: page.info.address6 ? qsTr("and %1 (IPv6)").arg(page.info.address6) : "" }
            Fact { visible: !!page.info.router; label: qsTr("Router"); value: page.info.router || ""; mono: true }
            Fact { visible: !!page.info.dns; label: qsTr("Names (DNS)"); value: page.info.dns || ""; mono: true
                   hint: qsTr("Strict in Security Center makes name lookups encrypted always") }
            Fact { label: qsTr("Hardware address"); value: (page.info.mac || "") + " · " + qsTr("private for this network"); mono: true
                   hint: qsTr("This network sees a different address than any other") }
        }
        Card {
            width: parent.width
            padding: 4
            Item {
                x: 12; width: parent.width - 24; height: col1.implicitHeight
                Column {
                    id: col1
                    width: parent.width
                    SwitchRow {
                        line: false
                        title: qsTr("Join by itself")
                        sub: qsTr("When this network is in range")
                        checked: page.current.autoConnect !== false
                        onToggled: (on) => Network.setAutoConnect(page.info.name, on)
                    }
                    SwitchRow {
                        visible: Sharing.service
                        title: qsTr("Trust this network")
                        sub: qsTr("Remote access and apps you let accept connections can be reached here (Security Center)")
                        checked: page.trust.trusted === true
                        enabled: !Sharing.busy
                        onToggled: (on) => Sharing.setTrusted(on)
                    }
                }
            }
        }
        Text {
            visible: Sharing.error !== ""
            width: parent.width; wrapMode: Text.Wrap
            text: Sharing.error
            color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            spacing: 12
            PushButton {
                danger: true
                text: qsTr("Forget this network")
                onClicked: { Network.forget(page.info.name); page.go("") }
            }
            Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Removes the saved password. Joining again asks for it.")
                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
        }
    }

    // ================= VPN, Hotspot, Metered networks, Data used =================
    Loader {
        id: subLoader
        width: parent.width
        readonly property string file: ({ "vpn": "NetVpnPage.qml", "vpn-one": "NetVpnOne.qml", "vpn-new": "NetVpnNew.qml", "vpn-places": "NetVpnPlaces.qml", "vpn-pq": "NetVpnPq.qml",
                                           "hotspot": "NetHotspotPage.qml", "hotspot-settings": "NetHotspotSettings.qml",
                                           "metered": "NetMeteredPage.qml", "data": "NetDataPage.qml",
                                           "ts": "NetTsPage.qml", "ts-exit": "NetTsExit.qml", "ts-reach": "NetTsReach.qml" })[page.view] || ""
        visible: file !== ""
        onFileChanged: {
            if (file === "") setSource("")
            else setSource(file, { page: page })
        }
    }
    // Add a VPN (a file, a QR code, typed in, or Tailscale), over the window
    NetVpnSheets { id: vpnSheets; host: page.host; page: page }
    // Signing in to Tailscale, over the window
    NetTsSignIn { id: tsSignInSheet; host: page.host; page: page }
}
