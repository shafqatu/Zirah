import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "PqTs.js" as P

// A WireGuard VPN's post-quantum keys (the board "Rosenpass", step
// "Working"; --page network/vpn/<id>/pq): a ring counting down to the next
// key, when the last one came, what it protects (traffic recorded today,
// broken years later, still secret), and today's keys, one mark each, with
// any stretch without one. While the server's Rosenpass doesn't answer it
// shows what Zirah checked and what you can do instead.
Column {
    id: wq
    property var page
    spacing: 14
    width: parent ? parent.width : 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#4F46E5"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var vs: NetExtras.vpn || ({})
    readonly property var v: ((vs.list || []).find((x) => x.id === (page ? page.vpnId : "")) || null)
    readonly property var pq: v && v.pq ? v.pq : ({})
    readonly property bool pqOn: pq.on === true
    readonly property bool isActive: v !== null && vs.active === v.id && (vs.state || "off") !== "off"
    readonly property var live: isActive && pqOn ? (vs.pqLive || ({})) : ({})
    readonly property string ls: !pqOn ? "off" : !isActive ? "idle" : (live.state && live.state !== "off" ? live.state : "starting")
    readonly property bool trouble: ls === "plain" || ls === "waiting"
    readonly property var keys: live.keys || []
    readonly property string server: (v && v.name || "").split(" · ")[0] || qsTr("the server")
    // The page's clock: the countdown and "47 s ago" move with it
    property real now: Date.now() / 1000
    Timer { interval: 1000; repeat: true; running: wq.visible && wq.isActive; onTriggered: wq.now = Date.now() / 1000 }
    // Keys missed today: a gap of more than three minutes counts the ones that didn't come
    readonly property int missed: {
        let n = 0
        for (let i = 1; i < keys.length; ++i) { const gap = keys[i] - keys[i - 1]; if (gap > 180) n += Math.round(gap / 120) - 1 }
        return n
    }

    component Small: Text { color: wq.c.muted; font.family: wq.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Heading: Text { color: wq.c.muted; font.family: wq.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
    // A stop in "What it protects"
    component Story: Rectangle {
        id: sto
        property string icon
        property string label
        property string sub
        property color hue
        readonly property var p: Paint.hue(hue, wq.t, wq.c)
        width: story.boxW; height: Math.max(84, stoCol.implicitHeight + 14)
        radius: wq.c.itemRadius
        color: wq.c.mono ? wq.c.bg : p.wash
        border.width: 1; border.color: wq.c.mono ? wq.c.text : p.line
        Column {
            id: stoCol
            anchors.centerIn: parent
            width: parent.width - 12
            spacing: 3
            PathIcon { anchors.horizontalCenter: parent.horizontalCenter; size: 20; lineWidth: 2.1; color: wq.c.mono ? wq.c.text : sto.p.ink; path: sto.icon }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: sto.label; color: wq.c.text
                   font.family: wq.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: sto.sub; color: wq.c.muted
                   font.family: wq.t.font; font.pixelSize: Theme.fs(10.5); lineHeight: 1.05 }
        }
    }
    component StoryArrow: Item {
        width: story.arrowW; height: story.height
        PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2; color: wq.c.mono ? wq.c.text : wq.c.muted; path: F.icons.arrow }
    }

    NetHead {
        page: wq.page
        crumbs: [{ label: qsTr("Network"), view: "" }, { label: qsTr("VPN"), view: "vpn" }, { label: wq.server, view: "vpn-one" }]
        title: qsTr("Post-quantum keys")
        sub: wq.v ? qsTr("Rosenpass 0.2.3 with %1").arg(wq.pq.server || wq.v.server) : ""
        PushButton {
            visible: wq.pqOn
            text: qsTr("Turn off")
            enabled: NetExtras.busy !== "pq-set"
            onClicked: wq.page.host.confirm.ask(qsTr("Turn post-quantum off for %1?").arg(wq.server),
                                                qsTr("The VPN goes on with WireGuard’s own key. The keys stay, so turning it on again needs nothing new."),
                                                qsTr("Turn off"), () => NetExtras.setPq(wq.v.id, { on: false }))
        }
        PushButton {
            visible: wq.v !== null && !wq.pqOn
            primary: true
            text: qsTr("Turn on…")
            onClicked: wq.page.pqSetup(wq.v.id)
        }
    }

    // ---- Off, or the VPN isn't on: what this page shows when it is ----
    Rectangle {
        visible: wq.v !== null && (wq.ls === "off" || wq.ls === "idle")
        width: parent.width
        height: idleRow.implicitHeight + 28
        radius: wq.c.radius
        color: wq.c.mono ? wq.c.bg : wq.hue.wash
        border.width: 1; border.color: wq.c.mono ? wq.c.text : wq.hue.border
        Row {
            id: idleRow
            x: 14; y: 14
            width: parent.width - 28
            spacing: 14
            NetIconBox { width: 36; path: P.icons.pq; hue: wq.hueColor }
            Column {
                width: parent.width - 50 - idleBtn.width - 14
                spacing: 3
                Text { width: parent.width; wrapMode: Text.Wrap; color: wq.c.text; font.family: wq.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                       text: wq.ls === "off" ? qsTr("Post-quantum is off for %1").arg(wq.server) : qsTr("Keys come while %1 is connected").arg(wq.server) }
                Small { width: parent.width
                        text: wq.ls === "off" ? qsTr("Turned on, Rosenpass adds a key every 2 minutes that quantum computers aren’t expected to break. The server must run Rosenpass too.")
                                              : qsTr("Rosenpass starts with the VPN and makes the first key within a minute or so.") }
            }
            PushButton {
                id: idleBtn
                anchors.verticalCenter: parent.verticalCenter
                primary: true
                text: wq.ls === "off" ? qsTr("Turn on…") : qsTr("Connect")
                onClicked: wq.ls === "off" ? wq.page.pqSetup(wq.v.id) : NetExtras.connectVpn(wq.v.id)
            }
        }
    }

    // ---- Working: the countdown, and what it protects ----
    Row {
        id: working
        visible: wq.ls === "on" || wq.ls === "starting"
        width: parent.width
        spacing: 14
        height: Math.max(ringCard.implicitHeight, protects.implicitHeight)
        PageHero {
            id: ringCard
            width: Math.round((parent.width - 14) * 0.48)
            height: parent.height
            hue: wq.hueColor
            padding: 14
            Row {
                width: parent.width
                spacing: 16
                // The ring: the green part is what's left until the next key
                Item {
                    id: ring
                    width: 112; height: 112
                    anchors.verticalCenter: parent.verticalCenter
                    readonly property real remain: wq.ls === "on" && wq.live.next > 0 ? Math.max(0, Math.min(120, wq.live.next - wq.now)) : 0
                    Accessible.role: Accessible.Graphic
                    Accessible.name: wq.ls === "on" ? qsTr("Next key in %1").arg(P.mmss(remain)) : qsTr("Waiting for the first key")
                    Shape {
                        anchors.fill: parent
                        preferredRendererType: Shape.CurveRenderer
                        ShapePath {
                            strokeColor: wq.c.mono ? Paint.alpha(wq.c.text, 0.25) : wq.t.dark ? Paint.alpha("#FFFFFF", 0.12) : Paint.alpha(wq.c.text, 0.1)
                            strokeWidth: 9; fillColor: "transparent"
                            PathAngleArc { centerX: 56; centerY: 56; radiusX: 47; radiusY: 47; startAngle: 0; sweepAngle: 360 }
                        }
                        ShapePath {
                            strokeColor: wq.ls === "on" ? (wq.c.mono ? wq.c.text : wq.c.ok) : "transparent"
                            strokeWidth: 9; fillColor: "transparent"
                            capStyle: wq.c.square ? ShapePath.FlatCap : ShapePath.RoundCap
                            PathAngleArc { centerX: 56; centerY: 56; radiusX: 47; radiusY: 47; startAngle: -90; sweepAngle: 360 * ring.remain / 120 }
                        }
                    }
                    Column {
                        anchors.centerIn: parent
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: wq.ls === "on" ? P.mmss(ring.remain) : "…"; color: wq.c.text
                               font.family: wq.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold; font.features: { "tnum": 1 } }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: wq.ls === "on" ? qsTr("to the next key") : qsTr("first key")
                               color: wq.c.muted; font.family: wq.t.font; font.pixelSize: Theme.fs(10) }
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - ring.width - 16
                    spacing: 4
                    Text { width: parent.width; wrapMode: Text.Wrap; color: wq.c.mono ? wq.c.text : wq.hue.ink
                           text: wq.ls === "on" ? qsTr("POST-QUANTUM · WORKING") : qsTr("POST-QUANTUM · STARTING")
                           font.family: wq.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Text { width: parent.width; wrapMode: Text.Wrap; color: wq.c.text; font.family: wq.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
                           text: wq.ls === "on" && wq.live.lastKey > 0 ? qsTr("Key renewed %1 ago").arg(F.span(Math.max(0, wq.now - wq.live.lastKey)))
                                                                         : qsTr("Rosenpass started %1 ago").arg(F.span(Math.max(0, wq.now - (wq.live.since || wq.now)))) }
                    Small {
                        width: parent.width; lineHeight: 1.15
                        text: wq.ls !== "on" ? qsTr("The first key comes within a minute or so, once %1’s Rosenpass answers on UDP %2.").arg(wq.pq.server || "").arg(wq.pq.port || 9999)
                            : (wq.keys.length === 1 ? qsTr("1 key today with %1").arg(wq.pq.server || wq.v.server) : qsTr("%1 keys today with %2").arg(wq.keys.length).arg(wq.pq.server || wq.v.server))
                              + (wq.missed === 0 ? qsTr(", none missed.") : wq.missed === 1 ? qsTr(", 1 missed.") : qsTr(", %1 missed.").arg(wq.missed))
                              + " " + qsTr("Each one takes the server a few milliseconds.")
                    }
                }
            }
        }
        Card {
            id: protects
            width: parent.width - ringCard.width - 14
            height: parent.height
            padding: 14
            spacing: 8
            Heading { text: qsTr("What it protects") }
            Row {
                id: story
                width: parent.width
                height: Math.max(s1.height, s2.height, s3.height)
                readonly property real arrowW: 24
                readonly property real boxW: (width - 2 * arrowW) / 3
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("Recorded today, attacked later: with Rosenpass both keys must be broken")
                Story { id: s1; icon: F.icons.down; hue: "#64748B"; label: qsTr("Recorded today"); sub: qsTr("someone copies the tunnel’s traffic") }
                StoryArrow {}
                Story { id: s2; icon: F.icons.clock; hue: "#D97706"; label: qsTr("Years later"); sub: qsTr("a quantum computer breaks X25519") }
                StoryArrow {}
                Story { id: s3; icon: F.icons.lock; hue: "#059669"; label: qsTr("Still secret"); sub: qsTr("Rosenpass’s key isn’t broken") }
            }
            Small {
                width: parent.width; lineHeight: 1.15
                text: qsTr("Traffic recorded today stays secret even if a quantum computer later breaks WireGuard’s own key (“harvest now, decrypt later”). WireGuard’s key stays too: an attacker must break both.")
            }
        }
    }

    // ---- Not working: why, and what you can do ----
    NetPqTrouble {
        visible: wq.trouble
        page: wq.page
        v: wq.v
        now: wq.now
        sheets: pqSheets
    }

    // ---- Today's keys, one mark each, by the time they came ----
    Card {
        visible: wq.isActive && wq.pqOn && wq.keys.length > 0
        width: parent.width
        padding: 14
        spacing: 6
        Item {
            width: parent.width; height: marksHead.implicitHeight
            Heading { id: marksHead; text: qsTr("Today’s keys, one mark each") }
            Row {
                anchors.right: parent.right
                spacing: 12
                Row {
                    spacing: 5
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: wq.c.square ? 0 : 2; color: wq.c.mono ? wq.c.text : wq.c.ok }
                    Small { text: qsTr("a key") }
                }
                Row {
                    visible: wq.missed > 0 || wq.trouble
                    spacing: 5
                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: wq.c.square ? 0 : 2
                                color: wq.c.mono ? wq.c.bg : Paint.alpha(wq.c.warn, 0.5); border.width: wq.c.mono ? 1 : 0; border.color: wq.c.text }
                    Small { text: qsTr("none came") }
                }
            }
        }
        Item {
            id: marks
            width: parent.width
            height: 34
            readonly property real from: wq.keys.length ? wq.keys[0] : wq.now
            readonly property real to: Math.max(wq.now, from + 600)
            readonly property real slot: Math.max(3, Math.min(14, width / Math.max(1, (to - from) / 120) * 0.62))
            function xOf(tm) { return (tm - from) / (to - from) * (width - slot) }
            Accessible.role: Accessible.Graphic
            Accessible.name: qsTr("%1 keys since %2").arg(wq.keys.length).arg(F.clock(from))
            Rectangle { y: parent.height - 1; width: parent.width; height: 1; color: wq.c.divider }
            // Stretches without a key: amber
            Repeater {
                model: {
                    const out = []
                    const k = wq.keys
                    for (let i = 1; i < k.length; ++i) if (k[i] - k[i - 1] > 180) out.push([k[i - 1], k[i]])
                    if (wq.trouble && k.length && wq.now - k[k.length - 1] > 180) out.push([k[k.length - 1], wq.now])
                    return out
                }
                delegate: Rectangle {
                    required property var modelData
                    x: marks.xOf(modelData[0]) + marks.slot + 1
                    width: Math.max(2, marks.xOf(modelData[1]) - marks.xOf(modelData[0]) - marks.slot - 2)
                    y: 4; height: marks.height - 5
                    radius: wq.c.square ? 0 : 3
                    color: wq.c.mono ? wq.c.bg : Paint.alpha(wq.c.warn, wq.t.dark ? 0.28 : 0.2)
                    border.width: wq.c.mono ? 1 : 0; border.color: wq.c.text
                }
            }
            Repeater {
                model: wq.keys
                delegate: Rectangle {
                    required property real modelData
                    required property int index
                    x: marks.xOf(modelData)
                    width: marks.slot
                    // A little taller on the hour, so the day reads like a ruler
                    readonly property bool hour: new Date(modelData * 1000).getMinutes() < 2
                    height: hour ? marks.height - 1 : marks.height - 9
                    y: marks.height - 1 - height
                    radius: wq.c.square ? 0 : 1.5
                    color: wq.c.mono ? wq.c.text : wq.c.ok
                    opacity: index === wq.keys.length - 1 && wq.ls === "on" ? 1 : 0.85
                }
            }
        }
        Item {
            width: parent.width; height: 14
            Small { text: wq.keys.length ? (Math.abs(wq.keys[0] - (wq.live.since || 0)) < 180 ? qsTr("%1, turned on").arg(F.clock(wq.keys[0])) : qsTr("%1, first today").arg(F.clock(wq.keys[0]))) : "" }
            Small { anchors.right: parent.right; text: qsTr("now, %1").arg(F.clock(wq.now)) }
        }
    }

    Text {
        visible: NetExtras.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: NetExtras.error
        color: wq.c.bad; font.family: wq.t.font; font.pixelSize: Theme.fs(12.5)
    }

    NetPqSheets { id: pqSheets; host: wq.page ? wq.page.host : null; page: wq.page; v: wq.v }
}
