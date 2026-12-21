import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F

// Network › Metered networks (the board "Metered networks", steps "What
// waits" and "Guesses"): what waits on a metered network (Updates,
// Downloads, Backup; Lockers asks first), each switch kept by
// its own owner; every network Zirah knows with its choice; and how Zirah
// guesses, drawn as the last time it did.
Column {
    id: mp
    property var page
    spacing: 14
    width: parent ? parent.width : 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color amber: "#D97706"
    readonly property var hue: Paint.hue(amber, t, c)
    readonly property var net: NetExtras.network || ({})
    readonly property var known: net.known || []
    readonly property var waits: NetExtras.waits || ({})
    readonly property bool joined: !!net.id && net.id !== "none"
    readonly property bool hereMetered: net.metered === true
    // Last time Zirah guessed by itself: this network, if the guess made it metered
    readonly property bool guessedHere: hereMetered && (net.choice || "auto") === "auto" && (net.guess || "") !== ""

    Component.onCompleted: if (page && page.anchor === "guesses") Qt.callLater(() => page.host.scrollToItem(guessHead))

    function nowWords(key) {
        if (waits[key] === false) return [qsTr("Goes ahead on metered networks"), ""]
        if (!joined) return [qsTr("Nothing waiting: not on a network"), ""]
        if (!hereMetered) return [qsTr("Nothing waits: %1 isn’t metered").arg(net.name), ""]
        return [key === "ask" ? qsTr("Now: asks first on %1").arg(net.name) : qsTr("Now: waiting on %1").arg(net.name), "warn"]
    }
    function guessShort(g) {
        return ({ "phone-hint": qsTr("the phone said so"), "phone-address": qsTr("a phone’s addresses"), "phone-name": qsTr("its name says phone"),
                  "usb": qsTr("a phone on a USB cable"), "mobile": qsTr("a mobile connection") })[g] || ""
    }
    function wordsFor(k) {
        const choice = k.choice || "auto"
        if (choice === "yes") return qsTr("Metered · you said so")
        if (choice === "no") return qsTr("Not metered · you said so")
        return k.metered ? qsTr("Metered · guessed: %1").arg(guessShort(k.guess)) : qsTr("Not metered · guessed")
    }
    function iconFor(k) {
        if (k.guess === "usb" || k.kind === "usb") return F.icons.usb
        if ((k.guess || "").indexOf("phone") === 0 || k.kind === "mobile") return F.icons.phone
        if (k.kind === "wired") return F.icons.plug
        if (/train|rail|bus|coach/i.test(k.name || "")) return F.icons.train
        if (/home|house/i.test(k.name || "")) return F.icons.house
        return F.icons.wifi
    }

    // ---- pieces ----
    component Small: Text { color: mp.c.muted; font.family: mp.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Heading: Text { color: mp.c.text; font.family: mp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: mp.c.divider }
    // A step of a guess, on the timeline
    component Step: Item {
        id: st
        property string icon
        property string when
        property string title
        property string sub
        property bool hot: false
        width: timeline.stepW
        height: stCol.implicitHeight
        Column {
            id: stCol
            width: parent.width
            spacing: 4
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter
                width: 40; height: 40; radius: mp.c.square ? 0 : 20
                color: mp.c.mono ? (st.hot ? mp.c.text : mp.c.bg) : st.hot ? mp.amber : mp.c.card
                border.width: st.hot && !mp.c.mono ? 0 : 2
                border.color: mp.c.mono ? mp.c.text : mp.hue.line
                PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2.2; color: mp.c.mono ? (st.hot ? mp.c.bg : mp.c.text) : st.hot ? "#FFFFFF" : mp.hue.ink; path: st.icon }
            }
            Text { visible: st.when !== ""; anchors.horizontalCenter: parent.horizontalCenter; text: st.when; color: mp.c.mono ? mp.c.text : mp.hue.ink
                   font.family: mp.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: st.title; color: mp.c.text
                   font.family: mp.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: st.sub; color: mp.c.muted
                   font.family: mp.t.font; font.pixelSize: Theme.fs(11) }
        }
    }
    component Way: Card {
        id: way
        property string icon
        property color hue
        property string title
        property string body
        property string tag
        property string tagTone: "ok"
        width: ways.cardW; height: ways.tallest
        padding: 14
        spacing: 8
        Row {
            width: parent.width
            spacing: 10
            NetIconBox { width: 28; path: way.icon; hue: way.hue }
            Text { anchors.verticalCenter: parent.verticalCenter; width: parent.width - 38; wrapMode: Text.Wrap; text: way.title; color: mp.c.text
                   font.family: mp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
        }
        Small { width: parent.width; text: way.body }
        NetPill { text: way.tag; tone: way.tagTone }
    }

    NetHead {
        page: mp.page
        crumbs: [{ label: qsTr("Network"), view: "" }]
        title: qsTr("Metered networks")
        sub: qsTr("Networks that charge by the gigabyte or have a monthly limit.")
        PushButton { fontSize: 12.5; text: qsTr("Data used…"); onClicked: mp.page.go("data") }
    }

    Card {
        visible: !NetExtras.present
        width: parent.width
        padding: 16
        Heading { text: qsTr("Metered networks can’t be shown right now") }
        Small { width: parent.width; text: qsTr("Zirah’s security service keeps them, and it isn’t answering.") }
    }

    // ================= What waits =================
    Grid {
        visible: NetExtras.present
        width: parent.width
        columns: 2
        spacing: 14
        readonly property real cardW: (width - 14) / 2
        readonly property real tallest: Math.max(w1.implicitHeight, w2.implicitHeight, w3.implicitHeight, w4.implicitHeight)
        NetSwitchCard { id: w1; width: parent.cardW; height: parent.tallest; fx: "updates"; icon: F.icons.refresh; hue: "#059669"
                        title: qsTr("Updates wait")
                        sub: qsTr("Checking still happens: a few kilobytes. The download starts by itself on the next network that isn’t metered.")
                        checked: mp.waits.updates !== false; note: mp.nowWords("updates")[0]; noteTone: mp.nowWords("updates")[1]
                        onToggled: (on) => NetExtras.setWait("updates", on) }
        NetSwitchCard { id: w2; width: parent.cardW; height: parent.tallest; fx: "downloads"; icon: F.icons.down; hue: "#0891B2"
                        title: qsTr("Downloads pause")
                        sub: qsTr("Each file keeps its place and gets Download anyway. Files you start while metered ask first.")
                        checked: mp.waits.downloads !== false; note: mp.nowWords("downloads")[0]; noteTone: mp.nowWords("downloads")[1]
                        onToggled: (on) => NetExtras.setWait("downloads", on) }
        NetSwitchCard { id: w3; width: parent.cardW; height: parent.tallest; fx: "backup"; icon: F.icons.down; hue: "#2563EB"
                        title: qsTr("Backups over the network wait")
                        sub: qsTr("Backups to a USB disk go on as usual. A backup can be started by hand at any time.")
                        checked: mp.waits.backup !== false; note: mp.nowWords("backup")[0]; noteTone: mp.nowWords("backup")[1]
                        onToggled: (on) => NetExtras.setWait("backup", on) }
        NetSwitchCard { id: w4; width: parent.cardW; height: parent.tallest; fx: "software"; icon: F.icons.apps; hue: "#7C3AED"
                        title: qsTr("Lockers asks first")
                        sub: qsTr("Before downloading a container or box image, with its size.")
                        checked: mp.waits.ask !== false; note: mp.nowWords("ask")[0]; noteTone: mp.nowWords("ask")[1]
                        onToggled: (on) => NetExtras.setWait("ask", on) }
    }

    // ================= Networks Zirah knows =================
    Card {
        visible: NetExtras.present
        width: parent.width
        padding: 14
        spacing: 0
        Heading { text: qsTr("Networks Zirah knows"); bottomPadding: 6 }
        Small { visible: mp.known.length === 0; width: parent.width; text: qsTr("None yet. Each network this computer joins is listed here.") }
        Repeater {
            model: mp.known
            delegate: Item {
                id: kRow
                required property var modelData
                required property int index
                readonly property var k: modelData
                width: parent.width
                height: 48
                Line { visible: kRow.index > 0 }
                NetIconBox { anchors.verticalCenter: parent.verticalCenter; width: 30; path: mp.iconFor(kRow.k); hue: kRow.k.metered ? mp.amber : "#2563EB" }
                Row {
                    x: 42; anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        width: Math.min(implicitWidth, kRow.width * 0.27 - (herePill.visible ? herePill.width + 6 : 0)); elide: Text.ElideRight
                        text: kRow.k.name
                        color: mp.c.text; font.family: mp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                    }
                    NetPill { id: herePill; visible: kRow.k.id === mp.net.id; anchors.verticalCenter: parent.verticalCenter; text: qsTr("now"); tone: "info"; fontSize: 10 }
                }
                Text {
                    x: 42 + parent.width * 0.28; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width * 0.38; elide: Text.ElideRight
                    text: mp.wordsFor(kRow.k) + (kRow.k.lastSeen && kRow.k.id !== mp.net.id ? qsTr(" · last %1").arg(F.dateOf(kRow.k.lastSeen)) : "")
                    color: mp.c.muted; font.family: mp.t.font; font.pixelSize: Theme.fs(12)
                }
                Text {
                    anchors.right: pick.left; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                    text: F.bytes(kRow.k.used30)
                    color: mp.c.text; font.family: mp.t.font; font.pixelSize: Theme.fs(12.5)
                    Accessible.name: qsTr("%1 in the last 30 days").arg(text)
                }
                Dropdown {
                    id: pick
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    width: 150
                    fontSize: 12
                    menu: mp.page && mp.page.host ? mp.page.host.menu : null
                    options: [{ value: "auto", label: (kRow.k.guess || "") !== "" ? qsTr("Guess: metered") : qsTr("Guess: not") },
                              { value: "yes", label: qsTr("Metered") }, { value: "no", label: qsTr("Not metered") }]
                    current: kRow.k.choice || "auto"
                    onPicked: (v) => NetExtras.setMetered(kRow.k.id, v)
                }
            }
        }
    }
    Small { visible: NetExtras.present; width: parent.width; text: qsTr("Only Zirah’s own services wait. Firefox and other apps aren’t told, and download as usual.") }

    // ================= How Zirah guesses =================
    Item { width: 1; height: 6 }
    Column {
        id: guessHead
        width: parent.width
        spacing: 3
        Heading { text: qsTr("How Zirah guesses"); font.pixelSize: Theme.fs(16) }
        Small { width: parent.width; text: qsTr("A guess is only a start: you can always say otherwise, network by network.") }
    }
    PageHero {
        width: parent.width
        hue: mp.amber
        padding: 16
        Column {
            id: timeline
            width: parent.width
            spacing: 12
            readonly property real stepW: (width - 3 * 12) / 4
            Text {
                text: mp.guessedHere ? qsTr("JOINING %1, AT %2").arg(mp.net.name.toUpperCase()).arg(F.clock(mp.net.since)) : qsTr("HOW A GUESS GOES")
                color: mp.c.mono ? mp.c.text : mp.hue.ink
                font.family: mp.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
            }
            Item {
                width: parent.width
                height: steps.height
                // The line through the steps
                Rectangle { x: timeline.stepW / 2; y: 19; width: parent.width - timeline.stepW; height: 2; color: mp.c.mono ? mp.c.text : mp.hue.line }
                Row {
                    id: steps
                    spacing: 12
                    Step { icon: F.icons.wifi; when: mp.guessedHere ? F.clock(mp.net.since) : ""
                           title: mp.guessedHere ? qsTr("Joined %1").arg(mp.net.name) : qsTr("This computer joins a network"); sub: qsTr("like any network") }
                    Step { hot: true; icon: mp.net.guess === "usb" ? F.icons.usb : F.icons.phone; when: mp.guessedHere ? F.clock(mp.net.since) : ""
                           title: mp.guessedHere ? qsTr("Guessed: metered") : qsTr("A phone says it’s metered")
                           sub: mp.guessedHere ? mp.net.why || "" : qsTr("a hint sent with this computer’s address") }
                    Step { icon: F.icons.pause; when: mp.guessedHere ? F.clock(mp.net.since) : ""
                           title: qsTr("Updates and downloads wait"); sub: qsTr("backups too") }
                    Step { icon: F.icons.bell; when: mp.guessedHere ? F.clock(mp.net.since) : ""
                           title: qsTr("One note to tell you"); sub: qsTr("with “It isn’t metered”") }
                }
            }
        }
    }
    Row {
        id: ways
        width: parent.width
        spacing: 14
        readonly property real cardW: (width - 28) / 3
        readonly property real tallest: Math.max(g1.implicitHeight, g2.implicitHeight, g3.implicitHeight)
        Way { id: g1; icon: F.icons.phone; hue: mp.amber; title: qsTr("Phone hotspots"); tag: qsTr("Automatic")
              body: qsTr("Android phones say so in the address they hand out. Other phones are known by their usual addresses (172.20.10.x) and names like “Sam’s phone”.") }
        Way { id: g2; icon: F.icons.usb; hue: mp.amber; title: qsTr("A phone on a USB cable"); tag: qsTr("Automatic")
              body: qsTr("Sharing a phone’s connection over USB is always treated as metered, and so is a mobile (SIM) connection.") }
        Way { id: g3; icon: F.icons.check; hue: "#2563EB"; title: qsTr("Networks you’ve marked"); tag: qsTr("Remembered"); tagTone: "info"
              body: qsTr("Wi-Fi by its name, a cable by its router. Your answer always beats a guess.") }
    }
    Rectangle {
        width: parent.width
        height: notGuessed.implicitHeight + 24
        radius: mp.c.radius
        color: mp.c.mono ? mp.c.bg : mp.hue.wash
        border.width: 1; border.color: mp.c.mono ? mp.c.text : mp.hue.border
        PathIcon { x: 14; y: 13; size: 16; lineWidth: 2; color: mp.c.muted; path: F.icons.train }
        Text {
            id: notGuessed
            x: 40; y: 12; width: parent.width - 54; wrapMode: Text.Wrap
            text: qsTr("Not guessed: hotel, train and plane Wi-Fi often limit data but don’t say so. Mark them once and Zirah remembers. A VPN on top changes nothing: the network underneath stays metered.")
            color: mp.c.text; font.family: mp.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }
    Text {
        visible: NetExtras.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: NetExtras.error
        color: mp.c.bad; font.family: mp.t.font; font.pixelSize: Theme.fs(12.5)
    }
}
