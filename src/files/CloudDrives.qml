import QtQuick
import Zirah.Ui
import Zirah.Clouds
import Zirah.Files
import "CloudParts.js" as P

// All drives (the board's "All drives" step): one page for every drive:
// how full, what's kept here, this week's traffic, and three plain choices
// about space, metered networks and pictures of online-only files.
// Adding a drive happens in Control Panel › Accounts, like Mail's accounts.
Item {
    id: page
    required property var host
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: c.mono
    readonly property var s: Clouds.state
    readonly property var drives: Clouds.drives
    readonly property var settings: s.settings || ({})
    readonly property real keptBytes: { let n = 0; for (const d of drives) for (const k of (d.kept || [])) n += k.bytes || 0; return n }
    readonly property real cacheBytes: { let n = 0; for (const d of drives) n += d.cacheBytes || 0; return n }

    // A ring: how full a drive is
    component Ring: Canvas {
        property real part: 0
        property color ink: page.c.accent
        width: 56; height: 56
        onPartChanged: requestPaint()
        onInkChanged: requestPaint()
        onPaint: {
            const g = getContext("2d")
            g.reset()
            const r = width / 2 - 5
            g.lineWidth = 7
            g.strokeStyle = page.mono ? page.c.text : (page.t.dark ? "rgba(255,255,255,0.12)" : "rgba(15,23,42,0.1)")
            g.beginPath(); g.arc(width / 2, height / 2, r, 0, Math.PI * 2); g.stroke()
            if (page.mono) { g.lineWidth = 5; g.strokeStyle = page.c.bg; g.beginPath(); g.arc(width / 2, height / 2, r, 0, Math.PI * 2); g.stroke(); g.lineWidth = 7; g.strokeStyle = page.c.text }
            else g.strokeStyle = ink
            g.lineCap = page.c.square ? "butt" : "round"
            g.beginPath(); g.arc(width / 2, height / 2, r, -Math.PI / 2, -Math.PI / 2 + Math.PI * 2 * Math.max(0.01, Math.min(1, part))); g.stroke()
        }
    }
    component Head: Text { color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
    component Small: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Card: Rectangle {
        default property alias content: inner.data
        height: inner.implicitHeight + 28
        radius: page.c.radius
        color: page.mono ? page.c.bg : page.c.card
        border.width: 1; border.color: page.mono ? page.c.text : page.c.cardBorder
        Column { id: inner; x: 14; y: 14; width: parent.width - 28; spacing: 8 }
    }

    Flickable {
        id: scroller
        anchors.fill: parent
        contentHeight: col.implicitHeight + 40
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            x: 20; y: 18
            width: scroller.width - 40
            spacing: 14

            Item {
                width: parent.width; height: Math.max(titleCol.implicitHeight, addBtn.height)
                Column {
                    id: titleCol
                    spacing: 3
                    Text { text: qsTr("Cloud drives"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                    Small {
                        text: page.drives.length === 0 ? qsTr("No cloud drives yet.")
                              : (page.drives.length === 1 ? qsTr("1 drive · %1 of it on this computer").arg(P.size(page.keptBytes + page.cacheBytes))
                                                           : qsTr("%1 drives · %2 of them on this computer").arg(page.drives.length).arg(P.size(page.keptBytes + page.cacheBytes)))
                                + " · " + (!Clouds.online ? qsTr("offline") : Clouds.paused ? qsTr("paused") : Clouds.metered ? qsTr("metered network: uploads wait") : qsTr("everything up to date"))
                    }
                }
                Row {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    PushButton {
                        visible: page.drives.length > 0
                        fontSize: 12; text: Clouds.paused ? qsTr("Resume") : qsTr("Pause all")
                        onClicked: Clouds.ask("pause", { on: !Clouds.paused }, () => {})
                    }
                    PushButton {
                        id: addBtn
                        primary: true; fontSize: 12; text: qsTr("Add a cloud drive…")
                        onClicked: { const why = Clouds.openAccounts("add"); if (why) page.host.toast(why) }
                    }
                }
            }

            // Each drive
            Flow {
                width: parent.width
                spacing: 14
                Repeater {
                    model: page.drives
                    delegate: Card {
                        required property var modelData
                        readonly property var d: modelData
                        width: Math.floor((col.width - 14) / 2)
                        Row {
                            width: parent.width; spacing: 12
                            Ring { part: P.used(d); ink: P.almostFull(d) ? (page.t.danger || "#DC2626") : P.hue(d.kind) }
                            Column {
                                width: parent.width - 68; spacing: 3
                                anchors.verticalCenter: parent.verticalCenter
                                Item {
                                    width: parent.width; height: nameText.implicitHeight
                                    Head { id: nameText; text: d.name; width: parent.width - pill.width - 6; elide: Text.ElideRight }
                                    Text {
                                        id: pill
                                        anchors.right: parent.right
                                        text: P.almostFull(d) ? qsTr("%1 left").arg(P.size(P.freeBytes(d))) : d.status === "ok" ? qsTr("Up to date") : P.statusLine(d, page.s)
                                        color: P.almostFull(d) ? page.t.danger : page.c.muted
                                        font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                                    }
                                }
                                Small { width: parent.width; text: P.whoLine(d) + (d.experimental ? " · " + qsTr("experimental") : "") }
                                Small {
                                    width: parent.width
                                    color: page.c.text
                                    text: (d.quota && d.quota.total > 0) ? qsTr("%1 of %2 used").arg(P.size(d.quota.used)).arg(P.size(d.quota.total)) : qsTr("The service doesn’t say how full it is.")
                                }
                                Small {
                                    width: parent.width
                                    text: (d.kept || []).length ? qsTr("Kept here: %1 · %2").arg((d.kept || []).map((k) => k.path.split("/").pop()).join(", ")).arg(P.size((d.kept || []).reduce((n, k) => n + (k.bytes || 0), 0)))
                                                                : qsTr("Nothing kept here yet")
                                }
                                Small { width: parent.width; text: qsTr("Fetched lately: %1 · cleared after %2 days").arg(P.size(d.cacheBytes)).arg(page.settings.cacheDays || 30) }
                            }
                        }
                        Row {
                            spacing: 8
                            PushButton { fontSize: 11.5; text: qsTr("Open"); enabled: d.mounted === true; onClicked: page.host.openCloud(d.mount) }
                            PushButton { fontSize: 11.5; text: qsTr("Recently deleted"); onClicked: page.host.showCloudPage("bin:" + d.id) }
                        }
                    }
                }
            }

            Row {
                width: parent.width; spacing: 14
                // On this computer
                Card {
                    id: onCard
                    width: Math.floor((col.width - 14) * 0.55)
                    readonly property var disk: FileOps.disk
                    readonly property real total: Math.max(1, disk.total || 1)
                    readonly property real usedAll: Math.max(0, (disk.total || 0) - (disk.free || 0))
                    readonly property real rest: Math.max(0, usedAll - page.keptBytes - page.cacheBytes)
                    Item {
                        width: parent.width; height: onHead.implicitHeight
                        Head { id: onHead; text: qsTr("On this computer") }
                        Small { anchors.right: parent.right; anchors.baseline: onHead.baseline; text: qsTr("%1 disk · %2 free").arg(P.size(onCard.disk.total)).arg(P.size(onCard.disk.free)) }
                    }
                    Rectangle {
                        id: diskBar
                        width: parent.width; height: 10
                        radius: page.c.square ? 0 : 5
                        clip: true
                        color: page.mono ? "transparent" : (page.t.dark ? Qt.rgba(1, 1, 1, 0.12) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.1))
                        border.width: page.mono ? 1 : 0; border.color: page.c.text
                        Row {
                            height: parent.height
                            Rectangle { width: diskBar.width * onCard.rest / onCard.total; height: parent.height; color: page.mono ? page.c.muted : "#64748B" }
                            Rectangle { width: diskBar.width * page.keptBytes / onCard.total; height: parent.height; color: page.mono ? page.c.text : page.c.ok }
                            Rectangle { width: diskBar.width * page.cacheBytes / onCard.total; height: parent.height; color: page.mono ? page.c.text : page.c.accent }
                        }
                    }
                    Repeater {
                        model: [
                            { label: qsTr("Zirah, apps and your files"), bytes: onCard.rest, hue: "#64748B" },
                            { label: qsTr("Kept cloud folders"), bytes: page.keptBytes, hue: page.c.ok },
                            { label: qsTr("Fetched cloud files (up to %1 GB)").arg(page.settings.cacheGB || 10), bytes: page.cacheBytes, hue: page.c.accent }
                        ]
                        delegate: Item {
                            required property var modelData
                            width: parent.width; height: legend.implicitHeight
                            Rectangle { y: 4; width: 9; height: 9; radius: page.c.square ? 0 : 4.5; color: page.mono ? page.c.text : modelData.hue }
                            Small { id: legend; x: 16; text: modelData.label; color: page.c.text }
                            Small { anchors.right: parent.right; text: P.size(modelData.bytes) }
                        }
                    }
                }
                // This week
                Card {
                    id: weekCard
                    width: Math.floor((col.width - 14) * 0.45)
                    readonly property var days: {
                        const out = []
                        const traffic = page.s.traffic || ({})
                        for (let i = 6; i >= 0; --i) {
                            const day = new Date(Date.now() - i * 86400000)
                            const key = day.toISOString().slice(0, 10)
                            let up = 0, down = 0
                            const t = traffic[key] || ({})
                            for (const id in t) { up += t[id].up || 0; down += t[id].down || 0 }
                            out.push({ name: Say.date(day, "ddd"), up: up, down: down })
                        }
                        return out
                    }
                    readonly property real peak: Math.max(1, ...days.map((d) => Math.max(d.up, d.down)))
                    Head { text: qsTr("This week") }
                    Row {
                        id: chart
                        width: parent.width; height: 70
                        spacing: 4
                        Repeater {
                            model: weekCard.days
                            delegate: Item {
                                required property var modelData
                                width: (chart.width - 24) / 7; height: chart.height
                                Row {
                                    anchors.bottom: dayName.top; anchors.bottomMargin: 3
                                    anchors.horizontalCenter: parent.horizontalCenter
                                    spacing: 2
                                    Rectangle { anchors.bottom: parent.bottom; width: 6; height: Math.max(2, 50 * modelData.up / weekCard.peak); color: page.mono ? page.c.text : page.c.accent; radius: page.c.square ? 0 : 1.5 }
                                    Rectangle { anchors.bottom: parent.bottom; width: 6; height: Math.max(2, 50 * modelData.down / weekCard.peak); color: page.mono ? page.c.muted : page.c.ok; radius: page.c.square ? 0 : 1.5 }
                                }
                                Small { id: dayName; anchors.bottom: parent.bottom; anchors.horizontalCenter: parent.horizontalCenter; text: modelData.name; font.pixelSize: Theme.fs(10) }
                            }
                        }
                    }
                    Small {
                        width: parent.width
                        text: qsTr("Sent %1 · Fetched %2. Network Monitor shows it as “Cloud drives”.")
                              .arg(P.size(weekCard.days.reduce((n, d) => n + d.up, 0))).arg(P.size(weekCard.days.reduce((n, d) => n + d.down, 0)))
                    }
                }
            }

            // How Files keeps cloud files
            Card {
                width: parent.width
                Head { text: qsTr("How Files keeps cloud files") }
                Grid {
                    width: parent.width
                    columns: 2; columnSpacing: 20; rowSpacing: 12
                    verticalItemAlignment: Grid.AlignVCenter
                    Column {
                        width: parent.width * 0.45; spacing: 2
                        Text { text: qsTr("Files you open but don’t keep"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Small { width: parent.width; text: qsTr("Stay here up to %1 days after you last open them, oldest cleared first.").arg(page.settings.cacheDays || 30) }
                    }
                    Segmented {
                        options: [{ label: qsTr("Up to 5 GB"), value: 5 }, { label: qsTr("Up to 10 GB"), value: 10 }, { label: qsTr("Up to 25 GB"), value: 25 }]
                        current: page.settings.cacheGB || 10
                        onPicked: (v) => Clouds.ask("settings", { cacheGB: v }, () => {})
                    }
                    Column {
                        width: parent.width * 0.45; spacing: 2
                        Text { text: qsTr("On a metered network"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Small { width: parent.width; text: qsTr("Uploads and kept folders wait for another network; files over 50 MB ask first.") }
                    }
                    Segmented {
                        options: [{ label: qsTr("Wait"), value: "wait" }, { label: qsTr("Only what I open"), value: "open" }, { label: qsTr("As usual"), value: "normal" }]
                        current: page.settings.metered || "open"
                        onPicked: (v) => Clouds.ask("settings", { metered: v }, () => {})
                    }
                    Column {
                        width: parent.width * 0.45; spacing: 2
                        Text { text: qsTr("Pictures of online-only files"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Small { width: parent.width; text: qsTr("A whole file is never fetched just to draw its picture; Search and Backup leave online-only files alone too.") }
                    }
                    Segmented {
                        options: [{ label: qsTr("Icons only"), value: "icons" }]
                        current: "icons"
                    }
                }
            }
        }
    }
}
