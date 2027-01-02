import QtQuick
import Zirah.Ui
import Zirah.Shell

// The top bar's status items with this computer's live facts: those of one
// part of the bar (order; TopBar.qml), or all of them on the bar in order.
StatusRow {
    readonly property var barLayout: Shell.topBar.layout || ({ start: [], middle: [], end: [] })
    property var order: (barLayout.start || []).concat(barLayout.middle || [], barLayout.end || [])
                        .filter(k => BarItems.statusIds.indexOf(k) >= 0)
    // The » beside the power button, also with nothing of the status items' own in
    // it: the bar's own items had no room (TopBar.qml, BarItems.movedOff)
    property bool forceMore: false
    // Zirah's VPN, hotspot and metered networks, from the security service
    // (NetExtras), beside the network item (barmodel.js: net.vpnState…)
    readonly property var netSigns: {
        if (!NetExtras.present) return ({})
        const v = NetExtras.vpn, h = NetExtras.hotspot, n = NetExtras.network
        const list = v.list || []
        let name = ""
        for (let i = 0; i < list.length; ++i) if (list[i].id === v.active) name = list[i].name || ""
        // Tailscale (an add-on) and its exit node, by the device's name
        const ts = NetExtras.tailscale || {}
        let exitName = ""
        const peers = ts.peers || []
        for (let i = 0; i < peers.length; ++i) if (peers[i].id === ts.exitNode) exitName = peers[i].name || ""
        if (v.blockedForExit === true && exitName !== "") name = exitName   // it's the exit node that's down
        return {
            vpnState: v.state || "off", vpnName: name, vpnBlocked: v.blocked === true,
            // Post-quantum keys (Rosenpass) of the VPN on: on|starting|plain|waiting, "" off
            vpnPq: (v.pqLive && v.pqLive.state !== "off") ? v.pqLive.state : "",
            tsState: ts.state || "", tsTailnet: ts.tailnet || "", tsExit: exitName,
            hotspotOn: h.on === true, hotspotDevices: (h.devices || []).filter(x => !x.blocked).length,
            metered: n.metered === true, meteredName: n.name || ""
        }
    }
    // Earbuds here: their sign, with the lower bud's battery, in Bluetooth's place (src/earbuds)
    readonly property var buds: {
        const p = Earbuds.now
        if (p.name) return { name: p.name, level: p.lowest === undefined ? -1 : p.lowest, headset: p.shape === "headset" }
        // (their service hasn't said anything yet: what Bluetooth knows)
        const d = Bluetooth.devices.find(x => x.connected && x.earbuds)
        return d ? { name: d.name, level: d.battery, headset: d.shape === "headset" } : null
    }
    // A pair of earbuds is paired with this computer: their service runs from now on
    readonly property bool budsHere: Bluetooth.devices.some(d => d.earbuds)
    onBudsHereChanged: if (budsHere) Earbuds.look()
    Component.onCompleted: if (budsHere) Earbuds.look()
    input: ({
        style: Shell.topBar.style, size: Shell.topBar.size, activity: Shell.topBar.activity,
        meters: Shell.topBar.meters || {}, custom: Shell.topBar.custom || {},
        order: order, onBar: (barLayout.start || []).concat(barLayout.middle || [], barLayout.end || []), more: forceMore,
        net: Object.assign({}, Shell.network, netSigns), sound: Shell.sound, bat: Shell.battery, bt: Object.assign({}, Shell.bluetooth, buds ? { buds: buds, present: true, connected: Math.max(1, (Shell.bluetooth || {}).connected || 0) } : {}), sec: Shell.security,
        privacy: Shell.privacy || {}, act: Shell.activity,
        remote: ({
            // (remote desktop stopped, its line having stopped too often, isn't
            // lit: nobody reaches it till Try again; remotedesktop.h)
            on: !!(Security.status.remote && (Security.status.remote.login.on
                                              || (Security.status.remote.desktop.on && !Security.status.remote.desktop.stopped))),
            // (a session kept for its app to come back isn't counted: nobody is
            // connected through it now, and it has its own "Coming back" sign)
            count: (Security.status.remote ? Security.status.remote.login.sessions.length : 0)
                   + RemoteDesktop.sessions.filter(function (s) { return !s.away; }).length,
            shared: RemoteDesktop.sessions.filter(function (s) { return !s.away; }).length,
            away: RemoteDesktop.sessions.filter(function (s) { return s.away; }).length,
            // another computer's microphone open here (Zirah Remote, remotesound.h): whose
            mic: RemoteDesktop.sessions.filter(s => s.mic).map(s => s.name)
        }), notes: Notifications.unread + Warnings.unseen, notesPresent: true, updates: 0,
        // the clock's list, new and seen, and Do Not Disturb (the bell's tooltip says both)
        notesListed: Notifications.items.length + Warnings.list.length, quiet: Notifications.quiet,
        time: Shell.timeText, date: Shell.dateText, longDate: Shell.longDateText,
        week: Shell.weekText, longWeek: Shell.longWeekText,
        day: Shell.dateText !== "" ? new Date().getDate() : 1,
        // The AI has no light of its own: the professor's face is its door (TopBar.qml)
        ai: ({ show: false }),
        // An alarm within the next 24 hours (Zirah Clocks, clocks.h): the bar's small alarm clock
        alarm: Clocks.nextAlarm.at ? ({ on: true, time: Say.clock(new Date(Clocks.nextAlarm.at)),
                                       tip: Clocks.nextAlarm.snoozed ? qsTr("Alarm snoozed until %1").arg(Say.clock(new Date(Clocks.nextAlarm.at)))
                                                                   : qsTr("Alarm at %1").arg(Say.date(new Date(Clocks.nextAlarm.at), "ddd") + " " + Say.clock(new Date(Clocks.nextAlarm.at)))
                                                                     + (Clocks.nextAlarm.name ? " · " + Clocks.nextAlarm.name : "") }) : ({ on: false }),
        // Zirah Weather, where the person put it (weather.h; on the bar or not: the layout)
        weather: Object.assign({ on: true, dark: Theme.t.dark === true || Theme.t.barText === "#FFFFFF" }, Weather.bar)
    })
}
