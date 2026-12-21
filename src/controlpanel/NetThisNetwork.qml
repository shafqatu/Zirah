import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F

// On a network's details page: whether it's metered (the board "Metered
// networks", step "This network"). A gauge of the plan used so far (or the
// data used in 30 days when there's no plan), the choice (Guess for me,
// Metered, Not metered), and what waits while you're on it, each with a way
// to go and see. Zirah's security service keeps the choice per Wi-Fi name,
// or per router for a cable.
Column {
    id: tn
    property var page
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var net: NetExtras.network || ({})
    readonly property var here: net.here || ({})
    readonly property bool has: NetExtras.present && !!net.id && net.id !== "none"
    readonly property bool metered: net.metered === true
    readonly property string choice: net.choice || "auto"
    readonly property var plan: here.plan && here.plan.gb > 0 ? here.plan : null
    readonly property real planBytes: plan ? plan.gb * 1e9 : 0
    readonly property real used: plan ? (Number(here.used) || 0) : (Number(here.used30) || 0)
    readonly property var waits: NetExtras.waits || ({})
    readonly property color hueColor: metered ? "#D97706" : "#0D9488"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property string name: net.name || qsTr("this network")
    visible: has

    // Where each waiting thing is kept: its page here, or its app
    function openOwner(key) {
        if (key === "updates") page.host.open("updates")
        else if (key === "backup") page.host.open("backup")
        else if (key === "downloads") { const why = ControlPanel.openApp("org.zirah.Downloads"); if (why) page.host.toast(why) }
    }
    function capital(s) { return s ? s.charAt(0).toUpperCase() + s.slice(1) : "" }
    function guessShort(g) {
        return ({ "phone-hint": qsTr("the phone said so"), "phone-address": qsTr("a phone’s addresses"), "phone-name": qsTr("its name says phone"),
                  "usb": qsTr("a phone on a USB cable"), "mobile": qsTr("a mobile connection") })[g] || ""
    }

    PageHero {
        width: parent.width
        hue: tn.hueColor
        padding: 18
        Row {
            width: parent.width
            spacing: 22
            // The plan so far, or what this network carried in 30 days
            Item {
                id: gaugeBox
                width: 216; height: 138
                anchors.verticalCenter: parent.verticalCenter
                // No plan: this network's share of all this computer's data in 30 days
                readonly property real all30: (tn.net.known || []).reduce((a, k) => a + (Number(k.used30) || 0), 0)
                readonly property real frac: tn.plan ? tn.used / tn.planBytes : Math.min(1, tn.used / Math.max(1, all30))
                NetGauge {
                    id: gauge
                    anchors.fill: parent
                    value: gaugeBox.frac
                    warnAt: tn.plan ? (tn.plan.warnPercent || 80) / 100 : -1
                    color: tn.c.mono ? tn.c.text : tn.metered ? "#D97706" : tn.hue.mid
                    track: tn.c.mono ? tn.c.text : Paint.alpha(tn.hueColor, tn.t.dark ? 0.25 : 0.2)
                    trackWidth: tn.c.mono ? 2 : thickness
                    tick: tn.c.mono ? tn.c.text : tn.c.bad
                }
                Column {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: gauge.cy - 18
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: F.bytes(tn.used); color: tn.c.text
                           font.family: tn.t.font; font.pixelSize: Theme.fs(24); font.weight: Font.DemiBold }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; color: tn.c.muted; font.family: tn.t.font; font.pixelSize: Theme.fs(11)
                           text: tn.plan ? qsTr("of %1 GB · resets %2").arg(tn.plan.gb).arg(F.day(new Date(new Date(tn.here.periodEnd + "T12:00:00").getTime() + 86400000)))
                                         : qsTr("in 30 days · %1% of all").arg(Math.round(gaugeBox.frac * 100)) }
                }
                Text {
                    visible: gauge.warnAt > 0
                    readonly property real a: (gauge.startAngle + gauge.sweep * gauge.warnAt) * Math.PI / 180
                    x: gauge.cx + Math.cos(a) * (gauge.r + 14) - (Math.cos(a) < 0 ? width : 0)
                    y: gauge.cy + Math.sin(a) * (gauge.r + 14) - height / 2
                    text: tn.plan ? qsTr("%1 GB").arg(Math.round(tn.plan.gb * (tn.plan.warnPercent || 80) / 10) / 10) : ""
                    color: tn.c.mono ? tn.c.text : tn.c.bad
                    font.family: tn.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold
                }
            }
            Column {
                width: parent.width - gaugeBox.width - 22
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: (tn.metered ? qsTr("METERED") : qsTr("NOT METERED")) + " · "
                          + (tn.choice !== "auto" ? qsTr("YOU SAID SO") : tn.metered ? qsTr("ZIRAH GUESSED IT") : qsTr("ZIRAH’S GUESS"))
                    color: tn.c.mono ? tn.c.text : tn.hue.ink
                    font.family: tn.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: tn.metered ? qsTr("Updates, downloads and backups wait on this network") : qsTr("Nothing waits on this network")
                    color: tn.c.text
                    font.family: tn.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: tn.metered ? (tn.choice === "yes" ? qsTr("You marked it metered. Everything else works as usual.")
                                                            : qsTr("%1. Everything else works as usual.").arg(tn.capital(tn.net.why || "")))
                                     : tn.choice === "no" ? qsTr("You marked it not metered: updates, downloads and backups go ahead here.")
                                     : qsTr("Nothing says it charges by the gigabyte. If it does (a hotel, a train, a phone plan), mark it below.")
                    color: tn.c.muted
                    font.family: tn.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Flow {
                    width: parent.width
                    spacing: 6
                    NetPill { visible: tn.choice === "auto" && (tn.net.guess || "") !== ""; tone: "warn"; icon: F.icons.gauge
                              text: qsTr("Guessed: %1").arg(tn.guessShort(tn.net.guess)) }
                    NetPill { visible: tn.plan !== null; icon: F.icons.clock
                              text: tn.plan ? qsTr("Plan: %1 GB from the %2").arg(tn.plan.gb).arg(F.nth(tn.plan.startDay || 1)) : "" }
                    NetPill { visible: tn.plan !== null; icon: F.icons.bell
                              text: tn.plan ? qsTr("A note at %1 GB").arg(Math.round(tn.plan.gb * (tn.plan.warnPercent || 80) / 10) / 10) : "" }
                    Text {
                        visible: tn.plan === null && tn.metered
                        height: 22; verticalAlignment: Text.AlignVCenter
                        text: qsTr("Set a monthly plan…")
                        color: tn.c.accent; font.family: tn.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
                        font.underline: planMouse.containsMouse || tn.c.mono
                        Accessible.role: Accessible.Link
                        Accessible.name: text
                        MouseArea { id: planMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: tn.page.go("data") }
                    }
                }
            }
        }
    }

    // ---- The choice ----
    Text {
        text: qsTr("Is %1 metered?").arg(tn.name)
        color: tn.c.text; font.family: tn.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
        Accessible.role: Accessible.Heading; Accessible.name: text
    }
    Row {
        id: choices
        width: parent.width
        spacing: 10
        readonly property real tileW: (width - 20) / 3
        readonly property real tallest: Math.max(guessTile.implicitHeight, yesTile.implicitHeight, noTile.implicitHeight)
        NetTile {
            id: guessTile
            width: choices.tileW; height: choices.tallest
            icon: F.icons.question
            title: qsTr("Guess for me")
            sub: (tn.net.guess || "") !== "" ? qsTr("Now: metered, %1").arg(tn.guessShort(tn.net.guess)) : qsTr("Now: not metered")
            on: tn.choice === "auto"
            onClicked: NetExtras.setMetered(tn.net.id, "auto")
        }
        NetTile {
            id: yesTile
            width: choices.tileW; height: choices.tallest
            icon: F.icons.gauge
            title: qsTr("Metered")
            sub: qsTr("Always, whatever the guess")
            on: tn.choice === "yes"
            onClicked: NetExtras.setMetered(tn.net.id, "yes")
        }
        NetTile {
            id: noTile
            width: choices.tileW; height: choices.tallest
            icon: F.icons.swap
            title: qsTr("Not metered")
            sub: qsTr("An unlimited plan: nothing waits")
            on: tn.choice === "no"
            onClicked: NetExtras.setMetered(tn.net.id, "no")
        }
    }

    // ---- What waits here, each with a way to go and see ----
    Card {
        visible: tn.metered
        width: parent.width
        padding: 14
        spacing: 0
        Text {
            bottomPadding: 6
            text: qsTr("Waiting while you’re on %1").arg(tn.name)
            color: tn.c.text; font.family: tn.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
            Accessible.role: Accessible.Heading; Accessible.name: text
        }
        Repeater {
            model: [
                { key: "updates", fx: "updates", d: F.icons.refresh, name: qsTr("Updates & Recovery"),
                  on: qsTr("New versions download once you’re on a network that isn’t metered. Checking still happens."), off: qsTr("Downloads here as usual: you turned waiting off."),
                  act: qsTr("Open Updates") },
                { key: "downloads", fx: "downloads", d: F.icons.down, name: qsTr("Downloads"),
                  on: qsTr("Big files pause and keep their place; each one has Download anyway."), off: qsTr("Downloads here as usual."),
                  act: qsTr("Open Downloads") },
                { key: "backup", fx: "backup", d: F.icons.down, name: qsTr("Backup"),
                  on: qsTr("Backups over the network wait; backups to a USB disk go on."), off: qsTr("Backs up over the network as usual."),
                  act: qsTr("Open Backup") },
                { key: "ask", fx: "software", d: F.icons.apps, name: qsTr("Lockers"),
                  on: qsTr("Asks first before downloading a container or box image, with its size."), off: qsTr("Download without asking."),
                  act: "" }
            ]
            delegate: Item {
                id: wRow
                required property var modelData
                required property int index
                readonly property bool waiting: tn.waits[modelData.key] !== false
                width: parent.width
                height: Math.max(48, wWords.implicitHeight + 16)
                Rectangle { visible: wRow.index > 0; width: parent.width; height: 1; color: tn.c.divider }
                Item {
                    width: 30; height: 30
                    anchors.verticalCenter: parent.verticalCenter
                    FxIcon { id: wFx; anchors.fill: parent; size: 30; iconId: wRow.modelData.fx; visible: available }
                    NetIconBox { visible: !wFx.visible; width: 30; path: wRow.modelData.d; hue: "#D97706" }
                }
                Column {
                    id: wWords
                    x: 42; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 42 - wActs.width - 12
                    spacing: 1
                    Text { text: wRow.modelData.name; color: tn.c.text; font.family: tn.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: wRow.waiting ? wRow.modelData.on : wRow.modelData.off
                           color: tn.c.muted; font.family: tn.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Row {
                    id: wActs
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    NetPill { anchors.verticalCenter: parent.verticalCenter
                              text: wRow.waiting ? (wRow.modelData.key === "ask" ? qsTr("Asks") : qsTr("Waits")) : qsTr("Goes ahead")
                              tone: wRow.waiting ? "warn" : "" }
                    PushButton { visible: wRow.modelData.act !== ""; anchors.verticalCenter: parent.verticalCenter; fontSize: 12
                                 text: wRow.modelData.act; onClicked: tn.openOwner(wRow.modelData.key) }
                }
            }
        }
        LinkText {
            topPadding: 8
            text: qsTr("Change what waits…")
            onClicked: tn.page.go("metered")
        }
    }

    component LinkText: Text {
        id: lt
        signal clicked()
        color: tn.c.accent
        font.family: tn.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
        font.underline: tn.c.mono || ltMouse.containsMouse
        Accessible.role: Accessible.Link
        Accessible.name: text
        MouseArea { id: ltMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lt.clicked() }
    }
}
