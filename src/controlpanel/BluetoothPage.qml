import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Bluetooth (the canvas board "Connectivity"): Bluetooth on
// or off and the name others see; your devices as cards with their battery
// drawn round them; devices nearby to pair, with their signal. Others can
// find this computer only while this page is open. Pairing codes show in the
// shell's card (the shell is BlueZ's agent): a keyboard pairs only when its
// code is typed on it.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#4F46E5"
    readonly property var hue: Paint.hue(hueColor, t, c)
    property bool showUnnamed: false
    // What BlueZ says (one place to read it)
    readonly property bool present: Bluetooth.present
    readonly property bool powered: Bluetooth.powered
    readonly property var devices: Bluetooth.devices
    readonly property var nearby: Bluetooth.nearby
    readonly property var nearbyShown: nearby.filter((d) => page.showUnnamed || d.named)
    readonly property int unnamed: nearby.length - nearby.filter((d) => d.named).length
    readonly property int connectedCount: devices.filter((d) => d.connected).length

    // Visible to others and looking for devices only while the page is open
    readonly property bool on: present && powered
    function look(yes) {
        if (yes) { Bluetooth.setDiscoverable(true); Bluetooth.startDiscovery() }
        else { Bluetooth.setDiscoverable(false); Bluetooth.stopDiscovery() }
    }
    onOnChanged: if (on) look(true)
    Component.onCompleted: { if (on) look(true); askEarbuds() }
    // Earbuds say more than Bluetooth does (each one's battery, the case's): their service
    // knows (src/earbuds), started only if there are any
    function askEarbuds() { if (devices.some((d) => d.earbuds)) Earbuds.look() }
    onDevicesChanged: askEarbuds()
    Component.onDestruction: if (Bluetooth.present) look(false)

    readonly property var icons: ({
        headphones: "M4 15v-3a8 8 0 0 1 16 0v3 M4 15a2 2 0 0 1 2-2h1v7H6a2 2 0 0 1-2-2z M20 15a2 2 0 0 0-2-2h-1v7h1a2 2 0 0 0 2-2z",
        keyboard: "M3 7h18v10H3z M6.5 10.5h.01 M9.5 10.5h.01 M12.5 10.5h.01 M15.5 10.5h.01 M18 10.5h.01 M7.5 14h9",
        mouse: "M12 3a6 6 0 0 1 6 6v6a6 6 0 0 1-12 0V9a6 6 0 0 1 6-6z M12 7v4",
        phone: "M8 2h8a1 1 0 0 1 1 1v18a1 1 0 0 1-1 1H8a1 1 0 0 1-1-1V3a1 1 0 0 1 1-1z M11 19h2",
        speaker: "M7 3h10v18H7z M12 13a2.5 2.5 0 1 0 0 .01 M12 7h.01",
        gamepad: "M6 9h12a4 4 0 0 1 4 4v1a3 3 0 0 1-5.5 1.6L15 14H9l-1.5 1.6A3 3 0 0 1 2 14v-1a4 4 0 0 1 4-4z M7 11v3 M5.5 12.5h3 M16 12h.01 M18 13.5h.01",
        computer: "M3 4h18v12H3z M8 20h8 M12 16v4",
        device: "M7 7l10 10-5 4V3l5 4L7 17"
    })
    readonly property var kindWords: ({ headphones: qsTr("Headphones"), keyboard: qsTr("Keyboard"), mouse: qsTr("Mouse"), phone: qsTr("Phone"),
                                       speaker: qsTr("Speaker"), gamepad: qsTr("Game controller"), computer: qsTr("Computer"), device: qsTr("Device") })
    // A received signal strength as bars (BlueZ's RSSI, in dBm)
    function rssiBars(r) { return !r ? 0 : r > -55 ? 4 : r > -67 ? 3 : r > -78 ? 2 : 1 }

    component LinkText: Text {
        id: lt
        signal clicked()
        color: page.c.accent
        font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Medium
        font.underline: page.c.mono || ltMouse.containsMouse
        Accessible.role: Accessible.Button
        Accessible.name: text
        MouseArea { id: ltMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lt.clicked() }
    }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: page.c.divider }
    component Pill: Rectangle {
        property string text
        property string tone: ""          // ok, warn, accent, or plain
        readonly property color ink: page.c.mono ? page.c.text : tone === "ok" ? page.c.ok : tone === "warn" ? page.c.warn : tone === "accent" ? page.hue.ink : page.c.muted
        width: pillText.implicitWidth + 16; height: 20; radius: page.c.square ? 0 : 10
        color: page.c.mono ? page.c.bg : tone !== "" ? Paint.alpha(tone === "accent" ? page.hue.mid : ink, page.t.dark ? 0.22 : 0.12) : Paint.alpha(page.c.text, 0.06)
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        Text { id: pillText; anchors.centerIn: parent; text: parent.text; color: parent.ink; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
    }
    component Signal: Row {
        id: sig
        property int n: 0
        spacing: 2; height: 12
        Repeater {
            model: 4
            delegate: Rectangle {
                required property int index
                anchors.bottom: parent.bottom
                width: 3; height: 4 + index * 2.6
                radius: page.c.square ? 0 : 1
                color: index < sig.n ? (page.c.mono ? page.c.text : page.hue.ink) : Paint.alpha(page.c.text, 0.18)
            }
        }
    }

    // ---- Bluetooth on or off ----
    PageHero {
        width: parent.width
        hue: page.hueColor
        padding: 18
        Item {
            width: parent.width; height: Math.max(emblem.height, heroCol.implicitHeight)
            // The rune, sending out rings while others can find this computer
            Item {
                id: emblem
                width: 108; height: 108
                anchors.verticalCenter: parent.verticalCenter
                Repeater {
                    model: page.on ? [1.0, 0.8] : []
                    delegate: Rectangle {
                        required property real modelData
                        anchors.centerIn: parent
                        width: emblem.width * modelData; height: width; radius: page.c.square ? 0 : width / 2
                        color: "transparent"
                        border.width: page.c.mono ? 1 : 2; border.color: page.c.mono ? page.c.text : page.hue.line
                        opacity: page.c.mono ? 1 : modelData === 1.0 ? 0.45 : 0.8
                    }
                }
                Rectangle {
                    anchors.centerIn: parent
                    width: 66; height: 66; radius: page.c.square ? 0 : 33
                    color: page.c.mono ? (page.on ? page.c.text : page.c.bg) : page.on ? page.hue.mid : page.c.card
                    border.width: page.c.mono || !page.on ? 1 : 0; border.color: page.c.mono ? page.c.text : page.c.cardBorder
                    PathIcon { anchors.centerIn: parent; size: 34; lineWidth: 2.4; color: page.c.mono ? (page.on ? page.c.bg : page.c.text) : page.on ? "#FFFFFF" : page.c.muted; path: page.icons.device }
                }
            }
            Column {
                id: heroCol
                x: emblem.width + 18
                width: parent.width - x - (btSwitch.visible ? btSwitch.width + 16 : 0)
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Text { text: qsTr("BLUETOOTH"); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: !page.present ? qsTr("Not available") : page.powered ? qsTr("On") : qsTr("Off")
                    color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(21); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: !page.present ? qsTr("This computer has no Bluetooth, or the Bluetooth service isn’t running.")
                        : page.powered ? qsTr("On · others can see this computer as “%1” only while this page is open").arg(Bluetooth.name)
                        : qsTr("Off")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
                Flow {
                    visible: page.on
                    width: parent.width
                    spacing: 6
                    topPadding: 4
                    Pill { text: qsTr("Visible as “%1”").arg(Bluetooth.name); tone: "accent" }
                    Pill { visible: Bluetooth.discovering; text: qsTr("Looking for devices…") }
                    Pill { visible: page.devices.length > 0
                           text: page.connectedCount === 1 ? qsTr("1 connected") : qsTr("%1 connected").arg(page.connectedCount); tone: page.connectedCount > 0 ? "ok" : "" }
                }
            }
            Toggle { id: btSwitch; visible: page.present; anchors.right: parent.right; anchors.top: heroCol.top; anchors.topMargin: 2; name: qsTr("Bluetooth"); checked: page.powered; onToggled: (on) => Bluetooth.setPowered(on) }
        }
    }

    Text {
        visible: Bluetooth.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: Bluetooth.error
        color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
        MouseArea { anchors.fill: parent; onClicked: Bluetooth.clearError() }
    }

    // ---- My devices: cards, with their battery round them ----
    Card {
        visible: page.on && page.devices.length > 0
        width: parent.width
        padding: 16
        spacing: 12
        Row {
            spacing: 10
            Text { id: mineTitle; text: qsTr("My devices"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                   Accessible.role: Accessible.Heading; Accessible.name: text }
            Text { anchors.baseline: mineTitle.baseline; text: page.devices.length === 1 ? qsTr("1 paired") : qsTr("%1 paired").arg(page.devices.length)
                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
        }
        Flow {
            id: mine
            width: parent.width
            spacing: 10
            readonly property int columns: width > 600 ? 3 : 2
            Repeater {
                model: page.devices
                delegate: Rectangle {
                    id: dev
                    required property var modelData
                    readonly property var d: modelData
                    readonly property var buds: d.earbuds && Earbuds.known ? Earbuds.pair(d.address) : ({})
                    readonly property bool busy: Bluetooth.busy === d.path || (buds.busy || "") !== ""
                    readonly property bool drawn: d.earbuds === "apple" || d.earbuds === "samsung" || (d.earbuds === "other" && d.shape !== "")
                    readonly property int battery: buds.connected && buds.lowest >= 0 ? buds.lowest : d.battery
                    readonly property bool low: battery >= 0 && battery <= 15
                    width: (mine.width - (mine.columns - 1) * mine.spacing) / mine.columns; height: 138
                    radius: page.c.itemRadius
                    color: page.c.mono ? page.c.bg : dev.d.connected ? Paint.alpha(page.hue.mid, page.t.dark ? 0.12 : 0.05) : page.c.card
                    border.width: 1; border.color: dev.d.connected && !page.c.mono ? page.hue.line : page.c.cardBorder
                    // Earbuds have a page of their own
                    Rectangle {
                        visible: opener.enabled
                        anchors.fill: parent; radius: parent.radius
                        color: opener.pressed ? Qt.rgba(0, 0, 0, 0.1) : opener.containsMouse ? page.c.hover : "transparent"
                    }
                    MouseArea {
                        id: opener
                        anchors.fill: parent
                        enabled: dev.d.earbuds !== undefined && dev.d.earbuds !== ""
                        hoverEnabled: true; cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
                        onClicked: page.host.open("bluetooth/" + dev.d.address)
                        activeFocusOnTab: enabled
                        Keys.onReturnPressed: clicked(null)
                        Keys.onSpacePressed: clicked(null)
                        Accessible.role: Accessible.Button
                        Accessible.name: enabled ? qsTr("Settings of %1").arg(dev.d.name) : ""
                    }
                    PathIcon { visible: opener.enabled; anchors.right: parent.right; anchors.rightMargin: 10; y: parent.height - 28; size: 15; lineWidth: 2.2; color: page.c.muted; path: "M9 6l6 6-6 6" }
                    // The device, with its battery as a ring
                    Item {
                        id: art
                        x: 14; y: 14
                        width: 56; height: 56
                        Accessible.role: Accessible.Indicator
                        Accessible.name: dev.battery >= 0 ? qsTr("Battery %1%").arg(dev.battery) : ""
                        Shape {
                            visible: dev.battery >= 0
                            anchors.fill: parent
                            preferredRendererType: Shape.CurveRenderer
                            ShapePath {
                                strokeColor: Paint.alpha(page.c.text, 0.12); strokeWidth: 4; fillColor: "transparent"
                                PathAngleArc { centerX: 28; centerY: 28; radiusX: 26; radiusY: 26; startAngle: -90; sweepAngle: 360 }
                            }
                            ShapePath {
                                strokeColor: page.c.mono ? page.c.text : dev.low ? page.c.bad : page.c.ok; strokeWidth: 4; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                                PathAngleArc { centerX: 28; centerY: 28; radiusX: 26; radiusY: 26; startAngle: -90; sweepAngle: 3.6 * Math.max(1, dev.battery) }
                            }
                        }
                        Rectangle {
                            anchors.centerIn: parent
                            width: 42; height: 42; radius: page.c.square ? 0 : 21
                            color: page.c.mono ? page.c.bg : dev.d.connected ? page.hue.soft : Paint.alpha(page.c.text, 0.06)
                            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                            PathIcon { visible: !dev.drawn; anchors.centerIn: parent; size: 22; lineWidth: 1.9; color: dev.d.connected ? page.hue.ink : page.c.text; path: page.icons[dev.d.kind] || page.icons.device }
                            Earbud { visible: dev.drawn; anchors.centerIn: parent; tall: 32; shape: dev.d.shape || "headset"; night: Paint.isDark(page.c) }
                        }
                    }
                    Column {
                        anchors.left: art.right; anchors.leftMargin: 12; anchors.right: parent.right; anchors.rightMargin: 12
                        anchors.verticalCenter: art.verticalCenter
                        spacing: 3
                        Text { width: parent.width; elide: Text.ElideRight; text: dev.d.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: dev.d.earbuds && dev.d.shape !== "headset" ? qsTr("Earbuds") : page.kindWords[dev.d.kind] || qsTr("Device"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                        Row {
                            spacing: 6
                            Pill {
                                text: dev.busy ? (dev.d.connected ? qsTr("Disconnecting…") : qsTr("Connecting…")) : dev.d.connected ? qsTr("Connected") : qsTr("Not connected")
                                tone: dev.d.connected && !dev.busy ? "ok" : ""
                            }
                            Text { visible: dev.battery >= 0; anchors.verticalCenter: parent.verticalCenter; text: dev.battery + "%"
                                   color: dev.low ? page.c.bad : page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.features: { "tnum": 1 } }
                        }
                    }
                    Rectangle { x: 12; y: parent.height - 40; width: parent.width - 24; height: 1; color: page.c.divider; opacity: 0.7 }
                    Row {
                        x: 14; y: parent.height - 28
                        spacing: 16
                        LinkText { visible: !dev.busy; text: dev.d.connected ? qsTr("Disconnect") : qsTr("Connect")
                                   onClicked: dev.d.connected ? Bluetooth.disconnectDevice(dev.d.path) : Bluetooth.connectDevice(dev.d.path) }
                        LinkText { visible: !dev.busy; text: qsTr("Forget"); color: page.c.muted; onClicked: Bluetooth.forget(dev.d.path) }
                    }
                }
            }
        }
    }

    // ---- Devices nearby ----
    Card {
        visible: page.on
        width: parent.width
        padding: 12
        Item {
            width: parent.width; height: 34
            Row {
                x: 4; anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                Text { id: nearTitle; text: qsTr("Devices nearby"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                       Accessible.role: Accessible.Heading; Accessible.name: text }
                Text { anchors.baseline: nearTitle.baseline; text: Bluetooth.discovering ? qsTr("Looking…") : qsTr("Put a device in pairing mode to see it")
                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            PushButton {
                anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                height: 28; fontSize: 12; padding: 12; icon: EarbudArt.icons.buds
                text: qsTr("Connect AirPods or headphones…")
                onClicked: page.host.connectEarbuds(page.devices.some((d) => d.earbuds === "samsung") && !page.devices.some((d) => d.earbuds === "apple") ? "samsung" : "")
            }
        }
        Item {
            visible: page.nearbyShown.length === 0
            width: parent.width; height: 56
            Rectangle {
                x: 4; anchors.verticalCenter: parent.verticalCenter
                width: 36; height: 36; radius: page.c.square ? 0 : 18
                color: page.c.mono ? page.c.bg : page.hue.soft
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                PathIcon { anchors.centerIn: parent; size: 18; lineWidth: 2; color: page.hue.ink; path: "M11 4a7 7 0 1 0 0 14a7 7 0 1 0 0-14z M20 20l-4-4" }
            }
            Text {
                x: 52; width: parent.width - 60; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap
                text: qsTr("Put the device in pairing mode (often a long press on its Bluetooth or power button) and it shows up here.")
                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
            }
        }
        Repeater {
            model: page.nearbyShown
            delegate: Item {
                id: near
                required property var modelData
                required property int index
                readonly property var d: modelData
                readonly property bool busy: Bluetooth.busy === d.path
                width: parent.width; height: 56
                Line { visible: near.index > 0; opacity: 0.7 }
                Rectangle {
                    x: 4; anchors.verticalCenter: parent.verticalCenter
                    width: 36; height: 36; radius: page.c.square ? 0 : 18
                    color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.06)
                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                    PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 1.9; color: page.c.text; path: page.icons[near.d.kind] || page.icons.device }
                }
                Column {
                    x: 52; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 52 - pairButton.width - sig.width - 40
                    spacing: 1
                    Text { width: parent.width; elide: Text.ElideRight; text: near.d.name; color: page.c.text; font.family: near.d.named ? page.t.font : page.t.monoFont; font.pixelSize: Theme.fs(13.5); font.weight: Font.Medium }
                    Text { width: parent.width; elide: Text.ElideRight; text: near.busy ? qsTr("Pairing… follow what the card says") : (page.kindWords[near.d.kind] || qsTr("Device"))
                           color: near.busy ? page.c.accent : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                }
                Signal {
                    id: sig
                    visible: page.rssiBars(near.d.rssi) > 0
                    anchors.right: pairButton.left; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                    n: page.rssiBars(near.d.rssi)
                    Accessible.role: Accessible.Indicator
                    Accessible.name: qsTr("Signal: %1 of 4").arg(n)
                }
                PushButton {
                    id: pairButton
                    anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                    fontSize: 12
                    enabled: Bluetooth.busy === ""
                    text: near.busy ? qsTr("Pairing…") : qsTr("Pair")
                    onClicked: Bluetooth.pair(near.d.path)
                }
            }
        }
        Item {
            visible: page.unnamed > 0
            width: parent.width; height: 38
            Line {}
            Text { x: 4; anchors.verticalCenter: parent.verticalCenter
                   text: page.showUnnamed ? qsTr("Devices without a name are shown by their address") : (page.unnamed === 1 ? qsTr("1 device without a name is hidden") : qsTr("%1 devices without a name are hidden").arg(page.unnamed))
                   color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            LinkText { anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter
                       text: page.showUnnamed ? qsTr("Hide them") : qsTr("Show them"); onClicked: page.showUnnamed = !page.showUnnamed }
        }
    }

    // How keyboards pair
    Row {
        visible: page.on
        width: parent.width
        spacing: 10
        PathIcon { size: 16; lineWidth: 2; color: page.c.muted; path: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M9 12l2 2 4-4" }
        Text {
            width: parent.width - 26; wrapMode: Text.Wrap
            text: qsTr("A keyboard pairs only when you type its code on it, so a keyboard nearby can’t pair by itself and type commands.")
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
        }
    }
}
