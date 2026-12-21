import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "PqTs.js" as P

// A WireGuard VPN's hero on its own page while it's on (the board
// "Rosenpass", steps "On a VPN", "Turn it on" and "Not working"): this
// computer, the network it's on, the tunnel locked twice (WireGuard's own
// key, and Rosenpass's post-quantum key with when it last came), the server,
// and what's on at a glance. Amber while the server's Rosenpass doesn't answer.
PageHero {
    id: vh
    property var page
    property var v: null                     // the VPN (a NetExtras.vpn.list entry)
    property real now: Date.now() / 1000     // the page's clock, a tick a second
    readonly property var vs: NetExtras.vpn || ({})
    readonly property var pq: v && v.pq ? v.pq : null
    readonly property bool pqOn: pq !== null && pq.on === true
    readonly property var live: vs.pqLive || ({})
    readonly property string ls: pqOn ? (live.state && live.state !== "off" ? live.state : "starting") : "off"
    readonly property bool trouble: ls === "plain" || ls === "waiting"
    readonly property string uplink: page ? page.uplinkName : qsTr("this network")
    readonly property var dk: Paint.deep(hue, t, c)
    readonly property string server: {
        const p = (v && v.name || "").split(" · ")
        return p[0] || qsTr("The server")
    }
    readonly property string lastAgo: live.lastKey > 0 ? F.span(Math.max(0, now - live.lastKey)) : ""
    readonly property string quiet: F.span(Math.max(0, now - (live.lastKey || live.since || now)))
    hue: trouble ? "#B45309" : "#4F46E5"
    deep: true
    padding: 16

    component Node: Item {
        id: nd
        property string icon
        property string label
        property string sub
        width: tun.nodeW; height: tun.height
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 42; height: 42; radius: vh.c.square ? 0 : 21
            color: vh.dk.chip
            border.width: 1.5; border.color: vh.dk.chipBorder
            PathIcon { anchors.centerIn: parent; size: 21; lineWidth: 2; color: vh.dk.text; path: nd.icon }
        }
        Text { x: -10; y: 48; width: parent.width + 20; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: nd.label; color: vh.dk.text
               font.family: vh.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        Text { visible: nd.sub !== ""; x: -10; y: 65; width: parent.width + 20; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: nd.sub
               color: vh.dk.muted; font.family: vh.t.font; font.pixelSize: Theme.fs(10.5) }
    }
    component Link: Item {
        id: lk
        property string label
        width: tun.linkW; height: tun.height
        Rectangle { x: 4; y: 21; width: parent.width - 8; height: 2; color: tun.track }
        Text { x: 0; y: 4; width: parent.width; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: lk.label; color: vh.dk.muted
               font.family: vh.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Medium }
    }
    Column {
        width: parent.width
        spacing: 12
        Item {
            width: parent.width
            height: Math.max(words.implicitHeight, act.height)
            Column {
                id: words
                width: parent.width - act.width - 16
                spacing: 3
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: {
                        const since = F.since(vh.vs.since).toUpperCase()
                        if (vh.ls === "plain") return qsTr("CONNECTED · PLAIN WIREGUARD FOR NOW")
                        if (vh.ls === "waiting") return qsTr("CONNECTED · WAITING FOR THE POST-QUANTUM KEY")
                        if (vh.ls === "starting") return qsTr("CONNECTED FOR %1 · ROSENPASS STARTING").arg(since)
                        if (vh.ls === "on") return qsTr("CONNECTED FOR %1 · WIREGUARD + ROSENPASS").arg(since)
                        return qsTr("CONNECTED FOR %1 · WIREGUARD").arg(since)
                    }
                    color: vh.dk.muted
                    font.family: vh.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: vh.ls === "plain" ? qsTr("%1, without its post-quantum key").arg(vh.server)
                        : vh.ls === "waiting" ? qsTr("%1 waits for its post-quantum key").arg(vh.server)
                        : vh.ls === "on" ? qsTr("Through %1, post-quantum").arg(vh.server)
                        : qsTr("Through %1").arg(vh.server)
                    color: vh.dk.text
                    font.family: vh.t.font; font.pixelSize: Theme.fs(23); font.weight: Font.DemiBold
                }
            }
            PushButton {
                id: act
                anchors.right: parent.right
                text: vh.trouble ? qsTr("Disconnect") : qsTr("Turn off")
                enabled: NetExtras.busy !== "vpn-disconnect"
                onClicked: NetExtras.disconnectVpn()
            }
        }

        // This computer → the network → the tunnel, locked twice → the server
        Item {
            id: tun
            width: parent.width
            height: 82
            readonly property real nodeW: 96
            // As wide as its two lines need, within reason
            readonly property real tubeW: Math.min(width * 0.46, Math.max(220, Math.max(tubeA.implicitWidth, tubeB.implicitWidth) + 45))
            readonly property real linkW: (width - 2 * nodeW - tubeW) / 2
            readonly property color track: vh.dk.track
            Accessible.role: Accessible.Graphic
            Accessible.name: vh.pqOn ? qsTr("This computer, over %1, through a tunnel locked twice: WireGuard’s own key and Rosenpass’s post-quantum key, to %2").arg(vh.uplink).arg(vh.server)
                                     : qsTr("This computer, over %1, through a tunnel locked with WireGuard’s own key, to %2").arg(vh.uplink).arg(vh.server)
            Row {
                Node { icon: F.icons.laptop; label: qsTr("This computer"); sub: vh.v && (vh.v.addresses || []).length ? vh.v.addresses[0].split("/")[0] : "" }
                Link { label: vh.uplink }
                // The tunnel: WireGuard's key, and Rosenpass's
                Rectangle {
                    width: tun.tubeW
                    height: tube.implicitHeight + 12
                    y: Math.max(0, 22 - height / 2)
                    radius: vh.c.square ? 0 : 12
                    color: vh.c.mono ? "transparent" : Paint.alpha("#FFFFFF", 0.16)
                    border.width: vh.c.mono ? 2 : 1.5
                    border.color: vh.c.mono ? vh.dk.text : Paint.alpha("#FFFFFF", 0.5)
                    Column {
                        id: tube
                        x: 12; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 24
                        spacing: 3
                        Row {
                            spacing: 7
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; color: vh.dk.text; path: F.icons.lock }
                            Text { id: tubeA; anchors.verticalCenter: parent.verticalCenter; width: tube.width - 21; elide: Text.ElideRight; text: qsTr("WireGuard’s own key (X25519)")
                                   color: vh.dk.text; font.family: vh.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                        }
                        Row {
                            spacing: 7
                            readonly property color ink: vh.c.mono ? vh.dk.text : vh.trouble ? "#FDE68A" : vh.ls === "off" ? vh.dk.muted : "#A7F3D0"
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; color: parent.ink; path: vh.trouble ? F.icons.warn : P.icons.pq }
                            Text {
                                id: tubeB
                                anchors.verticalCenter: parent.verticalCenter; width: tube.width - 21; elide: Text.ElideRight
                                text: vh.ls === "off" ? qsTr("Post-quantum key: off")
                                    : vh.trouble ? qsTr("Rosenpass: no answer for %1").arg(vh.quiet)
                                    : vh.ls === "starting" || vh.lastAgo === "" ? qsTr("Rosenpass: making the first key…")
                                    : qsTr("Rosenpass’s key, renewed %1 ago").arg(vh.lastAgo)
                                color: parent.ink; font.family: vh.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                            }
                        }
                    }
                }
                Link { label: vh.v ? (vh.v.proto || "udp").toUpperCase() + " " + (vh.v.port || "") + (vh.pqOn && vh.pq.port ? " · " + vh.pq.port : "") : "" }
                Node { icon: F.icons.server; label: vh.server
                       sub: vh.trouble ? qsTr("Rosenpass silent") : vh.pqOn ? qsTr("runs Rosenpass") : (vh.v && vh.v.name.split(" · ")[1]) || (vh.v ? vh.v.server : "") }
            }
        }

        // What's on, at a glance
        Flow {
            width: parent.width
            spacing: 6
            NetPill { deep: vh.dk; visible: vh.ls === "on" || vh.ls === "starting"; icon: P.icons.pq; text: vh.ls === "on" ? qsTr("Post-quantum") : qsTr("Post-quantum, starting") }
            NetPill { deep: vh.dk; visible: vh.trouble; icon: F.icons.warn; text: vh.ls === "waiting" ? qsTr("Nothing goes through") : qsTr("Not post-quantum") }
            NetPill { deep: vh.dk; visible: vh.ls === "plain"; icon: F.icons.lock; text: qsTr("WireGuard’s own key") }
            NetPill { deep: vh.dk; visible: vh.trouble; icon: F.icons.refresh; text: qsTr("Trying every 2 minutes") }
            NetPill { deep: vh.dk; visible: !vh.trouble && vh.v !== null && vh.v.sends === "all"; icon: F.icons.lock
                      text: !vh.v ? "" : vh.v.killSwitch === "never" ? qsTr("Kill switch off") : vh.v.killSwitch === "always" ? qsTr("Kill switch always on") : qsTr("Kill switch on") }
            NetPill { deep: vh.dk; visible: !vh.trouble && vh.v !== null && vh.v.names === true && (vh.v.dns || []).length > 0; icon: F.icons.names; text: qsTr("Names through the tunnel") }
            NetPill { deep: vh.dk; visible: vh.ls === "off"; icon: F.icons.warn; text: qsTr("Not post-quantum") }
        }
    }
}
