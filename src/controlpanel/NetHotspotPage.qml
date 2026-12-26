import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F

// Network › Hotspot (the canvas board "Hotspot"). Off: a picture of what
// would be shared and with whom, the name and password with the code phones
// scan, and what this computer can do (the card, something to share, the
// country for 5 GHz). On: the code big, who joined and what each used, and
// what was shared so far. When it can't start: why, what would fix it, and
// the honest limits (iwd's hotspot is WPA2 only, a card does one job at a
// time, 5 GHz needs the country). Run by Zirah's security service on iwd's
// own hotspot mode.
Column {
    id: hp
    property var page
    spacing: 14
    width: parent ? parent.width : 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#0891B2"
    readonly property color amber: "#D97706"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var deepInk: Paint.deep(hueColor, t, c)
    readonly property var h: NetExtras.hotspot || ({})
    readonly property var up: h.uplink || ({})
    readonly property bool on: h.on === true
    readonly property bool limited: !on && h.canStart === false
    readonly property var devices: h.devices || []
    readonly property var blockedOff: (h.blocked || []).filter((m) => !devices.some((d) => d.mac === m))
    property bool showPassword: false
    property string fixHint: ""

    function upWords() {
        if (!up.kind || up.kind === "none") return qsTr("nothing yet")
        const bits = [up.name || (up.kind === "usb" ? qsTr("a phone on USB") : up.kind === "wifi" ? qsTr("Wi-Fi") : qsTr("Wired"))]
        if (up.speed > 0) bits.push(up.speed >= 1000 ? qsTr("%1 Gb/s").arg(up.speed / 1000) : qsTr("%1 Mb/s").arg(up.speed))
        return bits.join(" · ")
    }
    function deviceIcon(d) {
        const n = (d.name || "").toLowerCase()
        if (/tablet|ipad|tab\b/.test(n)) return F.icons.tablet
        if (/phone|android|pixel|galaxy|iphone|redmi|moto/.test(n)) return F.icons.phone
        return F.icons.laptop
    }
    function deviceName(d) { return d.name ? d.name.replace(/-/g, " ").replace(/s phone$/i, "’s phone") : qsTr("Unnamed device") }

    // ---- pieces ----
    component Small: Text { color: hp.c.muted; font.family: hp.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Heading: Text { color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: hp.c.divider }
    // A check: ok (a tick), warn (a triangle) or bad (a cross), with words
    component Check: Item {
        id: ck
        property string tone: "ok"
        property string title
        property string sub
        property bool line: true
        width: parent ? parent.width : 0
        height: ckCol.implicitHeight + 16
        Line { visible: ck.line }
        Rectangle {
            y: 9
            width: 22; height: 22; radius: hp.c.square ? 0 : 11
            readonly property color tc: ck.tone === "ok" ? hp.c.ok : ck.tone === "bad" ? hp.c.bad : hp.c.warn
            color: hp.c.mono ? hp.c.bg : Paint.alpha(tc, hp.t.dark ? 0.2 : 0.14)
            border.width: hp.c.mono ? 1 : 0; border.color: hp.c.text
            PathIcon { anchors.centerIn: parent; size: 13; lineWidth: 2.8; color: hp.c.mono ? hp.c.text : parent.tc
                       path: ck.tone === "ok" ? F.icons.check : ck.tone === "bad" ? F.icons.cross : F.icons.warn }
        }
        Column {
            id: ckCol
            x: 32; y: 8
            width: parent.width - 32
            spacing: 1
            Text { width: parent.width; wrapMode: Text.Wrap; text: ck.title; color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; wrapMode: Text.Wrap; text: ck.sub; color: hp.c.muted; font.family: hp.t.font; font.pixelSize: Theme.fs(11.5) }
        }
    }

    // One of the hotspot's limits
    component Limit: Card {
        id: lim
        property string icon
        property color hue
        property string title
        property string tag
        property string tagTone: "warn"
        property string body
        width: limits.cardW; height: limits.rowH
        padding: 14
        spacing: 8
        Item {
            width: parent.width; height: Math.max(28, limTitle.implicitHeight)
            NetIconBox { width: 28; path: lim.icon; hue: lim.hue }
            Text { id: limTitle; x: 38; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 38 - limTag.width - 8; wrapMode: Text.Wrap
                   text: lim.title; color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
            NetPill { id: limTag; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: lim.tag; tone: lim.tagTone }
        }
        Small { width: parent.width; text: lim.body }
    }
    NetHead {
        page: hp.page
        crumbs: [{ label: qsTr("Network"), view: "" }]
        title: qsTr("Hotspot")
        sub: qsTr("Share this computer’s connection with your other devices over Wi-Fi.")
        PushButton { fontSize: 12.5; text: qsTr("Settings…"); onClicked: hp.page.go("hotspot-settings") }
    }

    Card {
        visible: !NetExtras.present
        width: parent.width
        padding: 16
        Heading { text: qsTr("The hotspot can’t be shown right now") }
        Small { width: parent.width; text: qsTr("Zirah’s security service runs the hotspot, and it isn’t answering. It starts with the computer; restarting usually brings it back.") }
    }

    // ================= Off, and can't start: the picture of what would be shared =================
    PageHero {
        id: offHero
        visible: NetExtras.present && !hp.on
        width: parent.width
        hue: hp.limited ? hp.amber : hp.hueColor
        padding: 18
        readonly property var ph: Paint.hue(hp.limited ? hp.amber : hp.hueColor, hp.t, hp.c)
        Row {
            width: parent.width
            spacing: 22
            // The laptop, what it's online through, its waves and the devices that would join
            Item {
                id: pic
                width: 340; height: 150
                anchors.verticalCenter: parent.verticalCenter
                readonly property color ink: hp.c.mono ? hp.c.text : hp.t.dark ? Paint.mix(hp.c.text, hp.hueColor, 0.25) : "#1E293B"
                readonly property color fill: hp.c.mono ? hp.c.bg : hp.t.dark ? Paint.mix("#18181B", hp.hueColor, 0.06) : "#FFFFFF"
                readonly property color wave: hp.c.mono ? hp.c.text : offHero.ph.mid
                readonly property color dev: hp.c.mono ? hp.c.text : Paint.alpha(pic.ink, 0.7)
                readonly property bool viaWifi: hp.up.kind === "wifi"
                readonly property bool viaCable: hp.up.kind === "wired" || hp.up.kind === "usb"
                Accessible.role: Accessible.Graphic
                Accessible.name: hp.limited ? qsTr("This computer, online through Wi-Fi only; the hotspot can’t start")
                                            : qsTr("This computer shares %1 over Wi-Fi with a phone and a tablet").arg(hp.upWords())
                Shape {
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    // The cable in
                    ShapePath {
                        strokeColor: pic.viaCable ? pic.ink : "transparent"; strokeWidth: 4; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                        PathSvg { path: "M4 100H66" }
                    }
                    ShapePath {
                        strokeColor: pic.viaCable ? pic.ink : "transparent"; strokeWidth: 2.4; fillColor: pic.viaCable ? pic.fill : "transparent"; joinStyle: ShapePath.RoundJoin
                        PathSvg { path: "M66 92h14v16H66z M80 96h6 M80 104h6" }
                    }
                    // Or the router it's on, over Wi-Fi
                    ShapePath {
                        strokeColor: pic.viaWifi ? pic.ink : "transparent"; strokeWidth: 2.4; fillColor: pic.viaWifi ? pic.fill : "transparent"; joinStyle: ShapePath.RoundJoin; capStyle: ShapePath.RoundCap
                        PathSvg { path: "M6 96h52v22H6z M16 107h.01 M26 107h.01" }
                    }
                    ShapePath {
                        strokeColor: pic.viaWifi ? pic.ink : "transparent"; strokeWidth: 2.4; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                        PathSvg { path: "M22 86a14 14 0 0 1 20 0 M14 78a26 26 0 0 1 36 0" }
                    }
                    ShapePath {
                        strokeColor: pic.viaWifi ? pic.ink : "transparent"; strokeWidth: 2; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                        strokeStyle: ShapePath.DashLine; dashPattern: [1.5, 2]
                        PathSvg { path: "M62 84c8-10 16-14 24-16" }
                    }
                    // The laptop
                    ShapePath {
                        strokeColor: pic.ink; strokeWidth: 3; fillColor: pic.fill; joinStyle: ShapePath.RoundJoin
                        PathSvg { path: "M92 26h124v80H92z" }
                    }
                    ShapePath {
                        strokeColor: "transparent"; fillColor: hp.c.mono ? hp.c.text : hp.t.dark ? Paint.alpha(hp.c.text, 0.22) : Paint.alpha(offHero.ph.mid, 0.35)
                        PathSvg { path: "M100 34h108v10H100z" }
                    }
                    ShapePath {
                        strokeColor: hp.c.mono ? hp.c.text : "transparent"; strokeWidth: 1; fillColor: hp.c.mono ? hp.c.bg : hp.t.dark ? Paint.alpha(hp.c.text, 0.14) : Paint.alpha(offHero.ph.mid, 0.18)
                        PathSvg { path: "M108 54h52v34h-52z" }
                    }
                    ShapePath {
                        strokeColor: pic.ink; strokeWidth: 3; fillColor: pic.fill; joinStyle: ShapePath.RoundJoin
                        PathSvg { path: "M82 112h144l-8 9H90z" }
                    }
                    // Its waves (broken when it can't)
                    ShapePath {
                        strokeColor: pic.wave; strokeWidth: 3; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                        strokeStyle: hp.limited ? ShapePath.DashLine : ShapePath.SolidLine; dashPattern: [1.4, 1.8]
                        PathSvg { path: "M238 52a24 24 0 0 1 0 34 M250 42a38 38 0 0 1 0 54 M262 32a52 52 0 0 1 0 74" }
                    }
                    // The devices that would join
                    ShapePath {
                        strokeColor: pic.dev; strokeWidth: 2.6; fillColor: "transparent"; joinStyle: ShapePath.RoundJoin; capStyle: ShapePath.RoundCap
                        strokeStyle: ShapePath.DashLine; dashPattern: [1.6, 1.6]
                        PathSvg { path: "M282 20h30v52h-30z M294 64h6 M292 82h44v62h-44z M311 136h6" }
                    }
                    ShapePath {
                        strokeColor: hp.limited ? (hp.c.mono ? hp.c.text : hp.c.bad) : "transparent"; strokeWidth: 4; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                        PathSvg { path: "M240 56l22 26 M262 56l-22 26" }
                    }
                }
                Text {
                    visible: pic.viaCable
                    x: 4; y: 76
                    text: hp.up.name || qsTr("Wired")
                    color: hp.c.mono ? hp.c.text : offHero.ph.ink
                    font.family: hp.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
                }
                Text {
                    visible: pic.viaCable && hp.up.speed > 0
                    x: 4; y: 110
                    text: hp.up.speed >= 1000 ? qsTr("%1 Gb/s").arg(hp.up.speed / 1000) : qsTr("%1 Mb/s").arg(hp.up.speed)
                    color: hp.c.mono ? hp.c.text : offHero.ph.ink
                    font.family: hp.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
                }
                Text {
                    visible: pic.viaWifi
                    x: 4; y: 126
                    text: hp.up.name || qsTr("Wi-Fi")
                    color: hp.c.mono ? hp.c.text : offHero.ph.ink
                    font.family: hp.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
                }
            }
            Column {
                width: parent.width - pic.width - 22
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Text {
                    text: hp.limited ? (hp.h.why === "only-wifi" || hp.h.why === "offline" ? qsTr("HOTSPOT · NOTHING TO SHARE YET") : qsTr("HOTSPOT · CAN’T START HERE"))
                                     : qsTr("HOTSPOT · OFF")
                    color: hp.c.mono ? hp.c.text : offHero.ph.ink
                    font.family: hp.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: !hp.limited ? qsTr("Share %1 over Wi-Fi").arg(hp.up.name || qsTr("this connection"))
                        : hp.h.why === "no-wifi" ? qsTr("A hotspot needs a Wi-Fi card")
                        : hp.h.why === "no-ap" ? qsTr("This Wi-Fi card can’t be a hotspot")
                        : hp.h.why === "offline" ? qsTr("A hotspot needs something to share")
                        : qsTr("A hotspot needs a second way online")
                    color: hp.c.text
                    font.family: hp.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: !hp.limited ? qsTr("Your phone, a tablet or another computer joins it like any Wi-Fi network, and goes online through this computer.")
                        : hp.h.why === "no-wifi" ? qsTr("This computer has no Wi-Fi card. A USB Wi-Fi adapter can be one.")
                        : hp.h.why === "no-ap" ? qsTr("%1 can join networks but can’t be one. A USB Wi-Fi adapter that can be a hotspot works.").arg(hp.h.card || qsTr("This card"))
                        : hp.h.why === "offline" ? qsTr("This computer isn’t online, so there’s nothing to share. Plug in a cable or a phone first.")
                        : qsTr("This computer is online only through %1, and its Wi-Fi card does one job at a time: join %1, or be a hotspot.").arg(hp.up.name || qsTr("Wi-Fi"))
                    color: hp.c.muted
                    font.family: hp.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Text {
                    visible: (hp.h.error || "") !== ""
                    width: parent.width; wrapMode: Text.Wrap
                    text: hp.h.error || ""
                    color: hp.c.bad; font.family: hp.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Flow {
                    width: parent.width
                    spacing: 8
                    topPadding: 4
                    PushButton {
                        primary: true
                        enabled: !hp.limited && NetExtras.busy !== "hotspot-on"
                        text: NetExtras.busy === "hotspot-on" ? qsTr("Starting…") : qsTr("Turn on hotspot")
                        onClicked: NetExtras.hotspotOn()
                    }
                    // What would fix it: each says how, in a line
                    Repeater {
                        model: !hp.limited ? []
                             : hp.h.why === "no-wifi" || hp.h.why === "no-ap" ? [["adapter", qsTr("A USB Wi-Fi adapter")]]
                             : [["cable", qsTr("Plug in a cable")], ["usb", qsTr("A phone on USB")], ["adapter", qsTr("A USB Wi-Fi adapter")]]
                        delegate: PushButton {
                            required property var modelData
                            fontSize: 12.5
                            text: modelData[1]
                            onClicked: hp.fixHint = hp.fixHint === modelData[0] ? "" : modelData[0]
                        }
                    }
                }
                Small {
                    visible: hp.fixHint !== ""
                    width: parent.width
                    color: hp.c.text
                    text: hp.fixHint === "cable" ? qsTr("Plug a network cable into this computer. It joins by itself, and the hotspot shares it while Wi-Fi is the hotspot.")
                        : hp.fixHint === "usb" ? qsTr("Connect a phone with a USB cable and turn on USB tethering on the phone. Its connection is shared, and counted as metered.")
                        : qsTr("Plug in a USB Wi-Fi adapter: one card stays on %1, the other is the hotspot. Zirah checks it when it’s plugged in.").arg(hp.up.name || qsTr("your network"))
                }
            }
        }
    }

    // ================= On: the code, who joined, what was shared =================
    PageHero {
        visible: NetExtras.present && hp.on
        width: parent.width
        hue: hp.hueColor
        deep: true
        padding: 18
        Row {
            width: parent.width
            spacing: 20
            Column {
                spacing: 6
                Rectangle {
                    width: 132; height: 132
                    radius: hp.c.square ? 0 : 10
                    color: "#FFFFFF"
                    border.width: hp.c.mono ? 2 : 0; border.color: hp.deepInk.text
                    QrCode { anchors.fill: parent; anchors.margins: 8; text: NetExtras.joinCode(); Accessible.name: qsTr("QR code to join %1").arg(hp.h.ssid || "") }
                }
                Text { anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Scan with a phone to join"); color: hp.deepInk.muted
                       font.family: hp.t.font; font.pixelSize: Theme.fs(11) }
            }
            Column {
                width: parent.width - 152 - offBtn.width - 20
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: qsTr("HOTSPOT ON FOR %1 · %2").arg(F.since(hp.h.since).toUpperCase())
                              .arg(hp.devices.length === 1 ? qsTr("1 DEVICE") : qsTr("%1 DEVICES").arg(hp.devices.length))
                    color: hp.deepInk.muted
                    font.family: hp.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                }
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: hp.h.ssid || ""
                    color: hp.deepInk.text
                    font.family: hp.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.DemiBold
                }
                Row {
                    spacing: 8
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 15; lineWidth: 2.2; color: hp.deepInk.text; path: F.icons.lock }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: hp.h.password || ""; color: hp.deepInk.text
                           font.family: hp.t.monoFont; font.pixelSize: Theme.fs(14) }
                    Item {
                        width: 20; height: 20
                        anchors.verticalCenter: parent.verticalCenter
                        PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.2; color: hp.deepInk.text; path: F.icons.copy }
                        MouseArea { id: copyMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor
                                    onClicked: { ControlPanel.copyText(hp.h.password || ""); hp.page.host.toast(qsTr("The password is copied.")) } }
                        HoverTip { target: copyMouse; hovered: copyMouse.containsMouse; text: qsTr("Copy the password") }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Copy the password")
                    }
                }
                Flow {
                    width: parent.width
                    spacing: 6
                    NetPill { deep: hp.deepInk; icon: F.icons.wifi
                              text: (hp.h.band === "5" ? qsTr("5 GHz") : qsTr("2.4 GHz")) + (hp.h.channel ? qsTr(" · channel %1").arg(hp.h.channel) : "") }
                    NetPill { deep: hp.deepInk; icon: F.icons.lock; text: qsTr("WPA2 Personal") }
                    NetPill { deep: hp.deepInk; icon: hp.up.kind === "usb" ? F.icons.usb : F.icons.plug; text: qsTr("Sharing %1").arg(hp.up.name || qsTr("the connection")) }
                    NetPill { visible: hp.h.fellBack === true; deep: hp.deepInk; icon: F.icons.warn; text: qsTr("5 GHz refused here: 2.4 GHz used") }
                }
            }
            PushButton {
                id: offBtn
                text: NetExtras.busy === "hotspot-off" ? qsTr("Turning off…") : qsTr("Turn off")
                enabled: NetExtras.busy !== "hotspot-off"
                onClicked: NetExtras.hotspotOff()
            }
        }
    }

    Row {
        visible: NetExtras.present && hp.on
        width: parent.width
        spacing: 14
        height: Math.max(joined.implicitHeight, shared.implicitHeight)
        // ---- Joined now ----
        Card {
            id: joined
            width: Math.round((parent.width - 14) * 0.6)
            height: parent.height
            padding: 14
            spacing: 0
            readonly property real most: Math.max(1, Math.max.apply(null, hp.devices.map((d) => d.bytes || 0).concat([0])))
            Heading { text: qsTr("Joined now"); bottomPadding: 4 }
            Small { visible: hp.devices.length === 0; width: parent.width; topPadding: 6; bottomPadding: 6
                    text: hp.h.aloneSince > 0 && hp.h.idleMinutes > 0 ? qsTr("Nobody yet. It turns off %1 min after the last device leaves.").arg(hp.h.idleMinutes) : qsTr("Nobody yet. Scan the code with a phone to join.") }
            Repeater {
                model: hp.devices
                delegate: Item {
                    id: dRow
                    required property var modelData
                    required property int index
                    readonly property var d: modelData
                    width: parent.width
                    height: 54
                    Line { visible: dRow.index > 0 }
                    NetIconBox { anchors.verticalCenter: parent.verticalCenter; width: 32; path: hp.deviceIcon(dRow.d)
                                 hue: ["#0891B2", "#7C3AED", "#64748B", "#059669"][dRow.index % 4] }
                    Column {
                        x: 44; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 44 - blockBtn.width - 12
                        spacing: 5
                        Item {
                            width: parent.width; height: 18
                            Text { id: dName; width: Math.min(implicitWidth, parent.width * 0.5); elide: Text.ElideRight
                                   text: hp.deviceName(dRow.d); color: dRow.d.blocked ? hp.c.muted : hp.c.text
                                   font.family: hp.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text { id: dMeta; x: dName.width + 8; anchors.baseline: dName.baseline; width: parent.width - x - dBytes.implicitWidth - 10; elide: Text.ElideRight
                                   text: [dRow.d.name ? "" : qsTr("private address"), dRow.d.ip || "", dRow.d.blocked ? qsTr("blocked") : F.sinceWords(dRow.d.since)].filter((s) => s !== "").join(" · ")
                                   color: hp.c.muted; font.family: hp.t.font; font.pixelSize: Theme.fs(11) }
                            Text { id: dBytes; anchors.right: parent.right; anchors.baseline: dName.baseline; text: F.bytes(dRow.d.bytes); color: hp.c.text
                                   font.family: hp.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                        Rectangle {
                            width: parent.width; height: 6; radius: hp.c.square ? 0 : 3
                            color: hp.c.mono ? hp.c.bg : Paint.alpha(hp.c.text, 0.1)
                            border.width: hp.c.mono ? 1 : 0; border.color: hp.c.text
                            Rectangle {
                                width: Math.max(4, parent.width * (dRow.d.bytes || 0) / joined.most); height: parent.height; radius: parent.radius
                                color: hp.c.mono ? hp.c.text : ["#0891B2", "#7C3AED", "#64748B", "#059669"][dRow.index % 4]
                            }
                        }
                    }
                    PushButton {
                        id: blockBtn
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        fontSize: 12
                        text: dRow.d.blocked ? qsTr("Unblock") : qsTr("Block")
                        onClicked: NetExtras.blockDevice(dRow.d.mac, !dRow.d.blocked)
                    }
                }
            }
            // Blocked ones that aren't here now
            Repeater {
                model: hp.blockedOff
                delegate: Item {
                    required property string modelData
                    width: parent.width; height: 36
                    Line {}
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Blocked: %1").arg(modelData); color: hp.c.muted
                           font.family: hp.t.monoFont; font.pixelSize: Theme.fs(11.5) }
                    PushButton { anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; fontSize: 12; text: qsTr("Unblock")
                                 onClicked: NetExtras.blockDevice(modelData, false) }
                }
            }
        }
        // ---- Shared so far ----
        Card {
            id: shared
            width: parent.width - joined.width - 14
            height: parent.height
            padding: 14
            spacing: 6
            Heading { text: qsTr("Shared so far") }
            Row {
                spacing: 6
                Text { id: sharedBig; text: F.bytes(hp.h.shared); color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(22); font.weight: Font.DemiBold }
                Text { anchors.baseline: sharedBig.baseline; text: qsTr("in %1").arg(F.since(hp.h.since)); color: hp.c.muted
                       font.family: hp.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            NetSpark {
                width: parent.width; height: 44
                values: hp.h.hist || []
                line: hp.c.mono ? hp.c.text : hp.t.dark ? Paint.mix(hp.hueColor, "#FFFFFF", 0.35) : hp.hueColor
                fill: hp.c.mono ? Paint.alpha(hp.c.text, 0.12) : Paint.alpha(hp.hueColor, hp.t.dark ? 0.22 : 0.14)
                Accessible.name: qsTr("Shared per minute")
            }
            Repeater {
                model: [
                    [F.icons.clock, hp.h.idleMinutes > 0 ? qsTr("Turns off %1 minutes after the last device leaves").arg(hp.h.idleMinutes) : qsTr("Stays on until you turn it off")],
                    [F.icons.lock, hp.h.reach === "all" ? qsTr("Devices reach the internet and this computer") : qsTr("Devices reach the internet, not this computer")],
                    [F.icons.gauge, hp.h.metered ? (hp.h.meteredHint === "off" ? qsTr("%1 is metered, but phones aren’t told").arg(hp.up.name || qsTr("The connection"))
                                                                               : qsTr("%1 is metered, so phones are told to hold back").arg(hp.up.name || qsTr("The connection")))
                                                 : hp.h.meteredHint === "on" ? qsTr("Phones are told it’s metered, so they hold back")
                                                 : qsTr("%1 isn’t metered, so phones aren’t told to hold back").arg(hp.up.name || qsTr("The connection"))]
                ]
                delegate: Item {
                    required property var modelData
                    required property int index
                    width: parent.width
                    height: shText.implicitHeight + 14
                    Line {}
                    PathIcon { y: 8; size: 15; lineWidth: 2; color: hp.c.muted; path: modelData[0] }
                    Text { id: shText; x: 24; y: 7; width: parent.width - 24; wrapMode: Text.Wrap; text: modelData[1]; color: hp.c.text
                           font.family: hp.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
        }
    }

    // ================= Off: name and password, and what this computer can do =================
    Row {
        visible: NetExtras.present && !hp.on && !hp.limited
        width: parent.width
        spacing: 14
        height: Math.max(nameCard.implicitHeight, canCard.implicitHeight)
        Card {
            id: nameCard
            width: (parent.width - 14) / 2
            height: parent.height
            padding: 14
            spacing: 6
            Heading { text: qsTr("Name and password"); bottomPadding: 2 }
            Small { text: qsTr("Network name") }
            Field {
                id: ssidField
                width: parent.width
                name: qsTr("Network name")
                text: hp.h.ssid || ""
                onAccepted: if (text.trim() !== "" && text.trim() !== hp.h.ssid) NetExtras.setHotspot({ ssid: text.trim() })
                input.onActiveFocusChanged: if (!input.activeFocus && text.trim() !== "" && text.trim() !== hp.h.ssid) NetExtras.setHotspot({ ssid: text.trim() })
            }
            Small { text: qsTr("Password"); topPadding: 4 }
            Row {
                width: parent.width
                spacing: 8
                Rectangle {
                    width: parent.width - newPass.width - 8; height: 30
                    radius: hp.c.fieldRadius
                    color: hp.c.fieldBg
                    border.width: 1; border.color: hp.c.fieldBorder
                    Text { x: 10; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 44; elide: Text.ElideRight
                           text: hp.showPassword ? (hp.h.password || "") : "•".repeat((hp.h.password || "").length)
                           color: hp.c.fieldText; font.family: hp.t.monoFont; font.pixelSize: Theme.fs(12.5) }
                    Item {
                        anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                        width: 24; height: 24
                        PathIcon { anchors.centerIn: parent; size: 16; color: hp.c.muted; path: hp.showPassword ? F.icons.eyeOff : F.icons.eye }
                        MouseArea { id: eyeMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: hp.showPassword = !hp.showPassword }
                        HoverTip { target: eyeMouse; hovered: eyeMouse.containsMouse; text: hp.showPassword ? qsTr("Hide the password") : qsTr("Show the password") }
                        Accessible.role: Accessible.Button
                        Accessible.name: hp.showPassword ? qsTr("Hide the password") : qsTr("Show the password")
                    }
                }
                PushButton {
                    id: newPass
                    text: qsTr("New")
                    onClicked: { const p = NetExtras.newHotspotPassword(); if (p) { NetExtras.setHotspot({ password: p }); hp.showPassword = true } }
                }
            }
            Row {
                width: parent.width
                spacing: 12
                topPadding: 6
                Rectangle {
                    width: 78; height: 78
                    radius: hp.c.square ? 0 : 6
                    color: "#FFFFFF"
                    border.width: 1; border.color: hp.c.mono ? hp.c.text : hp.c.cardBorder
                    QrCode { anchors.fill: parent; anchors.margins: 3; text: NetExtras.joinCode(); Accessible.name: qsTr("QR code to join %1").arg(hp.h.ssid || "") }
                }
                Small {
                    width: parent.width - 82
                    anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("WPA2 Personal. Four random words: easy to read out, hard to guess. Phones join by scanning the code.")
                }
            }
        }
        Card {
            id: canCard
            width: parent.width - nameCard.width - 14
            height: parent.height
            padding: 14
            spacing: 0
            Heading { text: qsTr("What this computer can do"); bottomPadding: 2 }
            Check {
                line: false
                tone: hp.h.why === "no-wifi" || hp.h.why === "no-ap" ? "bad" : "ok"
                title: hp.h.why === "no-wifi" ? qsTr("No Wi-Fi card") : hp.h.why === "no-ap" ? qsTr("This Wi-Fi card can’t be a hotspot") : qsTr("This Wi-Fi card can be a hotspot")
                sub: (hp.h.card || qsTr("The Wi-Fi card")) + qsTr(" · asked when Zirah started")
            }
            Check {
                tone: !hp.up.kind || hp.up.kind === "none" ? "warn" : "ok"
                title: !hp.up.kind || hp.up.kind === "none" ? qsTr("Nothing to share yet") : qsTr("Something to share")
                sub: !hp.up.kind || hp.up.kind === "none" ? qsTr("Plug in a cable or a phone on USB first")
                     : [hp.up.name || "", hp.up.speed > 0 ? qsTr("%1 Mb/s").arg(hp.up.speed) : "", hp.h.metered ? qsTr("metered") : qsTr("not metered")].filter((s) => s !== "").join(", ")
            }
            Check {
                tone: hp.h.country ? "ok" : "warn"
                title: hp.h.country ? qsTr("5 GHz allowed here") : qsTr("2.4 GHz only, for now")
                sub: hp.h.country ? qsTr("Country: %1, from Language & Region").arg(F.country(hp.h.country)) : qsTr("5 GHz needs the country, from Language & Region")
            }
            Check {
                tone: hp.up.kind === "wifi" ? "warn" : "ok"
                title: hp.up.kind === "wifi" ? qsTr("Not while on Wi-Fi") : qsTr("Wi-Fi stays free for the hotspot")
                sub: qsTr("The card does one job at a time: joining a network, or being a hotspot")
            }
        }
    }

    // ---- Turns itself off ----
    Card {
        visible: NetExtras.present && !hp.on && !hp.limited
        width: parent.width
        padding: 12
        Item {
            width: parent.width; height: 30
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2; color: hp.c.muted; path: F.icons.clock }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Turns itself off"); color: hp.c.text
                       font.family: hp.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            }
            Row {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("%1 min after the last device leaves").arg(hp.h.idleMinutes || 10)
                       color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(12) }
                Toggle { anchors.verticalCenter: parent.verticalCenter; name: qsTr("Turn off when nobody’s left"); checked: (hp.h.idleMinutes || 0) > 0
                         onToggled: (on) => NetExtras.setHotspot({ idleMinutes: on ? 10 : 0 }) }
                Item { width: 8; height: 1 }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Battery below %1%").arg(hp.h.batteryPercent || 30)
                       color: hp.c.text; font.family: hp.t.font; font.pixelSize: Theme.fs(12) }
                Toggle { anchors.verticalCenter: parent.verticalCenter; name: qsTr("Turn off on low battery"); checked: (hp.h.batteryPercent || 0) > 0
                         onToggled: (on) => NetExtras.setHotspot({ batteryPercent: on ? 30 : 0 }) }
            }
        }
    }

    // ================= The limits, honestly =================
    Grid {
        id: limits
        visible: NetExtras.present && hp.limited
        width: parent.width
        columns: 2
        spacing: 14
        readonly property real cardW: (width - 14) / 2
        readonly property real rowH: Math.max(l1.implicitHeight, l2.implicitHeight, l3.implicitHeight, l4.implicitHeight)
        Limit { id: l1; icon: F.icons.wifi; hue: hp.hueColor; title: qsTr("Can this card be a hotspot?"); tag: qsTr("Checked per card"); tagTone: "ok"
                body: qsTr("Zirah asks the card when it starts. Most built-in cards can. If one can’t, the hotspot switch says so and names the card, instead of failing.") }
        Limit { id: l2; icon: F.icons.globe; hue: "#2563EB"; title: qsTr("5 GHz"); tag: qsTr("Country and card"); tagTone: "info"
                body: qsTr("Linux allows 5 GHz hotspots only once the country is known (from Language & Region), and only on the channels the card permits. Otherwise 2.4 GHz, which every device can join.") }
        Limit { id: l3; icon: F.icons.lock; hue: hp.amber; title: qsTr("WPA3"); tag: qsTr("Not in iwd’s hotspot")
                body: qsTr("iwd’s hotspot speaks WPA2 Personal only. Zirah makes a long four-word password, so WPA2 stays hard to guess.") }
        Limit { id: l4; icon: F.icons.adapter; hue: hp.amber; title: qsTr("Wi-Fi and hotspot at once"); tag: qsTr("Not with iwd")
                body: qsTr("iwd uses a card for one thing at a time. Some cards could do both, but only with a second Wi-Fi program (hostapd) beside iwd. Not in this version.") }
    }

    Text {
        visible: NetExtras.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: NetExtras.error
        color: hp.c.bad; font.family: hp.t.font; font.pixelSize: Theme.fs(12.5)
    }
}
