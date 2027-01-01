import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "PqTs.js" as P

// Reaching this computer from the tailnet (the board "Tailscale", step
// "Reaching you"; --page network/tailscale/reach): Zirah's firewall between
// your other devices and this computer, drawn; "Let my tailnet reach this
// computer", off by default (then tailnet devices are turned away like on
// any network; on, the tailnet counts as a network you trust, so only what
// you share answers); how Tailscale runs on Zirah; and what was turned away
// today.
Column {
    id: rp
    property var page
    spacing: 14
    width: parent ? parent.width : 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#0F766E"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var ts: NetExtras.tailscale || ({})
    readonly property bool on: ts.present === true && ts.state === "on"
    readonly property bool reach: (ts.settings || {}).reach === true
    readonly property var peers: ts.peers || []
    readonly property var away: ts.turnedAway || []
    readonly property int tries: away.reduce((n, a) => n + (a.count || 1), 0)
    readonly property string tailnet: ts.tailnet || qsTr("your tailnet")
    // The three devices drawn: the ones that tried first, then the ones online
    readonly property var shown: {
        const tried = away.map((a) => a.peer).filter((n) => n)
        const rank = (p) => (tried.indexOf(p.name) >= 0 ? 0 : p.online ? 1 : 2)
        const list = peers.slice().sort((a, b) => rank(a) - rank(b)).slice(0, 3)
        return list.length ? list : [{ name: qsTr("your phone"), os: "android" }, { name: qsTr("your server"), os: "linux" }, { name: qsTr("a laptop"), os: "windows" }]
    }
    // What each drawn device tried here, if anything (Nearby Share, remote login…)
    function triedBy(name) { return away.find((a) => a.peer === name) || null }
    function serviceOf(a) { return !a ? "" : a.port === 53317 ? "nearby" : (a.port === 22 || a.port === 3389 || a.port === 4741 || a.port === 5900) ? "login" : "apps" }
    // What could answer here, in the rows of the devices that tried them
    readonly property var services: {
        const order = shown.map((p) => serviceOf(triedBy(p.name)))
        const seen = []
        for (let i = 0; i < order.length; ++i) { if (order[i] && seen.indexOf(order[i]) < 0) seen.push(order[i]); else order[i] = "" }
        const rest = ["login", "nearby", "apps"].filter((k) => seen.indexOf(k) < 0)
        const out = order.map((k) => k || rest.shift())
        while (out.length < 3 && rest.length) out.push(rest.shift())
        return out
    }
    readonly property var serviceWords: ({ login: [F.icons.key, qsTr("Remote login")], nearby: [F.icons.down, qsTr("Nearby Share")], apps: [P.icons.dots, qsTr("Your apps")] })

    component Small: Text { color: rp.c.muted; font.family: rp.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Heading: Text { color: rp.c.muted; font.family: rp.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: rp.c.divider }
    // A line with an icon and words, the first ones bold
    component Item2: Row {
        id: it2
        property string icon
        property string lead
        property string rest
        property color ink: rp.c.mono ? rp.c.text : rp.c.ok
        width: parent ? parent.width : 0
        spacing: 9
        PathIcon { y: 1; size: 15; lineWidth: 2.2; color: it2.ink; path: it2.icon }
        Text {
            width: parent.width - 24; wrapMode: Text.Wrap
            textFormat: Text.StyledText
            text: "<b>" + it2.lead.replace(/</g, "&lt;") + "</b> " + it2.rest.replace(/</g, "&lt;")
            color: rp.c.text; font.family: rp.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.1
        }
    }
    // An arrow: solid, or dashed (tried, turned away)
    component Arrow: Item {
        id: ar
        property bool dashed: false
        property bool head: true
        property color ink: rp.c.mono ? rp.c.text : rp.hue.mid
        height: 12
        Rectangle { visible: !ar.dashed; y: 5; width: parent.width - (ar.head ? 3 : 0); height: 2; color: ar.ink }
        Row {
            visible: ar.dashed
            y: 5; spacing: 3
            Repeater { model: Math.max(0, Math.floor((ar.width - 6) / 7)); delegate: Rectangle { width: 4; height: 2; color: ar.ink } }
        }
        PathIcon { visible: ar.head; anchors.right: parent.right; anchors.rightMargin: -3; y: 0; size: 12; lineWidth: 2.4; color: ar.ink; path: F.icons.chevron }
    }

    NetHead {
        page: rp.page
        crumbs: [{ label: qsTr("Network"), view: "" }, { label: qsTr("VPN"), view: "vpn" }, { label: qsTr("Tailscale"), view: "ts" }]
        title: qsTr("Reaching this computer")
        sub: qsTr("What devices on your tailnet may open here.")
    }

    // ================= The firewall between your tailnet and this computer =================
    PageHero {
        width: parent.width
        hue: rp.hueColor
        padding: 16
        Row {
            width: parent.width
            spacing: 22
            Item {
                id: wallPic
                width: 384; height: 116
                anchors.verticalCenter: parent.verticalCenter
                readonly property real rowH: 34
                readonly property real wallX: 160
                Accessible.role: Accessible.Graphic
                Accessible.name: rp.reach ? qsTr("Your tailnet’s devices, through Zirah’s firewall, to what you share on this computer")
                                          : qsTr("Your tailnet’s devices, stopped by Zirah’s firewall before this computer")
                // Your devices
                Repeater {
                    model: rp.shown
                    delegate: Item {
                        id: lane
                        required property var modelData
                        required property int index
                        readonly property var tried: rp.triedBy(modelData.name)
                        y: 6 + index * wallPic.rowH
                        width: wallPic.width; height: 24
                        Rectangle {
                            width: 118; height: 24
                            radius: rp.c.square ? 0 : 6
                            color: rp.c.mono ? rp.c.bg : rp.c.card
                            border.width: 1; border.color: rp.c.mono ? rp.c.text : rp.c.cardBorder
                            Row {
                                x: 8; anchors.verticalCenter: parent.verticalCenter
                                spacing: 6
                                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; color: rp.c.text; path: P.deviceIcon(lane.modelData, F) }
                                Text { anchors.verticalCenter: parent.verticalCenter; width: 88; elide: Text.ElideRight; text: lane.modelData.name; color: rp.c.text
                                       font.family: rp.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                            }
                        }
                        // Up to the wall; through it only when the tailnet may reach this computer
                        Arrow { x: 124; y: 6; width: wallPic.wallX - 130 }
                        Arrow {
                            visible: rp.reach || (lane.tried !== null && rp.services[lane.index] === rp.serviceOf(lane.tried))
                            dashed: !rp.reach
                            ink: rp.c.mono ? rp.c.text : rp.reach ? rp.hue.mid : rp.c.muted
                            x: wallPic.wallX + 34; y: 6
                            width: 32
                        }
                    }
                }
                // The wall: Zirah's firewall
                Column {
                    x: wallPic.wallX; y: 0
                    width: 28; height: parent.height
                    spacing: 2
                    Repeater {
                        model: Math.floor(wallPic.height / 10)
                        delegate: Rectangle { width: 28; height: 8; radius: rp.c.square ? 0 : 1
                                              color: rp.c.mono ? rp.c.text : rp.t.dark ? Paint.alpha("#FFFFFF", 0.5) : rp.t.style === "unix" ? "#5E6373" : rp.t.style === "gray" ? "#555555" : "#475569" }
                    }
                }
                // What could answer here
                Repeater {
                    model: rp.services
                    delegate: Rectangle {
                        id: svc
                        required property string modelData
                        required property int index
                        readonly property var w: rp.serviceWords[modelData] || ["", ""]
                        x: wallPic.wallX + 70; y: 6 + index * wallPic.rowH
                        width: wallPic.width - x; height: 24
                        radius: rp.c.square ? 0 : 6
                        opacity: rp.reach ? 1 : 0.5
                        color: rp.c.mono ? rp.c.bg : rp.reach ? rp.c.card : Paint.alpha(rp.c.card, 0.6)
                        border.width: 1; border.color: rp.c.mono ? rp.c.text : rp.c.cardBorder
                        Row {
                            x: 8; anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; color: rp.c.mono ? rp.c.text : rp.reach ? rp.hue.ink : rp.c.muted; path: svc.w[0] }
                            Text { anchors.verticalCenter: parent.verticalCenter; text: svc.w[1]; color: rp.reach ? rp.c.text : rp.c.muted
                                   font.family: rp.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        }
                    }
                }
            }
            Column {
                width: parent.width - wallPic.width - 22
                spacing: 5
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("TAILNET → THIS COMPUTER"); color: rp.c.mono ? rp.c.text : rp.hue.ink
                       font.family: rp.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                Text { width: parent.width; wrapMode: Text.Wrap; color: rp.c.text; font.family: rp.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.DemiBold; lineHeight: 0.95
                       text: rp.reach ? qsTr("Your tailnet reaches only what you share") : qsTr("Your tailnet can reach only what you share") }
                Small {
                    width: parent.width; color: rp.c.muted; lineHeight: 1.12; font.pixelSize: Theme.fs(12)
                    text: rp.reach ? qsTr("On: the tailnet counts as a network you trust. The things you share answer there, nothing else. Off again, Zirah’s firewall turns tailnet devices away like any other network.")
                                   : qsTr("Off, Zirah’s firewall turns tailnet devices away like any other network. On, the tailnet counts as a network you trust: the things you share answer there, nothing else.")
                }
                Item { width: 1; height: 2 }
                Row {
                    spacing: 10
                    Toggle { id: reachSwitch; anchors.verticalCenter: parent.verticalCenter; name: qsTr("Let my tailnet reach this computer"); checked: rp.reach
                             enabled: rp.on && NetExtras.busy !== "ts-set"; onToggled: (on) => NetExtras.setTailscale({ reach: on }) }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Let my tailnet reach this computer"); color: rp.c.text
                           font.family: rp.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                }
            }
        }
    }

    // ================= What answers, and how Tailscale runs here =================
    Row {
        width: parent.width
        spacing: 14
        height: Math.max(answers.implicitHeight, runs.implicitHeight)
        Card {
            id: answers
            width: (parent.width - 14) / 2
            height: parent.height
            padding: 14
            spacing: 8
            Heading { text: rp.reach ? qsTr("These answer on the tailnet now") : qsTr("With it on, these answer on the tailnet") }
            Item2 { icon: F.icons.key; lead: qsTr("Remote login"); rest: qsTr("only if it’s on in Remote access, and still with your password or key") }
            Item2 { icon: F.icons.down; lead: qsTr("Nearby Share"); rest: qsTr("so your other devices can send you files and links") }
            Item2 { icon: F.icons.check; lead: qsTr("Ports you allowed"); rest: qsTr("for apps in the firewall, such as a game server") }
            Item2 { icon: F.icons.lock; lead: qsTr("Nothing else"); rest: qsTr("what you don’t share stays shut, like on a Wi-Fi you trust") }
        }
        Card {
            id: runs
            width: (parent.width - 14) / 2
            height: parent.height
            padding: 14
            spacing: 8
            Heading { text: qsTr("How Tailscale runs on Zirah") }
            Item2 { icon: F.icons.check; lead: qsTr("A signed add-on:"); rest: qsTr("Tailscale’s own build, checked with Tailscale’s key, then signed by Zirah; merged in without a restart.") }
            Item2 { icon: F.icons.check; lead: qsTr("Firewall:"); rest: qsTr("Tailscale writes its rules in nftables, beside Zirah’s own.") }
            Item2 { icon: F.icons.check; lead: qsTr("Names:"); rest: qsTr("MagicDNS answers only for %1; other names go where they did.").arg(rp.tailnet) }
            Item2 { icon: F.icons.check; lead: qsTr("App firewall:"); rest: qsTr("named “Tailscale”; Network Monitor shows its traffic.") }
            Item2 { icon: F.icons.cross; ink: rp.c.muted; lead: qsTr("Left off:"); rest: qsTr("Tailscale SSH and Taildrop. Zirah’s remote login and Nearby Share do those jobs.") }
        }
    }

    // ================= Turned away today =================
    Card {
        width: parent.width
        padding: 14
        Row {
            width: parent.width
            spacing: 18
            Column {
                id: awayHead
                width: 200
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Heading { text: qsTr("Turned away today") }
                Text { text: rp.tries === 1 ? qsTr("1 try") : qsTr("%1 tries").arg(rp.tries); color: rp.c.text
                       font.family: rp.t.font; font.pixelSize: Theme.fs(24); font.weight: Font.DemiBold }
                Small { width: parent.width; text: qsTr("From your tailnet, by Zirah’s firewall. Network Monitor has each one.") }
            }
            Column {
                width: parent.width - awayHead.width - 18
                Small {
                    visible: rp.away.length === 0
                    width: parent.width; topPadding: 8; bottomPadding: 8
                    text: rp.reach ? qsTr("Nothing from your tailnet was turned away today: it reaches what you share.") : qsTr("Nothing from your tailnet tried to reach this computer today.")
                }
                Repeater {
                    model: rp.away
                    delegate: Item {
                        id: aw
                        required property var modelData
                        required property int index
                        readonly property var a: modelData
                        readonly property var peer: rp.peers.find((p) => p.name === a.peer) || null
                        width: parent.width
                        height: Math.max(38, awText.implicitHeight + 14)
                        Line { visible: aw.index > 0 }
                        Text { id: awTime; width: 48; anchors.verticalCenter: parent.verticalCenter; text: F.clock(aw.a.first); color: rp.c.muted
                               font.family: rp.t.monoFont; font.pixelSize: Theme.fs(12) }
                        NetIconBox { x: 52; anchors.verticalCenter: parent.verticalCenter; width: 26; path: P.portIcon(aw.a.port, F)
                                     hue: aw.peer ? P.hueOf(rp.peers, aw.peer.id) : "#64748B" }
                        Text {
                            id: awText
                            x: 88; anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 88 - awPill.width - 12; wrapMode: Text.Wrap
                            textFormat: Text.StyledText
                            text: "<b>" + String(aw.a.peer || aw.a.ip || "").replace(/</g, "&lt;") + "</b> " + P.portWords(aw.a.proto, aw.a.port)
                                  + ((aw.a.count || 1) > 1 ? " · " + ((aw.a.count === 2) ? qsTr("twice") : qsTr("%1 times").arg(aw.a.count)) : "")
                            color: rp.c.text; font.family: rp.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        NetPill { id: awPill; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Turned away") }
                    }
                }
            }
        }
    }

    Text {
        visible: NetExtras.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: NetExtras.error
        color: rp.c.bad; font.family: rp.t.font; font.pixelSize: Theme.fs(12.5)
    }
}
