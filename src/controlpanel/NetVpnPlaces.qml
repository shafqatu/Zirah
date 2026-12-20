import QtQuick
import QtQuick.Shapes
import Ferrix.Ui
import Ferrix.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F
import "WorldMap.js" as World
import "VpnProviders.js" as V

// A VPN with many places (a provider's .zip: the board "Any VPN", step 4):
// the world with each place on it, and the places as cards, the quickest
// from here first. A click on either goes there. How quick each is gets
// measured while no VPN is on (a tunnel would add its own way to all of
// them), by you, once when the page opens.
Column {
    id: pl
    property var page
    property string vpnId: page ? page.vpnId : ""
    spacing: 14
    width: parent ? parent.width : 0
    readonly property color quick: t.dark ? "#4ADE80" : t.style === "unix" ? "#1E5E22" : "#15803D"
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var vpn: NetExtras.vpn || ({})
    readonly property var v: (vpn.list || []).find((x) => x.id === vpnId) || null
    readonly property bool isActive: v !== null && vpn.active === v.id
    readonly property string vstate: isActive ? (vpn.state || "off") : "off"
    readonly property string here: v ? (v.placeCc || "") + "/" + (v.placeName || "") : ""
    property var places: []
    property var speed: ({})            // host → ms
    property int shown: 24
    readonly property string filter: find.text.trim().toLowerCase()
    readonly property var listed: {
        const q = pl.filter
        const l = places.filter((p) => q === "" || (p.country || "").toLowerCase().indexOf(q) >= 0 || (p.city || "").toLowerCase().indexOf(q) >= 0 || p.cc === q)
        const ms = (p) => speed[p.host] === undefined ? 100000 : speed[p.host]
        return l.slice().sort((a, b) => ms(a) - ms(b) || (a.country || "").localeCompare(b.country || "") || (a.city || "").localeCompare(b.city || ""))
    }
    readonly property var current: places.find((p) => p.key === here) || null

    Component.onCompleted: load()
    onVpnIdChanged: load()
    function load() {
        if (vpnId === "") return
        places = VpnFinder.group(NetExtras.vpnPlaces(vpnId))
        speed = {}
        Qt.callLater(measure)
    }
    function measure() {
        if (VpnFinder.measuring || vpn.active) return
        VpnFinder.measure(places.map((p) => p.host).filter((h) => h))
    }
    // For pictures of the page (--page network/vpn/places/sample)
    function fillSample() {
        places = VpnFinder.group([["de", "Frankfurt", 21], ["nl", "Amsterdam", 26], ["gb", "London", 33], ["tr", "Istanbul", 48], ["ae", "Dubai", 61], ["us", "New York", 104], ["sg", "Singapore", 139], ["jp", "Tokyo", 188], ["us", "Los Angeles", 171],
            ["ca", "Toronto", 112], ["br", "Sao Paulo", 190], ["fr", "Paris", 30], ["se", "Stockholm", 41], ["au", "Sydney", 240], ["za", "Johannesburg", 160]].map((p, i) => ({ i: i, n: p[0], cc: p[0], city: p[1], host: p[2] + ".example" })))
        const s = {}
        for (const p of places) s[p.host] = parseInt(p.host)
        speed = s
    }
    function goTo(p) { NetExtras.setVpnPlace(vpnId, p.i) }
    Connections {
        target: VpnFinder
        function onMeasured(ms) { pl.speed = Object.assign({}, pl.speed, ms) }
    }

    component Small: Text { color: pl.c.muted; font.family: pl.t.font; font.pixelSize: Theme.fs(12.5); wrapMode: Text.Wrap }

    NetHead {
        page: pl.page
        crumbs: [{ label: qsTr("Network"), view: "" }, { label: qsTr("VPN"), view: "vpn" }]
        title: pl.v ? pl.v.name : qsTr("Places")
        sub: {
            const where = pl.current ? (pl.current.city || pl.current.country) : pl.v ? pl.v.placeName : ""
            const s = pl.vstate === "on" ? qsTr("Through %1.").arg(where) : pl.vstate === "connecting" || pl.vstate === "trying" ? qsTr("Connecting to %1…").arg(where)
                    : pl.vstate === "signin" ? qsTr("Waiting for you to sign in.") : pl.vstate === "failed" ? (pl.vpn.error || qsTr("It didn’t connect.")) : qsTr("Off. Pick a place to connect.")
            return s + (pl.v && pl.v.killSwitch !== "never" && pl.vstate === "on" ? " " + qsTr("If this VPN drops, nothing goes around it.") : "")
        }
        Field { id: find; width: 210; name: placeholder; placeholder: qsTr("Find a country or city"); input.activeFocusOnTab: true; onAccepted: if (pl.listed.length) pl.goTo(pl.listed[0]) }
        PushButton { visible: pl.isActive; text: qsTr("Disconnect"); enabled: NetExtras.busy !== "vpn-disconnect"; onClicked: NetExtras.disconnectVpn() }
        PushButton { visible: !pl.isActive && pl.listed.length > 0 && Object.keys(pl.speed).length > 0; primary: true; text: qsTr("Quickest"); onClicked: pl.goTo(pl.listed[0]) }
    }

    // ---- The world ----
    Rectangle {
        id: map
        width: parent.width
        height: Math.round(width * 0.4)
        radius: pl.c.radius
        clip: true
        color: pl.c.mono ? pl.c.bg : "#1E1B4B"
        border.width: pl.c.mono ? 1 : 0; border.color: pl.c.text
        property bool upright: true      // (west is on the left, in every language)
        Accessible.role: Accessible.Graphic
        Accessible.name: qsTr("A map of the world with %1 places").arg(pl.places.length)
        // The part of the world people live in, as wide as the card
        readonly property real k: width / 400
        readonly property real ox: -30 * k
        readonly property real oy: -4 * k
        Shape {
            x: map.ox; y: map.oy
            width: World.width; height: World.height
            scale: map.k
            transformOrigin: Item.TopLeft
            preferredRendererType: Shape.CurveRenderer
            ShapePath { strokeWidth: pl.c.mono ? 0.6 : -1; strokeColor: pl.c.mono ? pl.c.text : "transparent"; fillColor: pl.c.mono ? "transparent" : "#4338CA"; PathSvg { path: World.land } }
        }
        Repeater {
            model: pl.places.filter((p) => p.lat !== undefined)
            delegate: Item {
                id: dot
                required property var modelData
                readonly property var at: World.project(modelData.lat, modelData.lon)
                readonly property bool on: modelData.key === pl.here && pl.isActive
                readonly property bool found: pl.filter === "" || pl.listed.some((p) => p.key === modelData.key)
                x: map.ox + at.x * map.k; y: map.oy + at.y * map.k
                z: on ? 3 : area.containsMouse ? 2 : 1
                Rectangle {
                    anchors.centerIn: parent
                    width: dot.on ? 15 : area.containsMouse ? 12 : 8; height: width
                    radius: pl.c.square ? 0 : width / 2
                    opacity: dot.found ? 1 : 0.25
                    color: pl.c.mono ? (dot.on ? pl.c.text : pl.c.bg) : dot.on ? "#34D399" : "#E0E7FF"
                    border.width: pl.c.mono ? 1.5 : dot.on ? 2 : 0; border.color: pl.c.mono ? pl.c.text : "#FFFFFF"
                    Behavior on width { NumberAnimation { duration: Theme.dur } }
                }
                MouseArea { id: area; anchors.centerIn: parent; width: 16; height: 16; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pl.goTo(dot.modelData) }
                Rectangle {
                    visible: dot.on || area.containsMouse
                    anchors.horizontalCenter: parent.horizontalCenter
                    anchors.horizontalCenterOffset: Math.max(0, width / 2 + 6 - dot.x) - Math.max(0, dot.x + width / 2 + 6 - map.width)
                    y: dot.y > 40 ? -36 : 12
                    width: dotText.implicitWidth + 16; height: 24
                    radius: pl.c.square ? 0 : 6
                    color: pl.c.mono ? pl.c.bg : "#0F172AE6"
                    border.width: pl.c.mono ? 1 : 0; border.color: pl.c.text
                    Text { id: dotText; anchors.centerIn: parent; text: (dot.modelData.city || dot.modelData.country) + (pl.speed[dot.modelData.host] !== undefined ? " · " + qsTr("%1 ms").arg(Math.round(pl.speed[dot.modelData.host])) : "")
                           color: pl.c.mono ? pl.c.text : "#FFFFFF"; font.family: pl.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                }
            }
        }
        NetPill { x: 12; y: parent.height - height - 12; visible: VpnFinder.measuring; text: qsTr("Measuring how quick each is from here…") }
    }

    // ---- The places ----
    Grid {
        id: cards
        width: parent.width
        columns: width > 700 ? 4 : width > 480 ? 3 : 2
        spacing: 9
        readonly property real cell: (width - (columns - 1) * spacing) / columns
        Repeater {
            model: pl.listed.slice(0, pl.shown)
            delegate: Rectangle {
                id: card
                required property var modelData
                required property int index
                readonly property bool on: modelData.key === pl.here && pl.isActive
                readonly property var ms: pl.speed[modelData.host]
                width: cards.cell; height: 54
                radius: pl.c.square ? 0 : 10
                color: pl.c.mono ? (on ? pl.c.text : pl.c.bg) : on ? Paint.alpha("#4F46E5", pl.t.dark ? 0.26 : 0.1) : cardArea.containsMouse ? pl.c.hover : pl.c.card
                border.width: on ? 2 : 1
                border.color: pl.c.mono ? pl.c.text : on ? "#818CF8" : pl.c.cardBorder
                readonly property color ink: pl.c.mono && on ? pl.c.bg : pl.c.text
                activeFocusOnTab: true
                Accessible.role: Accessible.Button
                Accessible.name: cityText.text + ", " + countryText.text
                Keys.onReturnPressed: pl.goTo(modelData)
                Keys.onSpacePressed: pl.goTo(modelData)
                Column {
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 24 - msText.width - (msText.visible ? 6 : 0)
                    Text { id: cityText; width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: card.modelData.city || card.modelData.country; color: card.ink; font.family: pl.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Text { id: countryText; width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText
                           text: card.modelData.city && card.modelData.country ? card.modelData.country : card.modelData.count > 1 ? qsTr("%1 servers").arg(card.modelData.count) : card.modelData.host || ""
                           color: pl.c.mono ? card.ink : pl.c.muted; font.family: pl.t.font; font.pixelSize: Theme.fs(12) }
                }
                Text { id: msText; visible: card.ms !== undefined; anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                       text: card.ms === undefined ? "" : qsTr("%1 ms").arg(Math.round(card.ms)); color: pl.c.mono ? card.ink : card.ms < 60 ? pl.quick : pl.c.muted; font.family: pl.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                MouseArea { id: cardArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: pl.goTo(card.modelData) }
            }
        }
    }
    Small { visible: pl.places.length > 0 && pl.listed.length === 0; width: parent.width; text: qsTr("No place by that name here.") }
    Small { visible: pl.v === null && pl.places.length === 0; width: parent.width; text: qsTr("This VPN isn’t here any more") }
    Row {
        spacing: 8
        PushButton { visible: pl.listed.length > pl.shown; text: qsTr("Show all %1").arg(pl.listed.length); onClicked: pl.shown = 10000 }
        PushButton { visible: pl.v !== null; text: qsTr("Kill switch, names and more…"); onClicked: pl.page.go("vpn-one", pl.vpnId) }
    }
}
