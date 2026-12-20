import QtQuick
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "VpnProviders.js" as V

// Network › VPN (the canvas board "VPN", step "VPN on"): the tunnel drawn as
// it runs (this computer, the network it's on, the encrypted tunnel, the
// VPN's server, the internet), every VPN with its switch, what went through
// the tunnel lately, and the three switches for the VPN in use: the kill
// switch, names through the tunnel, printers and shares here. With
// post-quantum keys (Rosenpass) the tunnel's second line says when the last
// key came. Tailscale, Ferrix's add-on, is listed with the VPNs (its own
// page: NetTsPage); tunnels other programs run (ZeroTier…) are listed, read
// only. All of it is run by Ferrix's security service (NetExtras).
Column {
    id: vp
    property var page
    spacing: 14
    width: parent ? parent.width : 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#4F46E5"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var deepInk: Paint.deep(heroHue, t, c)
    readonly property var vpn: NetExtras.vpn || ({})
    readonly property var list: vpn.list || []
    // Tunnels other programs run; Tailscale's own is listed with the VPNs once it's Ferrix's add-on
    readonly property var others: (vpn.others || []).filter((o) => !(tsHere && (/tailscale/i.test(o.program || "") || o.iface === "tailscale0")))
    readonly property string vstate: vpn.state || "off"
    readonly property var active: list.find((v) => v.id === vpn.active) || null
    readonly property bool connected: active !== null && vstate === "on"
    readonly property bool busyState: active !== null && ["connecting", "signin", "trying"].indexOf(vstate) >= 0
    // The VPN the switches below are for: the one in use, or the first
    readonly property var chosen: active || list[0] || null
    readonly property string uplink: page ? page.uplinkName : qsTr("this network")
    readonly property var knownNets: (NetExtras.network || {}).known || []
    readonly property var hueFor: [hueColor, "#0891B2", "#64748B", "#059669", "#D97706"]
    // Post-quantum keys on the VPN in use (Rosenpass, the board "Rosenpass"): the
    // tunnel's second line says when the last key came, or that none does
    readonly property bool pqOn: active !== null && active.pq !== undefined && active.pq.on === true && (connected || busyState)
    readonly property var pqLive: vpn.pqLive || ({})
    readonly property string pqState: pqOn ? (pqLive.state && pqLive.state !== "off" ? pqLive.state : "starting") : "off"
    readonly property bool pqTrouble: pqState === "plain" || pqState === "waiting"
    readonly property color heroHue: pqTrouble ? "#B45309" : hueColor
    property real now: Date.now() / 1000
    Timer { interval: 1000; repeat: true; running: vp.visible && vp.pqOn; onTriggered: vp.now = Date.now() / 1000 }
    // Tailscale (an add-on; the board "Tailscale"): listed with the VPNs, its own page
    readonly property var ts: NetExtras.tailscale || ({})
    readonly property var tsAddon: NetExtras.tailscaleAddon || ({})
    readonly property bool tsHere: ts.present === true && (ts.state || "absent") !== "absent"
    readonly property bool tsOffer: !tsHere && tsAddon.available === true

    function kindName(v) { return V.kindName(v) }
    function sendsWords(v) {
        if (v.sends === "all") return qsTr("everything goes through it")
        const ips = (v.allowedIps || []).join(", ")
        return ips ? qsTr("only these addresses (%1)").arg(ips) : qsTr("only some addresses")
    }
    function subFor(v) {
        const bits = [kindName(v)]
        if (v.places > 1) { bits.push(v.placeName || v.server); bits.push(qsTr("%1 servers").arg(Number(v.places).toLocaleString(Qt.locale(), "f", 0))); return bits.join(" · ") }
        if (v.web) bits.push(qsTr("signs in on its web page"))
        else if (v.signIn && v.kept !== true) bits.push(qsTr("asks for a password"))
        else if (v.kind !== "wireguard" && v.kind !== "openvpn" && !(v.allowedIps || []).length) bits.push(v.server || "")
        else bits.push(sendsWords(v))
        return bits.join(" · ")
    }
    function stateWords(v) {
        const s = v.id === vpn.active ? vp.vstate : (v.state || "off")
        return ({ on: [qsTr("Connected"), "ok"], connecting: [qsTr("Connecting…"), "warn"], signin: [qsTr("Signing in"), "warn"],
                  trying: [qsTr("Trying again"), "warn"], failed: [qsTr("Didn’t connect"), "bad"], blocked: [qsTr("Blocked"), "bad"] })[s] || [qsTr("Off"), ""]
    }
    function netName(id) {
        if (id === "any") return qsTr("any network")
        const k = knownNets.find((n) => n.id === id)
        return k ? k.name : ""
    }
    // "Brightline VPN · Amsterdam" → the server's name and its place
    function serverLabel(v) {
        if (!v) return [qsTr("Server"), ""]
        const parts = (v.name || "").split(" · ")
        return parts.length > 1 ? [parts[0], parts.slice(1).join(" · ")] : [qsTr("Server"), v.server || ""]
    }
    function addressOf(v) { return v && v.addresses && v.addresses.length ? v.addresses[0].split("/")[0] : "" }
    function connectFirst() {
        // The one that starts with this network, else the first
        const here = (NetExtras.network || {}).id
        const pick = list.find((v) => v.startWith === here) || list.find((v) => v.startWith === "any") || list[0]
        if (pick) NetExtras.connectVpn(pick.id)
    }

    // ---- pieces ----
    component Small: Text { color: vp.c.muted; font.family: vp.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Heading: Text { color: vp.c.text; font.family: vp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: vp.c.divider }
    // The tunnel drawing's stops and the lines between them
    component Node: Item {
        id: node
        property string icon
        property string label
        property string sub
        property bool dim: false
        width: tunnel.nodeW; height: tunnel.height
        readonly property real need: words.y + words.height
        opacity: dim ? 0.55 : 1
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 42; height: 42; radius: vp.c.square ? 0 : 21
            color: hero.deep ? vp.deepInk.chip : vp.c.mono ? vp.c.bg : vp.c.card
            border.width: hero.deep ? 1.5 : vp.c.mono ? 1 : 2
            border.color: hero.deep ? vp.deepInk.chipBorder : vp.c.mono ? vp.c.text : vp.hue.line
            PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 2; color: hero.deep ? tunnel.ink : vp.c.mono ? vp.c.text : vp.hue.ink; path: node.icon }
        }
        Column {
            id: words
            x: -12; y: 47; width: parent.width + 24
            spacing: 1
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: node.label; color: tunnel.ink
                   font.family: vp.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: node.sub; color: tunnel.soft
                   font.family: node.sub.indexOf(".") > 0 && node.sub.indexOf(" ") < 0 ? vp.t.monoFont : vp.t.font; font.pixelSize: Theme.fs(10.5) }
        }
    }
    component Link: Item {
        id: link
        property string label
        property bool broken: false
        width: tunnel.linkW; height: tunnel.height
        readonly property real over: name.implicitHeight - 17      // (how far its name stands above the drawing)
        // A solid line when the tunnel runs; dots when it doesn't
        Rectangle { visible: !link.broken; x: 2; y: 20; width: parent.width - 4; height: 2; color: tunnel.track }
        Row {
            visible: link.broken
            x: 4; y: 20; spacing: 4
            Repeater { model: Math.max(0, Math.floor((link.width - 8) / 8)); delegate: Rectangle { width: 4; height: 2; color: tunnel.track } }
        }
        // Over the line, on two lines when it's long
        Text { id: name; x: 3; y: 17 - implicitHeight; width: parent.width - 6; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.WordWrap; maximumLineCount: 2; elide: Text.ElideRight; text: link.label; color: tunnel.soft
               font.family: vp.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Medium }
    }


    NetHead {
        page: vp.page
        crumbs: [{ label: qsTr("Network"), view: "" }]
        title: qsTr("VPN")
        sub: qsTr("Your connection, wrapped in a tunnel to a server you choose.")
    }

    // ---- Not there ----
    Card {
        visible: !NetExtras.present
        width: parent.width
        padding: 16
        Heading { text: qsTr("VPNs can’t be shown right now") }
        Small { width: parent.width; text: qsTr("Ferrix’s security service runs the VPNs, and it isn’t answering. It starts with the computer; restarting usually brings it back.") }
    }

    // ================= The hero: the tunnel, drawn as it runs =================
    PageHero {
        id: hero
        visible: NetExtras.present
        width: parent.width
        hue: vp.heroHue
        deep: vp.connected || vp.busyState
        padding: 18
        readonly property color ink: deep ? vp.deepInk.text : vp.c.text
        readonly property color soft: deep ? vp.deepInk.muted : vp.c.muted
        readonly property color eyebrowInk: deep ? vp.deepInk.muted : vp.c.mono ? vp.c.text : vp.hue.ink
        Column {
            width: parent.width
            spacing: 14
            Item {
                width: parent.width
                height: Math.max(heroWords.implicitHeight, heroActs.height)
                Column {
                    id: heroWords
                    width: parent.width - heroActs.width - 16
                    spacing: 4
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: {
                            const k = vp.active ? " · " + vp.kindName(vp.active).toUpperCase() + (vp.pqState === "on" ? qsTr(" + ROSENPASS") : "") : ""
                            if (vp.connected && vp.pqState === "plain") return qsTr("CONNECTED · PLAIN WIREGUARD FOR NOW")
                            if (vp.connected && vp.pqState === "waiting") return qsTr("CONNECTED · WAITING FOR THE POST-QUANTUM KEY")
                            if (vp.connected) return qsTr("CONNECTED FOR %1").arg(F.since(vp.vpn.since).toUpperCase()) + k
                            if (vp.vstate === "connecting") return qsTr("CONNECTING") + k
                            if (vp.vstate === "signin") return qsTr("WAITING FOR YOU TO SIGN IN") + k
                            if (vp.vstate === "trying") return qsTr("THE CONNECTION DROPPED · TRYING AGAIN")
                            if (vp.vstate === "blocked") return qsTr("VPN DOWN · INTERNET BLOCKED")
                            if (vp.vstate === "failed") return qsTr("COULDN’T CONNECT")
                            return vp.list.length ? (vp.list.length === 1 ? qsTr("VPN · OFF · 1 VPN HERE") : qsTr("VPN · OFF · %1 VPNS HERE").arg(vp.list.length)) : qsTr("VPN · NONE YET")
                        }
                        color: vp.vstate === "blocked" || vp.vstate === "failed" ? (vp.c.mono ? vp.c.text : vp.c.bad) : hero.eyebrowInk
                        font.family: vp.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: vp.connected && vp.pqState === "plain" ? qsTr("%1, without its post-quantum key").arg(vp.active.name)
                            : vp.connected && vp.pqState === "waiting" ? qsTr("%1 waits for its post-quantum key").arg(vp.active.name)
                            : (vp.connected || vp.busyState) && vp.active && vp.active.sends !== "all" ? qsTr("%1: only its addresses go through").arg(vp.active.name)
                            : vp.connected && vp.pqState === "on" ? qsTr("Through %1, post-quantum").arg(vp.active.name)
                            : vp.connected || vp.busyState ? qsTr("Through %1").arg(vp.active.name)
                            : vp.vstate === "blocked" ? qsTr("Nothing goes out until a VPN is back")
                            : vp.vstate === "failed" && vp.active ? qsTr("%1 didn’t connect").arg(vp.active.name)
                            : vp.list.length ? qsTr("Not in a tunnel") : qsTr("Add your first VPN")
                        color: hero.ink
                        font.family: vp.t.font; font.pixelSize: Theme.fs(23); font.weight: Font.DemiBold
                    }
                    Text {
                        visible: text !== ""
                        width: parent.width; wrapMode: Text.Wrap
                        text: vp.connected || vp.busyState ? ""
                            : vp.vstate === "blocked" ? qsTr("The kill switch keeps apps from going out over %1 while the VPN is down.").arg(vp.uplink)
                            : vp.list.length ? vp.page.sentence(qsTr("%1 sees which sites you visit. Turn a VPN on to wrap everything in a tunnel to its server.").arg(vp.uplink))
                            : qsTr("A VPN provider or your work gives you a file, a QR code, or a server to type in.")
                        color: hero.soft
                        font.family: vp.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    // Signing in on the VPN's page, in a browser Ferrix's helper isn't in: it can't tell when that's done
                    Text {
                        visible: vp.vstate === "signin" && vp.vpn.webOpen === true && vp.vpn.webSeen !== true && helperLate.late
                        width: parent.width; wrapMode: Text.Wrap
                        text: qsTr("Ferrix’s helper isn’t answering in your browser, so Ferrix can’t tell when you’ve signed in. Turn it on in Control Panel › Browser, or make Firefox your browser while you sign in.")
                        color: hero.ink
                        font.family: vp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                        Timer { id: helperLate; property bool late: false; interval: 20000; running: vp.vpn.webOpen === true; onRunningChanged: late = false; onTriggered: late = true }
                    }
                    Text {
                        visible: (vp.vpn.error || "") !== ""
                        width: parent.width; wrapMode: Text.Wrap
                        text: vp.vpn.error || ""
                        color: hero.deep ? hero.ink : vp.c.bad
                        font.family: vp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                    }
                }
                Row {
                    id: heroActs
                    anchors.right: parent.right
                    spacing: 8
                    PushButton {
                        visible: vp.vstate === "signin"
                        primary: true
                        text: vp.vpn.webOpen === true ? qsTr("Open the page again") : qsTr("Sign in…")
                        onClicked: NetExtras.askVpnAgain()
                    }
                    PushButton {
                        visible: vp.active !== null && vp.vstate !== "off"
                        text: qsTr("Turn off")
                        enabled: NetExtras.busy !== "vpn-disconnect"
                        onClicked: NetExtras.disconnectVpn()
                    }
                    PushButton {
                        visible: (vp.active === null || vp.vstate === "off") && vp.list.length > 0
                        primary: true
                        text: qsTr("Connect")
                        enabled: NetExtras.busy !== "vpn-connect"
                        onClicked: vp.connectFirst()
                    }
                    PushButton {
                        visible: vp.list.length === 0
                        primary: true
                        text: qsTr("Add a VPN…")
                        onClicked: vp.page.addVpn()
                    }
                }
            }

            // This computer → the network it's on → the tunnel → the server → the internet
            Item {
                id: tunnel
                visible: vp.list.length > 0
                width: parent.width
                // (letters taller than Latin ones, Urdu's, make it higher)
                height: Math.max(98, stops.y + here.need)
                readonly property var v: vp.active || vp.chosen
                readonly property bool lit: vp.connected
                readonly property color ink: hero.ink
                readonly property color soft: hero.soft
                readonly property color track: hero.deep ? vp.deepInk.track : vp.c.mono ? vp.c.text : vp.hue.line
                readonly property real nodeW: 92
                readonly property real rest: Math.max(0, width - 3 * nodeW)
                // Wider with post-quantum keys: two locks to name
                readonly property real tubeW: vp.pqOn ? Math.min(310, rest * 0.64) : Math.min(270, rest * 0.5)
                readonly property real linkW: (rest - tubeW) / 3
                Accessible.role: Accessible.Graphic
                Accessible.name: lit ? qsTr("This computer, through %1, in an encrypted tunnel to %2, then the internet").arg(vp.uplink).arg(vp.serverLabel(v)[0])
                                     : qsTr("This computer goes out over %1 without a tunnel").arg(vp.uplink)

                // What carries it, in short: "UDP 51820", "TLS 443", "IPsec"
                readonly property string carrier: !v || !v.port ? "" : v.kind === "openconnect" || v.kind === "sstp" ? "TLS " + v.port : v.kind === "ikev2" || v.kind === "l2tp" ? "IPsec"
                                                : (v.proto || "udp").toUpperCase() + " " + v.port
                Row {
                    id: stops
                    y: Math.max(10, uplinkLink.over)
                    Node { id: here; icon: F.icons.laptop; label: qsTr("This computer"); sub: tunnel.lit ? vp.addressOf(tunnel.v) : qsTr("no tunnel") }
                    Link { id: uplinkLink; label: vp.uplink }
                    // The tunnel
                    Item {
                        width: tunnel.tubeW; height: tunnel.height
                        Rectangle {
                            y: -1; width: parent.width; height: 44
                            radius: vp.c.square ? 0 : 22
                            color: hero.deep ? vp.deepInk.soft : tunnel.lit ? vp.hue.soft : "transparent"
                            border.width: hero.deep ? 1.5 : 1
                            border.color: hero.deep ? vp.deepInk.chipBorder : vp.c.mono ? vp.c.text : tunnel.lit ? vp.hue.line : Paint.alpha(vp.c.muted, 0.6)
                            opacity: tunnel.lit || vp.busyState ? 1 : 0.85
                            Row {
                                anchors.centerIn: parent
                                width: Math.min(implicitWidth, parent.width - 20)
                                spacing: 8
                                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.2; color: tunnel.ink
                                           path: tunnel.lit || vp.busyState ? F.icons.lock : F.icons.globe }
                                Column {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: Math.min(Math.max(tubeA.implicitWidth, tubeB.implicitWidth), tunnel.tubeW - 52)
                                    Text { id: tubeA; width: parent.width; elide: Text.ElideRight; color: tunnel.ink; font.family: vp.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                                           text: tunnel.lit && vp.pqOn ? qsTr("WireGuard’s own key (X25519)") : tunnel.lit ? qsTr("Encrypted tunnel") : vp.busyState ? qsTr("Making the tunnel…") : qsTr("No tunnel") }
                                    // With post-quantum keys: Rosenpass's, and when it last came
                                    Text { id: tubeB; width: parent.width; elide: Text.ElideRight
                                           color: !(tunnel.lit && vp.pqOn) || vp.c.mono ? tunnel.soft : vp.pqTrouble ? "#FDE68A" : "#A7F3D0"
                                           font.family: vp.t.font; font.pixelSize: Theme.fs(10.5); font.weight: tunnel.lit && vp.pqOn ? Font.DemiBold : Font.Normal
                                           text: tunnel.lit && vp.pqOn ? (vp.pqTrouble ? qsTr("Rosenpass: no answer for %1").arg(F.span(Math.max(0, vp.now - (vp.pqLive.lastKey || vp.pqLive.since || vp.now))))
                                                                          : vp.pqState === "on" && vp.pqLive.lastKey > 0 ? qsTr("Rosenpass’s key, renewed %1 ago").arg(F.span(Math.max(0, vp.now - vp.pqLive.lastKey)))
                                                                          : qsTr("Rosenpass: making the first key…"))
                                               : tunnel.lit ? qsTr("closed to this network") : qsTr("open to this network") }
                                }
                            }
                        }
                    }
                    Link {
                        broken: !tunnel.lit
                        label: tunnel.carrier
                    }
                    Node { icon: F.icons.server; label: vp.serverLabel(tunnel.v)[0]; sub: vp.serverLabel(tunnel.v)[1]; dim: !tunnel.lit }
                    Link { broken: !tunnel.lit }
                    Node { icon: F.icons.globe; label: qsTr("Internet"); sub: tunnel.lit && tunnel.v && tunnel.v.sends === "all" ? qsTr("sees the server") : qsTr("sees your address") }
                }
            }

            // What's on, at a glance
            Flow {
                visible: vp.active !== null && vp.vstate !== "off"
                width: parent.width
                spacing: 6
                readonly property var v: vp.active || ({})
                NetPill { deep: hero.deep ? vp.deepInk : null; visible: vp.pqOn; icon: vp.pqTrouble ? F.icons.warn : "M12 2.5l7.5 3v5.5c0 4.6-3.2 8.6-7.5 10-4.3-1.4-7.5-5.4-7.5-10V5.5z M8.5 12.5l2.4 2.4 4.6-4.8"
                          text: vp.pqState === "waiting" ? qsTr("Nothing goes through") : vp.pqTrouble ? qsTr("Not post-quantum now") : qsTr("Post-quantum") }
                NetPill {
                    deep: hero.deep ? vp.deepInk : null
                    visible: parent.v.sends === "all"
                    icon: F.icons.lock
                    text: parent.v.killSwitch === "never" ? qsTr("Kill switch off") : parent.v.killSwitch === "always" ? qsTr("Kill switch always on") : qsTr("Kill switch on")
                }
                NetPill { deep: hero.deep ? vp.deepInk : null; visible: parent.v.names === true && (parent.v.dns || []).length > 0; icon: F.icons.names; text: qsTr("Names through the tunnel") }
                NetPill {
                    deep: hero.deep ? vp.deepInk : null
                    readonly property var a: parent.v.addresses || []
                    visible: a.length > 0
                    icon: F.icons.check
                    text: a.some((x) => x.indexOf(":") >= 0) && a.some((x) => x.indexOf(".") >= 0) ? qsTr("IPv4 and IPv6") : a.some((x) => x.indexOf(":") >= 0) ? qsTr("IPv6") : qsTr("IPv4")
                }
                NetPill { deep: hero.deep ? vp.deepInk : null; visible: parent.v.atStart === "always"; icon: F.icons.power; text: qsTr("Starts with this computer") }
                NetPill { deep: hero.deep ? vp.deepInk : null; visible: (parent.v.startWith || "") !== "" && vp.netName(parent.v.startWith) !== ""; icon: F.icons.wifi
                          text: qsTr("Starts with %1").arg(vp.netName(parent.v.startWith || "")) }
            }
        }
    }

    // ================= Every VPN, and what went through the tunnel =================
    Row {
        id: twoCards
        visible: NetExtras.present && vp.list.length > 0
        width: parent.width
        spacing: 14
        height: Math.max(listCard.implicitHeight, chartCard.implicitHeight)

        Card {
            id: listCard
            width: Math.round((parent.width - 14) * 0.58)
            height: parent.height
            padding: 14
            Heading { text: qsTr("VPNs on this computer"); bottomPadding: 6 }
            Repeater {
                model: vp.list
                delegate: Item {
                    id: vRow
                    required property var modelData
                    required property int index
                    readonly property var v: modelData
                    readonly property var st: vp.stateWords(v)
                    width: parent.width
                    height: Math.max(52, vWords.implicitHeight + 18)
                    Line { visible: vRow.index > 0 }
                    Rectangle {
                        anchors.fill: parent; anchors.topMargin: 1
                        radius: vp.c.itemRadius
                        color: rowMouse.containsMouse ? Paint.alpha(vp.c.text, 0.04) : "transparent"
                    }
                    NetIconBox { x: 0; anchors.verticalCenter: parent.verticalCenter; width: 30; path: F.icons.vpn; hue: vp.hueFor[vRow.index % vp.hueFor.length] }
                    Column {
                        id: vWords
                        x: 42; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 42 - statePill.width - vSwitch.width - 24
                        spacing: 1
                        Text { width: parent.width; elide: Text.ElideRight; text: vRow.v.name; color: vp.c.text
                               font.family: vp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                               font.underline: rowMouse.containsMouse && vp.c.mono }
                        Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: vp.subFor(vRow.v); color: vp.c.muted
                               font.family: vp.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    MouseArea {
                        id: rowMouse
                        anchors.fill: parent; anchors.rightMargin: vSwitch.width + 12
                        hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                        onClicked: vp.page.go(vRow.v.places > 1 ? "vpn-places" : "vpn-one", vRow.v.id)
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("%1: its settings").arg(vRow.v.name)
                    }
                    NetPill { id: statePill; anchors.right: vSwitch.left; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                              text: vRow.st[0]; tone: vRow.st[1] }
                    Toggle {
                        id: vSwitch
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        name: vRow.v.name
                        checked: vRow.v.id === vp.vpn.active && vp.vstate !== "off" && vp.vstate !== "failed"
                        onToggled: (on) => on ? NetExtras.connectVpn(vRow.v.id) : NetExtras.disconnectVpn()
                    }
                }
            }
            // Tailscale: the add-on, once it's here (or on offer)
            Item {
                id: tsRow
                visible: vp.tsHere || vp.tsOffer
                width: parent.width
                height: Math.max(52, tsWords.implicitHeight + 18)
                readonly property string st: vp.ts.state || "absent"
                readonly property var peers: vp.ts.peers || []
                readonly property var exitPeer: peers.find((p) => p.id === vp.ts.exitNode) || null
                readonly property bool signedIn: (vp.ts.user || "") !== ""
                Line {}
                Rectangle {
                    anchors.fill: parent; anchors.topMargin: 1
                    radius: vp.c.itemRadius
                    color: tsMouse.containsMouse ? Paint.alpha(vp.c.text, 0.04) : "transparent"
                }
                NetIconBox { anchors.verticalCenter: parent.verticalCenter; width: 30; hue: "#0F766E"
                             path: "M6 4a2 2 0 1 0 0 4a2 2 0 1 0 0-4z M18 4a2 2 0 1 0 0 4a2 2 0 1 0 0-4z M6 16a2 2 0 1 0 0 4a2 2 0 1 0 0-4z M18 16a2 2 0 1 0 0 4a2 2 0 1 0 0-4z M8 6h8 M8 18h8 M6 8v8 M18 8v8 M7.6 7.6l8.8 8.8" }
                Column {
                    id: tsWords
                    x: 42; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 42 - tsRight.width - 12
                    spacing: 1
                    Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Tailscale"); color: vp.c.text
                           font.family: vp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; font.underline: tsMouse.containsMouse && vp.c.mono }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                        color: vp.c.muted; font.family: vp.t.font; font.pixelSize: Theme.fs(11.5)
                        text: {
                            if (!vp.tsHere) return qsTr("Join your tailnet. A signed add-on, %1").arg(Math.round((vp.tsAddon.size || 0) / 1048576) + " MB")
                            const st = tsRow.st
                            const online = tsRow.peers.filter((p) => p.online).length
                            if (st === "on") return [vp.ts.tailnet || qsTr("Your tailnet"),
                                                     qsTr("%1 of %2 devices online").arg(online).arg(tsRow.peers.length),
                                                     tsRow.exitPeer ? qsTr("everything through %1").arg(tsRow.exitPeer.name) : qsTr("beside your VPNs")].join(" · ")
                            if (st === "stopped") return qsTr("%1 · disconnected").arg(vp.ts.tailnet || qsTr("Your tailnet"))
                            if (st === "starting") return qsTr("Connecting…")
                            if (st === "error") return vp.ts.error || qsTr("Tailscale stopped")
                            return qsTr("Add-on %1 · not signed in").arg(vp.ts.version || "")
                        }
                    }
                }
                MouseArea {
                    id: tsMouse
                    anchors.fill: parent; anchors.rightMargin: tsRight.width + 12
                    hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                    onClicked: vp.tsHere ? vp.page.go("ts") : vp.page.addTailscale()
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Tailscale: its settings")
                }
                Row {
                    id: tsRight
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    NetPill {
                        visible: vp.tsHere
                        anchors.verticalCenter: parent.verticalCenter
                        text: ({ on: qsTr("Connected"), starting: qsTr("Connecting…"), login: qsTr("Sign in"), stopped: qsTr("Off"), error: qsTr("Stopped") })[tsRow.st] || qsTr("Not signed in")
                        tone: tsRow.st === "on" ? "ok" : tsRow.st === "starting" || tsRow.st === "login" ? "warn" : tsRow.st === "error" ? "bad" : ""
                    }
                    Toggle {
                        visible: vp.tsHere
                        anchors.verticalCenter: parent.verticalCenter
                        name: qsTr("Tailscale")
                        checked: tsRow.st === "on" || tsRow.st === "starting"
                        enabled: ["ts-up", "ts-down"].indexOf(NetExtras.busy) < 0
                        onToggled: (on) => {
                            if (!on) NetExtras.tailscaleDown()
                            else if (tsRow.signedIn) NetExtras.tailscaleUp({})
                            else { const p = vp.page; p.go("ts"); p.tsSignIn() }
                        }
                    }
                    PushButton { visible: vp.tsOffer; anchors.verticalCenter: parent.verticalCenter; implicitHeight: 26; fontSize: 12; text: qsTr("Get…"); onClicked: vp.page.addTailscale() }
                }
            }
            Item { width: 1; height: 8 }
            PushButton { fontSize: 12.5; text: qsTr("Add a VPN…"); onClicked: vp.page.addVpn() }
        }

        Card {
            id: chartCard
            width: parent.width - listCard.width - 14
            height: parent.height
            padding: 14
            spacing: 8
            Heading { text: vp.connected ? qsTr("Through the tunnel, last 10 minutes") : qsTr("Through the tunnel") }
            NetSpark {
                width: parent.width; height: 62
                values: vp.connected ? (vp.vpn.rxHist || []) : []
                values2: vp.connected ? (vp.vpn.txHist || []) : []
                line: vp.c.mono ? vp.c.text : vp.t.dark ? Paint.mix(vp.hueColor, "#FFFFFF", 0.45) : vp.hueColor
                line2: vp.c.mono ? vp.c.text : vp.c.muted
                fill: vp.c.mono ? Paint.alpha(vp.c.text, 0.12) : Paint.alpha(vp.hueColor, vp.t.dark ? 0.24 : 0.14)
                Accessible.name: qsTr("Received and sent over the last ten minutes")
            }
            Row {
                visible: vp.connected
                spacing: 22
                Column {
                    Text { text: F.bytes(vp.vpn.rx); color: vp.c.text; font.family: vp.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold }
                    Small { text: qsTr("received (line)") }
                }
                Column {
                    Text { text: F.bytes(vp.vpn.tx); color: vp.c.text; font.family: vp.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold }
                    Small { text: qsTr("sent (dashes)") }
                }
            }
            Row {
                visible: vp.connected && vp.vpn.handshakeAgo !== undefined
                spacing: 7
                width: parent.width
                Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: vp.c.square ? 0 : 4
                            color: vp.c.mono ? vp.c.text : (vp.vpn.handshakeAgo || 0) < 180 ? vp.c.ok : vp.c.warn }
                Text { width: parent.width - 15; wrapMode: Text.Wrap; color: vp.c.text; font.family: vp.t.font; font.pixelSize: Theme.fs(12)
                       text: vp.active && vp.active.kind !== "wireguard" ? qsTr("Connected for %1").arg(F.span(Math.max(0, Date.now() / 1000 - (vp.vpn.since || 0))))
                                                                       : qsTr("Last answer from the server %1 ago").arg(F.span(vp.vpn.handshakeAgo || 0)) }
            }
            Small {
                width: parent.width
                text: vp.connected && vp.active && vp.active.sends !== "all" ? qsTr("Only %1’s own addresses go through the tunnel; other sites see %2’s address.").arg(vp.active.name).arg(vp.uplink)
                    : vp.connected ? qsTr("Sites see the VPN server’s address, not %1’s.").arg(vp.uplink)
                                   : qsTr("Nothing is going through a tunnel now. Turn a VPN on to see what goes through it, minute by minute.")
            }
        }
    }

    // ================= The three switches, for the VPN in use =================
    Text {
        visible: NetExtras.present && vp.chosen !== null && vp.active === null
        width: parent.width; wrapMode: Text.Wrap
        text: qsTr("For %1").arg(vp.chosen ? vp.chosen.name : "")
        color: vp.c.muted; font.family: vp.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
    }
    Row {
        visible: NetExtras.present && vp.chosen !== null
        width: parent.width
        spacing: 14
        readonly property var v: vp.chosen || ({})
        readonly property real cardW: (width - 28) / 3
        readonly property real tallest: Math.max(ks.implicitHeight, nm.implicitHeight, lc.implicitHeight)
        NetSwitchCard {
            id: ks
            width: parent.cardW; height: parent.tallest
            icon: F.icons.lock; hue: "#DC2626"
            title: qsTr("Kill switch")
            sub: parent.v.sends === "all" ? qsTr("Block the internet if this VPN drops, until it’s back")
                                          : qsTr("Only for a VPN that carries everything; this one carries some addresses")
            enabled: parent.v.sends === "all"
            checked: parent.v.sends === "all" && (parent.v.killSwitch || "never") !== "never"
            onToggled: (on) => NetExtras.setVpn(parent.v.id, { killSwitch: on ? "drop" : "never" })
        }
        NetSwitchCard {
            id: nm
            width: parent.cardW; height: parent.tallest
            icon: F.icons.names; hue: vp.hueColor
            title: qsTr("Names through the tunnel")
            // What it got when it connected (OpenVPN servers push theirs), else what its file says
            readonly property var dns: parent.v.id === (NetExtras.vpn.active || "") && (NetExtras.vpn.liveDns || []).length ? NetExtras.vpn.liveDns : (parent.v.dns || [])
            sub: dns.length === 0 ? qsTr("This VPN gives no names server, so %1’s is asked").arg(vp.uplink)
                 : parent.v.sends === "all" ? qsTr("Lookups go to %1, never to %2’s router").arg(dns[0]).arg(vp.uplink)
                 : qsTr("Asks %1 for %2; %3’s router for the rest").arg(dns[0]).arg((parent.v.domains || []).join(", ") || qsTr("its own names")).arg(vp.uplink)
            enabled: dns.length > 0
            checked: parent.v.names === true && dns.length > 0
            onToggled: (on) => NetExtras.setVpn(parent.v.id, { names: on })
        }
        NetSwitchCard {
            id: lc
            width: parent.cardW; height: parent.tallest
            icon: F.icons.printer; hue: "#059669"
            title: qsTr("Printers and shares here")
            sub: qsTr("Reach %1’s own devices without the tunnel").arg(vp.uplink)
            checked: parent.v.local === true
            onToggled: (on) => NetExtras.setVpn(parent.v.id, { local: on })
        }
    }

    // ================= Tunnels other programs run =================
    Card {
        visible: NetExtras.present && vp.others.length > 0
        width: parent.width
        padding: 14
        spacing: 4
        Item {
            width: parent.width; height: othersHead.implicitHeight + 6
            Column {
                id: othersHead
                width: parent.width
                spacing: 2
                Heading { text: qsTr("Run by other programs") }
                Small { width: parent.width; text: qsTr("Tunnels set up in their own apps. Ferrix shows them here and doesn’t change them.") }
            }
        }
        Repeater {
            model: vp.others
            delegate: Item {
                id: oRow
                required property var modelData
                required property int index
                readonly property var o: modelData
                width: parent.width
                height: 50
                Line { visible: oRow.index > 0 }
                NetIconBox { anchors.verticalCenter: parent.verticalCenter; width: 30; path: F.icons.shield; hue: "#64748B" }
                Column {
                    x: 42; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 42 - oPills.width - 12
                    spacing: 2
                    Row {
                        spacing: 8
                        Text { anchors.verticalCenter: parent.verticalCenter; text: oRow.o.program || qsTr("A VPN app"); color: vp.c.text
                               font.family: vp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                        NetPill { anchors.verticalCenter: parent.verticalCenter; text: oRow.o.iface || ""; monoFace: true; fontSize: 10.5 }
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: [(oRow.o.addresses || []).join(", "), qsTr("%1 in · %2 out").arg(F.bytes(oRow.o.rx)).arg(F.bytes(oRow.o.tx))].filter((s) => s !== "").join(" · ")
                        color: vp.c.muted; font.family: vp.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Row {
                    id: oPills
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    NetPill { visible: oRow.o.all === true; text: qsTr("Carries everything"); tone: "info" }
                    NetPill { text: oRow.o.up ? qsTr("Up", "VPN state: running") : qsTr("Down", "VPN state: not running"); tone: oRow.o.up ? "ok" : "" }
                }
            }
        }
        Item {
            width: parent.width; height: ksLine.implicitHeight + 12
            Line {}
            Row {
                y: 9
                spacing: 7
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; color: vp.c.mono ? vp.c.text : vp.c.ok; path: F.icons.lock }
                Text { id: ksLine; text: qsTr("Ferrix’s kill switch lets their tunnels through."); color: vp.c.text
                       font.family: vp.t.font; font.pixelSize: Theme.fs(12) }
            }
        }
    }

    Text {
        visible: NetExtras.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: NetExtras.error
        color: vp.c.bad; font.family: vp.t.font; font.pixelSize: Theme.fs(12.5)
    }
}
