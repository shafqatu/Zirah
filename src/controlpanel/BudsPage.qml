import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Bluetooth › your earbuds (canvas board "AirPods"): AirPods,
// Galaxy Buds and any other earbuds or headphones, each showing only what it
// can do. Everything here is the earbuds service's (org.zirah.Earbuds,
// src/earbuds); the sound itself is PipeWire's. Opened as bluetooth/ADDRESS.
Column {
    id: page
    property var host
    spacing: 12
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#4F46E5"
    readonly property string address: host ? host.subPage.split("/")[0] : ""
    property string tab: ""
    readonly property var self: page            // (for parts with a `page` of their own)

    // What the service says about this pair. Unpaired meanwhile: back to Bluetooth.
    // (`known` is really used: Qt's compiler drops a value that's only named, and the page would never hear of news)
    readonly property var pr: Earbuds.known ? Earbuds.pair(address) : ({})
    readonly property bool here: pr.address !== undefined
    readonly property var can: pr.can || {}
    readonly property var now: pr.set || {}
    readonly property bool ready: pr.connected === true && pr.ready === true
    readonly property bool apple: pr.brand === "apple"
    readonly property bool samsung: pr.brand === "samsung"
    readonly property string family: apple || samsung ? pr.family : can.headset || pr.shape === "headset" ? qsTr("Headphones") : qsTr("Earbuds")
    function set(key, value) { Earbuds.set(address, key, typeof value === "boolean" ? (value ? 1 : 0) : Math.round(value)) }

    // Where its sound is in PipeWire
    readonly property string inNode: address.replace(/:/g, "_")
    readonly property var sink: Audio.outputs.find((o) => o.kind === "bluetooth" && (o.address === page.address || o.name.indexOf(page.inNode) >= 0)) || null
    readonly property int sinkId: sink ? sink.id : -1
    readonly property bool out: sink !== null && sink.current
    readonly property string codec: sink ? sink.codec || "" : ""
    readonly property string codecName: {
        const n = { aac: "AAC", aac_eld: "AAC", sbc: "SBC", sbc_xq: "SBC XQ", msbc: "mSBC", cvsd: "CVSD", lc3: "LC3", lc3_swb: "LC3", aptx: "aptX", aptx_hd: "aptX HD", aptx_ll: "aptX LL", ldac: "LDAC", opus_g: "Opus", opus_05: "Opus", g722: "G.722", lc3plus_hr: "LC3plus" }
        return n[codec] || codec.toUpperCase().replace(/_/g, " ")
    }
    // Its microphone: the one over its own channel first, then the headset's
    readonly property string micNode: {
        const own = Audio.inputs.find((i) => i.name.indexOf("zirah_earbuds.") === 0)
        if (own && pr.headsetMode !== true) return own.name
        const set = Audio.inputs.find((i) => i.name.indexOf(page.inNode) >= 0 || i.name.indexOf(page.address) >= 0)
        return set ? set.name : ""
    }
    readonly property string lastHere: (pr.lastHere || 0) > 0 ? Qt.locale().toString(new Date(pr.lastHere * (pr.lastHere < 1e11 ? 1000 : 1)), "d MMMM") : ""

    readonly property var headerItem: ({ id: "bluetooth", bg: "#E0E7FF", fg: "#3730A3", d: "M7 7l10 10-5 4V3l5 4L7 17",
                                         crumb: qsTr("Bluetooth ›"), back: () => page.host.open("bluetooth"), label: family,
                                         long: can.noise ? qsTr("Noise control, buttons, microphone and battery.") : qsTr("Sound, microphone and battery.") })

    Component.onCompleted: { Earbuds.look(); Audio.watching = true }
    Component.onDestruction: Audio.watching = false
    onHereChanged: if (!here && Earbuds.known && host) Qt.callLater(() => { if (!page.here) page.host.open("bluetooth", true) })

    readonly property var tabs: {
        const l = []
        if (can.noise || can.ears || can.equalizer || can.personal || can.tone) l.push({ value: "listening", label: qsTr("Listening") })
        if (can.hold || can.speeds || can.swipe || can.touchLock) l.push({ value: "buttons", label: samsung && pr.shape !== "stem" ? qsTr("Touch") : qsTr("Buttons") })
        if (can.headsetMic || can.stereoMic) l.push({ value: "mic", label: qsTr("Microphone") })
        if (can.switching) l.push({ value: "phone", label: qsTr("With your iPhone") })
        l.push({ value: "about", label: qsTr("About") })
        return l
    }
    readonly property string shown: tabs.some((x) => x.value === tab) ? tab : tabs[0].value

    Item {   // not known yet, or nothing to say
        visible: !page.here
        width: parent.width; height: 120
        Text {
            anchors.centerIn: parent; width: parent.width - 40; wrapMode: Text.Wrap; horizontalAlignment: Text.AlignHCenter
            text: Earbuds.error !== "" ? Earbuds.error : Earbuds.known ? qsTr("They aren’t paired with this computer any more.") : qsTr("Asking them…")
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(13)
        }
    }

    Loader {
        active: page.here
        visible: active
        width: parent.width
        sourceComponent: BudsHero { page: self; width: self.width }
    }
    Text {
        visible: page.here && Earbuds.error !== ""
        width: parent.width; wrapMode: Text.Wrap
        text: Earbuds.error
        color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
        MouseArea { anchors.fill: parent; onClicked: Earbuds.clearError() }
    }
    Segmented {
        visible: page.here && page.tabs.length > 1
        itemHeight: 27; fontSize: 12.5
        options: page.tabs
        current: page.shown
        onPicked: (v) => page.tab = v
    }
    // Settings are in the earbuds: to change them they have to be here
    Text {
        visible: page.here && !page.ready && page.pr.brand !== "other" && (page.shown === "listening" || page.shown === "buttons")
        width: parent.width; wrapMode: Text.Wrap
        text: page.pr.connected ? qsTr("They’re connected, but they haven’t said how they’re set. If it stays like this, put them in the case for a few seconds and open it again.")
                                : qsTr("These settings are in them. Connect them to see and change how they’re set.")
        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
    }
    Loader {
        id: part
        active: page.here
        width: parent.width
        source: !page.here ? "" : ({ listening: "BudsListening.qml", buttons: "BudsButtons.qml", mic: "BudsMic.qml", phone: "BudsPhone.qml", about: "BudsAbout.qml" })[page.shown]
        onLoaded: item.page = page
    }
}
