import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "PqTs.js" as P

// Network › VPN › Tailscale (the board "Tailscale", step "Your tailnet";
// --page network/tailscale): this computer in the middle of its tailnet; every
// device, reached directly or through a relay, online, idle or offline; how
// much went to each since Tailscale started; and the few switches that
// matter, with the exit node and "Let my tailnet reach this computer" on
// pages of their own. Tailscale is a signed Zirah add-on; before it's here
// or signed in, the page says how to get there. All of it through
// NetExtras.tailscale (Zirah's security service runs tailscaled).
Column {
    id: tp
    property var page
    spacing: 14
    width: parent ? parent.width : 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#0F766E"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var ts: NetExtras.tailscale || ({})
    readonly property var addon: NetExtras.tailscaleAddon || ({})
    readonly property string st: ts.present === true ? (ts.state || "off") : "absent"
    readonly property bool on: st === "on"
    readonly property bool signedIn: (ts.user || "") !== ""
    readonly property var peers: ts.peers || []
    readonly property var settings: ts.settings || ({})
    readonly property var exitPeer: peers.find((p) => p.id === ts.exitNode) || null
    readonly property int online: peers.filter((p) => p.online).length
    readonly property int direct: peers.filter((p) => p.online && p.direct).length
    readonly property string tailnet: ts.tailnet || qsTr("your tailnet")
    readonly property var routes: peers.filter((p) => (p.routes || []).length > 0)

    function count(n) { return [qsTr("No"), qsTr("One"), qsTr("Two"), qsTr("Three"), qsTr("Four"), qsTr("Five"), qsTr("Six"), qsTr("Seven"), qsTr("Eight"), qsTr("Nine")][n] || String(n) }
    function stateOf(p) { return !p.online ? "off" : p.active ? "on" : "idle" }
    // "Linux · direct" · "Android · through a relay (fra)" · "Linux · last seen 3 days ago"
    function subOf(p) {
        const bits = [P.osName(p.os)]
        if (!p.online) bits.push(p.lastSeen > 0 ? qsTr("last seen %1 ago").arg(F.span(Date.now() / 1000 - p.lastSeen)) : qsTr("offline"))
        else if (p.direct) bits.push(qsTr("direct"))
        else bits.push(p.relay ? qsTr("through a relay (%1)").arg(p.relay) : qsTr("through a relay"))
        if ((p.routes || []).length) bits.push(qsTr("shares %1").arg(p.routes.join(", ")))
        return bits.join(" · ")
    }

    component Small: Text { color: tp.c.muted; font.family: tp.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Heading: Text { color: tp.c.muted; font.family: tp.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: tp.c.divider }
    // A switch, or a link to a page of its own
    component Setting: Item {
        id: se
        property string title
        property string sub
        property bool checked: false
        property string link: ""             // "None ›": opens a page instead of a switch
        property bool line: true
        property bool enabled: true
        signal toggled(bool on)
        signal opened()
        width: parent ? parent.width : 0
        height: seCol.implicitHeight + 20
        Line { visible: se.line }
        Column {
            id: seCol
            y: 10
            width: parent.width - (se.link !== "" ? seLink.width : seSwitch.width) - 14
            spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: se.title; color: tp.c.text; font.family: tp.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Small { width: parent.width; text: se.sub; lineHeight: 1.1 }
        }
        Toggle { id: seSwitch; visible: se.link === ""; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                 name: se.title; checked: se.checked; enabled: se.enabled && tp.on; onToggled: (on) => se.toggled(on) }
        Text {
            id: seLink
            visible: se.link !== ""
            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
            text: se.link + " ›"
            color: tp.c.accent; font.family: tp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
            font.underline: seMouse.containsMouse
        }
        MouseArea { id: seMouse; visible: se.link !== ""; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: se.opened()
                    Accessible.role: Accessible.Button; Accessible.name: se.title + ": " + se.link }
    }

    NetHead {
        page: tp.page
        crumbs: [{ label: qsTr("Network"), view: "" }, { label: qsTr("VPN"), view: "vpn" }]
        title: qsTr("Tailscale")
        sub: tp.st === "absent" ? qsTr("Not set up yet")
           : tp.signedIn && tp.st !== "login" ? qsTr("%1 · signed in as %2").arg(tp.tailnet).arg(tp.ts.user) + (tp.st === "stopped" ? qsTr(" · disconnected") : "")
           : qsTr("Add-on %1 · not signed in").arg(tp.ts.version || "")
        PushButton {
            visible: tp.signedIn && (tp.ts.controlServer || "") === ""
            text: qsTr("Admin console")
            onClicked: Qt.openUrlExternally("https://login.tailscale.com/admin/machines")
        }
    }

    // ================= The tailnet, drawn =================
    NetTsHero {
        width: parent.width
        ts: tp.ts
        sketch: !tp.signedIn || tp.peers.length === 0
        dim: !tp.on
        eyebrow: tp.st === "absent" ? qsTr("NOT SET UP · AN ADD-ON")
               : tp.on ? qsTr("CONNECTED FOR %1 · TAILSCALE %2").arg(F.since(tp.ts.since).toUpperCase()).arg((tp.ts.version || "").split(".").slice(0, 2).join("."))
               : tp.st === "starting" ? qsTr("CONNECTING")
               : tp.st === "stopped" ? qsTr("DISCONNECTED")
               : tp.st === "error" ? qsTr("TAILSCALE STOPPED")
               : tp.st === "login" ? qsTr("WAITING FOR YOU TO SIGN IN")
               : qsTr("THE ADD-ON IS HERE · NOT SIGNED IN")
        title: tp.st === "absent" ? qsTr("Tailscale") : tp.signedIn ? tp.tailnet : qsTr("Sign in to your tailnet")
        sub: tp.st === "absent" ? qsTr("Join your tailnet: your own devices, wherever they are, as if on one network.")
           : tp.on ? qsTr("This computer is %1, %2.").arg((tp.ts.self || {}).name || "").arg(((tp.ts.self || {}).ips || [])[0] || "") + " "
                     + (tp.peers.length === 0 ? qsTr("No other devices yet.")
                        : tp.online === tp.peers.length ? (tp.peers.length === 1 ? qsTr("Your other device is online.") : qsTr("All %1 of your other devices are online.").arg(tp.count(tp.peers.length).toLowerCase()))
                        : tp.online === 0 ? qsTr("None of your other devices is online.")
                        : qsTr("%1 of your %2 other devices are online.").arg(tp.count(tp.online)).arg(tp.count(tp.peers.length).toLowerCase()))
           : tp.st === "stopped" ? tp.ts.error || qsTr("Signed in, and off: your devices can’t reach this computer over the tailnet, nor it them.")
           : tp.st === "error" ? (tp.ts.error || qsTr("tailscaled stopped. Connecting again starts it."))
           : qsTr("Your devices, wherever they are, as if on one network. Sign in with your Tailscale account, or with your own control server.")
        chips: tp.st === "absent" ? [{ icon: F.icons.shield, text: qsTr("Signed by Zirah") }, (tp.addon.size || 0) > 0 ? { icon: F.icons.down, text: P.mib(tp.addon.size) } : null].filter((x) => x !== null)
             : tp.on ? [{ icon: P.icons.mesh, text: tp.direct === 1 ? qsTr("Direct to 1 device") : qsTr("Direct to %1 devices").arg(tp.direct) },
                        { icon: F.icons.names, text: tp.settings.magicDns ? qsTr("Tailnet names only") : qsTr("Names as before") },
                        tp.exitPeer ? { icon: F.icons.globe, text: qsTr("Exit node: %1").arg(tp.exitPeer.name) } : null,
                        { icon: tp.settings.reach ? F.icons.check : F.icons.lock, text: tp.settings.reach ? qsTr("Reaches what you share") : qsTr("Can’t reach you") }].filter((x) => x !== null)
             : []
        button: tp.st === "absent" ? qsTr("Get Tailscale") : tp.on || tp.st === "starting" ? qsTr("Disconnect")
              : tp.signedIn && tp.st !== "login" ? qsTr("Connect") : qsTr("Sign in…")
        buttonPrimary: false
        buttonEnabled: tp.st !== "absent" || tp.addon.available === true || tp.addon.offer === "asking" || tp.addon.offer === "unreachable"
        onAct: {
            if (tp.st === "absent") tp.page.addTailscale()
            else if (tp.on || tp.st === "starting") NetExtras.tailscaleDown()
            else if (tp.signedIn && tp.st !== "login") NetExtras.tailscaleUp({})
            else tp.page.tsSignIn()
        }
    }

    // ================= Not here yet, or not signed in =================
    Card {
        visible: tp.st === "absent" || !tp.signedIn || tp.st === "login"
        width: parent.width
        padding: 16
        spacing: 10
        Row {
            width: parent.width
            spacing: 14
            NetIconBox { width: 36; path: tp.st === "absent" ? F.icons.down : F.icons.key; hue: tp.hueColor }
            Column {
                width: parent.width - 50 - getBtn.width - 14
                spacing: 3
                Text { width: parent.width; wrapMode: Text.Wrap; color: tp.c.text; font.family: tp.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                       text: tp.st === "absent" ? qsTr("Tailscale comes as a signed add-on") : qsTr("One step left: sign in") }
                Small {
                    width: parent.width
                    text: tp.st === "absent"
                          ? (tp.addon.available === true ? qsTr("Zirah fetches Tailscale’s own Debian package, checks it with Tailscale’s key and merges it in as a signed add-on: %1 to download, no restart.").arg(P.mib(tp.addon.size || 0))
                             : tp.addon.offer === "asking" ? qsTr("Asking Zirah’s update server…")
                             : tp.addon.offer === "unreachable" ? qsTr("Zirah can’t reach its update server. Once this computer is online, this carries on by itself.")
                                                         : qsTr("Add-ons come with installed Zirah, through its updates; this one doesn’t offer it."))
                          : qsTr("On Tailscale’s own page in Firefox, or with your phone; or with an auth key from the admin console. Zirah never sees your password.")
                }
            }
            PushButton {
                id: getBtn
                anchors.verticalCenter: parent.verticalCenter
                primary: true
                enabled: tp.st !== "absent" || tp.addon.available === true || tp.addon.offer === "asking" || tp.addon.offer === "unreachable"
                text: tp.st === "absent" ? qsTr("Get Tailscale…") : qsTr("Sign in…")
                onClicked: tp.st === "absent" ? tp.page.addTailscale() : tp.page.tsSignIn()
            }
        }
    }

    // ================= Devices, and the switches =================
    Row {
        id: two
        visible: tp.signedIn && tp.st !== "login"
        width: parent.width
        spacing: 14
        height: Math.max(devCard.implicitHeight, setCard.implicitHeight)
        Card {
            id: devCard
            width: Math.round((parent.width - 14) * 0.58)
            height: parent.height
            padding: 14
            Heading { text: qsTr("Devices on the tailnet"); bottomPadding: 4 }
            Small { visible: !tp.on; width: parent.width; bottomPadding: 4; text: qsTr("As Tailscale last saw them. Connect to see which are online.") }
            Repeater {
                model: tp.peers
                delegate: Item {
                    id: dRow
                    required property var modelData
                    required property int index
                    readonly property var p: modelData
                    readonly property string s: tp.stateOf(p)
                    width: parent.width
                    height: Math.max(46, dWords.implicitHeight + 14)
                    opacity: s === "off" ? 0.6 : 1
                    Line { visible: dRow.index > 0 }
                    NetIconBox { anchors.verticalCenter: parent.verticalCenter; width: 30; path: P.deviceIcon(dRow.p, F); hue: P.hueOf(tp.peers, dRow.p.id) }
                    Column {
                        id: dWords
                        x: 42; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 42 - (dState.visible ? dState.width + 10 : 0)
                        spacing: 1
                        Row {
                            spacing: 7
                            Text { anchors.verticalCenter: parent.verticalCenter; text: dRow.p.name; color: tp.c.text
                                   font.family: tp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                            NetPill { visible: dRow.p.exitNodeOption === true; anchors.verticalCenter: parent.verticalCenter; implicitHeight: 18; fontSize: 10
                                      tone: dRow.p.id === tp.ts.exitNode ? "ok" : "info"; text: dRow.p.id === tp.ts.exitNode ? qsTr("exit node, in use") : qsTr("exit node") }
                        }
                        Text {
                            width: parent.width; elide: Text.ElideRight
                            textFormat: Text.StyledText
                            text: "<font face=\"" + tp.t.monoFont + "\">" + ((dRow.p.ips || [])[0] || "") + "</font> · " + tp.subOf(dRow.p).replace(/&/g, "&amp;").replace(/</g, "&lt;")
                            color: tp.c.muted; font.family: tp.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                    Row {
                        id: dState
                        visible: tp.on
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: tp.c.square ? 0 : 4
                                    color: tp.c.mono ? (dRow.s === "on" ? tp.c.text : tp.c.bg) : dRow.s === "on" ? tp.c.ok : dRow.s === "idle" ? tp.c.warn : tp.c.muted
                                    border.width: tp.c.mono ? 1 : 0; border.color: tp.c.text }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: dRow.s === "on" ? qsTr("Online") : dRow.s === "idle" ? qsTr("Idle") : qsTr("Offline")
                               color: tp.c.mono ? tp.c.text : dRow.s === "on" ? tp.c.ok : tp.c.muted; font.family: tp.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Medium }
                    }
                }
            }
            Item {
                visible: tp.settings.magicDns === true && tp.peers.length > 0
                width: parent.width; height: namesLine.implicitHeight + 14
                Line {}
                Text {
                    id: namesLine
                    y: 9; width: parent.width; wrapMode: Text.Wrap
                    textFormat: Text.StyledText
                    text: qsTr("Names work everywhere on the tailnet: %1").arg("<font face=\"" + tp.t.monoFont + "\">" + (tp.peers[0] ? tp.peers[0].dnsName || tp.peers[0].name : "") + "</font>")
                    color: tp.c.text; font.family: tp.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            // ---- How much went to each, since Tailscale started ----
            Item { visible: tp.on; width: 1; height: 10 }
            Item {
                visible: tp.on
                width: parent.width; height: trafficHead.implicitHeight + 6
                Heading { id: trafficHead; text: tp.ts.since > 0 ? qsTr("Over the tailnet since Tailscale started, %1 ago").arg(F.since(tp.ts.since)) : qsTr("Over the tailnet since Tailscale started") }
            }
            Column {
                id: traffic
                visible: tp.on
                width: parent.width
                spacing: 7
                readonly property var rows: tp.peers.filter((p) => (p.rx || 0) + (p.tx || 0) > 0).sort((a, b) => (b.rx + b.tx) - (a.rx + a.tx)).slice(0, 5)
                readonly property real most: rows.length ? rows[0].rx + rows[0].tx : 1
                Accessible.role: Accessible.Graphic
                Accessible.name: rows.map((p) => qsTr("%1: %2 received, %3 sent").arg(p.name).arg(F.bytes(p.rx)).arg(F.bytes(p.tx))).join("; ")
                Small { visible: traffic.rows.length === 0; width: parent.width; text: qsTr("Nothing yet.") }
                Repeater {
                    model: traffic.rows
                    delegate: Row {
                        id: tRow
                        required property var modelData
                        readonly property var p: modelData
                        readonly property color hc: tp.c.mono ? tp.c.text : Paint.hue(P.hueOf(tp.peers, p.id), tp.t, tp.c).mid
                        width: traffic.width
                        spacing: 10
                        Text { width: 96; elide: Text.ElideRight; text: tRow.p.name; color: tp.c.text; font.family: tp.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        // Received, then sent, on one bar
                        Item {
                            id: bar
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 96 - 10 - amt.width - 10
                            height: 8
                            Rectangle { anchors.fill: parent; radius: tp.c.square ? 0 : 4; color: tp.c.mono ? tp.c.bg : Paint.alpha(tp.c.text, tp.t.dark ? 0.1 : 0.07)
                                        border.width: tp.c.mono ? 1 : 0; border.color: tp.c.text }
                            Rectangle {
                                width: Math.max(3, bar.width * (tRow.p.rx + tRow.p.tx) / traffic.most); height: parent.height; radius: tp.c.square ? 0 : 4
                                color: tRow.hc
                                Rectangle {
                                    // the sent part, lighter, at the end
                                    readonly property real share: (tRow.p.tx || 0) / Math.max(1, tRow.p.rx + tRow.p.tx)
                                    anchors.right: parent.right
                                    width: Math.max(share > 0 ? 2 : 0, parent.width * share); height: parent.height
                                    radius: parent.radius
                                    color: tp.c.mono ? tp.c.bg : Paint.alpha("#FFFFFF", 0.45)
                                    border.width: tp.c.mono ? 1 : 0; border.color: tp.c.text
                                }
                            }
                        }
                        Text { id: amt; width: 118; elide: Text.ElideRight; color: tp.c.muted; font.family: tp.t.font; font.pixelSize: Theme.fs(11.5)
                               text: qsTr("%1 · %2 out").arg(F.bytes(tRow.p.rx + tRow.p.tx)).arg(F.bytes(tRow.p.tx)) }
                    }
                }
            }
        }

        Card {
            id: setCard
            width: parent.width - devCard.width - 14
            height: parent.height
            padding: 14
            Setting {
                line: false
                title: qsTr("Tailnet names (MagicDNS)")
                sub: qsTr("Only names ending in %1 go to Tailscale; the rest go where they did.").arg(tp.tailnet)
                checked: tp.settings.magicDns === true
                onToggled: (on) => NetExtras.setTailscale({ magicDns: on })
            }
            Setting {
                title: qsTr("Exit node")
                sub: tp.exitPeer ? qsTr("Everything goes through %1.").arg(tp.exitPeer.name) : qsTr("Send everything through one of your devices.")
                link: tp.exitPeer ? tp.exitPeer.name : qsTr("None")
                onOpened: tp.page.go("ts-exit")
            }
            Setting {
                title: qsTr("Let my tailnet reach this computer")
                sub: tp.settings.reach ? qsTr("On: what you share answers your tailnet, nothing else.") : qsTr("Off: tailnet devices are turned away, like on any network.")
                link: tp.settings.reach ? qsTr("On") : qsTr("Off")
                onOpened: tp.page.go("ts-reach")
            }
            Setting {
                title: qsTr("Routes others share")
                sub: tp.routes.length ? qsTr("Reach %1’s own network, %2.").arg(tp.routes[0].name).arg(tp.routes[0].routes.join(", "))
                                        + (tp.routes.length > 1 ? qsTr(" And %1 more.").arg(tp.routes.length - 1) : "")
                                      : qsTr("None of your devices shares a network of its own now.")
                checked: tp.settings.acceptRoutes === true
                onToggled: (on) => NetExtras.setTailscale({ acceptRoutes: on })
            }
            Setting {
                title: qsTr("Join when Zirah starts")
                sub: qsTr("Before you sign in to Zirah, like Wi-Fi.")
                checked: tp.settings.startAtBoot === true
                enabled: true
                onToggled: (on) => NetExtras.setTailscale({ startAtBoot: on })
            }
            Item {
                width: parent.width; height: who.implicitHeight + 16
                Line {}
                Text {
                    id: who
                    y: 11; width: parent.width; wrapMode: Text.Wrap
                    textFormat: Text.StyledText
                    linkColor: tp.c.accent
                    text: qsTr("Signed in as %1").arg(String(tp.ts.user || "").replace(/</g, "&lt;")) + (tp.ts.controlServer ? qsTr(" on %1").arg(tp.ts.controlServer) : "")
                          + " · <a href=\"out\">" + qsTr("Sign out") + "</a>"
                    color: tp.c.muted; font.family: tp.t.font; font.pixelSize: Theme.fs(12)
                    onLinkActivated: tp.page.host.confirm.ask(qsTr("Sign out of Tailscale?"),
                                                              qsTr("This computer leaves %1 until you sign in again. Your other devices aren’t changed.").arg(tp.tailnet),
                                                              qsTr("Sign out"), () => NetExtras.tailscaleLogout())
                    HoverHandler { enabled: who.hoveredLink !== ""; cursorShape: Qt.PointingHandCursor }
                }
            }
        }
    }

    // ================= An exit node took over a VPN, or the other way round =================
    Rectangle {
        visible: (tp.ts.conflict || "") !== ""
        width: parent.width
        height: conflictText.implicitHeight + 22
        radius: tp.c.radius
        color: tp.c.mono ? tp.c.bg : Paint.alpha(tp.c.accent, tp.t.dark ? 0.14 : 0.07)
        border.width: 1; border.color: tp.c.mono ? tp.c.text : Paint.alpha(tp.c.accent, 0.4)
        PathIcon { x: 14; y: 12; size: 16; lineWidth: 2; color: tp.c.mono ? tp.c.text : tp.c.accent; path: F.icons.vpn }
        Text { id: conflictText; x: 40; y: 11; width: parent.width - 54; wrapMode: Text.Wrap; color: tp.c.text; font.family: tp.t.font; font.pixelSize: Theme.fs(12.5)
               text: qsTr("%1 is off: the exit node carries everything now. Only one can; turning the exit node off doesn’t turn it back on.").arg(tp.ts.conflict || "") }
    }

    Text {
        visible: NetExtras.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: NetExtras.error
        color: tp.c.bad; font.family: tp.t.font; font.pixelSize: Theme.fs(12.5)
    }
}
