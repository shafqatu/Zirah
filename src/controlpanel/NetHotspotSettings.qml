import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F

// Network › Hotspot › Settings (the board "Hotspot", step "Settings"): the
// band (5 GHz only where the country and the card allow it), what it shares,
// what devices on it can reach, and when it turns itself off. Changes apply
// the next time the hotspot starts.
Column {
    id: hs
    property var page
    spacing: 14
    width: parent ? parent.width : 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#0891B2"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var h: NetExtras.hotspot || ({})
    readonly property var up: h.uplink || ({})
    property bool editing: false

    // ---- pieces ----
    component Small: Text { color: hs.c.muted; font.family: hs.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Label: Text { color: hs.c.text; font.family: hs.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: hs.c.divider }
    // A band's reach, drawn: rings round the laptop, wider for 2.4 GHz
    component Rings: Item {
        id: rings
        property real reach: 1
        property bool on: false
        width: 120; height: 46
        readonly property color ink: hs.c.mono ? hs.c.text : on ? hs.c.accent : hs.c.muted
        Rectangle { anchors.centerIn: parent; width: 44 * rings.reach; height: width; radius: hs.c.square ? 0 : width / 2; color: "transparent"
                    border.width: 1.2; border.color: rings.ink; opacity: 0.55 }
        Rectangle { anchors.centerIn: parent; width: 30 * rings.reach; height: width; radius: hs.c.square ? 0 : width / 2; color: "transparent"
                    border.width: 1.4; border.color: rings.ink; opacity: 0.8 }
        Rectangle { anchors.centerIn: parent; width: 20; height: 20; radius: hs.c.square ? 0 : 10; color: rings.ink; opacity: 0.25 }
        Rectangle { anchors.centerIn: parent; width: 12; height: 9; radius: 1; color: rings.ink }
    }
    component SwitchRow: Item {
        id: sr
        property string icon
        property string title
        property string sub
        property bool checked
        property bool line: true
        signal toggled(bool on)
        width: parent ? parent.width : 0
        height: srCol.implicitHeight + 22
        Line { visible: sr.line }
        PathIcon { y: 13; size: 17; lineWidth: 2; color: hs.c.muted; path: sr.icon }
        Column {
            id: srCol
            x: 28; y: 11
            width: parent.width - 28 - srSwitch.width - 14
            spacing: 2
            Text { width: parent.width; wrapMode: Text.Wrap; text: sr.title; color: hs.c.text; font.family: hs.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: sr.sub; color: hs.c.muted; font.family: hs.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Toggle { id: srSwitch; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: sr.title; checked: sr.checked; onToggled: (on) => sr.toggled(on) }
    }

    NetHead {
        page: hs.page
        crumbs: [{ label: qsTr("Network"), view: "" }, { label: qsTr("Hotspot"), view: "hotspot" }]
        title: qsTr("Hotspot settings")
        sub: hs.h.on ? qsTr("Changes apply the next time the hotspot starts.") : qsTr("For the next time the hotspot starts.")
    }

    Row {
        width: parent.width
        spacing: 14
        // ---- Band, what it shares, what devices can reach ----
        Column {
            id: left
            width: Math.round((parent.width - 14) * 0.55)
            spacing: 10
            Label { text: qsTr("Band") }
            Row {
                id: bands
                width: parent.width
                spacing: 10
                readonly property real tallest: Math.max(b24.implicitHeight, b5.implicitHeight)
                NetTile {
                    id: b24
                    width: (parent.width - 10) / 2; height: bands.tallest
                    title: qsTr("2.4 GHz")
                    sub: qsTr("Reaches further, and every device can join")
                    radio: false
                    on: hs.h.band !== "5"
                    onClicked: NetExtras.setHotspot({ band: "2.4" })
                    Rings { reach: 1; on: b24.on }
                }
                NetTile {
                    id: b5
                    width: (parent.width - 10) / 2; height: bands.tallest
                    title: qsTr("5 GHz")
                    sub: hs.h.country ? qsTr("Faster in the same room. Allowed here (%1) on this card").arg(F.country(hs.h.country))
                                      : qsTr("Faster in the same room. Needs the country, from Language & Region")
                    radio: false
                    enabled: !!hs.h.country
                    on: hs.h.band === "5"
                    onClicked: NetExtras.setHotspot({ band: "5" })
                    Rings { reach: 0.7; on: b5.on }
                }
            }
            Small { visible: hs.h.fellBack === true; width: parent.width; color: hs.c.warn
                    text: qsTr("Last time the card refused 5 GHz here, so the hotspot used 2.4 GHz.") }

            Label { text: qsTr("Share"); topPadding: 4 }
            Card {
                width: parent.width
                padding: 4
                Repeater {
                    model: [["wired", F.icons.plug, qsTr("Wired")], ["usb", F.icons.usb, qsTr("A phone on a USB cable")], ["wifi", F.icons.adapter, qsTr("A second Wi-Fi adapter")]]
                    delegate: Item {
                        required property var modelData
                        required property int index
                        readonly property bool on: hs.up.kind === modelData[0]
                        x: 10; width: parent.width - 20; height: 34
                        Line { visible: index > 0 }
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: 16; height: 16; radius: hs.c.square ? 0 : 8
                            color: hs.c.mono ? hs.c.bg : hs.c.card
                            border.width: parent.on ? 5 : 1.5
                            border.color: hs.c.mono ? hs.c.text : parent.on ? hs.c.accent : hs.c.fieldBorder
                            opacity: parent.on ? 1 : 0.5
                        }
                        PathIcon { x: 28; anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2; color: parent.on ? hs.c.text : hs.c.muted; path: modelData[1] }
                        Text { x: 52; anchors.verticalCenter: parent.verticalCenter; text: parent.on && hs.up.name && modelData[0] !== "wired" ? hs.up.name : modelData[2]
                               color: parent.on ? hs.c.text : hs.c.muted; font.family: hs.t.font; font.pixelSize: Theme.fs(12.5); font.weight: parent.on ? Font.DemiBold : Font.Normal }
                        Text { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                               text: parent.on ? (hs.up.speed > 0 ? qsTr("%1 Mb/s").arg(hs.up.speed) : qsTr("in use")) : qsTr("not in use")
                               color: hs.c.muted; font.family: hs.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
            }
            Small { width: parent.width; text: qsTr("The hotspot shares the way this computer is online now; plug one in and it’s used.") }

            Label { text: qsTr("Devices on the hotspot can reach"); topPadding: 4 }
            Row {
                id: reach
                width: parent.width
                spacing: 10
                readonly property real tallest: Math.max(rNet.implicitHeight, rAll.implicitHeight)
                NetTile { id: rNet; width: (parent.width - 10) / 2; height: reach.tallest; on: hs.h.reach !== "all"
                          title: qsTr("The internet only"); sub: qsTr("This computer stays closed to them")
                          onClicked: NetExtras.setHotspot({ reach: "internet" }) }
                NetTile { id: rAll; width: (parent.width - 10) / 2; height: reach.tallest; on: hs.h.reach === "all"
                          title: qsTr("The internet and this computer"); sub: qsTr("Nearby Share and shared folders too, as on a trusted network")
                          onClicked: NetExtras.setHotspot({ reach: "all" }) }
            }
        }

        // ---- Name and password, and when it turns off ----
        Column {
            width: parent.width - left.width - 14
            spacing: 14
            Card {
                width: parent.width
                padding: 4
                Item {
                    x: 10; width: parent.width - 20
                    height: hs.editing ? editCol.implicitHeight + 22 : namePlain.implicitHeight + 22
                    PathIcon { y: 13; size: 17; lineWidth: 2; color: hs.c.muted; path: F.icons.lock }
                    Column {
                        id: namePlain
                        visible: !hs.editing
                        x: 28; y: 11
                        width: parent.width - 28 - changeBtn.width - 10
                        spacing: 2
                        Text { text: qsTr("Name and password"); color: hs.c.text; font.family: hs.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: (hs.h.ssid || "") + " · " + (hs.h.password || ""); color: hs.c.muted
                               font.family: hs.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    PushButton { id: changeBtn; visible: !hs.editing; anchors.right: parent.right; y: 12; fontSize: 12; text: qsTr("Change…")
                                 onClicked: { ssidEdit.text = hs.h.ssid || ""; passEdit.text = hs.h.password || ""; hs.editing = true } }
                    Column {
                        id: editCol
                        visible: hs.editing
                        x: 28; y: 11
                        width: parent.width - 28
                        spacing: 6
                        Small { text: qsTr("Network name") }
                        Field { id: ssidEdit; width: parent.width; name: qsTr("Network name") }
                        Small { text: qsTr("Password (8 to 63 letters)") }
                        Row {
                            width: parent.width
                            spacing: 8
                            Field { id: passEdit; width: parent.width - mk.width - 8; mono: true; name: qsTr("Password")
                                    warn: text.length > 0 && (text.length < 8 || text.length > 63) }
                            PushButton { id: mk; text: qsTr("New"); onClicked: { const p = NetExtras.newHotspotPassword(); if (p) passEdit.text = p } }
                        }
                        Row {
                            spacing: 8
                            PushButton { text: qsTr("Cancel"); onClicked: hs.editing = false }
                            PushButton { primary: true; text: qsTr("Save")
                                         enabled: ssidEdit.text.trim() !== "" && passEdit.text.length >= 8 && passEdit.text.length <= 63
                                         onClicked: { NetExtras.setHotspot({ ssid: ssidEdit.text.trim(), password: passEdit.text }); hs.editing = false } }
                        }
                    }
                }
                Item {
                    x: 10; width: parent.width - 20; height: offCol.height
                    Column {
                        id: offCol
                        width: parent.width
                        SwitchRow { icon: F.icons.clock; title: qsTr("Turn off when nobody’s left")
                                    sub: (hs.h.idleMinutes || 0) > 0 ? qsTr("%1 minutes after the last device leaves").arg(hs.h.idleMinutes) : qsTr("Stays on until you turn it off")
                                    checked: (hs.h.idleMinutes || 0) > 0; onToggled: (on) => NetExtras.setHotspot({ idleMinutes: on ? 10 : 0 }) }
                        SwitchRow { icon: F.icons.battery; title: qsTr("Turn off on low battery")
                                    sub: (hs.h.batteryPercent || 0) > 0 ? qsTr("Below %1%, with a note").arg(hs.h.batteryPercent) : qsTr("Stays on whatever the battery")
                                    checked: (hs.h.batteryPercent || 0) > 0; onToggled: (on) => NetExtras.setHotspot({ batteryPercent: on ? 30 : 0 }) }
                        // Tell phones it's metered: automatic, always or never
                        Item {
                            width: parent.width
                            height: mCol.implicitHeight + 22
                            Line {}
                            PathIcon { y: 13; size: 17; lineWidth: 2; color: hs.c.muted; path: F.icons.gauge }
                            Column {
                                id: mCol
                                x: 28; y: 11
                                width: parent.width - 28
                                spacing: 6
                                Text { text: qsTr("Tell phones it’s metered"); color: hs.c.text; font.family: hs.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                Text { width: parent.width; wrapMode: Text.Wrap; color: hs.c.muted; font.family: hs.t.font; font.pixelSize: Theme.fs(11.5)
                                       text: qsTr("Android phones then hold back their own updates and backups.") + " "
                                             + (hs.h.meteredHint === "on" ? qsTr("Always told.") : hs.h.meteredHint === "off" ? qsTr("Never told.")
                                                : hs.h.metered ? qsTr("Now: told, since %1 is metered.").arg(hs.up.name || qsTr("the connection"))
                                                : qsTr("Now: not told, since %1 isn’t metered.").arg(hs.up.name || qsTr("the connection"))) }
                                Segmented {
                                    options: [{ label: qsTr("Automatic"), value: "auto" }, { label: qsTr("Always"), value: "on" }, { label: qsTr("Never"), value: "off" }]
                                    current: hs.h.meteredHint || "auto"
                                    onPicked: (v) => NetExtras.setHotspot({ meteredHint: v })
                                }
                            }
                        }
                        SwitchRow { icon: F.icons.bell; title: qsTr("Show a note when a device joins"); sub: qsTr("The first time each device joins")
                                    checked: hs.h.noteOnJoin === true; onToggled: (on) => NetExtras.setHotspot({ noteOnJoin: on }) }
                    }
                }
            }
            Rectangle {
                width: parent.width
                height: tip.implicitHeight + 24
                radius: hs.c.radius
                color: hs.c.mono ? hs.c.bg : hs.hue.wash
                border.width: 1; border.color: hs.c.mono ? hs.c.text : hs.hue.border
                PathIcon { x: 12; y: 13; size: 15; lineWidth: 2; color: hs.c.muted; path: F.icons.info }
                Text {
                    id: tip
                    x: 36; y: 12; width: parent.width - 48; wrapMode: Text.Wrap
                    text: qsTr("Devices get their own addresses from this computer and reach the internet through it. The firewall keeps them off this computer itself unless you pick the second choice.")
                    color: hs.c.text; font.family: hs.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
    }
    Text {
        visible: NetExtras.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: NetExtras.error
        color: hs.c.bad; font.family: hs.t.font; font.pixelSize: Theme.fs(12.5)
    }
}
