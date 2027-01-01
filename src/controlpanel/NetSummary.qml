import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F

// The foot of Control Panel › Network: VPN, Hotspot, Metered networks and
// Data used, each a live card that opens its own page (where "coming next"
// used to be; the board "Metered networks", step "When you join").
Grid {
    id: sum
    property var page
    columns: 2
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property real cardW: (width - 14) / 2
    readonly property var vpn: NetExtras.vpn || ({})
    readonly property var hot: NetExtras.hotspot || ({})
    readonly property var net: NetExtras.network || ({})
    readonly property var here: net.here || ({})
    readonly property var known: net.known || []
    readonly property var vpnList: vpn.list || []
    readonly property var activeVpn: vpnList.find((v) => v.id === vpn.active) || null
    readonly property bool vpnOn: activeVpn !== null && vpn.state !== "off"
    // The network with a plan to show: this one, else any
    readonly property var planNet: here.plan && here.plan.gb > 0 ? here : (known.find((k) => k.plan && k.plan.gb > 0) || null)
    readonly property real used30: known.reduce((a, k) => a + (Number(k.used30) || 0), 0)
    readonly property real rowH: Math.max(vpnCard.implicitHeight, hotCard.implicitHeight, metCard.implicitHeight, dataCard.implicitHeight)

    // One card: its icon in its colour, a name, a state, a line of words and a small picture
    component LiveCard: Rectangle {
        id: lc
        property string title
        property string sub
        property string icon
        property color hue
        property string pill: ""
        property string pillTone: ""
        property string view
        default property alias picture: pic.data
        readonly property var p: Paint.hue(hue, sum.t, sum.c)
        width: sum.cardW
        height: sum.rowH
        implicitHeight: lcCol.implicitHeight + 28
        radius: sum.c.radius
        color: lcMouse.containsMouse ? (sum.c.mono ? sum.c.bg : Paint.mix(sum.c.card, lc.hue, sum.t.dark ? 0.08 : 0.04)) : sum.c.card
        border.width: 1
        border.color: lcMouse.containsMouse && !sum.c.mono ? lc.p.border : sum.c.cardBorder
        Accessible.role: Accessible.Button
        Accessible.name: title + ": " + sub
        activeFocusOnTab: true
        Keys.onReturnPressed: sum.page.go(lc.view)
        Keys.onSpacePressed: sum.page.go(lc.view)
        Column {
            id: lcCol
            x: 14; y: 14
            width: parent.width - 28
            spacing: 10
            Item {
                width: parent.width; height: 32
                NetIconBox { width: 32; path: lc.icon; hue: lc.hue }
                // (a long name gets smaller letters, then is cut short, before the pill and arrow)
                Text { x: 44; anchors.verticalCenter: parent.verticalCenter; text: lc.title; color: sum.c.text
                       width: Math.max(0, Math.min(implicitWidth, parent.width - 44 - lcTail.width - 8))
                       elide: Text.ElideRight; fontSizeMode: Text.HorizontalFit; minimumPixelSize: Math.round(Theme.fs(12))
                       font.family: sum.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold }
                Row {
                    id: lcTail
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    NetPill { visible: lc.pill !== ""; anchors.verticalCenter: parent.verticalCenter; text: lc.pill; tone: lc.pillTone }
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2.2; color: sum.c.muted; path: F.icons.chevron }
                }
            }
            Text { width: parent.width; wrapMode: Text.Wrap; text: lc.sub; color: sum.c.muted; font.family: sum.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.1 }
            Column { id: pic; width: parent.width; spacing: 6 }
        }
        Rectangle {
            visible: lc.activeFocus
            anchors.fill: parent; anchors.margins: -3; radius: lc.radius + 3
            color: "transparent"; border.width: 2; border.color: sum.c.accent
        }
        MouseArea { id: lcMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: sum.page.go(lc.view) }
    }

    // ---- VPN: what's on, and what went through it lately ----
    LiveCard {
        id: vpnCard
        view: "vpn"
        title: qsTr("VPN")
        icon: F.icons.vpn
        hue: "#4F46E5"
        pill: !NetExtras.present ? "" : sum.vpnOn ? (sum.vpn.state === "on" ? qsTr("Connected") : sum.vpn.state === "blocked" ? qsTr("Blocked") : qsTr("Connecting…")) : qsTr("Off")
        pillTone: sum.vpnOn ? (sum.vpn.state === "on" ? "ok" : sum.vpn.state === "blocked" ? "bad" : "warn") : ""
        sub: {
            if (!NetExtras.present) return qsTr("Zirah’s security service isn’t answering, so VPNs can’t be shown.")
            if (sum.vpnOn) return qsTr("Through %1 for %2").arg(sum.activeVpn.name).arg(F.since(sum.vpn.since))
            if (sum.vpnList.length === 0) return qsTr("Add a WireGuard or OpenVPN file from your VPN provider or your work, or scan its QR code.")
            const boots = sum.vpnList.find((v) => v.atStart === "always")
            const starts = sum.vpnList.find((v) => (v.startWith || "") !== "")
            const n = sum.vpnList.length === 1 ? qsTr("1 VPN") : qsTr("%1 VPNs").arg(sum.vpnList.length)
            if (boots) return qsTr("Off · %1. %2 connects when this computer starts.").arg(n).arg(boots.name)
            if (!starts) return qsTr("Off · %1").arg(n)
            const where = starts.startWith === "any" ? qsTr("any network") : ((sum.known.find((k) => k.id === starts.startWith) || {}).name || qsTr("a network"))
            return qsTr("Off · %1. %2 connects with %3.").arg(n).arg(starts.name).arg(where)
        }
        NetSpark {
            visible: sum.vpnOn
            width: parent.width; height: 30
            values: sum.vpn.rxHist || []
            values2: sum.vpn.txHist || []
            line: sum.c.mono ? sum.c.text : sum.t.dark ? "#A5B4FC" : "#4F46E5"
            line2: sum.c.muted
            fill: sum.c.mono ? Paint.alpha(sum.c.text, 0.12) : Paint.alpha("#4F46E5", sum.t.dark ? 0.22 : 0.12)
        }
        // Off: the VPNs as little shields
        Flow {
            visible: !sum.vpnOn && sum.vpnList.length > 0
            width: parent.width
            spacing: 6
            Repeater {
                model: sum.vpnList.slice(0, 6)
                delegate: NetPill { required property var modelData; text: modelData.name; icon: F.icons.vpn; fontSize: 10.5 }
            }
        }
    }

    // ---- Hotspot: on with who joined, off with what it would share ----
    LiveCard {
        id: hotCard
        view: "hotspot"
        title: qsTr("Hotspot")
        icon: F.icons.hotspot
        hue: "#0891B2"
        readonly property var devs: sum.hot.devices || []
        pill: !NetExtras.present ? "" : sum.hot.on ? qsTr("On") : sum.hot.canStart === false ? qsTr("Can’t start") : qsTr("Off")
        pillTone: sum.hot.on ? "ok" : sum.hot.canStart === false ? "warn" : ""
        sub: {
            if (!NetExtras.present) return qsTr("Zirah’s security service isn’t answering.")
            const up = (sum.hot.uplink || {}).name || ""
            if (sum.hot.on) return qsTr("%1 · %2 · %3 shared").arg(sum.hot.ssid || "")
                                  .arg(devs.length === 1 ? qsTr("1 device") : qsTr("%1 devices").arg(devs.length)).arg(F.bytes(sum.hot.shared))
            if (sum.hot.canStart === false) {
                const w = sum.hot.why
                return w === "no-wifi" ? qsTr("This computer has no Wi-Fi card to share with.")
                     : w === "no-ap" ? qsTr("This Wi-Fi card can’t be a hotspot.")
                     : w === "offline" ? qsTr("Nothing to share: this computer isn’t online.")
                     : qsTr("Online only through Wi-Fi: a hotspot needs a second way online.")
            }
            return up ? qsTr("Off · shares %1 with your phone, tablet or another computer").arg(up) : qsTr("Off · share this computer’s connection over Wi-Fi")
        }
        // Who's on it
        Row {
            visible: sum.hot.on === true && hotCard.devs.length > 0
            spacing: 6
            Repeater {
                model: hotCard.devs.slice(0, 5)
                delegate: NetIconBox {
                    required property var modelData
                    width: 26
                    hue: "#0891B2"
                    path: /tablet|ipad/i.test(modelData.name || "") ? F.icons.tablet : /phone|android|pixel|galaxy/i.test(modelData.name || "") ? F.icons.phone : F.icons.laptop
                }
            }
        }
    }

    // ---- Metered networks: this one, and what waits ----
    LiveCard {
        id: metCard
        view: "metered"
        title: qsTr("Metered networks")
        icon: F.icons.gauge
        hue: "#D97706"
        pill: !NetExtras.present || !sum.net.id || sum.net.id === "none" ? "" : sum.net.metered ? qsTr("Metered") : qsTr("Not metered")
        pillTone: sum.net.metered ? "warn" : ""
        sub: {
            if (!NetExtras.present) return qsTr("Zirah’s security service isn’t answering.")
            if (!sum.net.id || sum.net.id === "none") return qsTr("Not on a network now. Phones’ hotspots are noticed by themselves; others you can mark.")
            if (sum.net.metered) return qsTr("%1 is metered: updates, downloads and backups wait while you’re on it.").arg(sum.net.name)
            return qsTr("%1 isn’t metered: nothing waits. %n network(s) known.", "", sum.known.length).arg(sum.net.name)
        }
        Flow {
            spacing: 6
            width: parent.width
            visible: NetExtras.present && sum.known.some((k) => k.metered)
            Text { height: 22; verticalAlignment: Text.AlignVCenter; text: qsTr("Metered:"); color: sum.c.muted; font.family: sum.t.font; font.pixelSize: Theme.fs(11.5) }
            Repeater {
                model: sum.known.filter((k) => k.metered).slice(0, 4)
                delegate: NetPill { required property var modelData; text: modelData.name; icon: F.netIcon(modelData); tone: "warn"; fontSize: 10.5 }
            }
        }
    }

    // ---- Data used: the plan, or the last 30 days by network ----
    LiveCard {
        id: dataCard
        view: "data"
        title: qsTr("Data used")
        icon: F.icons.down
        hue: "#2563EB"
        pill: sum.planNet ? qsTr("%1%").arg(Math.round(sum.planNet.used / (sum.planNet.plan.gb * 1e9) * 100)) : ""
        pillTone: sum.planNet && sum.planNet.used >= sum.planNet.plan.gb * 1e9 * (sum.planNet.plan.warnPercent || 80) / 100 ? "warn" : ""
        sub: !NetExtras.present ? qsTr("Zirah’s security service isn’t answering.")
             : sum.planNet ? qsTr("%1 of %2 GB on %3 since %4").arg(F.bytes(sum.planNet.used)).arg(sum.planNet.plan.gb).arg(sum.planNet.name).arg(F.day(sum.planNet.periodStart))
             : qsTr("%1 in the last 30 days, counted on this computer").arg(F.bytes(sum.used30))
        // The last 30 days, network by network
        Text {
            visible: sum.used30 > 0
            text: sum.c.mono ? qsTr("Last 30 days, network by network") : qsTr("Last 30 days, network by network · metered in amber")
            color: sum.c.muted; font.family: sum.t.font; font.pixelSize: Theme.fs(11)
        }
        Row {
            visible: sum.used30 > 0
            width: parent.width
            height: 10
            spacing: 2
            Repeater {
                model: sum.known.filter((k) => (k.used30 || 0) > 0)
                delegate: Rectangle {
                    required property var modelData
                    required property int index
                    width: Math.max(3, (parent.width - 2 * 5) * modelData.used30 / sum.used30)
                    height: 10
                    radius: sum.c.square ? 0 : 3
                    color: sum.c.mono ? (index % 2 ? sum.c.bg : sum.c.text) : modelData.metered ? "#D97706" : index % 2 ? "#64748B" : "#2563EB"
                    border.width: sum.c.mono ? 1 : 0; border.color: sum.c.text
                }
            }
        }
    }
}
