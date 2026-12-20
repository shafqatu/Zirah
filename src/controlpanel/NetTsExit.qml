import QtQuick
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "PqTs.js" as P

// Tailscale's exit node (the board "Tailscale", step "Exit node"; --page
// network/tailscale/exit): None, or one of your devices that offers to carry
// everything; only one thing can, so choosing one turns a full-tunnel Ferrix
// VPN off (and says so), and turning it off doesn't turn that VPN back on.
// Then: keep the local network, the kill switch, and only on Wi-Fi you don't
// trust.
Column {
    id: xp
    property var page
    spacing: 14
    width: parent ? parent.width : 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var ts: NetExtras.tailscale || ({})
    readonly property bool on: ts.present === true && ts.state === "on"
    readonly property var peers: ts.peers || []
    readonly property var settings: ts.settings || ({})
    readonly property var exitPeer: peers.find((p) => p.id === ts.exitNode) || null
    readonly property var offers: peers.filter((p) => p.exitNodeOption === true)
    readonly property var notOffering: peers.filter((p) => p.exitNodeOption !== true)
    readonly property string uplink: page ? page.uplinkName : qsTr("this network")
    // The Ferrix VPN that carries everything (on now, or the one an exit node turned off)
    readonly property var vpn: NetExtras.vpn || ({})
    readonly property var fullVpn: (vpn.list || []).find((v) => v.id === vpn.active && v.sends === "all" && (vpn.state || "off") !== "off") || null
    readonly property string vpnName: (ts.conflict || "") !== "" ? ts.conflict : fullVpn ? fullVpn.name : ""

    function subOf(p) {
        if (!p.online) return qsTr("Offline now")
        return [P.osName(p.os), p.direct ? qsTr("direct") : qsTr("through a relay")].join(" · ")
    }
    function pick(id) { if (xp.on) NetExtras.setTailscale({ exitNode: id }) }

    component Small: Text { color: xp.c.muted; font.family: xp.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Heading: Text { color: xp.c.muted; font.family: xp.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: xp.c.divider }
    // A device it could go through: a radio tile with its icon
    component Choice: Rectangle {
        id: ch
        property string title
        property string sub
        property string icon
        property bool picked: false
        property bool can: true
        signal chosen()
        width: parent ? parent.width : 0
        height: chCol.implicitHeight + 18
        radius: xp.c.square ? 0 : 9
        opacity: can ? 1 : 0.5
        color: xp.c.mono ? xp.c.bg : picked ? Paint.alpha(xp.c.accent, xp.t.dark ? 0.16 : 0.07) : chMouse.containsMouse && can ? Paint.alpha(xp.c.text, 0.03) : xp.c.card
        border.width: picked ? 2 : 1
        border.color: xp.c.mono ? xp.c.text : picked ? xp.c.accent : xp.c.cardBorder
        Accessible.role: Accessible.RadioButton
        Accessible.name: title
        Accessible.checked: picked
        Rectangle {
            x: 12; anchors.verticalCenter: parent.verticalCenter
            width: 16; height: 16; radius: xp.c.square ? 0 : 8
            color: xp.c.mono ? xp.c.bg : xp.c.card
            border.width: ch.picked ? 5 : 1.5
            border.color: xp.c.mono ? xp.c.text : ch.picked ? xp.c.accent : xp.c.fieldBorder
        }
        PathIcon { x: 38; anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2; color: xp.c.mono ? xp.c.text : ch.picked ? xp.c.accent : xp.c.muted; path: ch.icon }
        Column {
            id: chCol
            x: 66; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 78
            spacing: 1
            Text { width: parent.width; elide: Text.ElideRight; text: ch.title; color: xp.c.text; font.family: xp.t.font; font.pixelSize: Theme.fs(13); font.weight: ch.picked ? Font.DemiBold : Font.Medium }
            Small { width: parent.width; text: ch.sub }
        }
        MouseArea { id: chMouse; anchors.fill: parent; hoverEnabled: true; enabled: ch.can && xp.on; cursorShape: Qt.PointingHandCursor; onClicked: ch.chosen() }
    }
    component SwitchRow: Item {
        id: sw
        property string title
        property string sub
        property bool checked
        property bool line: true
        property string fixed: ""            // a word instead of a switch: it can't be turned off here
        signal toggled(bool on)
        width: parent ? parent.width : 0
        height: swCol.implicitHeight + 20
        Line { visible: sw.line }
        Column {
            id: swCol
            y: 10
            width: parent.width - (sw.fixed !== "" ? swFixed.width : swToggle.width) - 14
            spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: sw.title; color: xp.c.text; font.family: xp.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Small { width: parent.width; text: sw.sub; lineHeight: 1.1 }
        }
        Toggle { id: swToggle; visible: sw.fixed === ""; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                 name: sw.title; checked: sw.checked; enabled: xp.on; onToggled: (on) => sw.toggled(on) }
        NetPill { id: swFixed; visible: sw.fixed !== ""; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; tone: "ok"; icon: F.icons.lock; text: sw.fixed }
    }

    NetHead {
        page: xp.page
        crumbs: [{ label: qsTr("Network"), view: "" }, { label: qsTr("VPN"), view: "vpn" }, { label: qsTr("Tailscale"), view: "ts" }]
        title: qsTr("Exit node")
        sub: qsTr("Send all your traffic through a device on your tailnet.")
    }

    NetTsHero {
        width: parent.width
        ts: xp.ts
        sketch: xp.peers.length === 0
        eyebrow: !xp.on ? qsTr("TAILSCALE ISN’T CONNECTED")
               : xp.exitPeer ? qsTr("CONNECTED · EVERYTHING GOES THROUGH %1").arg(xp.exitPeer.name.toUpperCase())
               : qsTr("CONNECTED · NO EXIT NODE")
        title: xp.exitPeer ? qsTr("Out to the internet through %1").arg(xp.exitPeer.name)
             : xp.fullVpn ? qsTr("Out to the internet through %1").arg(xp.fullVpn.name.split(" · ")[0])
             : qsTr("Out to the internet over %1").arg(xp.uplink)
        sub: xp.exitPeer ? (xp.settings.allowLan ? qsTr("Sites see %1’s address. Your tailnet and %2’s printer still answer as before.").arg(xp.exitPeer.name).arg(xp.uplink)
                                                 : qsTr("Sites see %1’s address. Your tailnet still answers; %2’s own devices don’t.").arg(xp.exitPeer.name).arg(xp.uplink))
           : qsTr("Your tailnet carries only what’s for your devices; everything else goes out as before.")
        chips: xp.exitPeer ? [{ icon: P.icons.mesh, text: qsTr("Exit node: %1").arg(xp.exitPeer.name) }, { icon: F.icons.lock, text: qsTr("Kill switch on") }]
                             .concat(xp.vpnName !== "" ? [{ icon: F.icons.vpn, text: qsTr("%1 off").arg(xp.vpnName) }] : [])
                             .concat(xp.settings.allowLan ? [{ icon: F.icons.printer, text: qsTr("Local network kept") }] : [])
                           : xp.on ? [{ icon: P.icons.mesh, text: qsTr("No exit node") }]
                                     .concat(xp.fullVpn ? [{ icon: F.icons.vpn, text: qsTr("%1 carries everything").arg(xp.fullVpn.name.split(" · ")[0]) }] : [])
                           : []
        button: xp.on ? qsTr("Disconnect") : ""
        onAct: NetExtras.tailscaleDown()
    }

    Row {
        width: parent.width
        spacing: 14
        height: Math.max(pickCard.implicitHeight, rightCol.implicitHeight)
        Card {
            id: pickCard
            width: Math.round((parent.width - 14) * 0.55)
            height: parent.height
            padding: 14
            spacing: 8
            Heading { text: qsTr("Send everything through") }
            Choice {
                title: qsTr("None")
                sub: xp.fullVpn ? qsTr("Your own connection, or %1 while it’s on").arg(xp.fullVpn.name) : qsTr("Your own connection, or your Ferrix VPN if one is on")
                icon: F.icons.wifi
                picked: xp.exitPeer === null
                onChosen: xp.pick("")
            }
            Repeater {
                model: xp.offers
                delegate: Choice {
                    required property var modelData
                    title: modelData.name
                    sub: xp.subOf(modelData)
                    icon: P.deviceIcon(modelData, F)
                    picked: modelData.id === xp.ts.exitNode
                    can: modelData.online === true
                    onChosen: xp.pick(modelData.id)
                }
            }
            Small {
                visible: xp.notOffering.length > 0
                width: parent.width
                text: xp.notOffering.length === 1 ? qsTr("%1 doesn’t offer to be an exit node.").arg(xp.notOffering[0].name)
                    : qsTr("%1 don’t offer to be exit nodes.").arg(xp.notOffering.map((p) => p.name).join(", ").replace(/, ([^,]*)$/, qsTr(" and $1")))
            }
            Small {
                visible: xp.offers.length === 0
                width: parent.width
                text: qsTr("None of your devices offers to be an exit node yet. On the one you want, turn on “Run as exit node” in its Tailscale, then allow it in the admin console.")
            }
        }
        Column {
            id: rightCol
            width: parent.width - pickCard.width - 14
            spacing: 14
            // Only one thing can carry everything
            Rectangle {
                width: parent.width
                height: oneText.implicitHeight + 24
                radius: xp.c.radius
                color: xp.c.mono ? xp.c.bg : Paint.alpha(xp.c.accent, xp.t.dark ? 0.14 : 0.07)
                border.width: 1; border.color: xp.c.mono ? xp.c.text : Paint.alpha(xp.c.accent, 0.4)
                PathIcon { x: 14; y: 13; size: 16; lineWidth: 2; color: xp.c.mono ? xp.c.text : xp.c.accent; path: F.icons.vpn }
                Text {
                    id: oneText
                    x: 40; y: 12
                    width: parent.width - 54; wrapMode: Text.Wrap
                    textFormat: Text.StyledText
                    readonly property string vpnB: "<b>" + String(xp.vpnName).replace(/</g, "&lt;") + "</b>"
                    text: xp.vpnName !== "" && xp.exitPeer ? qsTr("Only one thing can carry everything. Choosing an exit node turned %1 off; turning the exit node off doesn’t turn it back on.").arg(vpnB)
                        : xp.vpnName !== "" ? qsTr("Only one thing can carry everything. Choosing an exit node turns %1 off; turning the exit node off doesn’t turn it back on.").arg(vpnB)
                        : qsTr("Only one thing can carry everything. Choosing an exit node turns a Ferrix VPN that carries everything off, and says so; VPNs for some addresses, such as work’s, keep running beside it.")
                    color: xp.c.text; font.family: xp.t.font; font.pixelSize: Theme.fs(12.5); lineHeight: 1.1
                }
            }
            Card {
                width: parent.width
                padding: 14
                SwitchRow {
                    line: false
                    title: qsTr("Keep the local network")
                    sub: xp.exitPeer ? xp.page.sentence(qsTr("%1’s printer and router still answer while the rest goes through %2.").arg(xp.uplink).arg(xp.exitPeer.name))
                                     : xp.page.sentence(qsTr("%1’s printer and router still answer while the rest goes through the exit node.").arg(xp.uplink))
                    checked: xp.settings.allowLan === true
                    onToggled: (on) => NetExtras.setTailscale({ allowLan: on })
                }
                SwitchRow {
                    title: qsTr("Kill switch covers it")
                    sub: xp.exitPeer ? qsTr("If %1 drops, nothing goes out until it’s back or you choose None.").arg(xp.exitPeer.name)
                                     : qsTr("If the exit node drops, nothing goes out until it’s back or you choose None.")
                    checked: xp.settings.killSwitch !== false
                    onToggled: (on) => NetExtras.setTailscale({ killSwitch: on })
                }
                SwitchRow {
                    title: qsTr("Only on Wi-Fi I don’t trust")
                    sub: qsTr("Turn the exit node on by itself on networks you haven’t marked as trusted, and off again at home.")
                    checked: xp.settings.untrustedOnly === true
                    onToggled: (on) => NetExtras.setTailscale({ untrustedOnly: on })
                }
            }
        }
    }

    Text {
        visible: NetExtras.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: NetExtras.error
        color: xp.c.bad; font.family: xp.t.font; font.pixelSize: Theme.fs(12.5)
    }
}
