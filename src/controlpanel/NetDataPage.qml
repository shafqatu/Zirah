import QtQuick
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "NetFormat.js" as F

// Network › Data used (the board "Metered networks", step "Data used"):
// a metered network's plan with this period's days drawn as bars and where
// the pace leads, then the last 30 days network by network and this month's
// apps on metered networks. Counted on this computer by Zirah's security
// service, kept 13 months, never sent anywhere. A plan (its size, the day it
// starts again, when the note comes) is set here.
Column {
    id: dp
    property var page
    spacing: 14
    width: parent ? parent.width : 0
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color amber: "#D97706"
    readonly property color blue: "#2563EB"
    readonly property var hue: Paint.hue(amber, t, c)
    readonly property var net: NetExtras.network || ({})
    readonly property var known: net.known || []
    property var use: ({})
    readonly property var days: use.days || []
    readonly property var names: use.names || ({})
    property bool editing: false

    Component.onCompleted: reload()
    function reload() { if (NetExtras.present) use = NetExtras.dataUse() }
    Timer { interval: 60000; repeat: true; running: true; onTriggered: dp.reload() }

    // The network the plan card is about: this one if it has a plan, else
    // another with a plan, else a metered one (to set a plan for)
    readonly property var planNet: {
        const here = net.here || null
        if (here && here.plan && here.plan.gb > 0) return here
        const withPlan = known.find((k) => k.plan && k.plan.gb > 0)
        if (withPlan) return withPlan
        if (here && here.metered) return here
        return known.find((k) => k.metered) || null
    }
    readonly property var plan: planNet && planNet.plan && planNet.plan.gb > 0 ? planNet.plan : null
    readonly property real planBytes: plan ? plan.gb * 1e9 : 0
    readonly property real used: plan ? (Number(planNet.used) || 0) : 0
    // This period's days, today's place in it, and where the pace leads
    readonly property var period: {
        if (!plan) return null
        const start = new Date(planNet.periodStart + "T12:00:00"), end = new Date(planNet.periodEnd + "T12:00:00")
        const n = Math.round((end - start) / 86400000) + 1
        const today = Qt.formatDate(new Date(), "yyyy-MM-dd")
        const out = []
        for (let i = 0; i < n; ++i) {
            const d = new Date(start.getTime() + i * 86400000)
            const key = Qt.formatDate(d, "yyyy-MM-dd")
            const rec = days.find((x) => x.date === key)
            out.push({ date: key, bytes: rec && rec.nets ? Number(rec.nets[planNet.id] || 0) : 0, future: key > today })
        }
        return out
    }
    readonly property int todayIndex: period ? (period.findIndex((x) => x.future) < 0 ? period.length - 1 : Math.max(0, period.findIndex((x) => x.future) - 1)) : -1
    readonly property real pace: period && todayIndex >= 0 ? used / (todayIndex + 1) * period.length : 0
    // Without a plan: the last 30 days, all networks
    readonly property var last30: {
        const out = []
        const recent = days.slice(-30)
        for (const d of recent) {
            let sum = 0, metered = 0
            for (const id in (d.nets || {})) {
                const b = Number(d.nets[id]) || 0
                sum += b
                if ((known.find((k) => k.id === id) || {}).metered) metered += b
            }
            out.push({ date: d.date, bytes: sum, metered: metered })
        }
        return out
    }
    // Network by network, last 30 days
    readonly property var byNet: {
        const sums = {}
        for (const d of days.slice(-30)) for (const id in (d.nets || {})) sums[id] = (sums[id] || 0) + (Number(d.nets[id]) || 0)
        for (const k of known) if (sums[k.id] === undefined && (k.used30 || 0) > 0) sums[k.id] = k.used30
        return Object.keys(sums).map((id) => {
            const k = known.find((x) => x.id === id) || {}
            const nm = names[id] || {}
            return { id: id, name: k.name || nm.name || id, kind: k.kind || nm.kind || "", guess: k.guess || "", metered: k.metered === true, bytes: sums[id] }
        }).filter((x) => x.bytes > 0).sort((a, b) => b.bytes - a.bytes)
    }
    // The hero's bars: the plan's period, else the metered network's last 30 days, else all networks'
    readonly property var heroBars: period || (planNet ? days.slice(-30).map((d) => ({ date: d.date, bytes: Number((d.nets || {})[planNet.id] || 0), metered: undefined }))
                                                       : last30)
    readonly property var apps: (dp.use.apps || []).slice().sort((a, b) => b.bytes - a.bytes)

    function startEdit() {
        gbField.text = plan ? String(plan.gb) : ""
        dayField.text = plan ? String(plan.startDay || 1) : String(new Date().getDate() > 28 ? 1 : new Date().getDate())
        warnPick.current = plan ? (plan.warnPercent || 80) : 80
        editing = true
    }
    function savePlan() {
        const gb = parseFloat(gbField.text.replace(",", "."))
        const day = Math.max(1, Math.min(28, parseInt(dayField.text) || 1))
        if (!(gb > 0)) return
        NetExtras.setPlan(planNet.id, { gb: gb, startDay: day, warnPercent: warnPick.current })
        editing = false
    }

    // ---- pieces ----
    component Small: Text { color: dp.c.muted; font.family: dp.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Heading: Text { color: dp.c.text; font.family: dp.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: dp.c.divider }
    // Days as bars: the plan's period, or the last 30 days
    component Bars: Item {
        id: bars
        property var items: []
        property int highlight: -1
        property real peak: Math.max(1, Math.max.apply(null, items.map((x) => x.bytes).concat([0])))
        property var labels: []        // [{index, text}]
        height: 150
        Accessible.role: Accessible.Graphic
        Row {
            id: barRow
            width: parent.width
            height: parent.height - 18
            spacing: 2
            readonly property real barW: Math.max(2, (width - (bars.items.length - 1) * spacing) / Math.max(1, bars.items.length))
            Repeater {
                model: bars.items
                delegate: Item {
                    required property var modelData
                    required property int index
                    width: barRow.barW; height: barRow.height
                    Rectangle {
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: modelData.future ? 2 : Math.max(2, (parent.height - 4) * modelData.bytes / bars.peak)
                        radius: dp.c.square ? 0 : Math.min(2, width / 2)
                        // Mono: today filled, the other days drawn as outlines
                        border.width: dp.c.mono && !modelData.future && index !== bars.highlight ? 1 : 0
                        border.color: dp.c.text
                        color: dp.c.mono ? (index === bars.highlight || modelData.future ? dp.c.text : dp.c.bg)
                             : modelData.future ? Paint.alpha(dp.c.text, 0.12)
                             : index === bars.highlight ? Paint.mix(dp.amber, "#000000", 0.35)
                             : modelData.metered === 0 ? (dp.t.dark ? "#60A5FA" : dp.blue) : dp.amber
                    }
                    // A day with metered data among other data: the metered part on top
                    Rectangle {
                        visible: !dp.c.mono && modelData.metered !== undefined && modelData.metered > 0 && modelData.metered < modelData.bytes
                        anchors.bottom: parent.bottom
                        width: parent.width
                        height: Math.max(2, (parent.height - 4) * (modelData.bytes - (modelData.metered || 0)) / bars.peak)
                        radius: dp.c.square ? 0 : Math.min(2, width / 2)
                        color: dp.t.dark ? "#60A5FA" : dp.blue
                    }
                }
            }
        }
        Repeater {
            model: bars.labels
            delegate: Text {
                required property var modelData
                x: Math.min(bars.width - width, Math.max(0, modelData.index * (barRow.barW + barRow.spacing) + barRow.barW / 2 - width / 2))
                y: bars.height - 14
                text: modelData.text
                color: dp.c.muted; font.family: dp.t.font; font.pixelSize: Theme.fs(10.5)
            }
        }
    }

    NetHead {
        page: dp.page
        crumbs: [{ label: qsTr("Network"), view: "" }]
        title: qsTr("Data used")
        sub: qsTr("Counted on this computer, per network and per app.")
        PushButton { fontSize: 12.5; text: qsTr("Metered networks…"); onClicked: dp.page.go("metered") }
    }

    Card {
        visible: !NetExtras.present
        width: parent.width
        padding: 16
        Heading { text: qsTr("Data used can’t be shown right now") }
        Small { width: parent.width; text: qsTr("Zirah’s security service counts it, and it isn’t answering.") }
    }

    // ================= The plan, or the last 30 days =================
    PageHero {
        visible: NetExtras.present
        width: parent.width
        hue: dp.planNet ? dp.amber : dp.blue
        padding: 18
        Row {
            width: parent.width
            spacing: 22
            Column {
                id: planWords
                width: Math.round(parent.width * 0.38)
                spacing: 6
                Text {
                    width: parent.width; elide: Text.ElideRight
                    text: dp.plan ? qsTr("%1 · %2 – %3").arg(dp.planNet.name.toUpperCase()).arg(F.day(dp.planNet.periodStart).toUpperCase()).arg(F.day(dp.planNet.periodEnd).toUpperCase())
                        : dp.planNet ? qsTr("%1 · NO PLAN YET").arg(dp.planNet.name.toUpperCase()) : qsTr("ALL NETWORKS · LAST 30 DAYS")
                    color: dp.c.mono ? dp.c.text : Paint.hue(dp.planNet ? dp.amber : dp.blue, dp.t, dp.c).ink
                    font.family: dp.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.8
                }
                Row {
                    spacing: 6
                    Text { id: bigUsed; text: F.bytes(dp.plan ? dp.used : dp.heroBars.reduce((a, d) => a + d.bytes, 0)); color: dp.c.text
                           font.family: dp.t.font; font.pixelSize: Theme.fs(30); font.weight: Font.DemiBold }
                    Text { anchors.baseline: bigUsed.baseline; text: dp.plan ? qsTr("of %1 GB").arg(dp.plan.gb) : qsTr("in 30 days"); color: dp.c.muted
                           font.family: dp.t.font; font.pixelSize: Theme.fs(13) }
                }
                // The plan used, with the note's place
                Rectangle {
                    visible: dp.plan !== null
                    width: Math.min(parent.width, 220); height: 8
                    radius: dp.c.square ? 0 : 4
                    color: dp.c.mono ? dp.c.bg : Paint.alpha(dp.c.text, 0.1)
                    border.width: dp.c.mono ? 1 : 0; border.color: dp.c.text
                    Rectangle { width: Math.max(4, Math.min(1, dp.used / Math.max(1, dp.planBytes)) * parent.width); height: parent.height; radius: parent.radius
                                color: dp.c.mono ? dp.c.text : dp.amber }
                    Rectangle { visible: dp.plan !== null; x: parent.width * (dp.plan ? (dp.plan.warnPercent || 80) / 100 : 0.8) - 1; y: -3; width: 2; height: 14
                                color: dp.c.mono ? dp.c.text : dp.c.bad }
                }
                Small {
                    width: parent.width
                    color: dp.c.text
                    text: dp.plan ? qsTr("At this pace about %1 by %2. A note comes at %3 GB.").arg(F.bytes(dp.pace)).arg(F.day(dp.planNet.periodEnd))
                                                                                                 .arg(Math.round(dp.plan.gb * (dp.plan.warnPercent || 80) / 10) / 10)
                        : dp.planNet ? qsTr("%1 is metered. Give it the plan’s size and the day it starts again, and Zirah notes when it’s nearly used.").arg(dp.planNet.name)
                        : qsTr("No network is metered, so there’s no plan to watch. Metered days would show in amber.")
                }
                PushButton {
                    visible: dp.planNet !== null && !dp.editing
                    fontSize: 12.5
                    text: dp.plan ? qsTr("Change the plan…") : qsTr("Set a plan…")
                    onClicked: dp.startEdit()
                }
                // Setting the plan
                Column {
                    visible: dp.editing
                    width: parent.width
                    spacing: 6
                    Row {
                        spacing: 8
                        Field { id: gbField; width: 64; mono: true; name: qsTr("Plan size in gigabytes"); placeholder: "10"; input.inputMethodHints: Qt.ImhFormattedNumbersOnly }
                        Small { anchors.verticalCenter: parent.verticalCenter; text: qsTr("GB a month, starting on day") }
                        Field { id: dayField; width: 44; mono: true; name: qsTr("Day of the month it starts again"); placeholder: "1"; input.validator: NumberValidator { bottom: 1; top: 28 } }
                    }
                    Row {
                        spacing: 8
                        Small { anchors.verticalCenter: parent.verticalCenter; text: qsTr("A note at") }
                        Segmented { id: warnPick; options: [{ label: "50%", value: 50 }, { label: "80%", value: 80 }, { label: "90%", value: 90 }]; current: 80; onPicked: (v) => current = v }
                    }
                    Row {
                        spacing: 8
                        PushButton { fontSize: 12; text: qsTr("Cancel"); onClicked: dp.editing = false }
                        PushButton { visible: dp.plan !== null; fontSize: 12; text: qsTr("No plan"); onClicked: { NetExtras.setPlan(dp.planNet.id, { gb: 0 }); dp.editing = false } }
                        PushButton { fontSize: 12; primary: true; text: qsTr("Save"); enabled: parseFloat(gbField.text.replace(",", ".")) > 0; onClicked: dp.savePlan() }
                    }
                }
            }
            Bars {
                width: parent.width - planWords.width - 22
                anchors.verticalCenter: parent.verticalCenter
                items: dp.heroBars
                highlight: dp.period ? dp.todayIndex : -1
                labels: {
                    const it = dp.heroBars
                    if (!it.length) return []
                    const out = [{ index: 0, text: F.day(it[0].date) }]
                    for (let i = 7; i < it.length - 4; i += 7) if (!dp.period || Math.abs(i - dp.todayIndex) > 3) out.push({ index: i, text: F.day(it[i].date) })
                    if (dp.period && dp.todayIndex >= 0) out.push({ index: dp.todayIndex, text: qsTr("today") })
                    if (!dp.period || dp.todayIndex < it.length - 4) out.push({ index: it.length - 1, text: dp.period ? F.day(it[it.length - 1].date) : qsTr("today") })
                    return out
                }
                Accessible.name: dp.period ? qsTr("Each day of this period on %1").arg(dp.planNet.name) : qsTr("Each day of the last 30 days")
            }
        }
    }

    // ================= By network, and by app =================
    Row {
        visible: NetExtras.present
        width: parent.width
        spacing: 14
        height: Math.max(netCard.implicitHeight, appCard.implicitHeight)
        Card {
            id: netCard
            width: (parent.width - 14) / 2
            height: parent.height
            padding: 14
            spacing: 0
            readonly property real most: Math.max(1, dp.byNet.length ? dp.byNet[0].bytes : 1)
            Heading { text: qsTr("By network · last 30 days"); bottomPadding: 6 }
            Small { visible: dp.byNet.length === 0; width: parent.width; text: qsTr("Nothing counted yet.") }
            Repeater {
                model: dp.byNet
                delegate: Item {
                    id: nRow
                    required property var modelData
                    required property int index
                    width: parent.width
                    height: 44
                    Line { visible: nRow.index > 0 }
                    PathIcon { y: 11; size: 15; lineWidth: 2; color: dp.c.text; path: F.netIcon(nRow.modelData) }
                    Text { x: 24; y: 9; width: parent.width - 24 - nVal.width - nPill.width - 20; elide: Text.ElideRight
                           text: nRow.modelData.name; color: dp.c.text; font.family: dp.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    NetPill { id: nPill; visible: nRow.modelData.metered; anchors.right: nVal.left; anchors.rightMargin: 10; y: 7; text: qsTr("Metered"); tone: "warn"; fontSize: 10.5 }
                    Text { id: nVal; anchors.right: parent.right; y: 9; text: F.bytes(nRow.modelData.bytes); color: dp.c.text; font.family: dp.t.font; font.pixelSize: Theme.fs(12.5) }
                    Rectangle {
                        y: 31; width: parent.width; height: 5; radius: dp.c.square ? 0 : 2.5
                        color: dp.c.mono ? dp.c.bg : Paint.alpha(dp.c.text, 0.08)
                        border.width: dp.c.mono ? 1 : 0; border.color: dp.c.text
                        Rectangle { width: Math.max(4, parent.width * nRow.modelData.bytes / netCard.most); height: parent.height; radius: parent.radius
                                    color: dp.c.mono ? dp.c.text : nRow.modelData.metered ? dp.amber : nRow.index % 2 ? "#64748B" : (dp.t.dark ? "#60A5FA" : dp.blue) }
                    }
                }
            }
        }
        Card {
            id: appCard
            width: parent.width - netCard.width - 14
            height: parent.height
            padding: 14
            spacing: 0
            readonly property real most: Math.max(1, dp.apps.length ? dp.apps[0].bytes : 1)
            Heading { text: qsTr("On metered networks, by app"); bottomPadding: 2 }
            Small { width: parent.width; bottomPadding: 6; text: qsTr("This month") }
            Small { visible: dp.apps.length === 0; width: parent.width; text: qsTr("Nothing on a metered network this month.") }
            Repeater {
                model: dp.apps
                delegate: Item {
                    id: aRow
                    required property var modelData
                    required property int index
                    width: parent.width
                    height: 36
                    Line { visible: aRow.index > 0 }
                    readonly property color tint: ["#EA580C", "#2563EB", "#64748B", "#059669", "#7C3AED"][aRow.index % 5]
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 22; height: 22; radius: dp.c.square ? 0 : 6
                        color: dp.c.mono ? dp.c.bg : Paint.hue(aRow.tint, dp.t, dp.c).soft
                        border.width: dp.c.mono ? 1 : 0; border.color: dp.c.text
                        Text { anchors.centerIn: parent; text: (aRow.modelData.name || "?").charAt(0).toUpperCase(); color: dp.c.mono ? dp.c.text : Paint.hue(aRow.tint, dp.t, dp.c).ink
                               font.family: dp.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
                    }
                    Text { x: 32; anchors.verticalCenter: parent.verticalCenter; width: parent.width * 0.32; elide: Text.ElideRight
                           text: aRow.modelData.name; color: dp.c.text; font.family: dp.t.font; font.pixelSize: Theme.fs(12.5) }
                    Rectangle {
                        x: 32 + parent.width * 0.34; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - aVal.width - 14; height: 5; radius: dp.c.square ? 0 : 2.5
                        color: dp.c.mono ? dp.c.bg : Paint.alpha(dp.c.text, 0.08)
                        border.width: dp.c.mono ? 1 : 0; border.color: dp.c.text
                        Rectangle { width: Math.max(3, parent.width * aRow.modelData.bytes / appCard.most); height: parent.height; radius: parent.radius
                                    color: dp.c.mono ? dp.c.text : aRow.tint }
                    }
                    Text { id: aVal; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: F.bytes(aRow.modelData.bytes); color: dp.c.text
                           font.family: dp.t.font; font.pixelSize: Theme.fs(12) }
                }
            }
        }
    }
    Small {
        width: parent.width
        text: qsTr("Counted on this computer by Zirah’s security service, kept 13 months, never sent anywhere. The phone company’s number wins: it also counts the phone itself and anything else on the plan.")
    }
}
