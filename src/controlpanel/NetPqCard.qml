import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "PqTs.js" as P

// A WireGuard VPN's post-quantum card (the board "Rosenpass", step "On a
// VPN"): the switch, the last ten minutes of Rosenpass's keys as ticks with
// the next one counted down, the facts, and the two keys: this computer's
// (saved as a file for the server; Server setup… says what its admin does)
// and the server's (opened from its file). Keys are files: Classic McEliece
// public keys are 524,160 bytes, far too big for a QR code.
Row {
    id: pc
    property var page
    property var v: null                     // the VPN (a NetExtras.vpn.list entry)
    property real now: Date.now() / 1000     // the page's clock, a tick a second
    property var sheets: null                // NetPqSheets: the sheets this card opens
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#4F46E5"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var vs: NetExtras.vpn || ({})
    readonly property var pq: v && v.pq ? v.pq : ({})
    readonly property bool pqOn: pq.on === true
    readonly property bool isActive: v !== null && vs.active === v.id && (vs.state || "off") !== "off"
    readonly property var live: isActive && pqOn ? (vs.pqLive || ({})) : ({})
    readonly property string ls: !pqOn ? "off" : !isActive ? "idle" : (live.state && live.state !== "off" ? live.state : "starting")
    readonly property bool trouble: ls === "plain" || ls === "waiting"
    readonly property var keys: live.keys || []
    readonly property string server: (v && v.name || "").split(" · ")[0] || qsTr("The server")
    readonly property string host: ControlPanel.about.hostName || qsTr("this-computer")
    spacing: 14
    width: parent ? parent.width : 0
    height: Math.max(pqCard.implicitHeight, keyCol.implicitHeight)

    // ---- pieces ----
    component Small: Text { color: pc.c.muted; font.family: pc.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Fact: Item {
        id: fa
        property string label
        property string value
        property bool line: true
        width: parent ? parent.width : 0
        height: faText.implicitHeight + 13
        Rectangle { visible: fa.line; width: parent.width; height: 1; color: pc.c.divider }
        Text { y: 6; width: 118; text: fa.label; color: pc.c.muted; font.family: pc.t.font; font.pixelSize: Theme.fs(12); wrapMode: Text.Wrap }
        Text {
            id: faText
            x: 130; y: 6
            width: parent.width - 130
            wrapMode: Text.Wrap
            textFormat: Text.StyledText
            linkColor: pc.c.accent
            text: fa.value
            color: pc.c.text; font.family: pc.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.1
            onLinkActivated: (link) => pc.linkTo(link)
            HoverHandler { enabled: faText.hoveredLink !== ""; cursorShape: Qt.PointingHandCursor }
        }
    }
    // A key, drawn as a file with its name, what it is and its fingerprint
    component KeyCard: Card {
        id: kc
        property string title
        property string file
        property string sub
        property string print
        property bool empty: false
        default property alias buttons: btnRow.data
        padding: 12
        spacing: 7
        Text { text: kc.title; color: pc.c.muted; font.family: pc.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        Item {
            width: parent.width
            height: Math.max(44, kcWords.implicitHeight)
            Rectangle {
                id: glyph
                width: 36; height: 44
                radius: pc.c.square ? 0 : 6
                color: pc.c.mono ? pc.c.bg : kc.empty ? "transparent" : pc.hue.soft
                border.width: 1
                border.color: pc.c.mono ? pc.c.text : kc.empty ? pc.c.divider : pc.hue.line
                // The folded corner
                Rectangle { visible: !kc.empty; anchors.right: parent.right; width: 10; height: 10; color: pc.c.mono ? pc.c.text : pc.hue.line; opacity: pc.c.mono ? 1 : 0.8 }
                Text { anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 6; text: kc.empty ? "?" : "PQ"
                       color: pc.c.mono ? pc.c.text : kc.empty ? pc.c.muted : pc.hue.ink; font.family: pc.t.font; font.pixelSize: Theme.fs(8.5); font.weight: Font.Bold; font.letterSpacing: 0.3 }
            }
            Column {
                id: kcWords
                x: 46; width: parent.width - 46
                spacing: 2
                Text { width: parent.width; elide: Text.ElideMiddle; text: kc.file; color: kc.empty ? pc.c.muted : pc.c.text
                       font.family: kc.empty ? pc.t.font : pc.t.monoFont; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: kc.sub; color: pc.c.muted; font.family: pc.t.font; font.pixelSize: Theme.fs(11) }
                Text { visible: kc.print !== ""; text: kc.print; color: pc.c.muted; font.family: pc.t.monoFont; font.pixelSize: Theme.fs(10.5) }
            }
        }
        Row { id: btnRow; spacing: 8 }
    }

    function linkTo(link) {
        if (!v) return
        if (link === "wait") NetExtras.setPq(v.id, { mode: "wait" })
        else if (link === "plain") NetExtras.setPq(v.id, { mode: "plain" })
        else if (link === "keys") page.go("vpn-pq", v.id)
        else if (link === "setup" && sheets) sheets.openSetup()
    }
    // The ten minutes the strip shows, and the two after (where the next key goes)
    readonly property real span: 600
    readonly property real ahead: 165

    // ================= The switch, the ticks, the facts =================
    Card {
        id: pqCard
        width: Math.round((parent.width - 14) * 0.58)
        height: parent.height
        padding: 14
        spacing: 10
        Item {
            width: parent.width
            height: Math.max(34, headWords.implicitHeight)
            NetIconBox { width: 34; anchors.verticalCenter: parent.verticalCenter; path: P.icons.pq; hue: pc.trouble ? "#D97706" : pc.hueColor }
            Column {
                id: headWords
                x: 46; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 46 - pqSwitch.width - 12
                spacing: 1
                Text { width: parent.width; text: qsTr("Post-quantum (Rosenpass)"); color: pc.c.text; font.family: pc.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                       Accessible.role: Accessible.Heading; Accessible.name: text }
                Small { width: parent.width; text: qsTr("A second key, renewed every 2 minutes, mixed into WireGuard’s") }
            }
            Toggle {
                id: pqSwitch
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                name: qsTr("Post-quantum (Rosenpass)")
                checked: pc.pqOn
                enabled: NetExtras.busy !== "pq-set"
                onToggled: (on) => {
                    if (!pc.v) return
                    if (!on) NetExtras.setPq(pc.v.id, { on: false })
                    else if (pc.pq.ready === true) NetExtras.setPq(pc.v.id, { on: true })
                    else if (pc.sheets) pc.sheets.openSetup()
                }
            }
        }

        // ---- The last ten minutes of keys; the next one counted down ----
        Column {
            visible: pc.pqOn
            width: parent.width
            spacing: 4
            Rectangle {
                id: strip
                width: parent.width
                height: 34
                radius: pc.c.square ? 0 : 7
                clip: true
                color: pc.c.mono ? pc.c.bg : pc.t.dark ? Paint.alpha("#FFFFFF", 0.04) : pc.hue.wash
                border.width: 1; border.color: pc.c.mono ? pc.c.text : pc.c.divider
                readonly property real axisW: width - 2
                function xOf(tm) { return 1 + (tm - (pc.now - pc.span)) / (pc.span + pc.ahead) * axisW }
                readonly property real nowX: xOf(pc.now)
                Accessible.role: Accessible.Graphic
                Accessible.name: pc.ls === "on" ? qsTr("A new key about every two minutes for the last ten minutes; the next in %1").arg(P.mmss((pc.live.next || 0) - pc.now))
                                                : qsTr("Rosenpass’s keys over the last ten minutes")
                // No key since the last one plus three minutes: an amber stretch
                Rectangle {
                    visible: pc.trouble
                    readonly property real from: strip.xOf(Math.max(pc.now - pc.span, (pc.live.lastKey || pc.now - pc.span) + 120))
                    x: from; y: 1
                    width: Math.max(0, strip.nowX - from); height: parent.height - 2
                    color: pc.c.mono ? "transparent" : Paint.alpha(pc.c.warn, pc.t.dark ? 0.22 : 0.16)
                    // Mono: hatched instead of tinted
                    Row {
                        visible: pc.c.mono
                        anchors.fill: parent
                        spacing: 3
                        Repeater { model: Math.floor(parent.width / 4); delegate: Rectangle { width: 1; height: parent ? parent.height : 0; color: pc.c.text } }
                    }
                }
                // Ahead of now: where the next key goes
                Rectangle {
                    visible: pc.isActive
                    x: strip.nowX; y: 1
                    width: strip.width - x - 1; height: parent.height - 2
                    color: pc.c.mono ? pc.c.bg : pc.t.dark ? Paint.alpha("#FFFFFF", 0.03) : Paint.alpha(pc.c.card, 0.7)
                }
                Repeater {
                    model: pc.keys.filter((k) => k > pc.now - pc.span && k <= pc.now + 1)
                    delegate: Rectangle {
                        required property real modelData
                        x: Math.round(strip.xOf(modelData)) - 1; y: 6
                        width: 3; height: 22; radius: pc.c.square ? 0 : 1.5
                        color: pc.c.mono ? pc.c.text : pc.c.ok
                    }
                }
                // Now
                Column {
                    visible: pc.isActive
                    x: strip.nowX; y: 3
                    spacing: 3
                    Repeater { model: 5; delegate: Rectangle { width: 1; height: 3; color: pc.c.mono ? pc.c.text : pc.c.muted } }
                }
                Text {
                    anchors.right: parent.right; anchors.rightMargin: 7
                    anchors.verticalCenter: parent.verticalCenter
                    width: Math.min(implicitWidth, parent.width - strip.nowX - 9)
                    elide: Text.ElideRight
                    visible: pc.isActive
                    text: pc.ls === "on" && pc.live.next > 0 ? qsTr("next in %1").arg(P.mmss(Math.max(0, pc.live.next - pc.now)))
                        : pc.trouble ? qsTr("no answer") : qsTr("first…")
                    color: pc.c.mono ? pc.c.text : pc.trouble ? pc.c.warn : pc.c.muted
                    font.family: pc.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; font.features: { "tnum": 1 }
                }
                // Off: keys come only while the VPN is on
                Text {
                    visible: !pc.isActive
                    anchors.centerIn: parent
                    width: parent.width - 24; elide: Text.ElideRight; horizontalAlignment: Text.AlignHCenter
                    text: qsTr("Keys come while %1 is connected").arg(pc.server)
                    color: pc.c.muted; font.family: pc.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Item {
                visible: pc.isActive
                width: parent.width; height: 14
                Text { text: qsTr("10 min ago"); color: pc.c.muted; font.family: pc.t.font; font.pixelSize: Theme.fs(10.5) }
                Text { x: strip.xOf(pc.now - pc.span / 2) - width / 2; text: qsTr("5 min"); color: pc.c.muted; font.family: pc.t.font; font.pixelSize: Theme.fs(10.5) }
                Text { x: strip.nowX - width / 2; text: qsTr("now"); color: pc.c.muted; font.family: pc.t.font; font.pixelSize: Theme.fs(10.5) }
            }
            Text {
                width: parent.width; wrapMode: Text.Wrap
                textFormat: Text.StyledText
                linkColor: pc.c.accent
                readonly property int today: pc.keys.length
                text: (today === 0 ? "" : (today === 1 ? qsTr("1 key today.") : qsTr("%1 keys today.").arg(today)) + " ")
                      + "<a href=\"keys\">" + qsTr("Today’s keys, and what they protect ›") + "</a>"
                color: pc.c.muted; font.family: pc.t.font; font.pixelSize: Theme.fs(11.5)
                onLinkActivated: (link) => pc.linkTo(link)
                HoverHandler { enabled: parent.hoveredLink !== ""; cursorShape: Qt.PointingHandCursor }
            }
        }
        // Off, and not set up: what it takes
        Rectangle {
            visible: !pc.pqOn
            width: parent.width
            height: offRow.implicitHeight + 18
            radius: pc.c.itemRadius
            color: pc.c.mono ? pc.c.bg : pc.t.dark ? Paint.alpha("#FFFFFF", 0.04) : pc.hue.wash
            border.width: 1; border.color: pc.c.mono ? pc.c.text : pc.c.divider
            Item {
                id: offRow
                x: 12; y: 9
                width: parent.width - 24
                implicitHeight: Math.max(offText.implicitHeight, offBtn.height)
                Small {
                    id: offText
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - offBtn.width - 12
                    color: pc.c.text
                    text: pc.pq.ready === true ? qsTr("Both keys are here. Turn it on when %1’s Rosenpass runs.").arg(pc.server)
                        : qsTr("It needs %1 to run Rosenpass too, with this computer’s key; you open the server’s.").arg(pc.server)
                }
                PushButton {
                    id: offBtn
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    implicitHeight: 28; fontSize: 12
                    primary: pc.pq.ready !== true
                    text: pc.pq.ready === true ? qsTr("Check the setup…") : qsTr("Set up…")
                    onClicked: if (pc.sheets) pc.sheets.openSetup()
                }
            }
        }
        Column {
            width: parent.width
            Fact { line: false; label: qsTr("Algorithms"); value: qsTr("Classic McEliece and Kyber (Rosenpass 0.2.3), mixed into WireGuard’s pre-shared key") }
            Fact { label: qsTr("Both must break"); value: qsTr("WireGuard’s own key exchange (X25519) stays as it is") }
            Fact { label: qsTr("The server")
                   value: pc.pq.server ? qsTr("%1 · its Rosenpass on UDP %2").arg(pc.pq.server).arg(pc.pq.port || 9999) : qsTr("Not set yet") }
            Fact {
                label: qsTr("If it stops answering")
                value: (pc.pq.mode || "plain") === "wait"
                       ? qsTr("The tunnel waits: nothing goes through until Rosenpass answers.") + " <a href=\"plain\">" + qsTr("Plain WireGuard meanwhile instead") + "</a>"
                       : qsTr("Plain WireGuard meanwhile, and the top bar says so.") + " <a href=\"wait\">" + qsTr("Wait instead") + "</a>"
            }
        }
    }

    // ================= The two keys =================
    Column {
        id: keyCol
        width: parent.width - pqCard.width - 14
        spacing: 14
        KeyCard {
            id: ownKey
            width: parent.width
            title: qsTr("This computer’s key")
            empty: pc.pq.own === undefined || pc.pq.own.made !== true
            file: empty ? (NetExtras.busy === "pq-keys" ? qsTr("Making it…") : qsTr("Not made yet")) : pc.host + ".rosenpass-public"
            sub: empty ? qsTr("Made here for this VPN only, when you set it up") : qsTr("Made here for this VPN · a large file (Classic McEliece keys are big)")
            print: empty ? "" : (pc.pq.own.print || "")
            PushButton { visible: !ownKey.empty; implicitHeight: 26; fontSize: 11.5; padding: 10; text: qsTr("Save the file…"); onClicked: if (pc.sheets) pc.sheets.saveOwn() }
            PushButton { visible: !ownKey.empty; implicitHeight: 26; fontSize: 11.5; padding: 10; text: qsTr("Server setup…"); onClicked: if (pc.sheets) pc.sheets.openServer() }
            PushButton { visible: ownKey.empty; implicitHeight: 26; fontSize: 11.5; padding: 10; text: qsTr("Make it"); enabled: NetExtras.busy !== "pq-keys"
                         onClicked: if (pc.v) NetExtras.makePqKeys(pc.v.id) }
        }
        KeyCard {
            id: peerKey
            width: parent.width
            title: qsTr("%1’s key").arg(pc.server)
            empty: pc.pq.peer === undefined || !(pc.pq.peer.added > 0)
            file: empty ? qsTr("Not opened yet") : P.slug(pc.v ? pc.v.name : "") + ".rosenpass-public"
            sub: empty ? qsTr("Its .rosenpass-public file, or the folder Rosenpass’s rp tool made")
                       : qsTr("Opened %1 · checked: a Rosenpass public key").arg(F.day(new Date(pc.pq.peer.added * 1000)))
            print: empty ? "" : (pc.pq.peer.print || "")
            PushButton { implicitHeight: 26; fontSize: 11.5; padding: 10; text: peerKey.empty ? qsTr("Open…") : qsTr("Replace…"); onClicked: if (pc.sheets) pc.sheets.openPeer() }
        }
    }
}
