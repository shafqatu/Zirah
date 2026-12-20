import QtQuick
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "VpnProviders.js" as V

// One VPN's own page (the board "VPN", steps "Kill switch" and "OpenVPN"):
// every connection in order (apps, the app firewall, the kill switch, the
// tunnel, the internet) with what happens when the tunnel drops; when the
// internet is blocked (Never, If this VPN drops, Always: only for a VPN that
// carries everything); what may still go outside the tunnel; where names
// are looked up; the facts read from its file; which network starts it; and
// for OpenVPN, how it compares with WireGuard. A WireGuard VPN also has its
// post-quantum keys (the board "Rosenpass"): the tunnel locked twice while
// it's on (NetVpnHero), the card with its keys (NetPqCard) and its sheets
// (NetPqSheets), and what Ferrix checked when the server's Rosenpass doesn't
// answer (NetPqTrouble).
Column {
    id: one
    property var page
    spacing: 14
    width: parent ? parent.width : 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#4F46E5"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var vpnState: NetExtras.vpn || ({})
    readonly property var v: ((vpnState.list || []).find((x) => x.id === (page ? page.vpnId : "")) || null)
    readonly property bool isActive: v !== null && vpnState.active === v.id && (vpnState.state || "off") !== "off"
    readonly property bool all: v !== null && v.sends === "all"
    readonly property bool wg: v !== null && v.kind === "wireguard"
    readonly property bool ovpn: v !== null && v.kind === "openvpn"
    readonly property string mode: v ? (v.killSwitch || "never") : "never"
    readonly property string uplink: page ? page.uplinkName : qsTr("this network")
    // What it got when it connected (OpenVPN servers push theirs), else what its file says
    readonly property var dns: !v ? [] : v.id === (NetExtras.vpn.active || "") && (NetExtras.vpn.liveDns || []).length ? NetExtras.vpn.liveDns : (v.dns || [])
    readonly property var domains: v ? (v.domains || []) : []
    readonly property var knownNets: (NetExtras.network || {}).known || []
    readonly property string iface: isActive ? (vpnState.iface || "") : ""

    // Post-quantum keys (Rosenpass, WireGuard only; the board "Rosenpass"):
    // the hero, the card and its sheets; while the server's Rosenpass doesn't
    // answer, what Ferrix checked. The clock moves the countdowns.
    readonly property var pqLive: NetExtras.vpn.pqLive || ({})
    readonly property bool pqTrouble: isActive && wg && v.pq !== undefined && v.pq.on === true && (pqLive.state === "plain" || pqLive.state === "waiting")
    property real now: Date.now() / 1000
    Timer { interval: 1000; repeat: true; running: one.visible && one.isActive && one.wg; onTriggered: one.now = Date.now() / 1000 }
    // "setup" (Make it post-quantum), "server" (Server setup), "keys" (Both keys): NetworkPage's --page network/vpn/<id>/pq-…
    function openPq(what) {
        if (!v || !wg) return
        if (what === "setup") pqSheets.openSetup()
        else if (what === "server") pqSheets.openServer()
        else if (what === "keys") pqSheets.openKeys()
    }

    function serverShort() { const p = (v && v.name || "").split(" · "); return p.length > 1 ? p[0] : qsTr("the server") }
    function place() { const p = (v && v.name || "").split(" · "); return p.length > 1 ? p.slice(1).join(" · ") : "" }

    // ---- pieces ----
    component Small: Text { color: one.c.muted; font.family: one.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Heading: Text { color: one.c.text; font.family: one.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: one.c.divider }
    // A stop on the way out
    component Stage: Rectangle {
        id: stage
        property string icon
        property string label
        property string sub
        property bool hot: false
        property bool apps: false
        width: pipe.boxW; height: 92
        radius: one.c.square ? 0 : 9
        color: one.c.mono ? (hot ? one.c.text : one.c.bg) : hot ? Paint.alpha(one.c.accent, one.t.dark ? 0.2 : 0.09) : one.c.card
        border.width: hot ? 2 : 1
        border.color: one.c.mono ? one.c.text : hot ? one.c.accent : one.c.cardBorder
        readonly property color ink: one.c.mono ? (hot ? one.c.bg : one.c.text) : hot ? one.c.accent : one.c.text
        Column {
            anchors.centerIn: parent
            width: parent.width - 14
            spacing: 4
            Item {
                width: parent.width; height: 24
                PathIcon { visible: !stage.apps; anchors.centerIn: parent; size: 20; lineWidth: 2; color: stage.ink; path: stage.icon }
                Row {
                    visible: stage.apps
                    anchors.centerIn: parent
                    spacing: 3
                    Repeater {
                        model: ["files", "downloads", "updates"]
                        delegate: Item {
                            required property string modelData
                            width: 22; height: 22
                            FxIcon { id: appFx; anchors.fill: parent; size: 22; iconId: modelData; visible: available }
                            NetIconBox { visible: !appFx.visible; width: 22; path: F.icons.apps; hue: one.hueColor }
                        }
                    }
                }
            }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: stage.label; color: stage.ink
                   font.family: one.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: stage.sub
                   color: one.c.mono ? stage.ink : one.c.muted; font.family: one.t.font; font.pixelSize: Theme.fs(10.5) }
        }
    }
    component Arrow: Item {
        width: pipe.arrowW; height: 92
        PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2; color: one.c.mono ? one.c.text : one.c.muted; path: F.icons.arrow }
    }
    // A fact read from its file
    component Fact: Item {
        id: f
        property string label
        property string value
        property string hint
        property bool mono: false
        property bool line: true
        readonly property real labelW: width < 480 ? 116 : 160
        width: parent ? parent.width : 0
        height: visible ? fCol.implicitHeight + 18 : 0
        Rectangle { visible: f.line; width: parent.width; height: 1; color: one.c.divider }
        Text { x: 10; y: 10; width: f.labelW - 20; text: f.label; color: one.c.muted; font.family: one.t.font; font.pixelSize: Theme.fs(12.5) }
        Column {
            id: fCol
            x: f.labelW; y: 9
            width: parent.width - f.labelW - 10
            spacing: 2
            Text { width: parent.width; wrapMode: Text.WrapAnywhere; text: f.value; color: one.c.text; font.family: f.mono ? one.t.monoFont : one.t.font; font.pixelSize: Theme.fs(13) }
            Text { visible: f.hint !== ""; width: parent.width; wrapMode: Text.Wrap; text: f.hint; color: one.c.muted; font.family: one.t.font; font.pixelSize: Theme.fs(11.5) }
        }
    }
    // One of its switches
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
        Rectangle { visible: sr.line; width: parent.width; height: 1; color: one.c.divider }
        Column {
            id: srCol
            y: 11
            width: parent.width - srSwitch.width - 16
            spacing: 2
            Text { width: parent.width; text: sr.title; color: one.c.text; font.family: one.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
            Text { visible: sr.sub !== ""; width: parent.width; wrapMode: Text.Wrap; text: sr.sub; color: one.c.muted; font.family: one.t.font; font.pixelSize: Theme.fs(12) }
        }
        Toggle { id: srSwitch; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: sr.title; checked: sr.checked; enabled: sr.enabled; onToggled: (on) => sr.toggled(on) }
    }
    // Allowed (a tick) or not (a cross), with words
    component Allow: Row {
        property bool ok: true
        property string lead
        property string rest
        width: parent ? parent.width : 0
        spacing: 8
        PathIcon { y: 1; size: 15; lineWidth: 2.6; color: one.c.mono ? one.c.text : parent.ok ? one.c.ok : one.c.bad; path: parent.ok ? F.icons.check : F.icons.cross }
        Text {
            width: parent.width - 23; wrapMode: Text.Wrap
            textFormat: Text.StyledText
            text: "<b>" + parent.lead.replace(/</g, "&lt;") + "</b> " + parent.rest.replace(/</g, "&lt;")
            color: one.c.text; font.family: one.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }

    NetHead {
        page: one.page
        crumbs: [{ label: qsTr("Network"), view: "" }, { label: qsTr("VPN"), view: "vpn" }]
        title: one.v ? one.v.name : qsTr("VPN")
        sub: !one.v ? "" : [V.kindName(one.v),
                           one.isActive ? ({ on: qsTr("connected"), connecting: qsTr("connecting"), signin: qsTr("waiting for the sign-in"), trying: qsTr("trying again"),
                                             failed: qsTr("didn’t connect"), blocked: qsTr("down, internet blocked") })[one.vpnState.state] || "" : qsTr("off"),
                           one.v.added ? qsTr("added %1").arg(F.dateOf(one.v.added)) : ""].filter((s) => s !== "").join(" · ")
        PushButton {
            visible: one.v !== null && one.isActive
            text: qsTr("Disconnect")
            enabled: NetExtras.busy !== "vpn-disconnect"
            onClicked: NetExtras.disconnectVpn()
        }
        PushButton {
            visible: one.v !== null && !one.isActive
            primary: true
            text: qsTr("Connect")
            enabled: NetExtras.busy !== "vpn-connect"
            onClicked: NetExtras.connectVpn(one.v.id)
        }
    }

    Card {
        visible: one.v === null
        width: parent.width
        padding: 16
        Heading { text: qsTr("This VPN isn’t here any more") }
        Small { width: parent.width; text: qsTr("It may have been removed. The VPN page lists the ones on this computer.") }
    }

    // ================= On, with its keys; post-quantum =================
    NetVpnHero { visible: one.v !== null && one.wg && one.isActive; width: parent.width; page: one.page; v: one.v; now: one.now }
    NetPqTrouble { visible: one.pqTrouble; page: one.page; v: one.v; now: one.now; sheets: pqSheets }
    NetPqCard { visible: one.v !== null && one.wg; page: one.page; v: one.v; now: one.now; sheets: pqSheets }

    // ================= Every connection, in order =================
    PageHero {
        visible: one.v !== null && one.all
        width: parent.width
        hue: one.hueColor
        padding: 16
        Column {
            id: pipe
            width: parent.width
            spacing: 10
            readonly property real arrowW: 26
            readonly property real boxW: (width - 4 * arrowW) / 5
            readonly property bool guarded: one.mode !== "never"
            Text {
                text: qsTr("EVERY CONNECTION, IN ORDER")
                color: one.c.mono ? one.c.text : one.hue.ink
                font.family: one.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
            }
            Row {
                Stage { apps: true; label: qsTr("Apps"); sub: qsTr("Firefox, Mail, updates…") }
                Arrow {}
                Stage { icon: F.icons.shield; label: qsTr("App firewall"); sub: qsTr("asks for each app, as now") }
                Arrow {}
                Stage { id: killStage; hot: pipe.guarded; icon: F.icons.lock; label: qsTr("Kill switch")
                        sub: one.mode === "always" ? qsTr("only into a tunnel, always") : pipe.guarded ? qsTr("only into the tunnel") : qsTr("off for this VPN") }
                Arrow {}
                Stage { icon: F.icons.vpn; label: qsTr("The tunnel"); sub: (one.iface ? one.iface + " · " : "") + one.serverShort() }
                Arrow {}
                Stage { icon: F.icons.globe; label: qsTr("Internet"); sub: one.place() ? qsTr("sites see %1").arg(one.place()) : qsTr("sites see the server") }
            }
            // When the tunnel drops
            Item {
                width: parent.width
                height: dropBox.height + 14
                Column {
                    x: 2 * (pipe.boxW + pipe.arrowW) + pipe.boxW / 2 - 1
                    spacing: 3
                    Repeater { model: 3; delegate: Rectangle { width: 2; height: 3; color: one.c.mono ? one.c.text : pipe.guarded ? one.c.bad : one.c.warn } }
                }
                Rectangle {
                    id: dropBox
                    y: 14
                    x: pipe.boxW + pipe.arrowW
                    width: 3 * pipe.boxW + 2 * pipe.arrowW
                    height: dropText.implicitHeight + 16
                    radius: one.c.square ? 0 : 8
                    readonly property color tone: pipe.guarded ? one.c.bad : one.c.warn
                    color: one.c.mono ? one.c.bg : Paint.alpha(tone, one.t.dark ? 0.16 : 0.08)
                    border.width: 1; border.color: one.c.mono ? one.c.text : Paint.alpha(tone, 0.55)
                    PathIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.2; color: one.c.mono ? one.c.text : dropBox.tone
                               path: pipe.guarded ? F.icons.block : F.icons.warn }
                    Text {
                        id: dropText
                        x: 36; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 48; wrapMode: Text.Wrap
                        text: pipe.guarded ? qsTr("Straight out over %1: refused at once, so apps say “no connection” instead of leaking").arg(one.uplink)
                                           : qsTr("If the tunnel drops, apps go straight out over %1 until it’s back").arg(one.uplink)
                        color: one.c.mono ? one.c.text : dropBox.tone
                        font.family: one.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                }
            }
        }
    }

    // ================= When the internet is blocked =================
    Heading { visible: one.v !== null && one.all; text: qsTr("Block the internet when this VPN is off") }
    Row {
        id: modes
        visible: one.v !== null && one.all
        width: parent.width
        spacing: 10
        readonly property real tileW: (width - 20) / 3
        readonly property real tallest: Math.max(m1.implicitHeight, m2.implicitHeight, m3.implicitHeight)
        NetTile { id: m1; width: modes.tileW; height: modes.tallest; title: qsTr("Never"); on: one.mode === "never"
                  sub: qsTr("If it drops, apps go out over %1 until it’s back").arg(one.uplink)
                  onClicked: NetExtras.setVpn(one.v.id, { killSwitch: "never" }) }
        NetTile { id: m2; width: modes.tileW; height: modes.tallest; title: qsTr("If this VPN drops"); on: one.mode === "drop"
                  sub: qsTr("The usual choice. Turning it off yourself opens the internet again")
                  onClicked: NetExtras.setVpn(one.v.id, { killSwitch: "drop" }) }
        NetTile { id: m3; width: modes.tileW; height: modes.tallest; title: qsTr("Always"); on: one.mode === "always"
                  sub: qsTr("Nothing goes out without a VPN, from the moment Ferrix starts")
                  onClicked: NetExtras.setVpn(one.v.id, { killSwitch: "always" }) }
    }

    // A VPN for some addresses: no kill switch, and why
    Rectangle {
        visible: one.v !== null && !one.all
        width: parent.width
        height: someCol.implicitHeight + 28
        radius: one.c.radius
        color: one.c.mono ? one.c.bg : one.hue.wash
        border.width: 1; border.color: one.c.mono ? one.c.text : one.hue.border
        Row {
            x: 14; y: 14
            width: parent.width - 28
            spacing: 14
            NetIconBox { width: 36; path: F.icons.vpn; hue: one.hueColor }
            Column {
                id: someCol
                width: parent.width - 50
                spacing: 3
                Heading { width: parent.width; wrapMode: Text.Wrap
                          text: (one.v && (one.v.allowedIps || []).length) ? qsTr("Only %1 goes through this VPN").arg(one.v.allowedIps.join(", ")) : qsTr("The server says what goes through this VPN") }
                Small { width: parent.width; text: qsTr("Everything else goes straight out over %1 as usual, so there’s no kill switch for this VPN: it would cut off the rest of the internet.").arg(one.uplink) }
            }
        }
    }

    // ================= What may go outside, and where names go =================
    Row {
        id: twoCards
        visible: one.v !== null
        width: parent.width
        spacing: 14
        height: Math.max(one.all ? outCard.implicitHeight : 0, namesCard.implicitHeight)
        Card {
            id: outCard
            visible: one.all
            width: (parent.width - 14) / 2
            height: parent.height
            padding: 14
            spacing: 7
            Heading { text: one.mode !== "never" ? qsTr("Outside the tunnel, only these") : qsTr("Outside the tunnel") }
            Allow { lead: qsTr("The VPN server itself:"); rest: one.v ? one.v.server + ", " + (one.v.proto || "udp").toUpperCase() + " " + (one.v.port || "") : "" }
            Allow { lead: qsTr("An address from %1’s router").arg(one.uplink); rest: qsTr("(DHCP), so the network keeps working") }
            Allow { ok: one.v !== null && one.v.local === true; lead: one.v && one.v.local ? one.page.sentence(qsTr("%1’s printers and shares,").arg(one.uplink)) : one.page.sentence(qsTr("%1’s printers and shares:").arg(one.uplink))
                    rest: one.v && one.v.local ? qsTr("because you allowed them") : qsTr("only through the tunnel") }
            Allow { visible: one.v !== null && one.v.names === true && one.dns.length > 0; ok: false; lead: qsTr("Names from %1’s router:").arg(one.uplink); rest: qsTr("asked through the tunnel instead") }
            Allow { visible: one.mode !== "never"; ok: false; lead: qsTr("Everything else"); rest: qsTr("waits for the tunnel") }
            Allow { visible: one.mode === "never"; ok: true; lead: qsTr("Everything,"); rest: qsTr("if the tunnel drops: the kill switch is off") }
        }
        Card {
            id: namesCard
            width: one.all ? (parent.width - 14) / 2 : parent.width
            height: parent.height
            padding: 14
            spacing: 9
            readonly property bool through: one.v !== null && one.v.names === true && (one.dns.length > 0 || !one.wg)
            readonly property string server: one.dns[0] || qsTr("its names server")
            Heading { text: namesCard.through ? (one.all ? qsTr("Names (DNS) go through the tunnel too") : qsTr("Names (DNS) for this VPN’s addresses")) : qsTr("Names (DNS)") }
            // A lookup, drawn
            Row {
                visible: namesCard.through
                spacing: 8
                NetPill { anchors.verticalCenter: parent.verticalCenter; monoFace: true; fontSize: 11.5
                          text: one.all ? "mail.example.com?" : qsTr("%1?").arg("intranet." + (one.domains[0] || "example.com")) }
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2; color: one.c.muted; path: F.icons.arrow }
                NetPill { anchors.verticalCenter: parent.verticalCenter; tone: "info"; fontSize: 11.5; text: qsTr("%1, in the tunnel").arg(namesCard.server) }
            }
            Small {
                width: parent.width
                color: one.c.text
                text: !namesCard.through ? (one.dns.length === 0 ? qsTr("This VPN gives no names server, so %1’s router answers lookups, and can see which sites you look up.").arg(one.uplink)
                                                                 : qsTr("Names go to %1’s router as usual: it can see which sites you look up. Turn on Names through the tunnel below to keep them inside.").arg(one.uplink))
                     : one.all ? one.page.sentence(qsTr("%1’s router isn’t asked, so it can’t see which sites you look up. Lookups to any other names server outside the tunnel are blocked while the kill switch is on.").arg(one.uplink))
                     : qsTr("%1 is asked only for %2; %3’s names server answers everything else.").arg(one.dns[0] || qsTr("The names server the VPN gives when it connects"))
                                                                                                    .arg(one.domains.join(", ") || qsTr("this VPN’s own names")).arg(one.uplink)
            }
            Small {
                visible: namesCard.through && one.all
                width: parent.width
                text: qsTr("A VPN that sends only some addresses keeps %1’s names for everything else, and asks its own names server only for its own names.").arg(one.uplink)
            }
        }
    }

    // ================= The facts, from its file (and for OpenVPN, how it compares) =================
    Row {
        visible: one.v !== null
        width: parent.width
        spacing: 14
        height: !one.ovpn ? factsCard.implicitHeight : Math.max(factsCard.implicitHeight, compare.implicitHeight)
    Card {
        id: factsCard
        width: !one.ovpn ? parent.width : Math.round((parent.width - 14) * 0.52)
        height: parent.height
        padding: 6
        Fact { line: false; label: qsTr("Kind"); value: V.kindName(one.v)
               hint: one.wg ? qsTr("in the Linux kernel, set up by systemd-networkd") : one.ovpn ? qsTr("OpenVPN 2.6, run by Ferrix’s security service") : qsTr("run by Ferrix’s security service, without rights of its own towards the server") }
        Fact { label: qsTr("Server"); mono: true; value: one.v ? one.v.server || "" : ""
               hint: !one.v ? "" : !one.wg && !one.ovpn ? (one.v.kind === "ikev2" || one.v.kind === "l2tp" ? "" : qsTr("port %1").arg(one.v.port)) : one.v ? ((one.v.proto || "udp").toUpperCase() + " " + (one.v.port || "") + (one.v.proto === "tcp" && one.v.port === 443 ? qsTr(", the same door as web pages") : "")) : "" }
        Fact { visible: one.v !== null && (one.v.addresses || []).length > 0; label: qsTr("This computer"); mono: true
               value: one.v ? (one.v.addresses || []).join(", ") : "" }
        Fact { visible: one.v !== null && one.v.signIn === true; label: qsTr("Sign-in"); value: one.v && one.v.web ? qsTr("On its web page, in your browser") : one.v && one.v.user ? qsTr("User name and password, as %1").arg(one.v.user) : qsTr("User name and password")
               hint: one.v && one.v.kept ? qsTr("remembered on this computer, where only the system can read it") : one.v && one.v.challenge ? qsTr("and a %1; asked by Ferrix when it connects").arg(one.v.challenge.toLowerCase())
                                              : qsTr("asked by Ferrix when it connects") }
        Fact { visible: one.v !== null && (one.v.auth === "cert" || one.v.auth === "eap-tls" || one.v.certificate === true); label: qsTr("Certificate"); value: qsTr("Kept by the system"); hint: qsTr("only the system can read it; never shown again") }
        Fact { visible: one.v !== null && (one.v.pin || "") !== ""; label: qsTr("Trusted by you"); mono: true; value: one.v ? one.v.pin || "" : ""; hint: qsTr("the server’s certificate, by its fingerprint") }
        Fact { label: qsTr("Sends"); visible: one.v !== null && (one.wg || one.ovpn || (one.v.allowedIps || []).length > 0); value: one.all ? qsTr("Everything") : qsTr("Only these addresses")
               hint: one.all ? qsTr("all of IPv4 and IPv6") : (one.v ? (one.v.allowedIps || []).join(", ") + (one.domains.length ? qsTr(" · names for %1").arg(one.domains.join(", ")) : "") : "") }
        Fact { visible: one.wg; label: qsTr("Private key"); value: qsTr("Kept by the system"); hint: qsTr("only the system can read it; never shown again") }
        Fact { visible: one.v !== null && one.v.keepalive > 0; label: qsTr("Kept alive"); value: one.v ? qsTr("every %1 seconds").arg(one.v.keepalive) : "" }
        Fact { visible: one.v !== null && (one.v.warnings || []).length > 0; label: qsTr("Left out")
               value: one.v ? (one.v.warnings || []).filter((w) => w !== "peers").join(", ") || qsTr("other servers") : ""
               hint: one.wg ? qsTr("commands in the file are never run; Ferrix sets the names itself") : qsTr("scripts in the file are never run; Ferrix sets the names itself") }
    }
    Card {
        id: compare
        visible: one.ovpn
        width: parent.width - factsCard.width - 14
        height: parent.height
        padding: 14
        spacing: 0
        readonly property var rows: [
            [qsTr("Speed"), [["ok", qsTr("Fast")], ["warn", qsTr("Slower")]]],
            [qsTr("Strict networks"), [["warn", qsTr("UDP only; some hotels block it")], ["ok", qsTr("TCP 443 gets through")]]],
            [qsTr("Signing in"), [["ok", qsTr("Key in the file")], ["", qsTr("Password, maybe a code")]]],
            [qsTr("Kill switch, names"), [["ok", qsTr("Yes")], ["ok", qsTr("Yes, the same")]]],
            [qsTr("Made by"), [["", qsTr("In the Linux kernel")], ["", qsTr("A program (in Ferrix)")]]]
        ]
        Row {
            width: parent.width
            bottomPadding: 6
            Heading { width: parent.width * 0.3; rightPadding: 8; wrapMode: Text.Wrap; text: qsTr("WireGuard or OpenVPN?") }
            Heading { width: parent.width * 0.35; text: qsTr("WireGuard"); color: one.c.muted }
            Heading { width: parent.width * 0.35; text: qsTr("OpenVPN"); color: one.c.muted }
        }
        Repeater {
            model: compare.rows
            delegate: Item {
                required property var modelData
                width: parent.width
                height: cmpRow.implicitHeight + 14
                Rectangle { width: parent.width; height: 1; color: one.c.divider }
                Row {
                    id: cmpRow
                    y: 7
                    width: parent.width
                    Text { width: parent.width * 0.3; rightPadding: 10; wrapMode: Text.Wrap; text: modelData[0]; color: one.c.text
                           font.family: one.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Repeater {
                        model: modelData[1]
                        delegate: Row {
                            required property var modelData
                            width: cmpRow.width * 0.35
                            spacing: 7
                            Rectangle { y: 5; width: 8; height: 8; radius: one.c.square ? 0 : 4
                                        color: one.c.mono ? one.c.text : modelData[0] === "ok" ? one.c.ok : modelData[0] === "warn" ? one.c.warn : one.c.muted }
                            Text { width: parent.width - 25; wrapMode: Text.Wrap; text: modelData[1]; color: one.c.text
                                   font.family: one.t.font; font.pixelSize: Theme.fs(12.5) }
                        }
                    }
                }
            }
        }
    }
    }

    // ================= Its switches, and what starts it =================
    Card {
        visible: one.v !== null
        width: parent.width
        padding: 4
        Item {
            x: 12; width: parent.width - 24; height: optCol.implicitHeight
            Column {
                id: optCol
                width: parent.width
                // After a shutdown or a restart
                Item {
                    width: parent.width
                    height: bootCol.implicitHeight + 22
                    Column {
                        id: bootCol
                        y: 11
                        width: parent.width - bootPick.width - 16
                        spacing: 2
                        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("When this computer starts"); color: one.c.text; font.family: one.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap; color: one.c.muted; font.family: one.t.font; font.pixelSize: Theme.fs(12)
                            readonly property string at: one.v ? (one.v.atStart || "") : ""
                            text: at === "never" ? qsTr("Stays off after a shutdown or restart until you turn it on")
                                : at === "" ? qsTr("Connects again after a shutdown or restart if it was on")
                                : one.v.signIn === true && one.v.kept !== true ? qsTr("Connects by itself after every shutdown or restart, and asks for its sign-in once you’re in Ferrix")
                                : qsTr("Connects by itself after every shutdown or restart, before anyone signs in to Ferrix")
                        }
                    }
                    Dropdown {
                        id: bootPick
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: 230
                        menu: one.page && one.page.host ? one.page.host.menu : null
                        options: [{ value: "", label: qsTr("Connect if it was on") }, { value: "always", label: qsTr("Always connect") }, { value: "never", label: qsTr("Stay off") }]
                        current: one.v ? (one.v.atStart || "") : ""
                        onPicked: (val) => NetExtras.setVpn(one.v.id, { atStart: val })
                    }
                }
                // Starts with: a network, any network, or only when you choose
                Item {
                    width: parent.width
                    height: startCol.implicitHeight + 22
                    Column {
                        id: startCol
                        y: 11
                        width: parent.width - startPick.width - 16
                        spacing: 2
                        Text { text: qsTr("Starts with"); color: one.c.text; font.family: one.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                        Text { width: parent.width; wrapMode: Text.Wrap; color: one.c.muted; font.family: one.t.font; font.pixelSize: Theme.fs(12)
                               text: (one.v && one.v.startWith) ? qsTr("Connects by itself when this computer joins it") : qsTr("Connects only when you turn it on") }
                    }
                    Dropdown {
                        id: startPick
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: 230
                        menu: one.page && one.page.host ? one.page.host.menu : null
                        options: [{ value: "", label: qsTr("Only when you choose") }, { value: "any", label: qsTr("Any network") }]
                                 .concat(one.knownNets.map((n) => ({ value: n.id, label: n.name })))
                        current: one.v ? (one.v.startWith || "") : ""
                        onPicked: (val) => NetExtras.setVpn(one.v.id, { startWith: val })
                    }
                }
                SwitchRow {
                    title: qsTr("Names through the tunnel")
                    sub: one.dns.length > 0 ? qsTr("Look names up with %1 instead of %2’s router").arg(one.dns.join(", ")).arg(one.uplink)
                         : !one.wg ? qsTr("Use the names server the VPN gives when it connects") : qsTr("This VPN gives no names server")
                    enabled: one.dns.length > 0 || !one.wg
                    checked: one.v !== null && one.v.names === true
                    onToggled: (on) => NetExtras.setVpn(one.v.id, { names: on })
                }
                SwitchRow {
                    title: qsTr("Printers and shares here")
                    sub: qsTr("Reach %1’s own devices without the tunnel").arg(one.uplink)
                    checked: one.v !== null && one.v.local === true
                    onToggled: (on) => NetExtras.setVpn(one.v.id, { local: on })
                }
            }
        }
    }

    Row {
        visible: one.v !== null && (one.v.kept === true || one.v.places > 1)
        spacing: 8
        PushButton { visible: one.v !== null && one.v.places > 1; text: qsTr("Its places…"); onClicked: one.page.go("vpn-places", one.v.id) }
        PushButton { visible: one.v !== null && one.v.kept === true; text: qsTr("Forget the sign-in"); onClicked: NetExtras.setVpn(one.v.id, { forget: true }) }
    }
    Rectangle {
        visible: one.v !== null && one.ovpn
        width: parent.width
        height: tipText.implicitHeight + 24
        radius: one.c.radius
        color: one.c.mono ? one.c.bg : Paint.alpha(one.c.text, one.t.dark ? 0.04 : 0.025)
        border.width: 1; border.color: one.c.mono ? one.c.text : one.c.cardBorder
        PathIcon { x: 14; y: 13; size: 16; lineWidth: 2; color: one.c.muted; path: F.icons.info }
        Text {
            id: tipText
            x: 40; y: 12
            width: parent.width - 54; wrapMode: Text.Wrap
            text: qsTr("OpenVPN comes with Ferrix. Ferrix reads plain .ovpn files: certificates inside or next to them, a user name and password, a one-time code. Files that run scripts get the same treatment as WireGuard’s PostUp: the scripts are left out.")
            color: one.c.text; font.family: one.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }

    // ================= Remove =================
    Row {
        visible: one.v !== null
        spacing: 12
        PushButton {
            danger: true
            text: qsTr("Remove this VPN")
            onClicked: one.page.host.confirm.ask(qsTr("Remove “%1”?").arg(one.v.name),
                                                 one.wg ? qsTr("Its keys are deleted from this computer. Adding it again needs the file or the code from your provider.")
                                                        : qsTr("Its file is deleted from this computer. Adding it again needs the file from your provider."),
                                                 qsTr("Remove"), () => { NetExtras.removeVpn(one.v.id); one.page.go("vpn") })
        }
        Small { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Disconnects it first if it’s on.") }
    }
    Text {
        visible: NetExtras.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: NetExtras.error
        color: one.c.bad; font.family: one.t.font; font.pixelSize: Theme.fs(12.5)
    }
    // Make it post-quantum, Server setup, Both keys: over the window
    NetPqSheets { id: pqSheets; host: one.page ? one.page.host : null; page: one.page; v: one.v }
}
