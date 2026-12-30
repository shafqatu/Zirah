import QtQuick
import Zirah.Ui
import Zirah.Jobs

// The overview, as on the board's "Next 24 hours": a red strip for a job that
// didn't finish, the timeline, three small tiles (today's runs, what's next,
// runs per hour) and your jobs by their next run.
Item {
    id: page
    readonly property var t: Theme.t
    readonly property real now: Jobs.nowMs
    readonly property var mine: (Jobs.list || []).filter(j => j.kind === "yours" || j.kind === "system" || j.kind === "hand")
    readonly property var failed: mine.filter(j => Look.bad(j.lastResult) && !j.running)
    readonly property var byNext: {
        const l = mine.slice()
        l.sort((a, b) => {
            const fa = Look.bad(a.lastResult) ? 0 : 1, fb = Look.bad(b.lastResult) ? 0 : 1
            if (fa !== fb) return fa - fb
            const na = a.paused || !a.next ? 9e15 : a.next, nb = b.paused || !b.next ? 9e15 : b.next
            return na - nb
        })
        return l
    }
    readonly property var soonest: {
        let best = null
        for (const j of mine) if (!j.paused && j.next > now && (!best || j.next < best.next)) best = j
        return best
    }
    readonly property var today: {
        let runs = 0, bad = 0
        const hours = new Array(24).fill(0)
        const day = Look.dayStart(now)
        for (const j of mine) {
            for (const r of (j.history || [])) if (r.start >= day) { runs++; if (Look.bad(r.result)) bad++; hours[new Date(r.start).getHours()]++ }
            if (!j.paused) for (const ms of Jobs.runs(j.key, now, day + 86400000)) hours[new Date(ms).getHours()]++
        }
        return { runs: runs, bad: bad, hours: hours, most: Math.max(1, ...hours) }
    }

    Flickable {
        id: flick
        anchors.fill: parent
        contentHeight: col.height + 32
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: col
            x: 22; y: 16
            width: flick.width - 44
            spacing: 11

            // Header
            Item {
                width: parent.width; height: 46
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 1
                    Text { text: qsTr("Next 24 hours"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
                    Text {
                        text: {
                            const d = new Date(page.now)
                            const head = Look.dateText(page.now) + ", " + Look.clock(page.now)
                            return page.soonest ? qsTr("%1 · next: %2, %3").arg(head).arg(page.soonest.name).arg(Look.inText(page.soonest.next, page.now)) : head
                        }
                        width: page.width - 260; elide: Text.ElideRight
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
                Segmented {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    options: [{ label: qsTr("24 hours"), value: "next" }, { label: qsTr("Week"), value: "week" }]
                    current: "next"
                    onPicked: (v) => win.go(v)
                }
            }

            // What needs a look
            Rectangle {
                visible: page.failed.length > 0
                width: parent.width; height: 40
                radius: Look.ir
                color: Look.tone("bad").soft
                border.width: 1
                border.color: Look.mono ? Look.ink : Look.rgba(Look.tone("bad").fill, 0.45)
                readonly property var job: page.failed[0] || ({})
                PathIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.warn; size: 17; lineWidth: 2.2; color: Look.tone("bad").ink }
                Text {
                    x: 38; anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 38 - alertBtns.width - 20
                    elide: Text.ElideRight
                    textFormat: Text.StyledText
                    text: page.failed.length > 1 ? qsTr("<b>%1 jobs</b> didn’t finish. The newest: %2.").arg(page.failed.length).arg(parent.job.name)
                                                 : qsTr("<b>%1</b> didn’t finish %2: %3.").arg(parent.job.name).arg(Look.atWhen(parent.job.last, page.now)).arg(((parent.job.explain || {}).title || "").toLowerCase())
                    color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Row {
                    id: alertBtns
                    anchors.right: parent.right; anchors.rightMargin: 6; anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    IconBtn { text: qsTr("Show"); onClicked: page.failed.length > 1 ? win.go("failed") : win.openJob(parent.parent.job.key) }
                    IconBtn { primary: true; icon: "play"; text: qsTr("Run again"); onClicked: Jobs.runNow(parent.parent.job.key) }
                }
            }

            // The timeline
            Rectangle {
                id: tlCard
                width: parent.width
                height: tlCol.height + 22
                radius: Look.heroR
                readonly property var hero: Look.heroOf("#EA580C")
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: tlCard.hero.a }
                    GradientStop { position: 1; color: tlCard.hero.b }
                }
                border.width: 1
                border.color: tlCard.hero.border
                Column {
                    id: tlCol
                    x: 16; y: 11
                    width: parent.width - 32
                    spacing: 6
                    Item {
                        width: parent.width; height: 18
                        Row {
                            spacing: 14
                            Text { text: qsTr("What runs when"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                            Text {
                                anchors.baseline: parent.children[0].baseline
                                text: qsTr("%1 to %2").arg(Look.when(page.now - 6 * 3600000, page.now)).arg(Look.dateText(page.now + 86400000) + " " + Look.clock(page.now))
                                color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        Row {
                            anchors.right: parent.right
                            spacing: 14
                            Repeater {
                                model: [{ label: qsTr("Ran fine"), fill: Look.mono ? Look.ink : Look.tone("ok").fill, ring: false },
                                        { label: qsTr("Didn’t finish"), fill: Look.tone("bad").fill, ring: false },
                                        { label: qsTr("Coming"), fill: Look.paper, ring: true }]
                                delegate: Row {
                                    required property var modelData
                                    spacing: 5
                                    Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 9; height: 9; radius: Look.square ? 0 : 4.5; color: modelData.fill; border.width: modelData.ring ? 2 : 0; border.color: Look.mono ? Look.ink : "#EA580C" }
                                    Text { text: modelData.label; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                                }
                            }
                        }
                    }
                    Timeline { width: parent.width; height: implicitHeight; onOpenJob: (key) => win.openJob(key) }
                }
            }

            // Three tiles, as high as the runs-per-hour one needs (its hours under the bars)
            Row {
                width: parent.width
                spacing: 10
                readonly property real w: (width - 20) / 3.25
                readonly property real tileH: Math.max(66, hoursColumn.implicitHeight + 16)
                Rectangle {
                    width: parent.w; height: parent.tileH
                    radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                    Column {
                        x: 13; y: 10; width: parent.width - 26; spacing: 6
                        Row {
                            spacing: 7
                            Text { text: String(page.today.runs); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold }
                            Text {
                                anchors.baseline: parent.children[0].baseline
                                width: Math.max(0, Math.min(implicitWidth, parent.parent.width - parent.children[0].width - 7))
                                elide: Text.ElideRight
                                text: page.today.bad ? qsTr("runs today · %1 didn’t finish").arg(page.today.bad) : qsTr("runs today, all fine")
                                color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                            }
                        }
                        Rectangle {
                            width: parent.width; height: 7; radius: Look.square ? 0 : 3; clip: true
                            color: Look.track
                            Rectangle { width: page.today.runs ? parent.width * (page.today.runs - page.today.bad) / page.today.runs : 0; height: parent.height; color: Look.mono ? Look.ink : Look.tone("ok").fill }
                            Rectangle { anchors.right: parent.right; width: page.today.runs ? parent.width * page.today.bad / page.today.runs : 0; height: parent.height; color: Look.tone("bad").fill }
                        }
                    }
                }
                Rectangle {
                    width: parent.w; height: parent.tileH
                    radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                    readonly property var ic: Look.jobIcon(page.soonest ? Look.hueFor(page.soonest) : "#EA580C")
                    Rectangle {
                        x: 13; anchors.verticalCenter: parent.verticalCenter
                        width: 34; height: 34; radius: Look.ir
                        color: parent.ic.bg; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        PathIcon { anchors.centerIn: parent; path: Look.icons.clock; size: 17; lineWidth: 2; color: parent.parent.ic.ink }
                    }
                    Column {
                        x: 58; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 66
                        spacing: 1
                        Row {
                            spacing: 6
                            Text { text: page.soonest ? Look.clock(page.soonest.next) : "—"; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold }
                            Text { anchors.baseline: parent.children[0].baseline; text: page.soonest ? Look.inText(page.soonest.next, page.now) : ""; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        }
                        Text { width: parent.width; elide: Text.ElideRight; text: page.soonest ? page.soonest.name : qsTr("Nothing planned"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    }
                }
                Rectangle {
                    width: parent.width - 2 * parent.w - 20; height: parent.tileH
                    radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                    Column {
                        id: hoursColumn
                        x: 13; y: 8; width: parent.width - 26; spacing: 3
                        Text { text: qsTr("Runs per hour, today"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        Row {
                            id: hourBars
                            width: parent.width; height: 26
                            spacing: 2
                            Repeater {
                                model: 24
                                delegate: Item {
                                    required property int index
                                    width: (hourBars.width - 23 * 2) / 24; height: 26
                                    readonly property int n: page.today.hours[index]
                                    readonly property bool past: index <= new Date(page.now).getHours()
                                    Rectangle {
                                        anchors.bottom: parent.bottom
                                        width: parent.width
                                        height: parent.n ? 3 + parent.n / page.today.most * 22 : 2
                                        radius: Look.square ? 0 : 1
                                        color: Look.mono ? (parent.past ? Look.ink : Look.paper) : (parent.past ? "#EA580C" : Look.rgba("#EA580C", Look.dark ? 0.4 : 0.35))
                                        border.width: Look.mono && !parent.past ? 1 : 0
                                        border.color: Look.ink
                                    }
                                }
                            }
                        }
                        Item {
                            width: parent.width; height: Math.ceil(Theme.fs(10) * 1.3)   // (the hours drawn at 12 px fit in it)
                            Repeater {
                                model: ["0:00", "6:00", "12:00", "18:00", "24:00"]
                                delegate: Text {
                                    required property string modelData
                                    required property int index
                                    x: index === 0 ? 0 : (index === 4 ? parent.width - width : parent.width * index / 4 - width / 2)
                                    text: modelData; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10)
                                }
                            }
                        }
                    }
                }
            }

            // Your jobs, by next run
            Item {
                width: parent.width; height: 20
                Row {
                    x: 8; spacing: 8
                    Text { text: qsTr("Your jobs"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.Bold }
                    Text { text: qsTr("· by next run"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                }
                Text { anchors.right: parent.right; anchors.rightMargin: 300; text: qsTr("Last 14 runs"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
            }
            Column {
                width: parent.width
                Repeater {
                    model: page.byNext
                    delegate: JobRow {
                        required property var modelData
                        width: col.width
                        job: modelData
                        hot: Look.bad(modelData.lastResult) && !modelData.running
                        onOpen: win.openJob(modelData.key)
                    }
                }
                Text {
                    visible: page.byNext.length === 0
                    x: 8; topPadding: 8
                    text: qsTr("No jobs yet. New job makes one; Import a crontab brings old ones over.")
                    color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }
    }
    ScrollBar { flickable: flick; anchors.right: parent.right; anchors.top: parent.top; anchors.bottom: parent.bottom; anchors.margins: 4; width: 10 }
}
