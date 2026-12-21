import QtQuick
import QtCore
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "PqTs.js" as P

// The post-quantum sheets for one WireGuard VPN (the board "Rosenpass", step
// "Turn it on"): "Make <VPN> post-quantum" (give the server this computer's
// key, open the server's, where its Rosenpass answers, and what happens when
// it doesn't: plain WireGuard meanwhile, or wait); "Server setup" (what the
// server's admin does, in plain words, with a short example config); and
// "Both keys" (their fingerprints, to compare with the server's). Rosenpass's
// public keys are files of 524,160 bytes: too big for a QR code.
Item {
    id: ps
    property var host
    property var page
    property var v: null                     // the VPN (a NetExtras.vpn.list entry)
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#4F46E5"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var pq: v && v.pq ? v.pq : ({})
    readonly property bool ownMade: pq.own !== undefined && pq.own.made === true
    readonly property bool peerAdded: pq.peer !== undefined && pq.peer.added > 0
    readonly property string server: (v && v.name || "").split(" · ")[0] || qsTr("the server")
    readonly property string computer: ControlPanel.about.hostName || "this-computer"
    readonly property string ownFile: computer + ".rosenpass-public"
    property string mode: "plain"
    property string savedTo: ""              // where this computer's key was saved ("Downloads")
    property string peerError: ""
    property bool turningOn: false
    width: 0; height: 0
    visible: false

    function openSetup() {
        if (!v) return
        NetExtras.clearError()
        mode = pq.mode || "plain"
        serverField.text = pq.server || v.server || ""
        portField.text = String(pq.port || 9999)
        peerError = ""
        turningOn = false
        if (!ownMade && NetExtras.busy !== "pq-keys") NetExtras.makePqKeys(v.id)
        setupSheet.open = true
    }
    function openServer() { serverSheet.open = true }
    function openKeys() { keysSheet.open = true }

    // Folders a key file can be saved to, as the picker lists them
    function folders() {
        const out = []
        const seen = {}
        for (const [where, label] of [[StandardPaths.DownloadLocation, qsTr("Downloads")], [StandardPaths.DocumentsLocation, qsTr("Documents")],
                                      [StandardPaths.DesktopLocation, qsTr("Desktop")]]) {
            const u = StandardPaths.writableLocation(where)
            const path = decodeURIComponent(String(u).replace(/^file:\/\//, ""))
            if (!path || seen[path]) continue
            seen[path] = true
            out.push({ value: path, label: label, sub: path })
        }
        return out
    }
    function saveOwn() {
        if (!v || !ownMade) return
        host.picker.open(qsTr("Save %1 to").arg(ownFile), folders(), "", (dir) => {
            const label = (folders().find((f) => f.value === dir) || { label: dir }).label
            if (NetExtras.savePqKey(v.id, dir + "/" + ownFile)) {
                savedTo = label
                host.toast(qsTr("Saved to %1 as %2. Send it to whoever runs %3.").arg(label).arg(ownFile).arg(server))
            }
        })
    }
    function openPeer() {
        if (!v) return
        const files = reader.findFiles([".rosenpass-public", "pqpk"])
        if (!files.length) {
            host.toast(qsTr("No .rosenpass-public file or pqpk in Downloads, Documents or on the Desktop. Save it there, or drop it on this window."))
            if (!setupSheet.open) openSetup()
            return
        }
        host.picker.open(qsTr("Choose %1’s Rosenpass key").arg(server), files.map((f) => ({ value: f.path, label: f.name, sub: f.folder })), "",
                         (path) => ps.checkPeer(path))
    }
    // A file or an rp folder the person picked or dropped: checked here first, then given to the service
    function checkPeer(path) {
        if (path.startsWith("file:")) path = decodeURIComponent(path.replace(/^file:\/\//, ""))
        const r = NetExtras.readPqKey(path)
        if (!r.ok) { peerError = r.error || qsTr("That isn’t a Rosenpass public key."); return }
        peerError = ""
        NetExtras.openPqKey(v.id, path)
    }
    readonly property bool portOk: /^\d{1,5}$/.test(portField.text.trim()) && parseInt(portField.text) > 0 && parseInt(portField.text) < 65536
    readonly property bool ready: ownMade && peerAdded && serverField.text.trim() !== "" && portOk
    function turnOn() {
        if (!ready || !v) return
        turningOn = true
        NetExtras.setPq(v.id, { on: true, mode: mode, server: serverField.text.trim(), port: parseInt(portField.text) })
    }
    Connections {
        target: NetExtras
        function onChanged() {
            if (ps.turningOn && ps.pq.on === true) { ps.turningOn = false; setupSheet.open = false }
        }
        function onErrorChanged() { if (NetExtras.error !== "") ps.turningOn = false }
    }
    QrReader { id: reader }

    // What the server's admin does, as text (shown, copied, saved)
    readonly property string configText:
        "# /etc/rosenpass/" + P.slug(server) + ".toml\n"
        + "public_key = \"/etc/rosenpass/pqpk\"\n"
        + "secret_key = \"/etc/rosenpass/pqsk\"\n"
        + "listen = [\"[::]:" + (pq.port || 9999) + "\"]\n"
        + "verbosity = \"Quiet\"\n\n"
        + "[[peers]]\n"
        + "public_key = \"/etc/rosenpass/" + ownFile + "\"\n"
        + "device = \"wg0\"\n"
        + "peer = \"" + (v && v.publicKey ? v.publicKey : qsTr("<this computer’s WireGuard public key>")) + "\"\n"
    // [what, in plain words, a command if there is one]
    readonly property var setupSteps: [
        [qsTr("Install Rosenpass"), qsTr("Version 0.2.3 or later, on the server beside its WireGuard. Debian 13 doesn’t package it: use a release from rosenpass.eu, or build it from source."), ""],
        [qsTr("Make the server’s keys"), qsTr("Send back the public one, pqpk: it’s the file you open here. pqsk never leaves the server. (Rosenpass’s rp tool makes them too.)"),
         "rosenpass gen-keys --secret-key pqsk --public-key pqpk"],
        [qsTr("Copy this computer’s key there"), qsTr("%1, where the config says.").arg(ownFile), ""],
        [qsTr("Let UDP %1 in").arg(pq.port || 9999), qsTr("Rosenpass’s own port, through the server’s firewall, beside WireGuard’s %1. Nothing else changes in WireGuard.").arg(v ? (v.port || 51820) : 51820), ""],
        [qsTr("Start it with a config like this one"), qsTr("As a service, so it runs whenever WireGuard does. device is the WireGuard interface; peer is this computer’s WireGuard public key, as in its [Peer]."),
         "rosenpass exchange-config /etc/rosenpass/" + P.slug(server) + ".toml"],
        [qsTr("No pre-shared key by hand"), qsTr("Rosenpass sets a new one for this computer every 2 minutes. If the server’s config had one for this computer, take it out."), ""]
    ]
    function setupText() {
        let s = qsTr("Rosenpass for %1 (post-quantum keys for its WireGuard VPN)").arg(server) + "\n\n"
        setupSteps.forEach((st, i) => { s += (i + 1) + ". " + st[0] + ": " + st[1] + "\n" + (st[2] ? "   " + st[2] + "\n" : "") })
        return s + "\n" + configText + "\n" + qsTr("Written for Rosenpass 0.2.3; man rosenpass on the server has the details for its version.") + "\n"
    }

    // ---- pieces ----
    component Small: Text { color: ps.c.muted; font.family: ps.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Title: Text { color: ps.c.text; font.family: ps.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
    // A numbered step: its number, what to do, and its buttons on the right; more under it
    component Step: Rectangle {
        id: st
        property string n
        property string title
        property string sub
        property bool done: false
        default property alias more: stMore.data
        property alias side: stSide.data
        width: parent ? parent.width : 0
        height: stCol.implicitHeight + 24
        radius: ps.c.radius
        color: ps.c.card
        border.width: 1; border.color: ps.c.cardBorder
        Rectangle {
            x: 12; y: 12
            width: 24; height: 24; radius: ps.c.square ? 0 : 12
            color: ps.c.mono ? ps.c.text : st.done ? ps.c.ok : ps.c.accent
            Text { anchors.centerIn: parent; text: st.done ? "" : st.n; color: ps.c.mono ? ps.c.bg : "#FFFFFF"; font.family: ps.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
            PathIcon { visible: st.done; anchors.centerIn: parent; size: 14; lineWidth: 3; color: ps.c.mono ? ps.c.bg : "#FFFFFF"; path: F.icons.check }
        }
        Column {
            id: stCol
            x: 48; y: 12
            width: parent.width - 60
            spacing: 6
            Item {
                width: parent.width
                height: Math.max(stWords.implicitHeight, stSide.childrenRect.height)
                Column {
                    id: stWords
                    width: parent.width - (stSide.childrenRect.width > 0 ? stSide.childrenRect.width + 14 : 0)
                    spacing: 2
                    Text { width: parent.width; wrapMode: Text.Wrap; text: st.title; color: ps.c.text; font.family: ps.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                    Small { width: parent.width; text: st.sub; lineHeight: 1.1 }
                }
                Column {
                    id: stSide
                    anchors.right: parent.right
                    spacing: 6
                }
            }
            Column { id: stMore; width: parent.width; spacing: 6 }
        }
    }
    // A key's fingerprint, large, to read out
    component Print: Rectangle {
        id: pr
        property string title
        property string file
        property string print
        property string sub
        width: parent ? (parent.width - 12) / 2 : 0
        height: prCol.implicitHeight + 24
        radius: ps.c.radius
        color: ps.c.mono ? ps.c.bg : ps.t.dark ? Paint.alpha("#FFFFFF", 0.04) : ps.hue.wash
        border.width: 1; border.color: ps.c.mono ? ps.c.text : ps.hue.border
        Column {
            id: prCol
            x: 14; y: 12
            width: parent.width - 28
            spacing: 4
            Text { text: pr.title; color: ps.c.muted; font.family: ps.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
            Text { width: parent.width; text: pr.print || "—"; color: ps.c.mono ? ps.c.text : ps.hue.ink; font.family: ps.t.monoFont; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
                   fontSizeMode: Text.HorizontalFit; minimumPixelSize: 12 }
            Text { width: parent.width; elide: Text.ElideMiddle; text: pr.file; color: ps.c.text; font.family: ps.t.monoFont; font.pixelSize: Theme.fs(11.5) }
            Small { width: parent.width; text: pr.sub }
        }
    }

    component End: Column {
        id: endC
        property string icon
        property string label
        width: 84
        spacing: 4
        Rectangle {
            anchors.horizontalCenter: parent.horizontalCenter
            width: 34; height: 34; radius: ps.c.square ? 0 : 17
            color: ps.c.mono ? ps.c.bg : ps.c.card
            border.width: ps.c.mono ? 1 : 1.5; border.color: ps.c.mono ? ps.c.text : ps.hue.line
            PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 2; color: ps.c.mono ? ps.c.text : ps.hue.ink; path: endC.icon }
        }
        Text { x: -10; width: parent.width + 20; horizontalAlignment: Text.AlignHCenter; elide: Text.ElideRight; text: endC.label; color: ps.c.text
               font.family: ps.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
    }

    // ================= Make <VPN> post-quantum =================
    NetSheet {
        id: setupSheet
        host: ps.host
        cardWidth: 700
        acceptsFiles: true
        Accessible.name: qsTr("Make %1 post-quantum").arg(ps.server)
        onFilesDropped: (urls) => ps.checkPeer(urls[0].toString())
        Column {
            width: parent.width
            spacing: 2
            Title { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Make %1 post-quantum").arg(ps.server) }
            Small { width: parent.width; text: qsTr("Rosenpass adds a key that quantum computers aren’t expected to break, renewed every 2 minutes. The server must run Rosenpass too, with this computer’s key.") }
        }
        Step {
            n: "1"
            done: ps.savedTo !== ""
            title: qsTr("Give the server this computer’s key")
            sub: !ps.ownMade ? (NetExtras.busy === "pq-keys" ? qsTr("Making this computer’s key for this VPN…") : qsTr("This computer’s key for this VPN is made first; it takes a moment."))
                 : qsTr("Made for this VPN only. Send the file to whoever runs the server: it’s large (Classic McEliece keys are big), so it travels as a file, not a code.")
            side: [
                PushButton { anchors.right: parent ? parent.right : undefined; primary: ps.savedTo === ""; implicitHeight: 28; fontSize: 12; enabled: ps.ownMade
                             text: qsTr("Save the key file…"); onClicked: ps.saveOwn() },
                PushButton { anchors.right: parent ? parent.right : undefined; implicitHeight: 28; fontSize: 12; text: qsTr("Server setup…"); onClicked: ps.openServer() }
            ]
            NetPill { visible: ps.savedTo !== ""; tone: "ok"; icon: F.icons.check; text: qsTr("Saved to %1 · %2").arg(ps.savedTo).arg(ps.ownFile) }
            NetPill { visible: ps.savedTo === "" && ps.ownMade; monoFace: true; text: ps.ownFile + " · " + (ps.pq.own ? ps.pq.own.print || "" : "") }
        }
        Step {
            n: "2"
            done: ps.peerAdded
            title: qsTr("Open the server’s key")
            sub: qsTr("Its .rosenpass-public file, or the folder Rosenpass’s rp tool made for it. Dropping it on this window works too.")
            side: [
                PushButton { anchors.right: parent ? parent.right : undefined; implicitHeight: 28; fontSize: 12; text: ps.peerAdded ? qsTr("Replace…") : qsTr("Open…")
                             enabled: NetExtras.busy !== "pq-peer"; onClicked: ps.openPeer() }
            ]
            NetPill { visible: ps.peerAdded && ps.peerError === ""; tone: "ok"; icon: F.icons.check
                      text: qsTr("A Rosenpass key · %1").arg(ps.pq.peer ? (ps.pq.peer.print || "").split(" ").slice(0, 2).join(" ") : "") }
            Text { visible: ps.peerError !== ""; width: parent.width; wrapMode: Text.Wrap; text: ps.peerError; color: ps.c.bad; font.family: ps.t.font; font.pixelSize: Theme.fs(12) }
        }
        Step {
            n: "3"
            done: ps.serverOk
            title: qsTr("Where its Rosenpass answers")
            sub: qsTr("The server’s address and Rosenpass’s own port (not WireGuard’s).")
            Row {
                width: parent.width
                spacing: 8
                Field { id: serverField; width: parent.width - 8 * 3 - colon.width - portField.width - udp.width; mono: true; name: qsTr("The server’s address"); placeholder: "vpn.example.com" }
                Text { id: colon; anchors.verticalCenter: parent.verticalCenter; text: ":"; color: ps.c.muted; font.family: ps.t.monoFont; font.pixelSize: Theme.fs(13) }
                Field { id: portField; width: 76; mono: true; name: qsTr("Rosenpass’s port"); placeholder: "9999"; warn: text.trim() !== "" && !ps.portOk }
                Text { id: udp; anchors.verticalCenter: parent.verticalCenter; text: "UDP"; color: ps.c.muted; font.family: ps.t.monoFont; font.pixelSize: Theme.fs(12) }
            }
        }
        Text {
            text: qsTr("If the server’s Rosenpass doesn’t answer")
            color: ps.c.text; font.family: ps.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        Row {
            id: modes
            width: parent.width
            spacing: 10
            readonly property real tallest: Math.max(mPlain.implicitHeight, mWait.implicitHeight)
            NetTile { id: mPlain; width: (parent.width - 10) / 2; height: modes.tallest; on: ps.mode === "plain"; title: qsTr("Plain WireGuard meanwhile")
                      sub: qsTr("Keeps the VPN working with WireGuard’s own key; the top bar and the VPN page say it isn’t post-quantum. The usual choice.")
                      onClicked: ps.mode = "plain" }
            NetTile { id: mWait; width: (parent.width - 10) / 2; height: modes.tallest; on: ps.mode === "wait"; title: qsTr("Wait for post-quantum")
                      sub: qsTr("Nothing goes through until Rosenpass answers, so the tunnel never runs without the post-quantum key.")
                      onClicked: ps.mode = "wait" }
        }
        Text {
            visible: NetExtras.error !== "" && setupSheet.open
            width: parent.width; wrapMode: Text.Wrap
            text: NetExtras.error
            color: ps.c.bad; font.family: ps.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Item {
            width: parent.width
            height: setupButtons.height
            Small {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - setupButtons.width - 16
                text: !ps.ownMade || !ps.peerAdded ? qsTr("It turns on once both keys are here.") : ""
            }
            Row {
                id: setupButtons
                anchors.right: parent.right
                spacing: 8
                PushButton { text: qsTr("Cancel"); onClicked: setupSheet.close() }
                PushButton { primary: true; enabled: ps.ready && !ps.turningOn; text: ps.turningOn ? qsTr("Turning on…") : qsTr("Turn on post-quantum"); onClicked: ps.turnOn() }
            }
        }
    }
    readonly property bool serverOk: serverField.text.trim() !== "" && portOk

    // ================= Server setup =================
    NetSheet {
        id: serverSheet
        host: ps.host
        cardWidth: 720
        Accessible.name: qsTr("Server setup")
        Column {
            width: parent.width
            spacing: 2
            Title { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Server setup for %1").arg(ps.server) }
            Small { width: parent.width; text: qsTr("What whoever runs %1 does once, so its Rosenpass and this computer’s agree. Send it to them with the key file.").arg(ps.v ? ps.v.server : ps.server) }
        }
        Row {
            width: parent.width
            spacing: 16
            // The steps, in plain words
            Column {
                id: setupList
                width: Math.round((parent.width - 16) * 0.5)
                spacing: 9
                Repeater {
                    model: ps.setupSteps
                    delegate: Row {
                        required property var modelData
                        required property int index
                        width: setupList.width
                        spacing: 10
                        Rectangle {
                            width: 20; height: 20; radius: ps.c.square ? 0 : 10
                            color: ps.c.mono ? ps.c.bg : ps.hue.soft
                            border.width: ps.c.mono ? 1 : 0; border.color: ps.c.text
                            Text { anchors.centerIn: parent; text: index + 1; color: ps.c.mono ? ps.c.text : ps.hue.ink; font.family: ps.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                        }
                        Column {
                            width: parent.width - 30
                            spacing: 1
                            Text { width: parent.width; wrapMode: Text.Wrap; text: modelData[0]; color: ps.c.text; font.family: ps.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Small { width: parent.width; text: modelData[1]; lineHeight: 1.1 }
                            Text { visible: modelData[2] !== ""; width: parent.width; topPadding: 2; wrapMode: Text.WrapAnywhere; text: modelData[2]
                                   color: ps.c.mono ? ps.c.text : ps.hue.ink; font.family: ps.t.monoFont; font.pixelSize: Theme.fs(11) }
                        }
                    }
                }
            }
            // The example config, and the picture of what talks to what
            Column {
                width: parent.width - setupList.width - 16
                spacing: 10
                // Server ⇄ this computer: two ports
                Rectangle {
                    width: parent.width
                    height: 70
                    radius: ps.c.radius
                    color: ps.c.mono ? ps.c.bg : ps.t.dark ? Paint.alpha("#FFFFFF", 0.04) : ps.hue.wash
                    border.width: 1; border.color: ps.c.mono ? ps.c.text : ps.hue.border
                    Accessible.role: Accessible.Graphic
                    Accessible.name: qsTr("This computer and %1 talk on two ports: WireGuard’s and Rosenpass’s").arg(ps.server)
                    End { x: 8; y: 9; icon: F.icons.laptop; label: qsTr("This computer") }
                    End { x: parent.width - width - 8; y: 9; icon: F.icons.server; label: ps.server }
                    // Two ways between them, each with its port
                    Column {
                        x: 72; y: 4
                        width: parent.width - 144
                        spacing: 0
                        Repeater {
                            model: [[qsTr("WireGuard · UDP %1").arg(ps.v ? (ps.v.port || 51820) : 51820), false], [qsTr("Rosenpass · UDP %1").arg(ps.pq.port || 9999), true]]
                            delegate: Item {
                                required property var modelData
                                width: parent.width; height: 20
                                Rectangle { y: 16; width: parent.width; height: 2; color: ps.c.mono ? ps.c.text : modelData[1] ? ps.hue.mid : ps.c.muted }
                                Text { anchors.horizontalCenter: parent.horizontalCenter; y: 1; text: modelData[0]; color: ps.c.mono ? ps.c.text : modelData[1] ? ps.hue.ink : ps.c.muted
                                       font.family: ps.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                            }
                        }
                    }
                }
                Rectangle {
                    width: parent.width
                    height: cfg.implicitHeight + 22
                    radius: ps.c.itemRadius
                    color: ps.c.mono ? ps.c.bg : ps.t.dark ? Paint.alpha("#000000", 0.25) : "#0F172A"
                    border.width: ps.c.mono ? 1 : 0; border.color: ps.c.text
                    TextEdit {
                        id: cfg
                        x: 12; y: 11
                        width: parent.width - 24
                        readOnly: true; selectByMouse: true
                        wrapMode: TextEdit.WrapAnywhere
                        text: ps.configText
                        color: ps.c.mono ? ps.c.text : "#E2E8F0"
                        selectionColor: ps.c.accent
                        font.family: ps.t.monoFont; font.pixelSize: Theme.fs(11)
                    }
                }
                Small { width: parent.width; text: qsTr("Written for Rosenpass 0.2.3; man rosenpass on the server has the details for its version.") }
            }
        }
        Item {
            width: parent.width
            height: serverButtons.height
            Row {
                spacing: 8
                PushButton { text: qsTr("Copy all"); onClicked: { ControlPanel.copyText(ps.setupText()); ps.host.toast(qsTr("Copied: the steps and the example config.")) } }
                PushButton {
                    text: qsTr("Save as a text file")
                    onClicked: {
                        const where = ControlPanel.saveText(qsTr("Rosenpass setup for %1.txt").arg(P.slug(ps.server)), ps.setupText())
                        ps.host.toast(where !== "" ? qsTr("Saved as %1").arg(where) : qsTr("Couldn’t save it in Documents."))
                    }
                }
            }
            Row {
                id: serverButtons
                anchors.right: parent.right
                spacing: 8
                PushButton { visible: ps.ownMade; text: qsTr("Save the key file…"); onClicked: ps.saveOwn() }
                PushButton { primary: true; text: qsTr("Done"); onClicked: serverSheet.close() }
            }
        }
    }

    // ================= Both keys =================
    NetSheet {
        id: keysSheet
        host: ps.host
        cardWidth: 640
        Accessible.name: qsTr("Both keys")
        Column {
            width: parent.width
            spacing: 2
            Title { text: qsTr("Both keys for %1").arg(ps.server) }
            Small { width: parent.width; text: qsTr("Compare these with the server’s, by phone or in a message. If one differs, that side has another key, and Rosenpass can’t agree on a key.") }
        }
        Row {
            width: parent.width
            spacing: 12
            Print { title: qsTr("This computer’s key"); file: ps.ownFile; print: ps.pq.own ? ps.pq.own.print || "" : ""
                    sub: ps.pq.own && ps.pq.own.madeAt > 0 ? qsTr("Made %1, for this VPN only").arg(F.dateOf(ps.pq.own.madeAt)) : qsTr("Not made yet") }
            Print { title: qsTr("%1’s key").arg(ps.server); file: P.slug(ps.v ? ps.v.name : "") + ".rosenpass-public"; print: ps.pq.peer ? ps.pq.peer.print || "" : ""
                    sub: ps.peerAdded ? qsTr("Opened %1").arg(F.dateOf(ps.pq.peer.added)) : qsTr("Not opened yet") }
        }
        Column {
            width: parent.width
            spacing: 6
            Text { text: qsTr("On the server"); color: ps.c.text; font.family: ps.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Rectangle {
                width: parent.width
                height: cmd.implicitHeight + 18
                radius: ps.c.itemRadius
                color: ps.c.mono ? ps.c.bg : ps.t.dark ? Paint.alpha("#000000", 0.25) : "#0F172A"
                border.width: ps.c.mono ? 1 : 0; border.color: ps.c.text
                TextEdit {
                    id: cmd
                    x: 12; y: 9
                    width: parent.width - 24
                    readOnly: true; selectByMouse: true; wrapMode: TextEdit.WrapAnywhere
                    text: "sha256sum /etc/rosenpass/" + ps.ownFile + " /etc/rosenpass/pqpk"
                    color: ps.c.mono ? ps.c.text : "#E2E8F0"; selectionColor: ps.c.accent
                    font.family: ps.t.monoFont; font.pixelSize: Theme.fs(11.5)
                }
            }
            Small { width: parent.width; text: qsTr("The first 16 letters of each line, in fours, are the fingerprints above.") }
        }
        Item {
            width: parent.width
            height: keysButtons.height
            PushButton {
                text: qsTr("New key for this computer…")
                enabled: NetExtras.busy !== "pq-keys"
                onClicked: ps.host.confirm.ask(qsTr("Make a new key for this computer?"),
                                               qsTr("The old one stops working at once: %1’s Rosenpass needs the new file before it’s post-quantum again.").arg(ps.server),
                                               qsTr("Make a new key"), () => { NetExtras.makePqKeys(ps.v.id, true); ps.savedTo = "" })
            }
            Row {
                id: keysButtons
                anchors.right: parent.right
                spacing: 8
                PushButton { text: ps.peerAdded ? qsTr("Replace the server’s…") : qsTr("Open the server’s…"); onClicked: ps.openPeer() }
                PushButton { primary: true; text: qsTr("Done"); onClicked: keysSheet.close() }
            }
        }
    }
}
