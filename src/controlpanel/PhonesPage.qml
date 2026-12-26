import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Phones (canvas board PhoneSettings): both phones at a glance,
// what each shares, where the link works, how long messages stay, how it
// works. Linking itself is in the Phone window (Link a phone). Sub-pages:
// phones/shares, phones/where, phones/kept, phones/how.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#0D9488"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var st: Phones.status
    readonly property var phones: st.phones || []
    property string view: ""
    property string picked: ""
    readonly property var ph: phones.find(p => p.id === picked) || phones[0] || ({})
    readonly property bool mono: c.mono
    property bool confirmForget: false

    onHostChanged: if (host && host.subPage) view = host.subPage
    Connections {
        target: ControlPanel
        function onPageRequested(p) { if (p === "phones") page.view = ""; else if (p.startsWith("phones/")) page.view = p.slice(7) }
    }
    function tone(name) { return mono ? c.text : name === "ok" ? (Theme.dark ? Qt.lighter(c.ok, 1.25) : Qt.darker(c.ok, 1.35)) : name === "warn" ? (Theme.dark ? Qt.lighter(c.warn, 1.2) : Qt.darker(c.warn, 1.6)) : name === "bad" ? c.bad : c.accent }
    function soft(name, a) { return mono ? "transparent" : Paint.alpha(name === "ok" ? c.ok : name === "warn" ? c.warn : name === "bad" ? c.bad : name === "teal" ? hueColor : c.accent, a === undefined ? 0.13 : a) }
    function sizeWords(b) { return !b ? "0 KB" : b >= 1048576 ? (b / 1048576).toFixed(1) + " MB" : Math.max(1, Math.round(b / 1024)) + " KB" }

    readonly property Component headerTools: Component {
        // The first phone: the Phone window's page with both kinds side by side, each with
        // its own Link button. Another one: the steps, with Android or iPhone to pick there
        PushButton { primary: true; text: qsTr("+ Link a phone"); onClicked: Phones.openApp(page.phones.length > 0 ? "link" : "answer") }
    }

    component Card: Rectangle {
        default property alias inner: box.data
        property real pad: 14
        width: parent ? parent.width : 0; height: box.childrenRect.height + 2 * pad
        radius: page.c.radius; color: page.c.card; border.width: 1; border.color: page.c.cardBorder
        Item { id: box; x: pad; y: pad; width: parent.width - 2 * pad }
    }
    component Chip2: Rectangle {
        property bool on: true
        property alias text: ct.text
        width: ct.implicitWidth + 26; height: 20; radius: page.c.square ? 0 : 10
        color: page.soft(on ? "ok" : "bad", 0.14); border.width: page.mono ? 1 : 0; border.color: page.c.text
        PathIcon { x: 7; anchors.verticalCenter: parent.verticalCenter; size: 9; lineWidth: 2.6; path: on ? "M5 12.5l4.5 4.5L19 7.5" : "M6 6l12 12 M18 6L6 18"; color: page.tone(on ? "ok" : "bad") }
        Text { id: ct; x: 19; anchors.verticalCenter: parent.verticalCenter; color: page.tone(on ? "ok" : "bad"); font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
    }

    Segmented {
        options: [{ label: qsTr("Phones"), value: "" }, { label: qsTr("What it shares"), value: "shares" }, { label: qsTr("Where it works"), value: "where" },
                  { label: qsTr("Messages kept"), value: "kept" }, { label: qsTr("How it works"), value: "how" }]
        current: page.view
        onPicked: (v) => page.view = v
    }

    // ---- Phones: both at a glance ----
    Column {
        visible: page.view === ""
        width: parent.width; spacing: 14
        PageHero {
            width: parent.width; hue: page.hueColor
            Item {
                width: parent.width; height: 200
                // This computer in the middle, the phones either side
                Column {
                    anchors.centerIn: parent; spacing: 4
                    Rectangle { anchors.horizontalCenter: parent.horizontalCenter; width: 54; height: 40; radius: 6; color: page.c.card; border.width: 2; border.color: page.c.text
                                Rectangle { anchors.horizontalCenter: parent.horizontalCenter; y: parent.height + 2; width: 66; height: 4; radius: 2; color: page.c.text } }
                    Item { width: 1; height: 6 }
                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: page.st.name || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                }
                Repeater {
                    model: page.phones.slice(0, 2)
                    Item {
                        required property var modelData
                        required property int index
                        readonly property bool isLeft: index === 0
                        readonly property bool apple: modelData.kind === "iphone"
                        readonly property bool here: apple ? !!(modelData.iphone && (modelData.iphone.map || modelData.iphone.ancs)) : !!modelData.here
                        anchors.fill: parent
                        Rectangle {
                            id: mock
                            x: parent.isLeft ? 20 : parent.width - width - 20; y: 10
                            width: 84; height: 172; radius: page.c.square ? 4 : 16; color: page.mono ? "#FFFFFF" : "#111827"
                            border.width: page.mono ? 2 : 0; border.color: "#000000"
                            Rectangle {
                                anchors.fill: parent; anchors.margins: 4; radius: page.c.square ? 2 : 12; color: "#FFFFFF"
                                Column {
                                    x: 7; y: 16; width: parent.width - 14; spacing: 3
                                    Text { text: parent.parent.parent.parent.apple ? qsTr("Bluetooth") : "KDE Connect"; color: "#0F172A"; font.pixelSize: 9; font.weight: Font.Bold }
                                    Text { width: parent.width; wrapMode: Text.Wrap; text: page.st.name || ""; color: "#64748B"; font.pixelSize: 7 }
                                    Text { text: parent.parent.parent.parent.here ? qsTr("Connected") : qsTr("Not connected"); color: "#64748B"; font.pixelSize: 7 }
                                }
                            }
                        }
                        // The line to this computer (dashes for Bluetooth)
                        Row {
                            readonly property real x0: parent.isLeft ? mock.x + mock.width + 6 : parent.width / 2 + 50
                            readonly property real x1: parent.isLeft ? parent.width / 2 - 50 : mock.x - 6
                            x: x0; y: 95; spacing: parent.apple ? 4 : 0
                            Repeater {
                                model: parent.parent.apple ? Math.max(0, Math.floor((parent.x1 - parent.x0) / 8)) : 1
                                Rectangle {
                                    width: parent.parent.apple ? 4 : Math.max(0, parent.x1 - parent.x0); height: 2
                                    color: page.mono ? page.c.text : (parent.parent.here ? (parent.parent.apple ? "#2563EB" : "#16A34A") : Paint.alpha(page.c.text, 0.3))
                                }
                            }
                        }
                        Column {
                            x: parent.isLeft ? mock.x + mock.width + 16 : parent.width / 2 + 56; y: 70
                            width: parent.width / 2 - mock.width - 80
                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: parent.parent.apple ? qsTr("Bluetooth") : (page.st.network && page.st.network.name ? page.st.network.name : qsTr("Wi-Fi"))
                                   color: page.tone(parent.parent.apple ? "accent" : "ok"); font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: parent.parent.apple ? qsTr("within about ten metres") : qsTr("encrypted, direct")
                                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10) }
                        }
                    }
                }
                Text {
                    visible: page.phones.length === 0
                    anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom
                    text: qsTr("No phone linked yet. Press Link a phone (top right) and pick Android phone or iPhone.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
        Grid {
            width: parent.width; columns: 2; columnSpacing: 12; rowSpacing: 12
            Repeater {
                model: page.phones
                Card {
                    required property var modelData
                    width: (page.width - 12) / 2
                    readonly property var s: modelData.shares || ({})
                    Column {
                        width: parent.width; spacing: 8
                        Row {
                            spacing: 10
                            IconTile { size: 32; path: modelData.kind === "iphone" ? "M7 7l10 10-5 4V3l5 4L7 17" : "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01"
                                       fg: modelData.kind === "iphone" ? "#2563EB" : "#16A34A"; bg: modelData.kind === "iphone" ? "#DBEAFE" : "#DCFCE7" }
                            Column {
                                Text { text: modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                Text { text: (modelData.kind === "iphone" ? qsTr("iOS · Bluetooth") : qsTr("Android · KDE Connect")) + " · " + qsTr("linked %1").arg(Qt.formatDate(new Date((modelData.linkedAt || 0) * 1000), "d MMM"))
                                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                            }
                        }
                        Flow {
                            width: parent.width; spacing: 6
                            Chip2 { on: s.texts !== false; text: modelData.kind === "iphone" ? qsTr("New texts only") : qsTr("Texts") }
                            Chip2 { on: s.notifications !== false; text: qsTr("Notifications") }
                            Chip2 { visible: modelData.kind !== "iphone"; on: s.battery !== false; text: qsTr("Battery") }
                            Chip2 { visible: modelData.kind !== "iphone"; on: s.ring !== false; text: qsTr("Ring", "a phone link feature: making the phone ring") }
                            Chip2 { visible: modelData.kind !== "iphone"; on: s.clipboard !== false; text: s.clipboard !== false ? qsTr("Clipboard") : qsTr("Clipboard off") }
                            Chip2 { visible: modelData.kind === "iphone"; on: false; text: qsTr("No ring, no clipboard") }
                            Chip2 { visible: modelData.kind === "iphone"; on: s.names !== false; text: qsTr("Names") }
                        }
                        Row {
                            spacing: 14
                            Text { text: qsTr("What it shares"); color: page.tone("accent"); font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                                   MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { page.picked = modelData.id; page.view = "shares" } } }
                            Text { text: qsTr("Unlink"); color: page.tone("bad"); font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                                   MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { page.picked = modelData.id; page.view = "kept"; page.confirmForget = false } } }
                        }
                    }
                }
            }
        }
    }

    // ---- What it shares ----
    Column {
        visible: page.view === "shares"
        width: parent.width; spacing: 12
        Segmented {
            visible: page.phones.length > 1
            options: page.phones.map(p => ({ label: p.name, value: p.id }))
            current: page.ph.id
            onPicked: (v) => page.picked = v
        }
        Row {
            width: parent.width; spacing: 12
            Grid {
                id: sw
                width: parent.width * 0.64; columns: 2; columnSpacing: 10; rowSpacing: 10
                readonly property bool apple: page.ph.kind === "iphone"
                Repeater {
                    model: sw.apple ? [["texts", qsTr("Texts"), qsTr("Read, reply, start new ones")], ["notifications", qsTr("Notifications"), qsTr("See and clear them here")],
                                       ["names", qsTr("Names"), qsTr("Kept with the messages")], ["calls", qsTr("Calls"), qsTr("Who’s calling")]]
                                    : [["texts", qsTr("Texts"), qsTr("Read, reply, start new ones")], ["notifications", qsTr("Notifications"), qsTr("From the apps on the right")],
                                       ["names", qsTr("Names"), qsTr("The phone’s contacts, kept with messages")], ["battery", qsTr("Battery and signal"), qsTr("In the top bar")],
                                       ["ring", qsTr("Ring my phone"), qsTr("From the top bar")], ["music", qsTr("Music on the phone"), qsTr("Play, pause, skip")],
                                       ["clipboard", qsTr("Shared clipboard"), qsTr("Never passwords")], ["calls", qsTr("Calls"), qsTr("Who’s calling; talking later")]]
                    Card {
                        required property var modelData
                        width: (sw.width - 10) / 2; pad: 12
                        readonly property bool on: (page.ph.shares || {})[modelData[0]] !== false
                        Item {
                            width: parent.width; height: 40
                            Column {
                                width: parent.width - 56
                                Text { text: modelData[1]; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text { width: parent.width; wrapMode: Text.Wrap; text: modelData[2]; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                            }
                            Toggle { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; checked: parent.parent.parent.on; name: modelData[1]
                                     onToggled: (v) => Phones.setShare(page.ph.id, modelData[0], v) }
                        }
                    }
                }
            }
            Card {
                width: parent.width * 0.36 - 12
                Column {
                    width: parent.width; spacing: 8
                    Text { text: qsTr("Apps that reach this computer"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold; font.capitalization: Font.AllUppercase }
                    Repeater {
                        model: Object.keys(page.ph.apps || {})
                        Column {
                            required property string modelData
                            readonly property var week: page.ph.week || ({})
                            readonly property int perDay: { let n = 0, d = 0; for (const k in week) { d++; const a = (week[k].apps || {})[modelData]; if (a) n += a[0] + a[1] } return d ? Math.round(n / d) : 0 }
                            width: parent.width; spacing: 3
                            Item {
                                width: parent.width; height: 22
                                Text { anchors.verticalCenter: parent.verticalCenter; width: parent.width - 90; elide: Text.ElideRight; text: modelData; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                                Text { anchors.right: at.left; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter; text: qsTr("%1/day").arg(parent.parent.perDay); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10) }
                                Toggle { id: at; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; checked: (page.ph.apps || {})[modelData] !== false; name: modelData
                                         onToggled: (v) => Phones.setApp(page.ph.id, modelData, v) }
                            }
                            Rectangle { width: parent.width; height: 4; radius: 2; color: Paint.alpha(page.c.text, 0.08)
                                Rectangle { width: parent.width * Math.min(1, parent.parent.perDay / 30); height: 4; radius: 2
                                            color: (page.ph.apps || {})[modelData] !== false ? page.c.ok : page.c.warn } }
                        }
                    }
                    Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                           text: qsTr("New apps come through until you switch them off. Counts stay on this computer.") }
                }
            }
        }
        // Today, by the hour: came through, held back
        Card {
            id: hoursCard
            visible: page.ph.kind !== "iphone"
            readonly property var hours: (page.ph.today && page.ph.today.hours) || []
            readonly property int most: Math.max(1, ...hours.map(h => h[0] + h[1]))
            readonly property int came: hours.reduce((n, h) => n + h[0], 0)
            readonly property int held: hours.reduce((n, h) => n + h[1], 0)
            Column {
                width: parent.width; spacing: 8
                Text { text: qsTr("Today from %1: %2 notifications came through · %3 held back").arg(page.ph.name || "").arg(hoursCard.came).arg(hoursCard.held)
                       color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                Row {
                    width: parent.width; height: 60; spacing: 2
                    Repeater {
                        model: 24
                        Item {
                            required property int index
                            readonly property var h: parent.parent.parent.parent.hours[index] || [0, 0]
                            width: (parent.width - 46) / 24; height: 60
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 60 * (h[0] + h[1]) / parent.parent.parent.parent.parent.most
                                        color: page.mono ? "transparent" : Paint.alpha(page.c.warn, 0.55); border.width: page.mono ? 1 : 0 }
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 60 * h[0] / parent.parent.parent.parent.parent.most; color: page.mono ? page.c.text : page.c.accent }
                        }
                    }
                }
                Row {
                    spacing: 14
                    Row { spacing: 5; Rectangle { width: 10; height: 10; color: page.c.accent; anchors.verticalCenter: parent.verticalCenter }
                          Text { text: qsTr("Came through"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) } }
                    Row { spacing: 5; Rectangle { width: 10; height: 10; color: Paint.alpha(page.c.warn, 0.55); anchors.verticalCenter: parent.verticalCenter }
                          Text { text: qsTr("Held back (switched off)"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) } }
                }
            }
        }
    }

    // ---- Where it works ----
    Column {
        visible: page.view === "where"
        width: parent.width; spacing: 12
        readonly property var net: page.st.network || ({})
        readonly property var hotspots: page.st.hotspots || []
        Card {
            Column {
                width: parent.width; spacing: 0
                Repeater {
                    model: {
                        const rows = []
                        const n = page.st.network || ({})
                        if (n.id) rows.push({ id: n.id, name: n.name || qsTr("This network"), kind: n.why === "hotspot" ? "hotspot" : n.trusted ? "home" : "here", open: !!n.open,
                                              sub: n.why === "trusted" ? qsTr("Trusted · the door is open while a phone is linked: TCP and UDP 1714–1764")
                                                 : n.why === "hotspot" ? qsTr("A linked phone’s own hotspot · you said yes")
                                                 : n.why === "here" ? qsTr("Open for a while, until %1").arg(Qt.formatTime(new Date((n.until || 0) * 1000), "hh:mm"))
                                                 : qsTr("Not trusted · the phone link waits until you’re on a network you trust"), now: true })
                        for (const h of (page.st.hotspots || []))
                            if (h.network !== n.id) rows.push({ id: h.network, name: qsTr("%1 (hotspot)").arg(h.name || qsTr("Phone")), kind: "hotspot", open: true,
                                                                sub: qsTr("The phone’s own hotspot · you said yes on %1").arg(Qt.formatDate(new Date((h.at || 0) * 1000), "d MMM")), hotspot: true })
                        return rows
                    }
                    Item {
                        required property var modelData
                        required property int index
                        width: parent.width; height: 54
                        Rectangle { visible: index > 0; width: parent.width; height: 1; color: page.c.divider }
                        IconTile { y: 11; size: 30; fg: modelData.kind === "hotspot" ? "#7C3AED" : modelData.open ? "#16A34A" : "#D97706"; bg: modelData.kind === "hotspot" ? "#EDE9FE" : modelData.open ? "#DCFCE7" : "#FEF3C7"
                                   path: modelData.kind === "hotspot" ? "M12 13a1.5 1.5 0 1 0 0-3a1.5 1.5 0 1 0 0 3z M8.5 15.5a5 5 0 0 1 0-7 M15.5 8.5a5 5 0 0 1 0 7" : "M3 11l9-7 9 7 M5 9.5V20h14V9.5" }
                        Column {
                            x: 42; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 42 - 230
                            Text { text: modelData.name + (modelData.now ? qsTr(" · here now") : ""); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        }
                        Row {
                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; spacing: 8
                            Chip2 { on: modelData.open; text: modelData.open ? qsTr("Open", "a door in the firewall: open, not shut") : qsTr("Shut") }
                            PushButton { visible: !modelData.open && !!modelData.now; text: qsTr("Use here for an hour"); onClicked: Phones.useHere() }
                            PushButton { visible: !!modelData.hotspot || modelData.kind === "hotspot"; text: qsTr("Forget"); onClicked: Phones.forgetHotspot(modelData.id) }
                        }
                    }
                }
            }
        }
        Row {
            width: parent.width; spacing: 12
            Card {
                width: (parent.width - 12) / 2
                Column { width: parent.width; spacing: 3
                    Text { text: qsTr("An iPhone links over Bluetooth"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                           text: qsTr("No door is needed and it works anywhere, but only with phones paired here, and only while Bluetooth is on.") } }
            }
            Card {
                width: (parent.width - 12) / 2
                Column { width: parent.width; spacing: 3
                    Text { text: qsTr("The same list as Nearby Share"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                           text: qsTr("Trusted networks are the security service’s list, shared with Nearby Share and remote access (Network shows them).") } }
            }
        }
    }

    // ---- Messages kept ----
    Column {
        visible: page.view === "kept"
        width: parent.width; spacing: 12
        Row {
            width: parent.width; spacing: 10
            Repeater {
                model: [["linked", qsTr("Only while linked"), qsTr("Done when you unlink or log out. An iPhone’s messages then disappear when it walks away."), [2, 3, 2, 4, 3, 0, 0, 0, 0, 0, 0, 5]],
                        ["30days", qsTr("30 days"), qsTr("Enough to scroll back this month; older ones are deleted here (never on the phone)."), [2, 3, 4, 3, 5, 4, 6, 5, 7, 6, 8, 7]],
                        ["forever", qsTr("Until I delete them"), qsTr("Grows slowly: about 1 MB for a thousand texts, more with pictures."), [2, 3, 4, 5, 5, 6, 7, 7, 8, 9, 9, 10]]]
                Rectangle {
                    required property var modelData
                    readonly property bool on: (page.st.keep || "30days") === modelData[0]
                    width: (parent.width - 20) / 3; height: kc.implicitHeight + 24
                    radius: page.c.radius
                    color: on ? page.soft("accent", 0.1) : page.c.card
                    border.width: on ? 2 : 1; border.color: on ? page.c.accent : page.c.cardBorder
                    Column {
                        id: kc
                        x: 12; y: 12; width: parent.width - 24; spacing: 8
                        Row {
                            spacing: 8
                            Rectangle { width: 14; height: 14; radius: 7; border.width: 2; border.color: parent.parent.parent.on ? page.c.accent : page.c.muted
                                        color: "transparent"; anchors.verticalCenter: parent.verticalCenter
                                        Rectangle { visible: parent.parent.parent.parent.on; anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: page.c.accent } }
                            Text { text: modelData[1]; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Rectangle { visible: modelData[0] === "30days"; width: sg.implicitWidth + 12; height: 17; radius: 8; color: page.soft("ok", 0.16)
                                        Text { id: sg; anchors.centerIn: parent; text: qsTr("Your pick"); color: page.tone("ok"); font.family: page.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.DemiBold } }
                        }
                        Row {
                            spacing: 3; height: 34
                            Repeater { model: modelData[3]
                                Rectangle { required property int modelData; anchors.bottom: parent.bottom; width: 10; height: 3 + modelData * 3; color: page.mono ? page.c.text : "#0D9488"; opacity: 0.85 } }
                        }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData[2]; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: Phones.setKeep(modelData[0]) }
                }
            }
        }
        Card {
            id: keptCard
            readonly property var k: page.st.kept || ({})
            Column {
                width: parent.width; spacing: 8
                Text { text: qsTr("Kept now: %1 messages · %2 pictures · %3").arg(keptCard.k.messages || 0).arg(keptCard.k.pictures || 0).arg(page.sizeWords(keptCard.k.bytes))
                       color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Row {
                    width: parent.width; height: 10
                    readonly property real all: Math.max(1, keptCard.k.bytes || 1)
                    readonly property real pics: keptCard.k.pictureBytes || 0
                    Rectangle { width: parent.width * (1 - parent.pics / parent.all) * 0.85; height: 10; color: page.mono ? page.c.text : "#0D9488" }
                    Rectangle { width: parent.width * (parent.pics / parent.all) * 0.85; height: 10; color: page.mono ? page.c.muted : "#D97706" }
                    Rectangle { width: parent.width * 0.15; height: 10; color: page.mono ? page.c.divider : "#EA580C" }
                }
                Text { text: qsTr("Texts · Pictures · Names (%1)").arg(keptCard.k.names || 0); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                Text { visible: page.st.store === "memory"; width: parent.width; wrapMode: Text.Wrap; color: page.tone("warn"); font.family: page.t.font; font.pixelSize: Theme.fs(11)
                       text: qsTr("The keyring isn’t open, so nothing is written to the disk now: messages stay in memory while the phone is linked.") }
            }
        }
        Row {
            width: parent.width; spacing: 10
            Repeater {
                model: [[qsTr("Encrypted here"), qsTr("In your home folder, with a key kept in the Zirah keyring; only the phone service can open them.")],
                        [qsTr("Not in Backup"), qsTr("The phone has the real copies. Backup leaves this folder out.")],
                        [qsTr("Names stay here"), qsTr("The phone’s contacts are used for names only; nothing is added to Contacts.")]]
                Card { required property var modelData; width: (parent.width - 20) / 3
                    Column { width: parent.width; spacing: 3
                        Text { text: modelData[0]; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData[1]; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) } } }
            }
        }
        Row {
            spacing: 10
            visible: page.phones.length > 0
            PushButton { danger: page.confirmForget; text: page.confirmForget ? qsTr("Forget them now") : qsTr("Forget all messages from %1").arg(page.ph.name || "")
                         onClicked: { if (!page.confirmForget) page.confirmForget = true; else { page.confirmForget = false; Phones.forget(page.ph.id) } } }
            PushButton { text: qsTr("Export a conversation…"); onClicked: Phones.openApp("messages", page.ph.id) }
            PushButton { danger: true; text: qsTr("Unlink %1").arg(page.ph.name || ""); onClicked: Phones.unlink(page.ph.id) }
        }
    }

    // ---- How it works ----
    Column {
        visible: page.view === "how"
        width: parent.width; spacing: 12
        PageHero {
            width: parent.width; hue: page.hueColor
            Item {
                width: parent.width; height: 210
                readonly property var lefts: [[qsTr("Android, over Wi-Fi"), qsTr("KDE Connect protocol 8, TLS"), "ok"], [qsTr("iPhone, over Bluetooth"), qsTr("BlueZ: MAP, notifications, PBAP"), "ok"], [qsTr("The internet"), qsTr("no server, no account"), "bad"]]
                readonly property var rights: [[qsTr("Phone window, top bar, cards"), qsTr("the shell draws every card"), "ok"], [qsTr("Contacts"), qsTr("only “who has this number?”"), "warn"], [qsTr("Other apps"), qsTr("can’t read messages"), "bad"]]
                Rectangle {
                    id: centre
                    anchors.centerIn: parent; width: 150; height: 96; radius: page.c.radius; color: page.c.card; border.width: 2; border.color: page.c.text
                    Column { anchors.centerIn: parent; spacing: 4
                        AppIcon { anchors.horizontalCenter: parent.horizontalCenter; appId: "org.zirah.Phone"; size: 34 }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Phone service"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("one per person"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10) } }
                }
                Repeater {
                    model: 6
                    Rectangle {
                        required property int index
                        readonly property bool l: index < 3
                        readonly property var row: l ? parent.lefts[index] : parent.rights[index - 3]
                        x: l ? 0 : parent.width - width; y: 6 + (index % 3) * 70; width: Math.min(220, (parent.width - centre.width) / 2 - 40); height: 52
                        radius: page.c.square ? 0 : 9; color: page.c.card; border.width: 1; border.color: page.c.cardBorder
                        Rectangle { x: 8; anchors.verticalCenter: parent.verticalCenter; width: 18; height: 18; radius: 9; color: page.soft(row[2], 0.18)
                                    PathIcon { anchors.centerIn: parent; size: 10; lineWidth: 2.6; color: page.tone(row[2])
                                               path: row[2] === "ok" ? "M5 12.5l4.5 4.5L19 7.5" : row[2] === "bad" ? "M6 6l12 12 M18 6L6 18" : "M12 7v6 M12 16.5h.01" } }
                        Column { x: 34; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 40
                            Text { width: parent.width; elide: Text.ElideRight; text: row[0]; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; elide: Text.ElideRight; text: row[1]; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10) } }
                        Rectangle { visible: true; y: parent.height / 2; x: parent.l ? parent.width : -((parent.parent.width - centre.width) / 2 - parent.width); height: 2
                                    width: (parent.parent.width - centre.width) / 2 - parent.width; color: row[2] === "bad" ? Paint.alpha(page.c.bad, 0.5) : Paint.alpha(page.c.text, 0.3) }
                    }
                }
            }
        }
        Grid {
            width: parent.width; columns: 2; columnSpacing: 12; rowSpacing: 12
            Repeater {
                model: [[qsTr("zirah-phone (new)"), qsTr("A service of yours in two halves: everything that reads what phones send runs sealed (no buses, its own folders, the network); a small bridge talks to the buses and Bluetooth and only carries bytes.")],
                        [qsTr("Bluetooth: BlueZ 5.82"), qsTr("obexd, rebuilt by Zirah without Evolution’s libraries, runs its message client on a private bus only the service reaches; notifications through BlueZ’s GATT API.")],
                        [qsTr("The firewall door"), qsTr("Ports 1714–1764 open only on networks you trust, a linked phone’s own hotspot you said yes to, or for an hour when you ask.")],
                        [qsTr("Keys"), qsTr("Each Android phone’s certificate is kept when it’s linked; a different one is refused. An iPhone’s Bluetooth bond is kept by BlueZ. Never a password.")],
                        [qsTr("Locked, shared, cast"), qsTr("Counts only on the lock screen; texts wait while the screen is shared or Do Not Disturb is on; replies need the computer unlocked.")],
                        [qsTr("Not used"), qsTr("KDE’s own kdeconnectd (68 KDE and Qt packages), browsing the phone’s files, running commands from the phone.")]]
                Card { required property var modelData; width: (page.width - 12) / 2
                    Column { width: parent.width; spacing: 3
                        Text { text: modelData[0]; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text { width: parent.width; wrapMode: Text.Wrap; text: modelData[1]; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) } } }
            }
        }
    }
}
