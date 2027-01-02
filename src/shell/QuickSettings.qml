import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// Quick settings: tiles for Wi-Fi, VPN, Bluetooth, the hotspot, Do Not
// Disturb, Night light, Nearby Share, Cast and Block all network; the volume
// and where sound plays; brightness where the screen has it; and the look.
//
// A tile's round sign is its switch. Where there's more to see, the name
// beside it opens a page in the same panel (19 Dec 2026): the networks
// nearby, the Bluetooth devices, the VPNs, the hotspot's code and who joined.
// One click on a name used to turn Wi-Fi off.
// Only what this computer has gets a tile: no Bluetooth, no tile.
//
// The panel keeps the same height while it is open: the pages take the
// tiles' room, and which tiles there are is settled while it is closed.
Item {
    id: panel
    readonly property var t: Theme.t
    readonly property bool shown: Shell.openPanel === "quick"
    readonly property bool glass: t.style === "glass" && t.dark === true   // the dark glass: Glass Midnight (Glass was charcoal by day until 0.9.13)
    readonly property bool mono: t.style === "mono"
    width: 388
    // No taller than the screen below the bar: with everything showing (VPN,
    // hotspot, sound, brightness) it can be; then the inside scrolls
    readonly property int roomH: Math.max(420, (Screen.height > 0 ? Screen.height : 1080) - Shell.barHeight - 16)
    // The Bluetooth page with earbuds on it needs more than the tiles do. The window can't
    // grow while it's open (Popup.qml), so room for it is kept; if they connect just then, it scrolls
    height: Math.min(Math.max(tilesH, face === "bt" && buds.name ? budsFace.implicitHeight + btPage.frameH : 0) + 28, roomH,
                     shown && Window.window ? Math.max(tilesH + 28, Window.window.height - 2) : roomH)
    readonly property real mostH: !buds.name ? 0 : Math.min(roomH, Math.round(436 * Math.max(1, Theme.textScale)) + btPage.others.length * 36)
    focus: true

    // What shows: "" the tiles, or the page a tile's name opened ("net",
    // "vpn", "bt", "hotspot"). The tiles' height is kept while they're away
    property string face: ""
    property real tilesH: 460
    Keys.onEscapePressed: (e) => { e.accepted = face !== ""; face = "" }
    // What went wrong has been read once its page is left
    property string lastFace: ""
    // Wi-Fi turned on from its tile: if that gives up, its page opens to say so
    property bool wifiAsked: false
    Connections {
        target: Network
        function onChanged() {
            if (!panel.wifiAsked) return
            if (Network.powered || !panel.shown) panel.wifiAsked = false
            else if (Network.error !== "" || Network.blocked === "hard") { panel.wifiAsked = false; if (panel.face === "") panel.face = "net" }
        }
    }
    onFaceChanged: {
        if (lastFace === "bt") Bluetooth.clearError()
        else if (lastFace === "net") Network.clearError()
        else if (lastFace !== "") NetExtras.clearError()
        lastFace = face
    }

    // Sound devices are re-read every second while the panel is open;
    // Wi-Fi scans once when it opens
    Binding { target: Audio; property: "watching"; value: panel.shown }
    onShownChanged: if (shown && Network.wifiPresent && Network.powered) Network.scan(); else if (!shown) { face = ""; relayout() }

    // (Unix Classic's steel blue is too pale for words on its grey)
    readonly property bool plainLinks: mono || Theme.name === "Unix Classic"
    readonly property color linkInk: glass ? "#FFFFFF" : plainLinks ? t.text : t.accentInk
    readonly property int percentW: Math.round(34 * Math.max(1, Theme.textScale))
    readonly property color hereBg: glass ? Qt.rgba(1, 1, 1, 0.16) : mono ? Qt.rgba(0, 0, 0, 0.08) : Qt.alpha(t.accent, 0.1)
    // (the pictures Control Panel › Bluetooth uses)
    readonly property var btIcons: ({
        headphones: "M4 15v-3a8 8 0 0 1 16 0v3 M4 15a2 2 0 0 1 2-2h1v7H6a2 2 0 0 1-2-2z M20 15a2 2 0 0 0-2-2h-1v7h1a2 2 0 0 0 2-2z",
        keyboard: "M3 7h18v10H3z M6.5 10.5h.01 M9.5 10.5h.01 M12.5 10.5h.01 M15.5 10.5h.01 M18 10.5h.01 M7.5 14h9",
        mouse: "M12 3a6 6 0 0 1 6 6v6a6 6 0 0 1-12 0V9a6 6 0 0 1 6-6z M12 7v4",
        phone: "M8 2h8a1 1 0 0 1 1 1v18a1 1 0 0 1-1 1H8a1 1 0 0 1-1-1V3a1 1 0 0 1 1-1z M11 19h2",
        speaker: "M7 3h10v18H7z M12 13a2.5 2.5 0 1 0 0 .01 M12 7h.01",
        gamepad: "M6 9h12a4 4 0 0 1 4 4v1a3 3 0 0 1-5.5 1.6L15 14H9l-1.5 1.6A3 3 0 0 1 2 14v-1a4 4 0 0 1 4-4z M7 11v3 M5.5 12.5h3 M16 12h.01 M18 13.5h.01",
        computer: "M3 4h18v12H3z M8 20h8 M12 16v4",
        device: "M7 7l10 10-5 4V3l5 4L7 17"
    })
    readonly property var connectedBt: {
        const list = Bluetooth.devices
        for (let i = 0; i < list.length; i++) if (list[i].connected) return list[i]
        return null
    }

    // The earbuds that are connected, with all their service knows (src/earbuds), or {}
    readonly property var buds: Earbuds.now

    // ---- the VPN and the hotspot (NetExtras) ----
    readonly property string vpnIcon: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M10 11.5V10a2 2 0 0 1 4 0v1.5 M9 11.5h6v4H9z"
    readonly property string hotspotIcon: "M12 12h.01 M8.5 15.5a5 5 0 0 1 0-7 M15.5 8.5a5 5 0 0 1 0 7 M5.6 18.4a9 9 0 0 1 0-12.8 M18.4 5.6a9 9 0 0 1 0 12.8"
    readonly property var vpnList: NetExtras.present ? (NetExtras.vpn.list || []) : []
    readonly property string vpnState: NetExtras.vpn.state || "off"
    // Connected, or on its way (connecting, signing in, trying again)
    function vpnKind(v) {
        if (v.kind === "openconnect") return ({ anyconnect: "Cisco AnyConnect", gp: "GlobalProtect", fortinet: "FortiGate", pulse: "Ivanti", f5: "F5", nc: "Juniper" })[v.proto] || "VPN"
        return ({ openvpn: "OpenVPN", ikev2: "IKEv2", l2tp: "L2TP", sstp: "SSTP" })[v.kind] || "WireGuard"
    }
    readonly property bool vpnActive: ["on", "connecting", "signin", "trying"].indexOf(vpnState) >= 0
    // The one the tile turns on: the one in use, else the last one used, else the first
    property string lastVpn: ""
    readonly property var vpnTarget: {
        const id = NetExtras.vpn.active || NetExtras.vpn.lastUsed || lastVpn
        for (let i = 0; i < vpnList.length; i++) if (vpnList[i].id === id) return vpnList[i]
        return vpnList.length > 0 ? vpnList[0] : null
    }
    function toggleVpn() {
        if (vpnActive) NetExtras.disconnectVpn()
        else if (vpnTarget) NetExtras.connectVpn(vpnTarget.id)
        else Shell.openSettingsPage("network/vpn")
    }
    // Which tiles there are: settled only while the panel is closed
    property bool btTile: false
    property bool hotspotTile: false
    property bool laidOut: false // (the panel is made when it's first opened, so that time it's asked for already)
    // Plugins' tiles (src/widgets: a widget's QuickTile), by id; drawn here from their data
    property var pluginTileIds: []
    function relayout() {
        if (shown && laidOut) return
        laidOut = true
        btTile = Bluetooth.present
        pluginTileIds = Plugins.tiles.map(t => t.id)
        // (a card that can't be a hotspot, or none: Control Panel says so)
        hotspotTile = NetExtras.present && (NetExtras.hotspot.on === true || (Network.wifiPresent && NetExtras.hotspot.why !== "no-ap"))
    }
    Component.onCompleted: relayout()
    Connections { target: Bluetooth; function onChanged() { panel.relayout() } }
    Connections { target: Plugins; function onTilesChanged() { panel.relayout() } }
    Connections { target: Network; function onChanged() { panel.relayout() } }
    Connections {
        target: NetExtras
        function onChanged() {
            if (NetExtras.vpn.active) panel.lastVpn = NetExtras.vpn.active
            panel.relayout()
        }
    }
    // An odd number of tiles leaves a place beside the last: Block all network
    // takes it. With an even number it has a row of its own, with more words
    readonly property int tileCount: 4 + (Cast.castingOn ? 1 : 0) + (NetExtras.present ? 1 : 0) + (btTile ? 1 : 0) + (hotspotTile ? 1 : 0) + pluginTileIds.length
    readonly property bool canBlock: Security.status.level !== undefined
    readonly property bool hotspotFace: NetExtras.present && NetExtras.hotspot.on === true
    function toggleHotspot() {
        const h = NetExtras.hotspot
        if (h.on === true) NetExtras.hotspotOff()
        else if (h.canStart !== false) NetExtras.hotspotOn()
        else Shell.openSettingsPage("network/hotspot")
    }
    function hotspotWhy(why) {
        // (short: the tile has room for about twenty letters; Control Panel says it in full)
        return why === "no-wifi" ? qsTr("No Wi-Fi card")
             : why === "no-ap" ? qsTr("Card can’t do it")
             : why === "offline" ? qsTr("Not online")
             : why === "only-wifi" ? qsTr("No other connection") : qsTr("Can’t start now")
    }
    function bytes(b) {
        return b >= 1e9 ? qsTr("%1 GB").arg((b / 1e9).toFixed(1)) : b >= 1e6 ? qsTr("%1 MB").arg(Math.round(b / 1e6)) : qsTr("%1 KB").arg(Math.max(1, Math.round(b / 1e3)))
    }

    component Tile: Rectangle {
        id: tile
        property string label
        property string sub
        property bool on: false
        property bool danger: false
        property bool fill: false        // the whole tile takes the colour while on
        property bool available: true
        property bool split: false       // the sign is a switch of its own, the name opens more
        property bool more: split        // the arrow: there's something behind it
        // A line icon (24-unit SVG path), as on the canvas boards
        property string icon: ""
        signal clicked()                 // the sign, or the whole tile
        signal opened()                  // the name, when split
        width: (col.width - 8) / 2; height: 50
        radius: panel.t.popRadius > 0 ? 12 : 0
        readonly property bool full: fill && on
        readonly property color onBg: danger ? panel.t.danger : panel.t.accent
        readonly property color inkOn: Qt.color(danger && !panel.mono ? "#FFFFFF" : String(panel.t.onAccent))
        readonly property color ink: full ? inkOn : panel.t.text
        function wash(hot) { return panel.glass ? Qt.rgba(1, 1, 1, hot ? 0.16 : 0.09) : Qt.alpha(panel.t.text, hot ? 0.1 : 0.05) }
        color: full ? onBg : wash(!split && nameMouse.containsMouse)
        border.width: panel.mono && !full ? 1 : 0
        border.color: panel.t.text
        opacity: available ? 1 : 0.6
        Accessible.ignored: true
        // The name's half lights up by itself
        Rectangle {
            visible: tile.split && nameMouse.containsMouse
            x: 46; width: parent.width - x; height: parent.height
            topRightRadius: tile.radius; bottomRightRadius: tile.radius
            color: panel.t.hover
        }
        Rectangle {
            id: sign
            x: 8; anchors.verticalCenter: parent.verticalCenter
            width: 34; height: 34
            radius: panel.t.popRadius > 0 ? 17 : 0
            color: tile.full ? Qt.alpha(tile.inkOn, 0.2) : tile.on ? tile.onBg : tile.wash(signMouse.containsMouse)
            border.width: panel.t.popRadius > 0 ? 0 : 1
            border.color: panel.mono ? (tile.full ? panel.t.onAccent : panel.t.text) : panel.t.sBorder
            Behavior on color { ColorAnimation { duration: Theme.durFast } }
            // While on, the pointer shows as a ring
            Rectangle {
                visible: tile.split && tile.on && signMouse.containsMouse
                anchors.fill: parent; anchors.margins: -2
                radius: parent.radius > 0 ? width / 2 : 0
                color: "transparent"; border.width: 2; border.color: Qt.alpha(tile.onBg, 0.45)
            }
            PathIcon {
                anchors.centerIn: parent
                size: 18; lineWidth: 2.1
                color: tile.on ? tile.inkOn : panel.t.text
                path: tile.icon
            }
        }
        Column {
            x: 50; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - (tile.more ? 22 : 6)
            spacing: 1
            Text { width: parent.width; elide: Text.ElideRight; text: tile.label; color: tile.ink
                   font.family: panel.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            Text { width: parent.width; elide: Text.ElideRight; text: tile.sub
                   color: tile.full ? Qt.alpha(tile.inkOn, 0.9) : tile.danger && tile.on ? panel.t.danger : panel.t.muted
                   font.family: panel.t.font; font.pixelSize: Theme.fs(11) }
        }
        PathIcon {
            visible: tile.more
            anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
            size: 12; lineWidth: 2.4; color: panel.t.muted; path: "M9 5l7 7-7 7"
        }
        MouseArea {
            id: nameMouse
            anchors.fill: parent
            hoverEnabled: true
            onClicked: tile.split ? tile.opened() : tile.clicked()
            Accessible.role: Accessible.Button
            Accessible.name: tile.label + ", " + tile.sub
            Accessible.checkable: !tile.split && !tile.more
            Accessible.checked: tile.on && Accessible.checkable
            Accessible.onPressAction: clicked(null)
        }
        MouseArea {
            id: signMouse
            visible: tile.split
            width: 46; height: parent.height
            hoverEnabled: true
            onClicked: tile.clicked()
            Accessible.role: Accessible.CheckBox
            Accessible.name: tile.label
            Accessible.checked: tile.on
            Accessible.onPressAction: clicked(null)
        }
        // The sign of a split tile is a switch of its own: what a click does
        HoverTip { target: signMouse; hovered: signMouse.containsMouse; text: tile.on ? qsTr("Turn off %1").arg(tile.label) : qsTr("Turn on %1").arg(tile.label) }
    }

    component BlockTile: Tile {
        label: qsTr("Block all network")
        icon: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M5.7 5.7l12.6 12.6"
        on: Security.offline
        danger: true; fill: true
        onClicked: Security.setOffline(!Security.offline)
    }

    // Signal strength, 0 to 4 bars
    component Bars: Row {
        id: bars
        property int n: 0
        property color lit: panel.t.text
        spacing: 2
        height: 13
        Repeater {
            model: 4
            delegate: Rectangle {
                required property int index
                anchors.bottom: parent.bottom
                width: 3; height: 4 + index * 3
                radius: panel.t.popRadius > 0 ? 1 : 0
                color: index < bars.n ? bars.lit : Qt.alpha(panel.t.text, 0.22)
            }
        }
    }

    component Row30: Rectangle {
        id: row
        property bool here: false
        signal clicked()
        width: col.width; height: 30
        radius: panel.t.popRadius > 0 ? 7 : 0
        color: here ? panel.hereBg : rowMouse.containsMouse ? panel.t.hover : "transparent"
        MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; onClicked: row.clicked() }
    }

    component Header: Text {
        color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
    }

    component Link: Text {
        id: link
        signal clicked()
        leftPadding: 8
        height: 26; verticalAlignment: Text.AlignVCenter
        color: panel.linkInk
        font.family: panel.t.font; font.pixelSize: Theme.fs(12)
        font.underline: panel.plainLinks || linkMouse.containsMouse
        Accessible.role: Accessible.Link
        Accessible.name: text
        MouseArea { id: linkMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: link.clicked() }
    }

    // A page behind a tile: the way back, its name, its switch, what's in it
    // (scrolling when there's more than fits) and the link to Control Panel
    component Page: Item {
        id: page
        property string name
        property string title
        property bool hasSwitch: true
        property bool on: false
        property string note: ""          // said in the middle when there's nothing to list
        property string problem: ""
        property string link: ""
        property alias rows: body.data
        signal switched()
        signal linked()
        visible: panel.face === name
        x: 14; y: 14
        width: col.width; height: panel.height - 28
        Rectangle {
            id: back
            width: 30; height: 30; radius: panel.t.popRadius > 0 ? 15 : 0
            color: backMouse.containsMouse ? panel.t.hover : "transparent"
            PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2.2; color: panel.t.text; path: "M15 5l-7 7 7 7" }
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Back")
            Accessible.onPressAction: panel.face = ""
            MouseArea { id: backMouse; anchors.fill: parent; hoverEnabled: true; onClicked: panel.face = "" }
            HoverTip { target: back; hovered: backMouse.containsMouse; text: qsTr("Back") }
        }
        Text {
            anchors.left: back.right; anchors.leftMargin: 6; anchors.verticalCenter: back.verticalCenter
            anchors.right: parent.right; anchors.rightMargin: 52
            elide: Text.ElideRight
            text: page.title; color: panel.t.text
            font.family: panel.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
        }
        Toggle {
            visible: page.hasSwitch
            anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: back.verticalCenter
            name: page.title; checked: page.on
            onToggled: page.switched()
        }
        Rectangle { y: 38; width: parent.width; height: 1; color: panel.t.divider }
        Flickable {
            id: list
            y: 47; width: parent.width; height: foot.y - y - 6
            contentWidth: width; contentHeight: body.implicitHeight
            interactive: contentHeight > height
            boundsBehavior: Flickable.StopAtBounds
            clip: interactive
            Column { id: body; width: list.width; spacing: 2 }
        }
        ScrollBar { flickable: list; anchors.right: parent.right; anchors.rightMargin: -11; y: list.y; height: list.height }
        Text {
            visible: page.note !== ""
            anchors.centerIn: list
            width: list.width - 40; wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            text: page.note
            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(13)
        }
        Link {
            id: foot
            anchors.bottom: parent.bottom
            width: parent.width; elide: Text.ElideRight
            text: page.problem !== "" ? page.problem : page.link
            color: page.problem !== "" ? panel.t.danger : panel.linkInk
            onClicked: page.linked()
        }
    }

    component Slider: Item {
        id: slider
        property int value: 0
        signal moved(int value)
        height: 22
        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: parent.width; height: 4; radius: 2; color: panel.t.tOff; border.width: panel.t.tOffBorder === "transparent" ? 0 : 1; border.color: panel.t.tOffBorder }
        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: Math.max(4, parent.width * slider.value / 100); height: 4; radius: 2; color: panel.glass ? "#FFFFFF" : panel.t.accent }
        Rectangle { x: (parent.width - 16) * slider.value / 100; anchors.verticalCenter: parent.verticalCenter; width: 16; height: 16; radius: panel.t.popRadius > 0 ? 8 : 0; color: "#FFFFFF"; border.width: 1; border.color: panel.t.sBorder }
        Accessible.role: Accessible.Slider
        MouseArea {
            id: slideMouse
            anchors.fill: parent
            hoverEnabled: true
            function set(mx) { slider.moved(Math.round(Math.max(0, Math.min(1, mx / width)) * 100)) }
            onPressed: (e) => set(e.x)
            onPositionChanged: (e) => { if (pressed) set(e.x) }
        }
        // Its name (the screen reader's): Volume, Brightness
        HoverTip { target: slider; hovered: slideMouse.containsMouse && !slideMouse.pressed; text: slider.Accessible.name }
        Keys.onLeftPressed: slider.moved(Math.max(0, slider.value - 5))
        Keys.onRightPressed: slider.moved(Math.min(100, slider.value + 5))
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        contentWidth: width
        contentHeight: panel.tilesH + 28
        visible: panel.face === ""
        interactive: contentHeight > height
        boundsBehavior: Flickable.StopAtBounds
        clip: interactive
    Column {
        id: col
        x: 14; y: 14
        width: panel.width - 28
        spacing: 12
        onImplicitHeightChanged: if (panel.face === "" && implicitHeight > 0) panel.tilesH = implicitHeight

        Grid {
            columns: 2; columnSpacing: 8; rowSpacing: 8
            Tile {
                label: Network.wifiPresent ? qsTr("Wi-Fi") : qsTr("Network")
                icon: Network.wifiPresent ? "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01"
                                          : "M4 8h16v9H4z M8 17v-3 M12 17v-3 M16 17v-3 M9 8V5.5h6V8"
                on: Network.wifiPresent ? Network.powered : Network.wired.connected === true
                sub: !Network.wifiPresent ? (Network.wired.connected ? qsTr("Wired") : qsTr("No cable"))
                   : !Network.powered ? (Network.busy || qsTr("Off"))
                   : Network.current.name ? Network.current.name
                   : panel.hotspotFace ? qsTr("Used by the hotspot")
                   : Network.state === "connecting" ? qsTr("Joining…") : qsTr("Not connected")
                split: Network.wifiPresent
                more: true
                // Off by the computer's own key (a hard block): its page opens, which
                // says what to do ("Press Fn+F3…"), and the switch still lifts what it
                // can (the laptop's own switch can be what holds the card). Turning on
                // that gives up opens the page too, with what went wrong
                onClicked: {
                    if (!Network.wifiPresent) { panel.face = "net"; return }
                    if (!Network.powered && Network.blocked === "hard") panel.face = "net"
                    panel.wifiAsked = !Network.powered
                    Network.setPowered(!Network.powered)
                }
                onOpened: panel.face = "net"
            }
            // Zirah's VPN: the sign turns on the one in use (or used last);
            // the name opens the list, or Control Panel while there's none yet
            Tile {
                visible: NetExtras.present
                readonly property string st: NetExtras.busy === "vpn-connect" && !panel.vpnActive ? "connecting" : panel.vpnState
                label: qsTr("VPN")
                icon: panel.vpnIcon
                // Red while the kill switch holds everything back
                on: panel.vpnActive || st === "blocked" || NetExtras.vpn.blocked === true
                danger: !panel.vpnActive && (st === "blocked" || NetExtras.vpn.blocked === true)
                sub: panel.vpnList.length === 0 ? qsTr("None yet")
                   : st === "on" ? (panel.vpnTarget ? panel.vpnTarget.name : qsTr("On"))
                   : st === "connecting" ? qsTr("Connecting…")
                   : st === "signin" ? qsTr("Waiting for you to sign in")
                   : st === "trying" ? qsTr("Trying again…")
                   : danger ? qsTr("Internet blocked")
                   : st === "failed" ? qsTr("Didn’t connect")
                   : qsTr("Off")
                Accessible.description: panel.vpnTarget ? panel.vpnTarget.name : ""
                split: panel.vpnList.length > 0
                more: true
                onClicked: panel.toggleVpn()
                onOpened: panel.face = "vpn"
            }
            Tile {
                label: qsTr("Bluetooth")
                icon: "M7 7l10 10-5 4V3l5 4L7 17"
                visible: panel.btTile
                available: Bluetooth.present
                on: Bluetooth.present && Bluetooth.powered
                sub: !Bluetooth.present || !Bluetooth.powered ? qsTr("Off") : panel.buds.name ? budsText(panel.buds.family || panel.buds.name, panel.buds.lowest)
                     : panel.connectedBt ? panel.connectedBt.name : qsTr("On")
                // (a long name is cut at its end: the battery goes first then, so it's always there)
                function budsText(whole, level) { const name = whole.replace("Galaxy ", ""); return !(level >= 0) ? name : name.length > 8 ? Say.digits(level + "%") + " · " + name : name + " · " + Say.digits(level + "%") }
                split: true
                onClicked: if (Bluetooth.present) Bluetooth.setPowered(!Bluetooth.powered)
                onOpened: panel.face = "bt"
            }
            // The hotspot: how many devices joined; dimmed with the reason
            // when it can't start
            Tile {
                visible: panel.hotspotTile
                readonly property var h: NetExtras.hotspot
                readonly property int n: (h.devices || []).length
                label: qsTr("Hotspot")
                icon: panel.hotspotIcon
                on: h.on === true
                available: h.on === true || h.canStart !== false
                sub: NetExtras.busy === "hotspot-on" ? qsTr("Starting…")
                   : NetExtras.busy === "hotspot-off" ? qsTr("Turning off…")
                   : h.on === true ? (n === 0 ? qsTr("No devices yet") : n === 1 ? qsTr("1 device") : qsTr("%1 devices").arg(n))
                   : h.canStart === false ? panel.hotspotWhy(h.why)
                   : qsTr("Off")
                split: true
                onClicked: panel.toggleHotspot()
                onOpened: panel.face = "hotspot"
            }
            Tile {
                label: qsTr("Do Not Disturb")
                icon: "M20 14.5A8 8 0 0 1 9.5 4a8 8 0 1 0 10.5 10.5z"
                on: Notifications.doNotDisturb
                // On by itself (the schedule, sharing the screen…) shows too
                sub: on ? qsTr("Banners wait")
                   : Notifications.quietReason === "schedule" ? qsTr("Until %1").arg(Say.digits(Notifications.settings.to))
                   : Notifications.quietReason === "game" ? qsTr("While you play")
                   : Notifications.quiet ? qsTr("On by itself") : qsTr("Off")
                onClicked: Notifications.doNotDisturb = !Notifications.doNotDisturb
            }
            // Warmer colours in the evening (wlsunset)
            Tile {
                label: qsTr("Night light")
                icon: "M12 3v2 M12 19v2 M5 12H3 M21 12h-2 M12 8a4 4 0 1 0 0 8a4 4 0 1 0 0-8z"
                on: Shell.nightLight
                sub: on ? qsTr("On") : qsTr("Off")
                onClicked: Shell.nightLight = !Shell.nightLight
            }
            // Nearby Share: who may send you files. A click switches between
            // off and devices you know; everyone (10 minutes, with a code) is
            // chosen in Nearby Share itself, where the code shows
            Tile {
                readonly property var st: Nearby.status
                readonly property string mode: st.mode || "known"
                label: qsTr("Nearby Share")
                icon: "M4 9h13 M14 5.5L17.5 9 14 12.5 M20 15H7 M10 11.5L6.5 15l3.5 3.5"
                on: mode !== "off" && st.listening === true
                sub: mode === "off" ? qsTr("Off")
                   : mode === "everyone" ? qsTr("Everyone · %1 min").arg(Math.max(1, Math.ceil(((st.everyoneUntil || 0) - Date.now() / 1000) / 60)))
                   : st.listening ? qsTr("Devices you know")
                   : (st.network && st.network.id && !st.network.trusted) ? qsTr("Shut on this network") : qsTr("Devices you know")
                onClicked: Nearby.setMode(mode === "off" ? "known" : "off")
            }
            // Cast: opens the Cast panel (what to show, which TV); rose while casting.
            // Not there while casting is off (Control Panel › Casting)
            Tile {
                visible: Cast.castingOn
                readonly property var live: Cast.sessions.filter(s => s.phase !== "ended" && s.phase !== "not-proven")
                label: qsTr("Cast")
                icon: "M3 5h18v12H3z M8 21h8 M12 17v4 M10 8.5l5 2.5-5 2.5z"   // Zirah's own (TV and play), not Google's Cast symbol
                on: live.length > 0
                more: true
                sub: live.length > 1 ? qsTr("%n screens", "", live.length) : live.length === 1 ? live[0].screenName : qsTr("Show on a TV")
                onClicked: Shell.togglePanel("cast")
            }
            // A plugin's tile: its symbol and words, and which plugin it is; a click
            // goes to the plugin as just that (plugins.h)
            Repeater {
                model: panel.pluginTileIds
                delegate: Tile {
                    required property string modelData
                    readonly property var p: Plugins.tiles.find(t => t.id === modelData) || null
                    label: p ? "\u2068" + p.text + "\u2069" : qsTr("A plugin")
                    icon: BarItems.symbolPath(p ? p.symbol : "puzzle")
                    on: p !== null && p.on
                    available: p !== null
                    sub: p ? "\u2068" + (p.sub !== "" ? p.sub : p.from) + "\u2069" : qsTr("Not running")
                    Accessible.description: p ? qsTr("From %1, a plugin").arg(p.from) : ""
                    onClicked: if (p) Plugins.clickTile(p.id)
                }
            }
            BlockTile {
                visible: panel.canBlock && panel.tileCount % 2 === 1
                sub: on ? qsTr("Internet blocked") : qsTr("Off")
            }
        }
        // Everything offline, even apps you allowed (Zirah's security
        // service): red while on
        BlockTile {
            visible: panel.canBlock && panel.tileCount % 2 === 0
            width: col.width
            sub: on ? qsTr("Everything is offline, even apps you allowed") : qsTr("Takes this computer offline, even apps you allowed")
        }

        // Sound: the volume of the output in use, and where sound plays
        Item {
            visible: Audio.present
            width: parent.width; height: 20
            Header { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Sound") }
            Link { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; rightPadding: 4; text: qsTr("Sound settings…"); onClicked: Shell.openSettingsPage("sound") }
        }
        Row {
            visible: Audio.present
            width: parent.width
            spacing: 10
            readonly property var out: Audio.output
            readonly property bool muted: out.muted === true
            PathIcon {
                id: muteIcon
                anchors.verticalCenter: parent.verticalCenter
                size: 17
                color: parent.muted ? panel.t.danger : panel.t.text
                path: parent.muted ? "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M16 9.5l5 5 M21 9.5l-5 5" : "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M16 9a4 4 0 0 1 0 6"
                Accessible.role: Accessible.Button
                Accessible.name: parent.muted ? qsTr("Unmute") : qsTr("Mute")
                MouseArea { id: muteMouse; anchors.fill: parent; anchors.margins: -5; hoverEnabled: true; onClicked: Audio.setMuted(Audio.output.id, !Audio.output.muted) }
                HoverTip { target: muteIcon; hovered: muteMouse.containsMouse; text: muteIcon.parent.muted ? qsTr("Unmute") : qsTr("Mute") }
            }
            Slider {
                width: parent.width - 37 - panel.percentW
                anchors.verticalCenter: parent.verticalCenter
                value: Math.min(100, parent.out.volume || 0)
                Accessible.name: qsTr("Volume")
                onMoved: (v) => Audio.setVolume(Audio.output.id, v)
            }
            Text { width: panel.percentW; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight
                   text: parent.muted ? qsTr("Off") : Say.digits((parent.out.volume || 0) + "%")
                   color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12) }
        }
        // On the earbuds: said by name, as they're what you hear
        Row {
            visible: Audio.present && Audio.outputs.length < 2 && Audio.output.kind === "bluetooth"
            spacing: 8; leftPadding: 1
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; color: panel.t.muted; path: panel.buds.shape === "headset" ? EarbudArt.icons.headphones : EarbudArt.icons.buds }
            Text { anchors.verticalCenter: parent.verticalCenter; width: Math.min(implicitWidth, col.width - 30); elide: Text.ElideRight; textFormat: Text.PlainText
                   text: qsTr("Plays on %1").arg(Audio.output.desc || ""); color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5) }
        }
        // (only when there's a choice)
        Column {
            visible: Audio.present && Audio.outputs.length > 1
            width: parent.width
            spacing: 2
            Repeater {
                model: Audio.outputs.slice(0, 3)
                delegate: Row30 {
                    required property var modelData
                    here: modelData.current === true
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.desc
                    Accessible.checked: here
                    onClicked: Audio.setDefault(modelData.id)
                    PathIcon {
                        x: 8; anchors.verticalCenter: parent.verticalCenter
                        size: 15; color: panel.t.text
                        path: modelData.kind === "bluetooth" && modelData.address && modelData.address === panel.buds.address && panel.buds.shape !== "headset" ? EarbudArt.icons.buds
                            : modelData.kind === "headphones" || modelData.kind === "bluetooth" ? "M4 15v-3a8 8 0 0 1 16 0v3 M4 15h3v5H4z M17 15h3v5h-3z"
                            : modelData.kind === "hdmi" ? "M3 4h18v12H3z M8 20h8 M12 16v4"
                            : modelData.kind === "usb" ? "M12 3v14 M9 6l3-3 3 3 M7 11v2l5 3 M17 9v3l-5 3 M10 19a2 2 0 1 0 4 0 2 2 0 1 0-4 0"
                            : "M4 9.5h3.5L12 5.6v12.8L7.5 14.5H4z M16 9a4 4 0 0 1 0 6"
                    }
                    Text {
                        x: 33; width: parent.width - 41 - kindTag.implicitWidth - 8
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideRight
                        text: modelData.desc
                        color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5)
                        font.weight: parent.here ? Font.DemiBold : Font.Normal
                    }
                    Text {
                        id: kindTag
                        anchors.right: parent.right; anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        text: modelData.kind === "bluetooth" ? qsTr("Bluetooth") : modelData.kind === "hdmi" ? qsTr("HDMI") : modelData.kind === "usb" ? qsTr("USB") : ""
                        color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
            }
        }

        // Brightness, where the screen has a backlight
        Row {
            visible: Shell.brightness.present === true
            width: parent.width
            spacing: 10
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 17; color: panel.t.text
                       path: "M12 8a4 4 0 1 0 0 8 4 4 0 1 0 0-8 M12 2v2 M12 20v2 M4.9 4.9l1.4 1.4 M17.7 17.7l1.4 1.4 M2 12h2 M20 12h2 M4.9 19.1l1.4-1.4 M17.7 6.3l1.4-1.4" }
            Slider {
                width: parent.width - 37 - panel.percentW
                anchors.verticalCenter: parent.verticalCenter
                value: Shell.brightness.percent || 0
                Accessible.name: qsTr("Brightness")
                onMoved: (v) => Shell.setBrightness(v)
            }
            Text { width: panel.percentW; anchors.verticalCenter: parent.verticalCenter; horizontalAlignment: Text.AlignRight
                   text: Say.digits((Shell.brightness.percent || 0) + "%"); color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12) }
        }

        Rectangle { width: parent.width; height: 1; color: panel.t.divider }

        // The look has its own panel
        Row30 {
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Look")
            onClicked: Shell.togglePanel("look")
            PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; size: 15; color: panel.t.text
                       path: "M12 3a9 9 0 1 0 0 18c1 0 1.5-.7 1.5-1.5 0-.4-.2-.8-.4-1.1-.3-.3-.4-.7-.4-1.1 0-.8.7-1.5 1.5-1.5H16a5 5 0 0 0 5-5c0-4.4-4-8-9-8z M7.5 11h.01 M10.5 7.5h.01 M15 8h.01" }
            Text { x: 33; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Look")
                   color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5) }
            Text { anchors.right: chevron.left; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                   text: Theme.displayName(Shell.themeName, Shell.dark); color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5) }
            PathIcon { id: chevron; anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                       size: 13; color: panel.t.muted; path: "M9 5l7 7-7 7" }
        }

        // Lock, log out, restart and shut down are in the power menu (the top
        // bar's last button)
        Text {
            width: parent.width
            text: Shell.fullName + " · " + Shell.version + "\n" + qsTr("Graphics: ") + Shell.gpuName + (Shell.gpuAccelerated ? qsTr(" (accelerated)") : qsTr(" (software rendering)"))
            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11)
            wrapMode: Text.Wrap
        }
    }
    }

    // ---- the pages ----
    // The networks nearby, the one you're on first; the cable, when it's in
    Page {
        name: "net"
        title: Network.wifiPresent ? qsTr("Wi-Fi") : qsTr("Network")
        hasSwitch: Network.wifiPresent
        on: Network.powered
        onSwitched: Network.setPowered(!Network.powered)
        // Off: a card being restarted, or the computer's own key to press (Fn+F3), says so
        note: !Network.wifiPresent ? "" : !Network.powered ? (Network.busy || Network.blockedWords || qsTr("Wi-Fi is off"))
            : Network.networks.length > 0 ? "" : panel.hotspotFace ? qsTr("Used by the hotspot")
            : Network.scanning ? qsTr("Looking for networks…") : qsTr("No networks nearby")
        problem: Network.error
        link: qsTr("Network settings…")
        onLinked: { Network.clearError(); Shell.openSettingsPage("network") }
        rows: [
            Item {
                visible: !Network.wifiPresent || Network.wired.connected === true
                width: col.width; height: 46
                Rectangle { x: 12; anchors.verticalCenter: parent.verticalCenter; width: 8; height: 8; radius: 4
                            color: Network.wired.connected ? panel.t.okDot : panel.t.warnDot }
                Column {
                    x: 36; width: parent.width - 44
                    anchors.verticalCenter: parent.verticalCenter
                    Text { width: parent.width; elide: Text.ElideRight
                           text: Network.wired.connected ? qsTr("Wired network") : qsTr("No network")
                           color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                    Text { width: parent.width; elide: Text.ElideRight
                           text: Network.wired.connected ? qsTr("Connected · %1").arg(Network.wired.address || Network.wired.iface || "")
                                                         : qsTr("Plug in a cable to connect")
                           color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11) }
                }
            },
            Repeater {
                model: Network.wifiPresent && Network.powered ? Network.networks.length : 0
                delegate: Row30 {
                    required property int index
                    height: 34
                    readonly property var net: index < Network.networks.length ? Network.networks[index] : null
                    here: net !== null && net.connected === true
                    Accessible.role: Accessible.Button
                    Accessible.name: net ? net.name + (tag.text ? ", " + tag.text : "") : ""
                    onClicked: if (net) { if (net.connected) Shell.openSettingsPage("network"); else Network.join(net.path) }
                    Bars { x: 8; anchors.verticalCenter: parent.verticalCenter; n: parent.net ? parent.net.bars : 0 }
                    Text {
                        x: 36; width: parent.width - 44 - tag.implicitWidth - 8
                        anchors.verticalCenter: parent.verticalCenter
                        elide: Text.ElideRight
                        text: parent.net ? parent.net.name : ""
                        color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13)
                        font.weight: parent.here ? Font.DemiBold : Font.Normal
                    }
                    Text {
                        id: tag
                        anchors.right: parent.right; anchors.rightMargin: 8
                        anchors.verticalCenter: parent.verticalCenter
                        readonly property var n: parent.net
                        text: !n ? "" : Network.joining === n.path ? qsTr("Joining…") : n.connected ? qsTr("Connected")
                            : n.known ? qsTr("Saved") : n.type === "open" ? qsTr("Open", "a Wi-Fi network: anyone may join, no password") : ""
                        color: n && n.type === "open" && !n.connected && !n.known ? panel.t.danger : panel.t.muted
                        font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
        ]
    }

    // The Bluetooth devices paired: a click connects one, or lets it go
    Page {
        id: btPage
        name: "bt"
        title: qsTr("Bluetooth")
        on: Bluetooth.present && Bluetooth.powered
        onSwitched: if (Bluetooth.present) Bluetooth.setPowered(!Bluetooth.powered)
        note: !on ? qsTr("Bluetooth is off") : Bluetooth.devices.length === 0 ? qsTr("No devices yet") : ""
        problem: Bluetooth.powered ? Bluetooth.error : ""
        link: !panel.buds.name ? qsTr("Bluetooth settings…") : panel.buds.brand === "apple" ? qsTr("AirPods settings…") : panel.buds.brand === "samsung" ? qsTr("Galaxy Buds settings…") : qsTr("Headphone settings…")
        onLinked: { Bluetooth.clearError(); Shell.openSettingsPage(panel.buds.name ? "bluetooth/" + panel.buds.address : "bluetooth") }
        // The earbuds on top: batteries, noise control (EarbudsFace.qml); the other devices under them
        readonly property var others: Bluetooth.devices.filter((d) => !panel.buds.name || d.address !== panel.buds.address)
        readonly property real frameH: 47 + 6 + Math.round(34 * Math.max(1, Theme.textScale)) + others.length * 36
        rows: [EarbudsFace {
            id: budsFace
            visible: btPage.on && !!panel.buds.name
            width: btPage.width
            buds: panel.buds
            lined: btPage.others.length > 0
        }, Repeater {
            model: Bluetooth.present && Bluetooth.powered ? btPage.others.length : 0
            delegate: Row30 {
                required property int index
                height: 34
                readonly property var dev: index < btPage.others.length ? btPage.others[index] : null
                readonly property bool busy: dev !== null && Bluetooth.busy === dev.path
                here: dev !== null && dev.connected === true
                Accessible.role: Accessible.Button
                Accessible.name: dev ? dev.name + (btTag.text ? ", " + btTag.text : "") : ""
                onClicked: if (dev && !busy) { if (dev.connected) Bluetooth.disconnectDevice(dev.path); else Bluetooth.connectDevice(dev.path) }
                PathIcon {
                    x: 8; anchors.verticalCenter: parent.verticalCenter
                    size: 16; color: panel.t.text
                    path: panel.btIcons[parent.dev ? parent.dev.kind : ""] || panel.btIcons.device
                }
                Text {
                    x: 36; width: parent.width - 44 - btTag.implicitWidth - 8
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    text: parent.dev ? parent.dev.name : ""
                    color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13)
                    font.weight: parent.here ? Font.DemiBold : Font.Normal
                }
                Text {
                    id: btTag
                    anchors.right: parent.right; anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    readonly property var d: parent.dev
                    text: !d ? "" : parent.busy ? (d.connected ? qsTr("Disconnecting…") : qsTr("Connecting…"))
                        : d.connected ? (d.battery >= 0 ? Say.digits(d.battery + "%") + " · " : "") + qsTr("Connected") : ""
                    color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }]
    }

    // The VPNs: a click connects one, or disconnects the one in use
    Page {
        name: "vpn"
        title: qsTr("VPN")
        hasSwitch: panel.vpnList.length > 0
        on: panel.vpnActive
        onSwitched: panel.toggleVpn()
        note: panel.vpnList.length === 0 ? qsTr("None yet") : ""
        problem: NetExtras.error !== "" ? NetExtras.error : panel.vpnState === "failed" ? (NetExtras.vpn.error || "") : ""
        link: qsTr("VPN settings…")
        onLinked: { NetExtras.clearError(); Shell.openSettingsPage("network/vpn") }
        rows: Repeater {
            model: panel.vpnList.length
            delegate: Row30 {
                required property int index
                height: 34
                readonly property var vpn: index < panel.vpnList.length ? panel.vpnList[index] : null
                readonly property bool active: vpn !== null && vpn.id === NetExtras.vpn.active && panel.vpnActive
                here: active
                Accessible.role: Accessible.Button
                Accessible.name: vpn ? vpn.name + ", " + vpnTag.text : ""
                onClicked: if (vpn) { if (active) NetExtras.disconnectVpn(); else NetExtras.connectVpn(vpn.id) }
                PathIcon {
                    x: 8; anchors.verticalCenter: parent.verticalCenter
                    size: 15; color: panel.t.text
                    lineWidth: parent.active && panel.vpnState === "on" ? 2.4 : 1.8
                    path: parent.active && panel.vpnState === "on" ? "M5 12.5l4.5 4.5L19 7.5" : panel.vpnIcon
                }
                Text {
                    x: 36; width: parent.width - 44 - vpnTag.implicitWidth - 8
                    anchors.verticalCenter: parent.verticalCenter
                    elide: Text.ElideRight
                    text: parent.vpn ? parent.vpn.name : ""
                    color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(13)
                    font.weight: parent.here ? Font.DemiBold : Font.Normal
                }
                Text {
                    id: vpnTag
                    anchors.right: parent.right; anchors.rightMargin: 8
                    anchors.verticalCenter: parent.verticalCenter
                    readonly property var v: parent.vpn
                    readonly property bool failed: v !== null && v.id === NetExtras.vpn.active && panel.vpnState === "failed"
                    text: !v ? "" : parent.active ? (panel.vpnState === "on" ? qsTr("Connected") : panel.vpnState === "signin" ? qsTr("Signing in…")
                                                     : panel.vpnState === "trying" ? qsTr("Trying again…") : qsTr("Connecting…"))
                        : failed ? qsTr("Didn’t connect")
                        : v.places > 1 && v.placeName ? v.placeName : panel.vpnKind(v)
                    color: failed ? panel.t.danger : panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
    }

    // The hotspot: the code phones scan, the password, the band and what it
    // shares, who joined
    Page {
        name: "hotspot"
        title: panel.hotspotFace && NetExtras.hotspot.ssid ? qsTr("Hotspot · %1").arg(NetExtras.hotspot.ssid) : qsTr("Hotspot")
        on: panel.hotspotFace
        onSwitched: panel.toggleHotspot()
        note: panel.hotspotFace ? "" : NetExtras.busy === "hotspot-on" ? qsTr("Starting…")
            : NetExtras.hotspot.canStart === false ? panel.hotspotWhy(NetExtras.hotspot.why) : qsTr("The hotspot is off")
        problem: NetExtras.hotspot.error || NetExtras.error || ""
        link: qsTr("Hotspot settings…")
        onLinked: { NetExtras.clearError(); Shell.openSettingsPage("network/hotspot") }
        rows: Column {
            id: hotFace
            visible: panel.hotspotFace
            width: col.width
            spacing: 8
            readonly property var h: NetExtras.hotspot
            readonly property var devices: h.devices || []
            Row {
                id: hotTop
                x: 8
                width: parent.width - 16
                spacing: 14
                // Black on white in every theme: scanners need it
                Rectangle {
                    width: 132; height: 132
                    color: "#FFFFFF"
                    radius: panel.t.popRadius > 0 ? 4 : 0
                    border.width: panel.mono || panel.t.style === "gray" || panel.t.style === "unix" ? 1 : 0
                    border.color: "#000000"
                    QrCode {
                        anchors.fill: parent; anchors.margins: 6
                        // (re-read whenever the hotspot changes: name or password)
                        text: hotFace.visible && hotFace.h.password !== undefined ? NetExtras.joinCode() : ""
                        dark: "#000000"; light: "#FFFFFF"; quiet: 0
                        Accessible.role: Accessible.Graphic
                        Accessible.name: qsTr("Code to scan to join the hotspot")
                    }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 132 - 14
                    spacing: 3
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: hotFace.h.password || ""
                        color: panel.t.text; font.family: panel.t.monoFont || "JetBrains Mono"; font.pixelSize: Theme.fs(12.5)
                        Accessible.name: qsTr("Password: %1").arg(text)
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 4; elide: Text.ElideRight
                        text: qsTr("%1 GHz").arg(hotFace.h.band || "2.4")
                              + (hotFace.h.uplink && hotFace.h.uplink.name ? qsTr(" · sharing %1").arg(hotFace.h.uplink.name) : "")
                              + ((hotFace.h.shared || 0) > 0 ? qsTr(" · %1 so far").arg(panel.bytes(hotFace.h.shared)) : "")
                        color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
            // Who joined
            Column {
                width: parent.width
                spacing: 2
                Repeater {
                    model: hotFace.devices
                    delegate: Row30 {
                        required property var modelData
                        height: 34
                        readonly property string name: (modelData.name || "").replace(/-/g, " ")
                        // A random ("private") hardware address has the locally administered bit set
                        readonly property bool privateMac: (parseInt((modelData.mac || "00").substr(0, 2), 16) & 2) === 2
                        readonly property real age: Date.now() / 1000 - (modelData.since || 0)
                        readonly property bool fresh: age >= 0 && age < 90
                        Accessible.role: Accessible.Button
                        Accessible.name: devName.text + ", " + devTag.text
                        onClicked: Shell.openSettingsPage("network/hotspot")
                        PathIcon {
                            x: 8; anchors.verticalCenter: parent.verticalCenter
                            size: 15; color: panel.t.text
                            path: /phone|pixel|galaxy|android/i.test(parent.name) ? "M8 3h8v18H8z M11.5 18h1"
                                : /ipad|tab/i.test(parent.name) ? "M5 3h14v18H5z M11.5 18h1"
                                : "M5 5h14v10H5z M2.5 18.5h19"
                        }
                        Text {
                            id: devName
                            x: 36; width: parent.width - 44 - devTag.implicitWidth - 8
                            anchors.verticalCenter: parent.verticalCenter
                            elide: Text.ElideRight
                            text: parent.name !== "" ? parent.name : parent.privateMac ? qsTr("A device with a private address") : qsTr("A device without a name")
                            color: panel.t.text; font.family: panel.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        Text {
                            id: devTag
                            anchors.right: parent.right; anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            text: modelData.blocked ? qsTr("Blocked") : parent.fresh ? qsTr("just joined") : panel.bytes(modelData.bytes || 0)
                            color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                }
            }
            Text {
                visible: hotFace.devices.length === 0
                x: 8
                width: parent.width - 16; topPadding: 6
                wrapMode: Text.Wrap
                text: qsTr("No devices yet. A phone can scan the code to join.")
                color: panel.t.muted; font.family: panel.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }
    ScrollBar { flickable: scroller; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 3; visible: panel.face === "" && needed }
}
