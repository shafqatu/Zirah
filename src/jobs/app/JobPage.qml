import QtQuick
import Zirah.Ui
import Zirah.Jobs

// One job, as on the board's "A job" and "Didn't finish": when it runs in
// words with its cron and systemd text and the next runs (or, when its last
// run didn't finish, what happened in plain words and the last 14 runs), how
// long the last 40 took, its settings, and each run's log from the journal,
// live while it runs.
Item {
    id: page
    property string key: ""
    readonly property var job: Jobs.list ? Jobs.job(key) : ({})
    readonly property var t: Theme.t
    readonly property real now: Jobs.nowMs
    readonly property color hue: job.kind === "own" ? "#64748B" : Look.hueFor(job)
    readonly property bool failedHero: Look.bad(job.lastResult) && !job.running
    readonly property var history: job.history || []
    readonly property bool busy: (Jobs.busy || []).includes(key)
    // A "Back up lockers" job: Lockers' last run, locker by locker
    readonly property bool lockersJob: /^\s*(?:\/usr\/bin\/)?zirah-lockers\s+backup(\s|$)/.test(job.command || "")
    readonly property var lockersRun: { job.last; job.running; return lockersJob ? Jobs.lockersRun() : ({}) }
    readonly property var lockerRows: lockersRun.rows || []
    function sizeWords(b) {
        if (!b) return qsTr("0 B")
        const u = [qsTr("B"), qsTr("KB"), qsTr("MB"), qsTr("GB"), qsTr("TB")]
        let i = 0
        while (b >= 1000 && i < 4) { b /= 1000; i++ }
        return (b >= 10 || i === 0 ? Math.round(b) : b.toFixed(1)) + " " + u[i]
    }

    // The runs to look at: now (when running), the last few, and the newest that didn't finish
    readonly property var tabs: {
        const out = []
        if (job.running) out.push({ label: qsTr("Now"), start: job.runningSince || now - 1000, end: 0, result: "running", live: true })
        const h = history.slice().reverse()
        for (const r of h.slice(0, 3)) out.push({ label: Look.when(r.start, now), start: r.start, end: r.end, result: r.result, tail: r.tail || [], code: r.code, why: r.why })
        const bad = h.find(r => Look.bad(r.result))
        if (bad && !out.some(x => x.start === bad.start)) out.push({ label: Look.when(bad.start, now), start: bad.start, end: bad.end, result: bad.result, tail: bad.tail || [], code: bad.code, why: bad.why })
        if (out.length === 0 && job.kind === "own") out.push({ label: qsTr("Recent"), start: 0, end: 0, result: job.lastResult || "", recent: true })
        return out
    }
    property int tab: 0
    readonly property var run: tabs[Math.min(tab, tabs.length - 1)] || ({})
    // Which run is shown. The tabs are made again as the minute turns (their
    // labels); the log is read again only when the run itself is another
    readonly property string runId: run.start === undefined ? "" : run.start + "/" + (run.end || 0) + (run.live ? "/live" : "") + (run.recent ? "/recent" : "")
    property var lines: []
    property bool loading: false
    property int following: 0
    onKeyChanged: { tab = 0; lines = []; askLog() }
    onRunIdChanged: askLog()
    function askLog() {
        if (!key || run.start === undefined) { Jobs.unfollow(following); following = 0; return }
        loading = true
        // A running job's lines arrive as it prints them (journalctl --follow);
        // a finished run's are read once
        if (run.live) following = Jobs.follow(key, run.start)
        else { Jobs.unfollow(following); following = 0; Jobs.log(key, run.start, run.end || 0) }
    }
    Component.onDestruction: Jobs.unfollow(following)
    Connections {
        target: Jobs
        function onLogReady(k, from, got) {
            if (k !== page.key || Math.abs(from - (page.run.start || 0)) > 1) return
            page.lines = got
            page.loading = false
        }
    }
    // "12 s so far" moves each second while a running job's page is on screen
    property real liveNow: 0
    Timer { interval: 1000; repeat: true; triggeredOnStart: true; running: page.run.live === true && Jobs.shown && !Jobs.sample; onTriggered: page.liveNow = Jobs.nowMs }

    readonly property var chart: history.slice(-40)
    readonly property real most: Math.max(1, ...chart.map(r => r.end - r.start))
    readonly property real usual: {
        const ok = chart.filter(r => r.result === "ok").map(r => r.end - r.start).sort((a, b) => a - b)
        return ok.length ? ok[Math.floor(ok.length / 2)] : 0
    }
    readonly property int okCount: chart.filter(r => r.result === "ok").length
    readonly property int badCount: chart.filter(r => Look.bad(r.result)).length

    readonly property var facts: {
        const j = job
        const out = []
        const where = j.where === "box" ? qsTr("The %1, as %2").arg(j.whereLabel).arg(Jobs.user) : j.where === "container" ? qsTr("The container %1").arg(j.target)
                    : j.where === "system" ? qsTr("The system (root)") : qsTr("Your account, as %1").arg(Jobs.user)
        out.push({ icon: j.where === "system" ? "lock" : (j.where === "zirah" ? "user" : "box"), label: qsTr("Runs in"), value: where })
        if (j.command) out.push({ icon: "terminal", label: qsTr("Command"), value: j.command, mono: true })
        if (j.kind === "own" || j.kind === "hand") {
            if (j.unitName) out.push({ icon: "clock", label: qsTr("Timer"), value: j.unitName, mono: true })
            out.push({ icon: "info", label: qsTr("Comes from"), value: j.kind === "own" ? qsTr("Zirah’s sealed system; an update can change it") : qsTr("A timer you made in ~/.config/systemd/user") })
            return out
        }
        if (!j.loginJob && !j.startupJob) out.push({ icon: "moon", label: qsTr("If it was off"), value: j.catchUp ? qsTr("Runs when the computer is back") : qsTr("Skips that run") })
        out.push({ icon: "logout", label: qsTr("Logged out"), value: j.kind === "system" ? qsTr("Runs anyway (a system job)") : (Jobs.linger ? qsTr("Keeps running") : qsTr("Waits until you log in")) })
        out.push({ icon: "timer", label: qsTr("Stops after"), value: j.limitMinutes > 0 ? (j.limitMinutes % 60 === 0 ? (j.limitMinutes === 60 ? qsTr("1 hour") : qsTr("%1 hours").arg(j.limitMinutes / 60)) : qsTr("%1 minutes").arg(j.limitMinutes)) : qsTr("No time limit") })
        const waits = []
        if (j.waitNetwork) waits.push(qsTr("the network"))
        if (j.needPower) waits.push(qsTr("mains power"))
        if (j.avoidMetered) waits.push(qsTr("a network that isn’t metered"))
        if (waits.length) out.push({ icon: "network", label: qsTr("Waits for"), value: waits.join(", ") })
        if (j.wake) out.push({ icon: "wake", label: qsTr("Wakes"), value: qsTr("The computer, to run") })
        out.push({ icon: "bell", label: qsTr("Tells you"), value: ({ first: qsTr("When it fails, the first time"), every: qsTr("Every time it fails"), all: qsTr("After every run"), never: qsTr("Never") })[j.notify] || "" })
        return out
    }

    Column {
        id: col
        x: 22; y: 16
        width: page.width - 44
        height: page.height - 32
        spacing: 11

        // Header: the job, where it runs, where it came from, and its buttons
        Item {
            width: parent.width; height: 46
            Rectangle {
                id: icon
                anchors.verticalCenter: parent.verticalCenter
                width: 40; height: 40; radius: Look.ir
                readonly property var ic: Look.jobIcon(page.hue)
                color: ic.bg; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                PathIcon { anchors.centerIn: parent; path: Look.icons[page.job.icon || "jobs"] || Look.icons.jobs; size: 21; lineWidth: 2; color: icon.ic.ink }
            }
            Column {
                id: headCol
                anchors.left: icon.right; anchors.leftMargin: 12
                anchors.right: buttons.left; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                // Chips that don't fit beside the buttons are left out, "In your
                // account" before where the job came from ("Workflow: …")
                readonly property bool roomForSource: backLink.width + 8 + sourceTag.implicitWidth <= width
                readonly property bool roomForWhere: backLink.width + 8 + whereTag.implicitWidth + (sourceTag.wanted ? 8 + sourceTag.implicitWidth : 0) <= width
                Row {
                    spacing: 8
                    Text {
                        id: backLink
                        anchors.verticalCenter: parent.verticalCenter
                        text: "‹ " + (page.job.kind === "system" || page.job.kind === "own" ? qsTr("System jobs") : qsTr("Your jobs"))
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                        MouseArea { id: backMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.run("back") }
                        HoverTip { target: backLink; hovered: backMouse.containsMouse; command: "back"; text: qsTr("Back") }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Back")
                    }
                    Tag {
                        id: whereTag
                        readonly property var w: Look.whereTag(page.job)
                        visible: headCol.roomForWhere
                        anchors.verticalCenter: parent.verticalCenter
                        height: 20; kind: "plain"; fontSize: 11
                        text: page.job.where === "box" ? qsTr("In the %1").arg(page.job.whereLabel) : page.job.where === "container" ? qsTr("In the container %1").arg(page.job.target)
                            : page.job.where === "system" ? qsTr("As the system") : qsTr("In your account")
                        letter: w.letter; letterBg: w.letterBg; icon: w.icon
                    }
                    Tag {
                        id: sourceTag
                        readonly property bool wanted: (page.job.sourceLabel || "") !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        visible: wanted && headCol.roomForSource
                        height: 20; kind: "plain"; fontSize: 11
                        text: page.job.sourceLabel || ""
                        icon: page.job.source === "import" || page.job.source === "crontab" ? "imp" : (page.job.source === "workflow" ? "repeat" : (page.job.kind === "own" ? "lock" : "plus"))
                    }
                }
                Text { width: parent.width; elide: Text.ElideRight; text: page.job.name || ""; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold }
            }
            Row {
                id: buttons
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                IconBtn { visible: page.job.running === true; icon: "stop"; text: qsTr("Stop"); command: "stop"; onClicked: win.run(command) }
                IconBtn { visible: !page.job.running && page.job.canRun !== false; icon: "play"; text: qsTr("Run now"); primary: !page.failedHero; enabled: !page.busy; command: "runNow"; onClicked: win.run(command) }
                IconBtn { visible: page.job.canPause === true; icon: page.job.paused ? "play" : "pause"; text: page.job.paused ? qsTr("Resume") : qsTr("Pause"); command: "pause"; onClicked: win.run(command) }
                IconBtn { visible: (page.job.workflowId || "") !== ""; icon: "open"; text: qsTr("Open in Zirah Workflows"); command: "openWorkflow"; onClicked: win.run(command) }
                IconBtn { visible: page.job.editable === true; icon: "pen"; text: qsTr("Edit"); command: "edit"; onClicked: win.run(command) }
                IconBtn { visible: page.job.canDelete === true; icon: "trash"; text: qsTr("Delete"); command: "delete"; onClicked: win.run(command) }
            }
        }

        // When it runs (or what went wrong)
        Rectangle {
            id: hero
            visible: !page.failedHero
            width: parent.width; height: Math.max(whenCol.height, nextCol.height) + 26
            radius: Look.heroR
            readonly property var w: Look.heroOf(page.hue)
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: hero.w.a }
                GradientStop { position: 1; color: hero.w.b }
            }
            border.width: 1; border.color: w.border
            Column {
                id: whenCol
                x: 16; y: 13
                width: parent.width - 32 - 250
                spacing: 8
                Text { text: qsTr("WHEN IT RUNS"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6 }
                Text { width: parent.width; wrapMode: Text.Wrap; text: page.job.words || ""; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                Repeater {
                    model: win.scheduleLines(page.job)
                    delegate: Row {
                        required property var modelData
                        required property int index
                        spacing: 8
                        Text { width: 58; anchors.verticalCenter: parent.verticalCenter; text: modelData.kind; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        Rectangle {
                            anchors.verticalCenter: parent.verticalCenter
                            width: codeText.implicitWidth + 20; height: 26
                            radius: Look.square ? 0 : 4
                            color: Look.code; border.width: 1; border.color: Look.mono ? Look.ink : Look.line
                            Text { id: codeText; anchors.centerIn: parent; text: modelData.text; color: Theme.c.text; font.family: page.t.monoFont || "monospace"; font.pixelSize: Theme.fs(12.5) }
                        }
                        PathIcon {
                            id: copyIcon
                            anchors.verticalCenter: parent.verticalCenter
                            path: Look.icons.copy; size: 13; lineWidth: 2; color: Theme.c.muted
                            readonly property string command: "copySchedule:" + index
                            MouseArea { id: copyMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.run(copyIcon.command) }
                            HoverTip { target: copyIcon; hovered: copyMouse.containsMouse; text: qsTr("Copy") }
                            Accessible.role: Accessible.Button
                            Accessible.name: qsTr("Copy")
                        }
                    }
                }
            }
            Column {
                id: nextCol
                anchors.right: parent.right; anchors.rightMargin: 16; y: 13
                width: 236
                spacing: 4
                Text { text: page.job.paused ? qsTr("PAUSED") : qsTr("NEXT"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6 }
                Repeater {
                    model: page.job.paused ? [] : (page.job.loginJob ? [] : (page.job.nextRuns || []))
                    delegate: Row {
                        required property var modelData
                        required property int index
                        spacing: 8
                        Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: Look.square ? 0 : 3.5; color: index === 0 ? hero.w.mid : "transparent"; border.width: 1.5; border.color: hero.w.mid }
                        Text { width: 100; text: Look.sameDay(modelData, page.now) ? qsTr("%1 today").arg(Look.clock(modelData)) : Look.when(modelData, page.now); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: index === 0 ? Font.DemiBold : Font.Normal }
                        Text { text: Look.inText(modelData, page.now); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                    }
                }
                Text {
                    visible: page.job.paused === true || page.job.loginJob === true
                    width: parent.width; wrapMode: Text.Wrap
                    text: page.job.paused ? qsTr("It keeps its schedule but doesn’t run until you resume it.") : qsTr("Each time you log in.")
                    color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }
        Rectangle {
            id: badHero
            visible: page.failedHero
            width: parent.width; height: Math.max(badLeft.height, badRight.height) + 28
            radius: Look.heroR
            readonly property var deep: Look.deepOf("#DC2626")
            readonly property var lastRun: page.history.length ? page.history[page.history.length - 1] : ({})
            readonly property var why: page.job.explain || ({})
            gradient: Gradient {
                orientation: Gradient.Horizontal
                GradientStop { position: 0; color: badHero.deep.a }
                GradientStop { position: 1; color: badHero.deep.b }
            }
            border.width: Look.mono || Look.classic ? 1 : 0; border.color: deep.border
            Column {
                id: badLeft
                x: 18; y: 14
                width: parent.width - 36 - 230
                spacing: 7
                Row {
                    spacing: 8
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.warn; size: 20; lineWidth: 2.2; color: badHero.deep.text }
                    Text { text: qsTr("Didn’t finish at %1").arg(Look.whenLong(badHero.lastRun.start, page.now).replace(qsTr("Today "), "") + (Look.sameDay(badHero.lastRun.start || 0, page.now) ? qsTr(" today") : "")); color: badHero.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: {
                        const r = badHero.lastRun
                        const took = Look.took((r.end || 0) - (r.start || 0))
                        const usual = page.usual ? qsTr(" Other runs took about %1.").arg(Look.took(page.usual)) : ""
                        return r.result === "limit" ? qsTr("Stopped at its time limit after %1.").arg(took) : qsTr("Stopped after %1 with code %2.").arg(took).arg(r.code) + usual
                    }
                    color: badHero.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Rectangle {
                    width: parent.width; height: whyCol.height + 18
                    radius: Look.ir
                    color: Look.mono ? "transparent" : Qt.rgba(1, 1, 1, 0.12)
                    border.width: 1; border.color: Look.mono ? Look.paper : Qt.rgba(1, 1, 1, 0.22)
                    Column {
                        id: whyCol
                        x: 12; y: 9; width: parent.width - 24; spacing: 3
                        Text { text: badHero.why.title || qsTr("In plain words"); color: badHero.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
                            text: (badHero.why.text || "") + (page.job.next && !page.job.paused ? " " + qsTr("It runs again %1, or run it now.").arg(Look.inText(page.job.next, page.now)) : "")
                            color: badHero.deep.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                    }
                }
            }
            Column {
                id: badRight
                anchors.right: parent.right; anchors.rightMargin: 18; y: 14
                width: 214
                spacing: 8
                Text { text: qsTr("THE LAST 14 RUNS"); color: badHero.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6 }
                Grid {
                    columns: 7; spacing: 5
                    Repeater {
                        model: page.history.slice(-14)
                        delegate: Rectangle {
                            required property var modelData
                            readonly property bool bad: Look.bad(modelData.result)
                            width: (214 - 30) / 7; height: 24; radius: Look.square ? 0 : 4
                            color: bad ? "#FFFFFF" : (Look.mono ? "transparent" : Qt.rgba(1, 1, 1, 0.18))
                            border.width: Look.mono || !bad ? 1 : 0; border.color: Look.mono ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.22)
                            Text { anchors.centerIn: parent; text: new Date(modelData.start).getDate(); color: parent.bad ? (Look.mono ? "#000000" : "#B91C1C") : "#FFFFFF"; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold }
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("%1 fine, %2 didn’t finish").arg(page.history.slice(-14).filter(r => r.result === "ok").length).arg(page.history.slice(-14).filter(r => Look.bad(r.result)).length)
                    color: badHero.deep.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                }
                Rectangle {
                    width: againRow.implicitWidth + 24; height: 30
                    radius: Look.square ? 0 : 7
                    color: "#FFFFFF"
                    Row {
                        id: againRow
                        anchors.centerIn: parent; spacing: 6
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons.play; size: 13; lineWidth: 2.3; color: Look.mono ? "#000000" : "#7F1D1D" }
                        Text { text: qsTr("Run again now"); color: Look.mono ? "#000000" : "#7F1D1D"; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    }
                    readonly property string command: "runNow"
                    MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run(parent.command) }
                    Accessible.role: Accessible.Button; Accessible.name: qsTr("Run again now")
                }
            }
        }

        Item {
            width: parent.width
            height: col.height - y
            // Left: how it went, and its settings
            Column {
                id: leftCol
                width: 324; height: parent.height
                spacing: 11
                Rectangle {
                    id: chartCard
                    visible: page.chart.length > 0
                    width: parent.width; height: chartCol.height + 20
                    radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                    Column {
                        id: chartCol
                        x: 13; y: 10; width: parent.width - 26; spacing: 7
                        Row {
                            spacing: 8
                            Text { text: qsTr("How long it took"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text { anchors.baseline: parent.children[0].baseline; text: (page.chart.length === 1 ? qsTr("the last run") : qsTr("the last %1 runs").arg(page.chart.length)); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                        }
                        Item {
                            width: parent.width; height: 58
                            Row {
                                anchors.bottom: parent.bottom
                                width: parent.width
                                spacing: 2
                                Repeater {
                                    model: page.chart
                                    delegate: Rectangle {
                                        required property var modelData
                                        readonly property bool bad: Look.bad(modelData.result)
                                        anchors.bottom: parent.bottom
                                        width: Math.max(2, (chartCol.width - 2 * 39) / 40)
                                        height: bad ? 54 : Math.max(3, (modelData.end - modelData.start) / page.most * 54)
                                        radius: Look.square ? 0 : 1
                                        color: bad ? Look.tone("bad").fill : (Look.mono ? Look.ink : (Look.dark ? Look.mix(page.hue, "#FFFFFF", 0.25) : Look.heroOf(page.hue).mid))
                                    }
                                }
                            }
                            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
                            Rectangle {
                                visible: page.usual > 0
                                y: parent.height - 1 - page.usual / page.most * 54
                                width: parent.width; height: 1
                                color: Look.mono ? Look.ink : Theme.c.muted; opacity: 0.6
                            }
                        }
                        Row {
                            spacing: 6
                            Tag { kind: "ok"; icon: "check"; text: qsTr("%1 fine").arg(page.okCount) }
                            Tag { visible: page.badCount > 0; kind: "bad"; icon: "warn"; text: qsTr("%1 didn’t finish").arg(page.badCount) }
                            Tag { visible: page.usual > 0; kind: "none"; icon: "clock"; text: qsTr("usually %1").arg(Look.took(page.usual)) }
                        }
                    }
                }
                Rectangle {
                    width: parent.width
                    height: parent.height - (chartCard.visible ? chartCard.height + 11 : 0)
                    radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                    clip: true
                    Column {
                        x: 13; y: 4; width: parent.width - 26
                        Repeater {
                            model: page.facts
                            delegate: Item {
                                required property var modelData
                                required property int index
                                width: parent.width; height: Math.max(30, val.height + 14)
                                Rectangle { visible: index > 0; width: parent.width; height: 1; color: Look.line }
                                PathIcon { y: 8; path: Look.icons[modelData.icon] || ""; size: 14; lineWidth: 2; color: Theme.c.muted }
                                Text { x: 24; y: 7; width: 92; text: modelData.label; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                                Text {
                                    id: val
                                    x: 122; y: 7; width: parent.width - 122
                                    // Words break between words; a command anywhere
                                    text: modelData.value; wrapMode: modelData.mono ? Text.WrapAnywhere : Text.Wrap
                                    color: Theme.c.text; font.family: modelData.mono ? (page.t.monoFont || "monospace") : page.t.font; font.pixelSize: Theme.fs(modelData.mono ? 11.5 : 12)
                                }
                            }
                        }
                    }
                }
            }
            // Right, on a "Back up lockers" job: the last run's lockers, one by one
            Rectangle {
                id: lockersCard
                visible: page.lockerRows.length > 0
                anchors.left: leftCol.right; anchors.leftMargin: 12
                width: parent.width - leftCol.width - 12; height: visible ? lkCol.height + 18 : 0
                radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                readonly property int kept: page.lockerRows.filter(r => r.result === "ok").length
                Column {
                    id: lkCol
                    x: 13; y: 9; width: parent.width - 26
                    Item {
                        width: parent.width; height: 28
                        Row {
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 8
                            Text {
                                anchors.verticalCenter: parent.verticalCenter
                                text: (page.lockersRun.by === "job" ? qsTr("Last run") : qsTr("Back up now")) + " · " + Look.when(page.lockersRun.start, page.now)
                                      + " · " + qsTr("took %1").arg(Look.took(page.lockersRun.end - page.lockersRun.start))
                                color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            }
                            Tag {
                                anchors.verticalCenter: parent.verticalCenter
                                kind: lockersCard.kept === page.lockerRows.length ? "ok" : "warn"
                                icon: lockersCard.kept === page.lockerRows.length ? "check" : "warn"
                                text: qsTr("%1 of %2 kept").arg(lockersCard.kept).arg(page.lockerRows.length)
                            }
                        }
                        Text {
                            anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                            visible: !Jobs.sample
                            text: qsTr("Open in Lockers")
                            color: Look.mono ? Look.ink : Look.accentFill; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold; font.underline: Look.mono
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run("openLockersCopies") }
                        }
                    }
                    Repeater {
                        model: page.lockerRows
                        delegate: Item {
                            id: lr
                            required property var modelData
                            readonly property bool ok: modelData.result === "ok"
                            readonly property color hue: ({ box: "#8B5CF6", container: "#0EA5E9", project: "#16A34A", vm: "#0E7490" })[modelData.kind] || "#64748B"
                            width: lkCol.width; height: 34
                            Rectangle { width: parent.width; height: 1; color: Look.line }
                            Rectangle {
                                id: lrIcon
                                anchors.verticalCenter: parent.verticalCenter
                                width: 24; height: 24; radius: Look.square ? 0 : 6
                                color: Look.mono ? Look.paper : Look.rgba(lr.hue, Look.dark ? 0.24 : 0.13)
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                PathIcon {
                                    anchors.centerIn: parent; size: 14; lineWidth: 2
                                    path: ({ box: Look.icons.terminal, container: Look.icons.box, project: Look.icons.layers, vm: Look.icons.window })[lr.modelData.kind] || Look.icons.box
                                    color: Look.mono ? Look.ink : (Look.dark ? Qt.lighter(lr.hue, 1.5) : Qt.darker(lr.hue, 1.3))
                                }
                            }
                            Text {
                                id: lrName
                                anchors.left: lrIcon.right; anchors.leftMargin: 9; anchors.verticalCenter: parent.verticalCenter
                                width: 104; elide: Text.ElideRight
                                text: lr.modelData.name
                                color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                            }
                            PathIcon {
                                id: lrMark
                                anchors.left: lrName.right; anchors.leftMargin: 6; anchors.verticalCenter: parent.verticalCenter
                                path: lr.ok ? Look.icons.check : Look.icons.warn; size: 13; lineWidth: 2.4
                                color: Look.tone(lr.ok ? "ok" : (lr.modelData.result === "skipped" ? "warn" : "bad")).ink
                            }
                            Text {
                                anchors.left: lrMark.right; anchors.leftMargin: 6; anchors.right: lrTook.left; anchors.rightMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                elide: Text.ElideRight
                                text: lr.modelData.why || (lr.ok ? qsTr("Kept") : qsTr("Not kept"))
                                color: lr.ok ? Theme.c.muted : Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            Text {
                                id: lrTook
                                anchors.right: lrSize.left; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                                width: 70; horizontalAlignment: Text.AlignRight
                                text: Look.took((lr.modelData.seconds || 0) * 1000)
                                color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            Text {
                                id: lrSize
                                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                width: 84; horizontalAlignment: Text.AlignRight
                                text: lr.ok ? qsTr("%1 new").arg(page.sizeWords(lr.modelData.added || 0)) : qsTr("not kept")
                                color: lr.ok ? Theme.c.text : Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                            }
                        }
                    }
                }
            }
            // Right: the log of one run, from the journal
            Rectangle {
                anchors.left: leftCol.right; anchors.leftMargin: 12
                y: lockersCard.visible ? lockersCard.height + 11 : 0
                width: parent.width - leftCol.width - 12; height: parent.height - y
                radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                clip: true
                Rectangle {
                    id: tabBar
                    // No runs yet: no tabs, so no empty bar either
                    visible: page.tabs.length > 0
                    width: parent.width; height: visible ? 36 : 0
                    color: Look.dark ? Qt.rgba(1, 1, 1, 0.04) : (Look.mono ? Look.paper : (Look.unix ? "#B4B8C5" : (Look.gray ? "#DDDDDD" : Look.rgba("#0F172A", 0.035))))
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
                    Row {
                        x: 6; anchors.bottom: parent.bottom
                        spacing: 2
                        Repeater {
                            model: page.tabs
                            delegate: Rectangle {
                                required property var modelData
                                required property int index
                                readonly property bool on: index === page.tab
                                width: tabRow.implicitWidth + 20; height: 30
                                radius: Look.square ? 0 : 7
                                color: on ? Look.cardSolid : "transparent"
                                border.width: on ? 1 : 0; border.color: Look.line
                                Rectangle { visible: parent.on; anchors.bottom: parent.bottom; width: parent.width; height: 8; color: Look.cardSolid }
                                Row {
                                    id: tabRow
                                    anchors.centerIn: parent; spacing: 6
                                    Rectangle {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: 7; height: 7; radius: Look.square ? 0 : 3.5
                                        color: modelData.result === "running" ? Look.accentFill : (Look.bad(modelData.result) ? Look.tone("bad").fill : (modelData.result === "ok" ? Look.tone("ok").fill : Look.tone("none").fill))
                                    }
                                    Text { text: modelData.label; color: parent.parent.on ? Theme.c.text : Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: parent.parent.on ? Font.DemiBold : Font.Medium }
                                }
                                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.tab = index }
                            }
                        }
                    }
                }
                Item {
                    id: logHead
                    anchors.top: tabBar.bottom
                    width: parent.width; height: 36
                    Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
                    Row {
                        x: 12; anchors.verticalCenter: parent.verticalCenter; spacing: 8
                        Tag {
                            anchors.verticalCenter: parent.verticalCenter
                            height: 20; fontSize: 11
                            kind: page.run.result === "running" ? "info" : (Look.bad(page.run.result) ? "bad" : (page.run.result === "ok" ? "ok" : "none"))
                            icon: page.run.result === "running" ? "play" : (Look.bad(page.run.result) ? "warn" : "check")
                            text: page.run.result === "running" ? qsTr("Running") : page.run.result === "limit" ? qsTr("Time limit") : Look.bad(page.run.result) ? qsTr("Code %1").arg(page.run.code)
                                : page.run.result === "ok" ? qsTr("Fine", "result") : page.run.result === "skipped" ? qsTr("Skipped") : page.run.result === "stopped" ? qsTr("Stopped") : qsTr("Log")
                        }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: page.run.result === "running" ? qsTr("Started %1 · %2 so far").arg(Look.clockSec(page.run.start)).arg(Look.took(Math.max(page.now, page.liveNow) - page.run.start))
                                : page.run.recent ? qsTr("Its latest lines")
                                : page.run.start ? qsTr("Started %1 · took %2").arg(Look.clockSec(page.run.start)).arg(Look.took(page.run.end - page.run.start)) : ""
                            color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                Flickable {
                    id: logFlick
                    anchors.top: logHead.bottom; anchors.bottom: logFoot.top
                    width: parent.width
                    contentHeight: logCol.height + 16
                    clip: true
                    boundsBehavior: Flickable.StopAtBounds
                    onContentHeightChanged: if (page.run.live) contentY = Math.max(0, contentHeight - height)
                    Column {
                        id: logCol
                        y: 8; width: parent.width
                        Repeater {
                            model: page.lines
                            delegate: Rectangle {
                                required property var modelData
                                width: logCol.width; height: lineText.height + 2
                                color: modelData.err ? Look.tone("bad").soft : "transparent"
                                Rectangle { visible: modelData.err; width: 3; height: parent.height; color: Look.tone("bad").fill }
                                Text { id: lineTime; x: 12; text: modelData.t; color: Theme.c.muted; font.family: page.t.monoFont || "monospace"; font.pixelSize: Theme.fs(11.5) }
                                Text {
                                    id: lineText
                                    x: 12 + 70; width: parent.width - x - 12
                                    text: modelData.text; wrapMode: Text.WrapAnywhere
                                    color: modelData.sys ? Theme.c.muted : (modelData.err ? Look.tone("bad").ink : Theme.c.text)
                                    font.family: page.t.monoFont || "monospace"; font.pixelSize: Theme.fs(11.5); font.weight: modelData.err ? Font.DemiBold : Font.Normal
                                    lineHeight: 1.2
                                }
                            }
                        }
                        Text {
                            visible: page.lines.length === 0
                            x: 12; width: logCol.width - 24; wrapMode: Text.Wrap
                            text: page.loading ? qsTr("Reading the journal…") : (page.tabs.length ? qsTr("Nothing in the journal for this run.") : qsTr("It hasn’t run yet."))
                            color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                ScrollBar { flickable: logFlick; anchors.right: parent.right; anchors.top: logFlick.top; anchors.bottom: logFlick.bottom; anchors.margins: 4; width: 10 }
                Item {
                    id: logFoot
                    anchors.bottom: parent.bottom
                    width: parent.width; height: 34
                    Rectangle { width: parent.width; height: 1; color: Look.line }
                    Text { x: 12; anchors.verticalCenter: parent.verticalCenter; text: qsTr("From the journal"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    Row {
                        anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
                        spacing: 14
                        Text {
                            text: qsTr("Copy"); color: Look.accent; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run("copyLog") }
                        }
                        Text {
                            text: qsTr("Open in Console"); color: Look.accent; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: win.run("openConsole") }
                        }
                    }
                }
            }
        }
    }
}
