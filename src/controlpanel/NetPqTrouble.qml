import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "PqTs.js" as P

// When the server's Rosenpass doesn't answer (the board "Rosenpass", step
// "Not working"): what Zirah checked, the likely causes, and what you can
// do: try again now, wait for it instead (or plain WireGuard meanwhile), or
// show both keys to compare their fingerprints with the server's.
Row {
    id: tr
    property var page
    property var v: null                     // the VPN (a NetExtras.vpn.list entry)
    property real now: Date.now() / 1000
    property var sheets: null                // NetPqSheets
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var vs: NetExtras.vpn || ({})
    readonly property var pq: v && v.pq ? v.pq : ({})
    readonly property var live: vs.pqLive || ({})
    readonly property bool waiting: live.state === "waiting"
    readonly property string quiet: F.span(Math.max(0, now - (live.lastKey || live.since || now)))
    readonly property int port: pq.port || 9999
    spacing: 14
    width: parent ? parent.width : 0
    height: Math.max(checked.implicitHeight, right.implicitHeight)

    component Small: Text { color: tr.c.muted; font.family: tr.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Heading: Text { color: tr.c.muted; font.family: tr.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
    // One thing Zirah checked: ok, warn or bad, with what it found
    component Check: Item {
        id: ck
        property string tone: "ok"
        property string label
        property string sub
        property bool line: true
        width: parent ? parent.width : 0
        height: ckWords.implicitHeight + 16
        readonly property color ink: tr.c.mono ? tr.c.text : tone === "ok" ? tr.c.ok : tone === "warn" ? tr.c.warn : tr.c.bad
        Rectangle { visible: ck.line; width: parent.width; height: 1; color: tr.c.divider }
        Rectangle {
            y: 8
            width: 22; height: 22; radius: tr.c.square ? 0 : 11
            color: tr.c.mono ? tr.c.bg : Paint.alpha(ck.ink, tr.t.dark ? 0.22 : 0.14)
            border.width: tr.c.mono ? 1 : 0; border.color: tr.c.text
            PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 3; color: ck.ink
                       path: ck.tone === "ok" ? F.icons.check : ck.tone === "warn" ? F.icons.warn : F.icons.cross }
        }
        Column {
            id: ckWords
            x: 32; y: 8
            width: parent.width - 32
            spacing: 1
            Text { width: parent.width; wrapMode: Text.Wrap; text: ck.label; color: tr.c.text; font.family: tr.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Small { width: parent.width; text: ck.sub; lineHeight: 1.1 }
        }
    }

    Card {
        id: checked
        width: Math.round((parent.width - 14) * 0.535)
        height: parent.height
        padding: 14
        Heading { text: qsTr("What Zirah checked"); bottomPadding: 2 }
        Check {
            line: false
            tone: tr.live.wgAnswers === false ? "bad" : "ok"
            label: tr.live.wgAnswers === false ? qsTr("WireGuard doesn’t answer either") : qsTr("WireGuard answers")
            sub: !tr.v ? "" : tr.live.wgAnswers === false ? qsTr("Nothing back from %1:%2 lately: the server, or the way to it, may be down").arg(tr.v.server).arg(tr.v.port || 51820)
                 : tr.vs.handshakeAgo !== undefined ? qsTr("%1:%2 replied %3 ago").arg(tr.v.server).arg(tr.v.port || 51820).arg(F.span(tr.vs.handshakeAgo))
                 : qsTr("%1:%2 replies").arg(tr.v.server).arg(tr.v.port || 51820)
        }
        Check {
            tone: "bad"
            label: (tr.live.error || "") !== "" ? qsTr("Rosenpass stopped") : qsTr("Rosenpass doesn’t answer")
            sub: (tr.live.error || "") !== "" ? tr.live.error
                 : tr.live.lastKey > 0 ? qsTr("Nothing back from UDP %1 for %2, so its last key was dropped").arg(tr.port).arg(tr.quiet)
                 : qsTr("Nothing back from UDP %1 for %2, and no key yet").arg(tr.port).arg(tr.quiet)
        }
        Check {
            tone: tr.waiting ? "bad" : "warn"
            label: tr.waiting ? qsTr("Nothing goes through") : qsTr("Not post-quantum right now")
            sub: tr.waiting ? qsTr("You chose to wait for the post-quantum key, so apps say “no connection” until Rosenpass answers")
                            : qsTr("WireGuard’s own key protects the traffic; the top bar shows it")
        }
        Check {
            tone: "ok"
            label: qsTr("Back by itself")
            sub: qsTr("When Rosenpass answers, the next key makes it post-quantum again")
        }
    }

    Column {
        id: right
        width: parent.width - checked.width - 14
        spacing: 12
        Card {
            width: parent.width
            padding: 13
            spacing: 5
            Heading { text: qsTr("Most likely") }
            Repeater {
                model: [qsTr("The server doesn’t run Rosenpass (yet), or it stopped"),
                        qsTr("A firewall on the way blocks UDP %1").arg(tr.port),
                        qsTr("The server has another key for this computer")]
                delegate: Row {
                    required property string modelData
                    required property int index
                    width: parent.width
                    spacing: 8
                    Text { text: index + 1; color: tr.c.muted; font.family: tr.t.font; font.pixelSize: Theme.fs(12) }
                    Text { width: parent.width - 16; wrapMode: Text.Wrap; text: modelData; color: tr.c.text; font.family: tr.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
        }
        Card {
            id: acts
            width: parent.width
            padding: 13
            spacing: 8
            readonly property real btnW: Math.min(Math.max(b1.implicitWidth, b2.implicitWidth, b3.implicitWidth), width * 0.55)
            Heading { text: qsTr("What you can do") }
            Row {
                width: parent.width
                spacing: 10
                PushButton { id: b1; width: acts.btnW; implicitHeight: 28; fontSize: 12; text: qsTr("Try again now")
                             enabled: NetExtras.busy !== "pq-retry"; onClicked: NetExtras.retryPq() }
                Small { anchors.verticalCenter: parent.verticalCenter; width: parent.width - acts.btnW - 10; text: qsTr("Zirah tries every 2 minutes anyway") }
            }
            Row {
                width: parent.width
                spacing: 10
                PushButton { id: b2; width: acts.btnW; implicitHeight: 28; fontSize: 12
                             text: tr.waiting ? qsTr("Plain WireGuard meanwhile") : qsTr("Wait for it instead")
                             enabled: NetExtras.busy !== "pq-set"
                             onClicked: if (tr.v) NetExtras.setPq(tr.v.id, { mode: tr.waiting ? "plain" : "wait" }) }
                Small { anchors.verticalCenter: parent.verticalCenter; width: parent.width - acts.btnW - 10
                        text: tr.waiting ? qsTr("Lets traffic through with WireGuard’s own key") : qsTr("Stops traffic until Rosenpass answers") }
            }
            Row {
                width: parent.width
                spacing: 10
                PushButton { id: b3; width: acts.btnW; implicitHeight: 28; fontSize: 12; text: qsTr("Show both keys"); onClicked: if (tr.sheets) tr.sheets.openKeys() }
                Small { anchors.verticalCenter: parent.verticalCenter; width: parent.width - acts.btnW - 10; text: qsTr("To compare their fingerprints with the server’s") }
            }
        }
    }
}
