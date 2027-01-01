import QtQuick
import Zirah.Ui
import Zirah.Jobs

// Making or changing a job, as on the board: its name and what to run, where
// it runs (pictures: your account, a Linux box, a container, the system), when
// in plain words, cron or systemd text with a live preview (what Zirah
// understood, the month with its run days, the next runs and the same as
// text), and a second tab for what happens if things go wrong. What to run
// is a command or script, or "Back up lockers": Lockers' boxes, containers,
// projects and VMs into Zirah Backup (zirah-lockers backup NAME…).
Item {
    id: page
    property string key: ""            // empty: a new job
    property string startAs: "yours"   // a new job: yours or system
    property string startWhat: ""      // a new job: "lockers" for Back up lockers
    property var startLockers: []      // … with these ticked
    readonly property var t: Theme.t
    readonly property real now: Jobs.nowMs
    readonly property bool system: kind === "system"
    property string tab: "when"

    // The form
    property string kind: "yours"
    property string name: ""
    property string command: ""
    property string where: "zirah"
    property string target: ""
    property string mode: "words"
    property string typed: ""
    property bool catchUp: true
    property bool keepLoggedOut: true
    property int limitMinutes: 60
    property bool waitNetwork: false
    property bool needPower: false
    property bool avoidMetered: false
    property string notify: "first"
    property bool wake: false
    property bool paused: false
    property string script: ""
    property string scriptFrom: ""
    property string source: "app"
    property string sourceDetail: ""
    property string what: "command"    // command, lockers
    property var lockerNames: []       // Back up lockers: names; a project as project:NAME
    readonly property var parsed: typed.trim() === "" ? ({ ok: false, error: "" }) : Jobs.parse(typed, mode)

    function load() {
        const j = key ? Jobs.job(key) : null
        if (!j || !j.key) {
            kind = startAs; name = ""; command = ""; where = startAs === "system" ? "system" : "zirah"; target = ""
            mode = "words"; typed = ""; catchUp = true; keepLoggedOut = true; limitMinutes = 60; waitNetwork = false; needPower = false
            avoidMetered = false; notify = "first"; wake = false; paused = false; script = ""; scriptFrom = ""; source = "app"; sourceDetail = ""
            what = "command"; lockerNames = []
            if (startWhat === "lockers" && startAs !== "system") { useLockers(); lockerNames = (startLockers || []).slice() }
            return
        }
        kind = j.kind; name = j.name; command = j.command; where = j.where; target = j.target || ""
        mode = j.typedAs || "words"
        typed = j.typed || (mode === "cron" ? j.cron : (mode === "systemd" ? (j.calendar || []).join("\n") : j.words))
        if (mode === "words" && !Jobs.parse(typed, "words").ok) { mode = j.cron ? "cron" : "systemd"; typed = j.cron || (j.calendar || []).join("\n") }
        catchUp = j.catchUp; limitMinutes = j.limitMinutes; waitNetwork = j.waitNetwork; needPower = j.needPower; avoidMetered = j.avoidMetered
        notify = j.notify || "first"; wake = j.wake === true; paused = j.paused; source = j.source || "app"; sourceDetail = j.sourceDetail || ""
        keepLoggedOut = Jobs.linger
        const m = /^\s*(?:\/usr\/bin\/)?zirah-lockers\s+backup((?:\s+\S+)*)\s*$/.exec(command || "")
        what = m && kind !== "system" ? "lockers" : "command"
        lockerNames = m ? m[1].trim().split(/\s+/).filter(n => n !== "") : []
    }
    // Back up lockers: a new job starts as the board has it (every night at 2:00,
    // up to 6 hours, on mains power, run when the computer's back)
    function useLockers() {
        what = "lockers"; where = "zirah"; target = ""; kind = "yours"
        if (key) return
        if (name === "" || name === command) name = qsTr("Back up lockers")
        if (typed.trim() === "") { mode = "words"; typed = "every night at 2:00" }   // English: what Zirah Jobs reads
        limitMinutes = 360; needPower = true; catchUp = true; notify = "first"
    }
    function toggleLocker(entry) {
        const l = lockerNames.slice(), i = l.indexOf(entry)
        if (i >= 0) l.splice(i, 1); else l.push(entry)
        lockerNames = l
    }
    // What Lockers has here: boxes, containers (not those of a project), projects, VMs
    readonly property var lockerChoices: {
        const out = [], projects = {}
        for (const b of Jobs.boxes || []) {
            if (b.kind === "box") out.push({ entry: b.name, name: b.name, kind: "box", sub: b.system ? qsTr("Linux box · %1").arg(b.system) : qsTr("Linux box"), bytes: b.copyBytes || 0 })
            else if (b.kind === "vm") out.push({ entry: b.name, name: b.name, kind: "vm", sub: b.system ? qsTr("VM · %1").arg(b.system) : qsTr("VM"), bytes: b.copyBytes || 0 })
            else if (b.kind === "container" && b.project) {
                const p = projects[b.project] || (projects[b.project] = { n: 0, bytes: b.projectBytes || 0 })
                p.n++
            } else if (b.kind === "container") out.push({ entry: b.name, name: b.name, kind: "container", sub: b.running ? qsTr("Container · running") : qsTr("Container · stopped"), bytes: b.copyBytes || 0 })
        }
        for (const p in projects) out.push({ entry: "project:" + p, name: p, kind: "project", sub: (projects[p].n === 1 ? qsTr("Project · 1 container") : qsTr("Project · %1 containers").arg(projects[p].n)), bytes: projects[p].bytes })
        // Ticked but not here now: still listed, so they can be unticked
        for (const n of lockerNames) if (!out.some(o => o.entry === n)) out.push({ entry: n, name: n.replace(/^project:/, ""), kind: "gone", sub: qsTr("Not on this computer now"), bytes: 0 })
        const order = { box: 0, container: 1, project: 2, vm: 3, gone: 4 }
        return out.sort((a, b) => order[a.kind] - order[b.kind] || a.name.localeCompare(b.name))
    }
    function sizeWords(b) {
        if (!b) return ""
        const u = [qsTr("B"), qsTr("KB"), qsTr("MB"), qsTr("GB"), qsTr("TB")]
        let i = 0
        while (b >= 1000 && i < 4) { b /= 1000; i++ }
        return (b >= 10 || i === 0 ? Math.round(b) : b.toFixed(1)) + " " + u[i]
    }
    // The boxes and containers it can run in, asked of podman as the editor opens
    Component.onCompleted: { load(); opened = state(); Jobs.refreshBoxes() }
    onKeyChanged: { load(); opened = state() }
    // The job as it opened, so that leaving asks only when something would be lost (Main's leaveEditor)
    property string opened: ""
    function state() {
        return JSON.stringify([kind, name, command, where, target, mode, typed, catchUp, keepLoggedOut, limitMinutes, waitNetwork, needPower,
                               avoidMetered, notify, wake, paused, script, scriptFrom, source, sourceDetail, what, lockerNames])
    }
    readonly property bool modified: opened !== "" && state() !== opened

    function setMode(m) {
        if (m === mode) return
        // Carry what's understood over as the other kind of text
        if (parsed.ok) typed = m === "cron" ? (parsed.cron || typed) : m === "systemd" ? (parsed.calendar || []).join("\n") : (parsed.words ? parsed.words.toLowerCase() : typed)
        mode = m
    }
    function save() {
        if (!parsed.ok) { win.toast(parsed.error || qsTr("Say when it runs first.")); tab = "when"; return }
        if (what === "lockers") {
            if (!lockerNames.length) { win.toast(qsTr("Tick the lockers to back up first.")); tab = "when"; return }
            command = "zirah-lockers backup " + lockerNames.join(" ")
            where = "zirah"; target = ""; kind = "yours"
            if (name.trim() === "") name = qsTr("Back up lockers")
        }
        Jobs.save({ key: key, kind: kind, name: name.trim() || command.trim().slice(0, 48), command: command, where: where, target: target,
                    schedule: parsed.schedule, typed: typed, typedAs: mode, catchUp: catchUp, keepLoggedOut: keepLoggedOut, limitMinutes: limitMinutes,
                    waitNetwork: waitNetwork, needPower: needPower, avoidMetered: avoidMetered, notify: notify, wake: wake, paused: paused,
                    script: script, scriptFrom: scriptFrom, source: source, sourceDetail: sourceDetail })
    }
    Connections {
        target: Jobs
        function onFileChosen(purpose, path) {
            if (purpose === "script") {
                if (page.system) { page.script = Jobs.readFile(path); page.scriptFrom = path; page.command = path }
                else page.command = path.indexOf(" ") >= 0 ? "'" + path + "'" : path
                if (page.name === "") page.name = path.split("/").pop()
            }
        }
    }

    // Where it can run: your account, each Linux box, a container, the system
    readonly property var places: {
        const out = [{ where: "zirah", target: "", label: qsTr("Your account"), sub: qsTr("Zirah itself, as %1").arg(Jobs.user), fx: "terminal", letter: "" }]
        const boxes = (Jobs.boxes || []).filter(b => b.kind === "box")
        for (const b of boxes) out.push({ where: "box", target: b.name, label: b.label, sub: b.sub || qsTr("A Linux box: its own programs"), letter: b.letter || "B", letterBg: b.letter === "F" ? "#2563EB" : "#BE123C", fx: "" })
        const ctrs = (Jobs.boxes || []).filter(b => b.kind === "container")
        if (ctrs.length) {
            const pick = ctrs.find(c => c.name === page.target) || ctrs.find(c => c.running) || ctrs[0]
            out.push({ where: "container", target: pick.name, label: qsTr("A container"), sub: pick.sub || pick.name, fx: "containers", letter: "", many: ctrs.length > 1 })
        }
        out.push({ where: "system", target: "", label: qsTr("The system"), sub: qsTr("As root, for everyone. Needs the administrator’s password"), fx: "security", letter: "" })
        return out
    }

    Column {
        id: col
        x: 22; y: 16
        width: page.width - 44
        height: page.height - 32
        spacing: 10

        Item {
            width: parent.width; height: 46
            Rectangle {
                id: icon
                anchors.verticalCenter: parent.verticalCenter
                width: 40; height: 40; radius: Look.ir
                readonly property var ic: Look.jobIcon(page.key ? Look.hueFor(Jobs.job(page.key)) : "#EA580C")
                color: ic.bg; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                PathIcon { anchors.centerIn: parent; path: Look.icons.jobs; size: 21; lineWidth: 2; color: icon.ic.ink }
            }
            Column {
                anchors.left: icon.right; anchors.leftMargin: 12; anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text {
                    id: backLink
                    text: "‹ " + (page.system ? qsTr("System jobs") : qsTr("Your jobs")); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    MouseArea { id: backMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: win.run("cancelEdit") }
                    HoverTip { target: backLink; hovered: backMouse.containsMouse; command: "back"; text: qsTr("Back") }
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Back")
                }
                Text {
                    text: page.key ? page.name : (page.system ? qsTr("New system job") : qsTr("New job"))
                    color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.DemiBold
                }
            }
            Row {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                IconBtn { text: qsTr("Cancel"); command: "cancelEdit"; keyTip: true; onClicked: win.run(command) }
                IconBtn { primary: true; icon: page.system ? "key" : "check"; text: page.system ? qsTr("Save…") : (page.key ? qsTr("Save") : qsTr("Save job")); enabled: !(Jobs.busy || []).length; command: "save"; onClicked: win.run(command) }
            }
        }
        // Tabs
        Item {
            width: parent.width; height: 31
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Look.line }
            Row {
                spacing: 4
                Repeater {
                    model: [{ id: "when", label: qsTr("What and when"), icon: "clock" }, { id: "wrong", label: qsTr("If things go wrong"), icon: "warn" }]
                    delegate: Item {
                        required property var modelData
                        readonly property bool on: page.tab === modelData.id
                        width: tabRow.implicitWidth + 24; height: 31
                        Row {
                            id: tabRow
                            anchors.centerIn: parent; spacing: 6
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[modelData.icon]; size: 13; lineWidth: 2.2; color: parent.parent.on ? Theme.c.text : Theme.c.muted }
                            Text { text: modelData.label; color: parent.parent.on ? Theme.c.text : Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: parent.parent.on ? Font.DemiBold : Font.Medium }
                        }
                        Rectangle { visible: parent.on; anchors.bottom: parent.bottom; width: parent.width; height: 2; color: Look.mono ? Look.ink : Look.accentFill }
                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.tab = modelData.id }
                        Accessible.role: Accessible.PageTab; Accessible.name: modelData.label
                    }
                }
            }
        }

        // ================= What and when =================
        Item {
            visible: page.tab === "when"
            width: parent.width
            height: col.height - y
            Column {
                id: form
                width: parent.width - preview.width - 14
                height: parent.height
                spacing: 10
                Row {
                    width: parent.width
                    spacing: 10
                    Column {
                        width: (parent.width - 10) * 0.4
                        spacing: 5
                        // (on the last line of What to run's words, so the two fields stay level)
                        Item {
                            width: parent.width; height: whatHead.height
                            Text { y: parent.height - 20 + (20 - height) / 2; text: qsTr("Name"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        }
                        Field { width: parent.width; text: page.name; placeholder: qsTr("Weekly report"); name: qsTr("Name"); onEdited: page.name = text }
                    }
                    Column {
                        width: (parent.width - 10) * 0.6
                        spacing: 5
                        // (the choice goes under the words where they don't fit side by side: German)
                        Flow {
                            id: whatHead
                            width: parent.width
                            spacing: 6
                            Item {
                                width: whatWords.implicitWidth; height: 20
                                Text { id: whatWords; anchors.verticalCenter: parent.verticalCenter; text: qsTr("What to run"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                            }
                            Tag { visible: page.system || page.source === "workflow"; height: 18; kind: "plain"; fontSize: 11; text: page.source === "workflow" ? qsTr("A workflow") : qsTr("A script, kept by Zirah") }
                            // A command or script, or Back up lockers
                            Segmented {
                                visible: !page.system && page.source !== "workflow"
                                options: [{ label: qsTr("A command or script"), value: "command" }, { label: qsTr("Back up lockers"), value: "lockers" }]
                                current: page.what
                                itemHeight: 20; fontSize: 11
                                onPicked: (v) => { if (v === "lockers") page.useLockers(); else page.what = "command" }
                            }
                        }
                        // Back up lockers: where they go, in the command's place
                        Rectangle {
                            visible: page.what === "lockers"
                            width: parent.width; height: chooseBtn.height
                            radius: Look.ir
                            color: Look.mono ? Look.paper : Look.rgba("#0F766E", Look.dark ? 0.16 : 0.07)
                            border.width: 1; border.color: Look.mono ? Look.ink : Look.rgba("#0F766E", 0.28)
                            PathIcon { id: intoIcon; x: 10; anchors.verticalCenter: parent.verticalCenter; path: Look.icons.lock; size: 14; lineWidth: 2.2; color: Look.mono ? Look.ink : (Look.dark ? "#5EEAD4" : "#0F766E") }
                            Text {
                                anchors.left: intoIcon.right; anchors.leftMargin: 8; anchors.right: parent.right; anchors.rightMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                elide: Text.ElideRight; textFormat: Text.StyledText
                                text: qsTr("<b>Into Zirah Backup</b>, encrypted, on its drive")
                                color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                        Row {
                            visible: page.what === "command"
                            width: parent.width
                            spacing: 6
                            Field {
                                width: parent.width - chooseBtn.width - 6
                                text: page.command
                                mono: true
                                input.readOnly: page.source === "workflow"
                                placeholder: qsTr("python3 ~/bin/report.py --week")
                                name: qsTr("What to run")
                                onEdited: { page.command = text; if (page.system) { page.script = ""; page.scriptFrom = "" } }
                            }
                            IconBtn { id: chooseBtn; enabled: page.source !== "workflow"; icon: "folder"; text: qsTr("Choose…"); onClicked: Jobs.chooseFile("script", page.system ? qsTr("The script to run as the system") : qsTr("A script or program to run")) }
                        }
                    }
                }
                // Where it runs
                Text { visible: page.what === "command"; text: page.system || page.where === "system" ? qsTr("Run it as, or in") : qsTr("Run it in"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                // Back up lockers: which ones
                Item {
                    visible: page.what === "lockers"
                    width: parent.width; height: 16
                    Text { text: qsTr("Which lockers"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Text {
                        anchors.right: parent.right
                        text: {
                            const on = page.lockerChoices.filter(c => page.lockerNames.includes(c.entry))
                            const bytes = on.reduce((a, c) => a + c.bytes, 0)
                            return qsTr("%1 of %2").arg(on.length).arg(page.lockerChoices.length) + (bytes ? " · " + qsTr("%1 at their last copies; each night stores only what changed").arg(page.sizeWords(bytes)) : "")
                        }
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Flow {
                    id: lockerFlow
                    visible: page.what === "lockers"
                    width: parent.width
                    spacing: 8
                    readonly property int across: width > 620 ? 3 : 2
                    Repeater {
                        model: page.lockerChoices
                        delegate: Rectangle {
                            id: lk
                            required property var modelData
                            readonly property bool on: page.lockerNames.includes(modelData.entry)
                            readonly property color hue: ({ box: "#8B5CF6", container: "#0EA5E9", project: "#16A34A", vm: "#0E7490" })[modelData.kind] || "#64748B"
                            width: (lockerFlow.width - 8 * (lockerFlow.across - 1)) / lockerFlow.across; height: 46
                            radius: Look.ir
                            color: on ? Look.accentSoft : Look.card
                            border.width: on && Look.mono ? 2 : 1
                            border.color: on ? (Look.mono ? Look.ink : Look.rgba(Look.accentFill, 0.5)) : Look.cardBorder
                            Rectangle {
                                id: lkBox
                                x: 10; anchors.verticalCenter: parent.verticalCenter
                                width: 15; height: 15; radius: Look.square ? 0 : 3
                                color: lk.on ? (Look.mono ? Look.ink : Look.accentFill) : "transparent"
                                border.width: lk.on ? 0 : 1.5; border.color: Look.mono ? Look.ink : Theme.c.muted
                                PathIcon { visible: lk.on; anchors.centerIn: parent; path: Look.icons.check; size: 10; lineWidth: 3.4; color: Look.mono ? Look.paper : "#FFFFFF" }
                            }
                            Rectangle {
                                id: lkIcon
                                anchors.left: lkBox.right; anchors.leftMargin: 9; anchors.verticalCenter: parent.verticalCenter
                                width: 28; height: 28; radius: Look.square ? 0 : 7
                                color: Look.mono ? Look.paper : Look.rgba(lk.hue, Look.dark ? 0.24 : 0.13)
                                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                                PathIcon {
                                    anchors.centerIn: parent; size: 16; lineWidth: 2
                                    path: ({ box: Look.icons.terminal, container: Look.icons.box, project: Look.icons.layers, vm: Look.icons.window })[lk.modelData.kind] || Look.icons.warn
                                    color: Look.mono ? Look.ink : (Look.dark ? Qt.lighter(lk.hue, 1.5) : Qt.darker(lk.hue, 1.3))
                                }
                            }
                            // Name and its last copy's size; what it is below, the whole width
                            Column {
                                anchors.left: lkIcon.right; anchors.leftMargin: 9
                                anchors.right: parent.right; anchors.rightMargin: 10
                                anchors.verticalCenter: parent.verticalCenter
                                Item {
                                    width: parent.width; height: lkName.implicitHeight
                                    Text { id: lkName; width: parent.width - lkSize.implicitWidth - 6; elide: Text.ElideRight; text: lk.modelData.name; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                    Text {
                                        id: lkSize
                                        anchors.right: parent.right; anchors.baseline: lkName.baseline
                                        text: page.sizeWords(lk.modelData.bytes)
                                        color: lk.on ? Theme.c.text : Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                                    }
                                }
                                Text { width: parent.width; elide: Text.ElideRight; text: lk.modelData.sub; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                            }
                            MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: page.toggleLocker(lk.modelData.entry) }
                            Accessible.role: Accessible.CheckBox; Accessible.name: lk.modelData.name; Accessible.checked: lk.on
                        }
                    }
                    Text {
                        visible: page.lockerChoices.length === 0
                        width: lockerFlow.width
                        text: qsTr("No boxes, containers or virtual machines yet: make them in Lockers.")
                        color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                // (in a narrow window, or with many boxes, the places keep a width their words
                // fit in, and the row scrolls sideways)
                Item {
                    visible: page.what === "command"
                    width: parent.width; height: 92
                    Flickable {
                        id: placesFlick
                        anchors.fill: parent
                        contentWidth: placesRow.width; contentHeight: height
                        clip: contentWidth > width + 0.5
                        interactive: contentWidth > width + 0.5
                        flickableDirection: Flickable.HorizontalFlick
                        boundsBehavior: Flickable.StopAtBounds
                        readonly property real tileW: Math.max(104, (width - 8 * (page.places.length - 1)) / page.places.length)
                    Row {
                    id: placesRow
                    spacing: 8
                    Repeater {
                        model: page.places
                        delegate: Rectangle {
                            id: tile
                            required property var modelData
                            readonly property bool on: page.where === modelData.where && (modelData.where !== "box" || page.target === modelData.target)
                            readonly property bool locked: page.key !== "" && ((page.kind === "system") !== (modelData.where === "system"))
                            width: placesFlick.tileW
                            height: 92
                            radius: Look.ir
                            opacity: locked ? 0.45 : 1
                            color: on ? Look.accentSoft : Look.card
                            border.width: on ? 2 : 1
                            border.color: on ? (Look.mono ? Look.ink : Look.accentFill) : Look.cardBorder
                            Column {
                                x: 10; y: 9; width: parent.width - 20; spacing: 4
                                Item {
                                    width: parent.width; height: 28
                                    FxIcon { visible: tile.modelData.letter === ""; iconId: tile.modelData.fx || "terminal"; size: 28 }
                                    Rectangle {
                                        visible: tile.modelData.letter !== ""
                                        width: 28; height: 28; radius: Look.square || Look.classic ? 0 : 7
                                        color: Look.mono ? Look.ink : (tile.modelData.letterBg || "#BE123C")
                                        Text { anchors.centerIn: parent; text: tile.modelData.letter; color: Look.mono ? Look.paper : "#FFFFFF"; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                                    }
                                    Rectangle {
                                        anchors.right: parent.right; y: 0
                                        width: 16; height: 16; radius: 8
                                        color: tile.on ? (Look.mono ? Look.ink : Look.accentFill) : "transparent"
                                        border.width: tile.on ? 0 : 1.5; border.color: Look.mono ? Look.ink : Theme.c.muted
                                        Rectangle { visible: tile.on; anchors.centerIn: parent; width: 6; height: 6; radius: 3; color: "#FFFFFF" }
                                    }
                                }
                                Text { width: parent.width; elide: Text.ElideRight; text: tile.modelData.label; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                                Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: tile.modelData.sub; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); lineHeight: 1.1 }
                            }
                            MouseArea {
                                anchors.fill: parent
                                enabled: !tile.locked
                                cursorShape: Qt.PointingHandCursor
                                onClicked: {
                                    page.where = tile.modelData.where
                                    page.target = tile.modelData.target
                                    page.kind = tile.modelData.where === "system" ? "system" : "yours"
                                }
                            }
                            Accessible.role: Accessible.RadioButton; Accessible.name: tile.modelData.label; Accessible.checked: tile.on
                        }
                    }
                    }
                    }
                    ScrollBar { flickable: placesFlick; horizontal: true; anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.bottomMargin: -11 }
                }
                // When
                Rectangle {
                    width: parent.width
                    height: form.height - y
                    radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                    // (what doesn't fit a short window scrolls inside the card)
                    Flickable {
                        id: whenFlick
                        anchors.fill: parent; anchors.topMargin: 1; anchors.bottomMargin: 1
                        contentWidth: width
                        contentHeight: whenCol.implicitHeight + 22
                        clip: contentHeight > height + 0.5
                        interactive: contentHeight > height + 0.5
                        boundsBehavior: Flickable.StopAtBounds
                        Column {
                            id: whenCol
                            x: 14; y: 12; width: whenFlick.width - 28; spacing: 9
                            Item {
                                width: parent.width; height: 28
                                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("When"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                                Segmented {
                                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                    options: [{ label: qsTr("Plain words"), value: "words" }, { label: qsTr("Cron"), value: "cron" }, { label: qsTr("systemd"), value: "systemd" }]
                                    current: page.mode
                                    onPicked: (v) => page.setMode(v)
                                }
                            }
                            Item {
                                width: parent.width; height: 42
                                Field {
                                    id: whenField
                                    anchors.fill: parent
                                    text: page.typed
                                    mono: page.mode !== "words"
                                    warn: page.typed.trim() !== "" && !page.parsed.ok
                                    placeholder: page.mode === "cron" ? "0 9 * * 1-5" : page.mode === "systemd" ? "Mon..Fri *-*-* 09:00:00" : "every weekday at 9:00"   // English: what Zirah Jobs reads
                                    name: qsTr("When it runs")
                                    onEdited: page.typed = text
                                }
                                Tag {
                                    anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                                    visible: page.typed.trim() !== ""
                                    kind: page.parsed.ok ? (page.parsed.note ? "warn" : "ok") : "bad"
                                    icon: page.parsed.ok ? (page.parsed.note ? "info" : "check") : "warn"
                                    text: page.parsed.ok ? (page.parsed.note ? qsTr("Understood, read below") : qsTr("Understood")) : qsTr("Not understood")
                                }
                            }
                            Text {
                                visible: page.typed.trim() !== "" && !page.parsed.ok
                                width: parent.width; wrapMode: Text.Wrap
                                text: page.parsed.error || ""
                                color: Look.tone("bad").ink; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                            }
                            // Plain words: suggestions and days
                            Flow {
                                visible: page.mode === "words"
                                width: parent.width; spacing: 6
                                Repeater {
                                    model: [{ label: qsTr("Every hour"), text: "every hour", icon: "repeat" }, { label: qsTr("Every day at…"), text: "every day at 9:00", icon: "sun" },
                                            { label: qsTr("Every weekday at…"), text: "every weekday at 9:00", icon: "briefcase" }, { label: qsTr("Every Monday at…"), text: "every monday at 9:00", icon: "calendar" },
                                            { label: qsTr("The 1st of the month"), text: "the 1st of the month at 9:00", icon: "calendar" },
                                            { label: qsTr("After start-up"), text: "after start-up", icon: "power" }, { label: qsTr("When I log in"), text: "when I log in", icon: "user" }]
                                    delegate: Rectangle {
                                        required property var modelData
                                        readonly property bool on: page.typed.trim().toLowerCase() === modelData.text
                                        width: sugRow.implicitWidth + 20; height: 26
                                        radius: Look.square ? 0 : 13
                                        color: on ? (Look.mono ? Look.ink : Look.accentSoft) : (Look.mono ? Look.paper : Look.cardSolid)
                                        border.width: 1; border.color: on ? (Look.mono ? Look.ink : Look.rgba(Look.accentFill, 0.5)) : (Look.mono ? Look.ink : Look.line)
                                        Row {
                                            id: sugRow
                                            anchors.centerIn: parent; spacing: 6
                                            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[modelData.icon] || ""; size: 12; lineWidth: 2.2; color: parent.parent.on ? (Look.mono ? Look.paper : Look.accent) : Theme.c.text }
                                            Text { text: modelData.label; color: parent.parent.on ? (Look.mono ? Look.paper : Look.accent) : Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: parent.parent.on ? Font.DemiBold : Font.Medium }
                                        }
                                        MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: { page.typed = modelData.text; whenField.input.forceActiveFocus() } }
                                    }
                                }
                            }
                            // Cron: the five fields, spelled out
                            Row {
                                visible: page.mode === "cron" && page.typed.trim().split(/\s+/).length === 5
                                width: parent.width; spacing: 7
                                Repeater {
                                    model: {
                                        const f = page.typed.trim().split(/\s+/)
                                        const names = [qsTr("MINUTE"), qsTr("HOUR"), qsTr("DAY"), qsTr("MONTH"), qsTr("WEEKDAY")]
                                        const either = page.parsed.ok && page.parsed.note !== "" && f[2] !== "*" && f[4] !== "*"
                                        function say(v, i) {
                                            const unit = [qsTr("minute"), qsTr("hour"), qsTr("day"), qsTr("month"), qsTr("weekday")][i]
                                            if (v === "*") return qsTr("every %1").arg(unit)
                                            if (/^\*\/(\d+)$/.test(v)) return qsTr("every %1 %2s").arg(v.slice(2)).arg(unit)
                                            if (i === 0 && /^\d+$/.test(v)) return qsTr("at :%1").arg(v.padStart(2, "0"))
                                            if (i === 1 && /^\d+$/.test(v)) return qsTr("%1 o’clock").arg(v)
                                            if (i === 2 && /^\d+$/.test(v)) return qsTr("the %1").arg(v) + (either ? "…" : "")
                                            if (i === 4 && /^\d$/.test(v)) return ([qsTr("Sunday"), qsTr("Monday"), qsTr("Tuesday"), qsTr("Wednesday"), qsTr("Thursday"), qsTr("Friday"), qsTr("Saturday"), qsTr("Sunday")])[+v] + (either ? qsTr(", or") : "")
                                            return v.replace(/-/g, qsTr(" to ")).replace(/,/g, ", ")
                                        }
                                        return f.map((v, i) => ({ v: v, what: names[i], means: say(v, i), hot: either && (i === 2 || i === 4) }))
                                    }
                                    delegate: Rectangle {
                                        required property var modelData
                                        width: (parent.width - 28) / 5; height: 70
                                        radius: Look.ir
                                        color: modelData.hot ? Look.tone("warn").soft : (Look.mono ? Look.paper : Look.cardSolid)
                                        border.width: modelData.hot && Look.mono ? 2 : 1; border.color: modelData.hot ? (Look.mono ? Look.ink : Look.rgba("#F59E0B", 0.5)) : Look.line
                                        Column {
                                            anchors.centerIn: parent; width: parent.width - 12; spacing: 3
                                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: modelData.v; color: modelData.hot ? Look.tone("warn").ink : Theme.c.text; font.family: page.t.monoFont || "monospace"; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; text: modelData.what; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold }
                                            Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; text: modelData.means; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                                        }
                                    }
                                }
                            }
                            Rectangle {
                                visible: page.parsed.ok === true && (page.parsed.note || "") !== ""
                                width: parent.width; height: noteText.height + 18
                                radius: Look.ir
                                color: Look.tone("warn").soft
                                border.width: 1; border.color: Look.mono ? Look.ink : Look.rgba("#F59E0B", 0.45)
                                PathIcon { x: 12; y: 10; path: Look.icons.info; size: 16; lineWidth: 2.2; color: Look.tone("warn").ink }
                                Text {
                                    id: noteText
                                    x: 36; y: 9; width: parent.width - 48; wrapMode: Text.Wrap
                                    text: (page.parsed.note || "") + (page.parsed.ok && (page.parsed.calendar || []).length > 1 ? " " + qsTr("Zirah keeps that meaning with two systemd lines.") : "")
                                    color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); lineHeight: 1.15
                                }
                            }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap
                                text: page.mode === "words" ? qsTr("Zirah understands days, times, “every N minutes or hours”, spans like “from 9:00 to 17:00”, “the 1st of the month”, “after start-up” and “when I log in”.")
                                    : page.mode === "cron" ? qsTr("Pasting a whole crontab line fills in the command too. @daily, @hourly, @weekly and @reboot work as well.")
                                    : qsTr("systemd’s calendar text, one per line (man systemd.time). systemd checks it, and shows the next runs.")
                                color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                        }
                    }
                    ScrollBar {
                        flickable: whenFlick
                        anchors.right: parent.right; anchors.rightMargin: 2
                        anchors.top: parent.top; anchors.bottom: parent.bottom
                    }
                }
            }

            // The preview: in words, the month, the next runs, the same as text
            Rectangle {
                id: preview
                anchors.right: parent.right
                width: 276; height: parent.height
                radius: Look.heroR
                readonly property var w: Look.heroOf("#EA580C")
                gradient: Gradient {
                    orientation: Gradient.Horizontal
                    GradientStop { position: 0; color: preview.w.a }
                    GradientStop { position: 1; color: preview.w.b }
                }
                border.width: 1; border.color: w.border
                readonly property var month: {
                    const d = new Date(page.now); d.setDate(1); d.setHours(0, 0, 0, 0)
                    const first = d.getTime()
                    const e = new Date(first); e.setMonth(e.getMonth() + 1)
                    const days = Math.round((e.getTime() - first) / 86400000)
                    const runs = page.parsed.ok && page.parsed.schedule && !page.parsed.raw ? Jobs.scheduleRuns(page.parsed.schedule, page.now, e.getTime()) : []
                    const marked = new Set(runs.map(ms => new Date(ms).getDate()))
                    const lead = (d.getDay() + 6) % 7
                    const cells = []
                    for (let i = 0; i < 35; i++) {
                        const n = i - lead + 1
                        cells.push({ n: n >= 1 && n <= days ? n : 0, run: marked.has(n), today: n === new Date(page.now).getDate(), past: n < new Date(page.now).getDate() })
                    }
                    return { name: Look.monthNames[d.getMonth()] + " " + d.getFullYear(), cells: cells, count: runs.length }
                }
                Column {
                    x: 14; y: 13; width: parent.width - 28
                    spacing: 9
                    Text { text: qsTr("IN WORDS"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6 }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: page.parsed.ok ? (page.parsed.words || (page.parsed.calendar || []).join("; ")) : (page.typed.trim() ? qsTr("Not understood yet") : qsTr("Say when it runs"))
                        color: page.parsed.ok ? Theme.c.text : Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                    }
                    Item {
                        width: parent.width; height: 16
                        Text { text: preview.month.name; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text { anchors.right: parent.right; text: page.parsed.ok && !page.parsed.raw && page.parsed.schedule && page.parsed.schedule.kind === "calendar" ? (preview.month.count === 1 ? qsTr("1 more run") : qsTr("%1 more runs").arg(preview.month.count)) : ""; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    }
                    Grid {
                        columns: 7; columnSpacing: 3; rowSpacing: 3
                        readonly property real cw: (parent.width - 18) / 7
                        Repeater {
                            model: [qsTr("M", "Monday"), qsTr("T", "Tuesday"), qsTr("W", "Wednesday"), qsTr("T", "Thursday"), qsTr("F", "Friday"), qsTr("S", "Saturday"), qsTr("S", "Sunday")]
                            delegate: Text { required property string modelData; width: parent.cw; horizontalAlignment: Text.AlignHCenter; fontSizeMode: Text.HorizontalFit; minimumPixelSize: 7; text: modelData; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10); font.weight: Font.Bold }
                        }
                        Repeater {
                            model: preview.month.cells
                            delegate: Rectangle {
                                required property var modelData
                                width: parent.cw; height: 26
                                radius: Look.square ? 0 : 4
                                opacity: modelData.n === 0 ? 0 : (modelData.past ? 0.45 : 1)
                                color: modelData.today ? Look.nowInk : (modelData.run ? (Look.mono ? Look.paper : (Look.dark ? Qt.rgba(1, 1, 1, 0.08) : Qt.rgba(1, 1, 1, 0.7))) : "transparent")
                                border.width: modelData.run && Look.mono ? 1 : 0; border.color: Look.ink
                                Text { anchors.horizontalCenter: parent.horizontalCenter; y: 4; text: parent.modelData.n || ""; color: parent.modelData.today ? (Look.mono ? Look.paper : "#FFFFFF") : Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: parent.modelData.today ? Font.Bold : Font.Medium }
                                Rectangle { visible: parent.modelData.run; anchors.horizontalCenter: parent.horizontalCenter; y: 19; width: 5; height: 5; radius: 2.5; color: parent.modelData.today ? "#FFFFFF" : (Look.mono ? Look.ink : "#EA580C") }
                            }
                        }
                    }
                    Column {
                        width: parent.width; spacing: 3
                        Text { text: qsTr("NEXT"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6 }
                        Repeater {
                            model: page.parsed.ok ? (page.parsed.next || []).slice(0, 4) : []
                            delegate: Item {
                                required property var modelData
                                required property int index
                                width: parent.width; height: 17
                                Text { text: Look.dateText(modelData) + ", " + Look.clock(modelData); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: index === 0 ? Font.DemiBold : Font.Normal }
                                Text { anchors.right: parent.right; text: Look.inText(modelData, page.now); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                            }
                        }
                        Text {
                            visible: page.parsed.ok === true && (page.parsed.kind === "startup" || page.parsed.kind === "login")
                            text: page.parsed.kind === "startup" ? qsTr("Each time your jobs start") : qsTr("Each time you log in")
                            color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    Column {
                        width: parent.width; spacing: 4
                        Text { text: qsTr("IF THINGS GO WRONG"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6 }
                        Repeater {
                            // Catching up means nothing for "after start-up" and "when I log in"
                            model: (page.parsed.ok && page.parsed.schedule && page.parsed.schedule.kind !== "calendar" ? []
                                    : [{ icon: "moon", text: page.catchUp ? qsTr("Off at that time: catches up") : qsTr("Off at that time: skips it") }]).concat([
                                    { icon: "logout", text: page.system ? qsTr("Runs as the system") : (page.keepLoggedOut ? qsTr("Logged out: keeps running") : qsTr("Only while you’re logged in")) },
                                    { icon: "bell", text: ({ first: qsTr("Tells you the first time it fails"), every: qsTr("Tells you each time it fails"), all: qsTr("Tells you after every run"), never: qsTr("Doesn’t tell you") })[page.notify] }])
                            delegate: Row {
                                required property var modelData
                                spacing: 7
                                PathIcon { anchors.verticalCenter: parent.verticalCenter; path: Look.icons[modelData.icon]; size: 12; lineWidth: 2.2; color: Theme.c.muted }
                                Text { text: modelData.text; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                            }
                        }
                    }
                }
                Column {
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 13
                    x: 14; width: parent.width - 28
                    spacing: 5
                    visible: page.parsed.ok === true
                    Text { text: qsTr("THE SAME, AS TEXT"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold; font.letterSpacing: 0.6 }
                    Repeater {
                        model: {
                            const out = []
                            if (page.parsed.cron) out.push({ kind: "cron", text: page.parsed.cron })
                            ;(page.parsed.calendar || []).forEach((c, i) => out.push({ kind: i === 0 ? "systemd" : "", text: c }))
                            return out
                        }
                        delegate: Row {
                            required property var modelData
                            spacing: 7
                            Text { width: 50; anchors.verticalCenter: parent.verticalCenter; text: modelData.kind; color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                            Rectangle {
                                width: preview.width - 28 - 50 - 7 - 7 - 12; height: 24
                                radius: Look.square ? 0 : 4; clip: true
                                color: Look.code; border.width: 1; border.color: Look.mono ? Look.ink : Look.line
                                Text { x: 8; anchors.verticalCenter: parent.verticalCenter; text: modelData.text; color: Theme.c.text; font.family: page.t.monoFont || "monospace"; font.pixelSize: Theme.fs(11.5) }
                            }
                            PathIcon {
                                id: copyIcon
                                anchors.verticalCenter: parent.verticalCenter
                                path: Look.icons.copy; size: 12; lineWidth: 2; color: Theme.c.muted
                                MouseArea { id: copyMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: { Jobs.copy(modelData.text); win.toast(qsTr("Copied.")) } }
                                HoverTip { target: copyIcon; hovered: copyMouse.containsMouse; text: qsTr("Copy") }
                                Accessible.role: Accessible.Button
                                Accessible.name: qsTr("Copy")
                            }
                        }
                    }
                }
            }
        }

        // ================= If things go wrong =================
        Grid {
            id: opts
            visible: page.tab === "wrong"
            width: parent.width
            height: col.height - y
            columns: 2; columnSpacing: 10; rowSpacing: 10
            readonly property real cw: (width - 10) / 2
            readonly property real ch: (height - 20) / 3
            component Card: Rectangle {
                id: card
                property string title: ""
                property string icon: ""
                property color hue: "#4338CA"
                property string text: ""
                property bool locked: false
                default property alias content: slot.data
                width: opts.cw; height: opts.ch
                radius: Look.ir; color: Look.card; border.width: 1; border.color: Look.cardBorder
                readonly property var ic: Look.jobIcon(hue)
                Row {
                    x: 13; y: 11; spacing: 9
                    Rectangle {
                        width: 28; height: 28; radius: Look.ir; color: card.ic.bg; border.width: Look.mono ? 1 : 0; border.color: Look.ink
                        PathIcon { anchors.centerIn: parent; path: Look.icons[card.icon] || ""; size: 15; lineWidth: 2.1; color: card.ic.ink }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: card.title; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    Tag { visible: card.locked; anchors.verticalCenter: parent.verticalCenter; height: 20; kind: "none"; icon: "key"; fontSize: 10.5; text: qsTr("System jobs only") }
                }
                Item {
                    id: slot
                    x: 13; y: 47; width: parent.width - 26; height: parent.height - 58
                }
            }
            component Choice: Rectangle {
                id: choice
                property string label: ""
                property bool on: false
                property bool check: false
                signal picked()
                width: choiceRow.implicitWidth + 20; height: 28
                radius: Look.ir
                color: on ? Look.accentSoft : "transparent"
                border.width: on && Look.mono ? 2 : 1
                border.color: on ? (Look.mono ? Look.ink : Look.rgba(Look.accentFill, 0.5)) : (Look.mono ? Look.ink : Look.line)
                Row {
                    id: choiceRow
                    anchors.centerIn: parent; spacing: 7
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 14; height: 14
                        radius: choice.check ? (Look.square ? 0 : 3) : 7
                        color: choice.on ? (Look.mono ? Look.ink : Look.accentFill) : "transparent"
                        border.width: choice.on ? 0 : 1.5; border.color: Look.mono ? Look.ink : Theme.c.muted
                        Rectangle { visible: choice.on && !choice.check; anchors.centerIn: parent; width: 5; height: 5; radius: 2.5; color: "#FFFFFF" }
                        PathIcon { visible: choice.on && choice.check; anchors.centerIn: parent; path: Look.icons.check; size: 10; lineWidth: 3.4; color: "#FFFFFF" }
                    }
                    Text { text: choice.label; color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: choice.on ? Font.DemiBold : Font.Normal }
                }
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; onClicked: choice.picked() }
                Accessible.role: choice.check ? Accessible.CheckBox : Accessible.RadioButton; Accessible.name: label; Accessible.checked: on
            }
            component Words: Text {
                width: parent ? parent.width : 100; wrapMode: Text.Wrap; lineHeight: 1.15
                color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
            }

            Card {
                title: qsTr("If the computer was off or asleep"); icon: "moon"; hue: "#4338CA"
                Column {
                    width: parent.width; spacing: 6
                    // Off from 0:40 to 7:30, due at 3:00: it runs at 7:31
                    Item {
                        id: pic
                        width: parent.width; height: 52
                        readonly property real span: 12 * 3600000
                        function px(h) { return (h + 2) / 12 * width }
                        Rectangle { y: 22; width: parent.width; height: 2; color: Look.line }
                        Rectangle { x: pic.px(0.67); y: 4; width: pic.px(7.5) - pic.px(0.67); height: 38; radius: Look.square ? 0 : 5; color: Look.mono ? "transparent" : (Look.dark ? Qt.rgba(1, 1, 1, 0.06) : Look.rgba("#0F172A", 0.05)); border.width: 1; border.color: Theme.c.muted }
                        Text { x: pic.px(0.67) + 7; y: 6; text: qsTr("Off, then asleep"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        Rectangle { x: pic.px(3) - 7; y: 16; width: 14; height: 14; radius: 7; color: Look.cardSolid; border.width: 2; border.color: Look.mono ? Look.ink : Look.heroOf("#2563EB").mid; opacity: 0.8 }
                        Rectangle { visible: page.catchUp; x: pic.px(3) + 10; y: 22; width: pic.px(7.52) - pic.px(3) - 10; height: 2; color: Theme.c.muted }
                        Rectangle { visible: page.catchUp; x: pic.px(7.52) + 12; y: 15; width: 16; height: 16; radius: 8; color: Look.mono ? Look.ink : Look.tone("ok").fill }
                        Text { x: pic.px(3) - 20; y: 40; text: qsTr("Due 3:00"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                        Text { visible: page.catchUp; x: pic.px(7.52) + 2; y: 40; text: qsTr("Runs 7:31"); color: Theme.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                        Text { visible: !page.catchUp; x: pic.px(7.52) + 2; y: 40; text: qsTr("Skipped"); color: Theme.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                    }
                    Words { text: qsTr("It catches up once when the computer is back, not once for every run it missed.") }
                    Flow {
                        width: parent.width; spacing: 6
                        Choice { label: qsTr("Run it when it’s back"); on: page.catchUp; onPicked: page.catchUp = true }
                        Choice { label: qsTr("Skip that run"); on: !page.catchUp; onPicked: page.catchUp = false }
                    }
                }
            }
            Card {
                title: qsTr("When you’re logged out"); icon: "logout"; hue: "#0891B2"
                Column {
                    width: parent.width; spacing: 8
                    Words { text: page.system ? qsTr("System jobs run whether anyone is logged in or not.") : qsTr("Keep running turns on “Run while logged out” for your account. Your jobs then start with the computer.") }
                    Flow {
                        visible: !page.system
                        width: parent.width; spacing: 6
                        Choice { label: qsTr("Keep running"); on: page.keepLoggedOut; onPicked: page.keepLoggedOut = true }
                        Choice { label: qsTr("Only while I’m logged in"); on: !page.keepLoggedOut; onPicked: page.keepLoggedOut = false }
                    }
                }
            }
            Card {
                title: qsTr("Wake the computer"); icon: "wake"; hue: "#D97706"; locked: !page.system
                Column {
                    width: parent.width; spacing: 8
                    Words { text: page.system ? qsTr("If the computer is asleep at that time, it wakes up to run the job. It doesn’t go back to sleep by itself.") : qsTr("Only a system job can wake a sleeping computer. Choose The system under Run it as to use this.") }
                    Flow {
                        visible: page.system
                        width: parent.width; spacing: 6
                        Choice { label: qsTr("Wake it"); on: page.wake; check: true; onPicked: page.wake = !page.wake }
                    }
                }
            }
            Card {
                title: qsTr("Stop it if it runs longer than"); icon: "hourglass"; hue: "#7C3AED"
                readonly property var job: page.key ? Jobs.job(page.key) : ({})
                Column {
                    width: parent.width; spacing: 8
                    Words {
                        text: {
                            const h = (parent.parent.parent.job.history || []).filter(r => r.result === "ok").map(r => r.end - r.start).sort((a, b) => a - b)
                            const usual = h.length ? h[Math.floor(h.length / 2)] : 0
                            return (usual ? qsTr("It usually takes %1. ").arg(Look.took(usual)) : "") + qsTr("A job that’s stopped counts as didn’t finish.")
                        }
                    }
                    Flow {
                        width: parent.width; spacing: 6
                        Repeater {
                            model: [{ label: qsTr("10 min"), v: 10 }, { label: qsTr("1 hour"), v: 60 }, { label: qsTr("6 hours"), v: 360 }, { label: qsTr("Never"), v: 0 }]
                            delegate: Choice { required property var modelData; label: modelData.label; on: page.limitMinutes === modelData.v; onPicked: page.limitMinutes = modelData.v }
                        }
                    }
                }
            }
            Card {
                title: qsTr("Wait for"); icon: "network"; hue: "#16A34A"
                Column {
                    width: parent.width; spacing: 8
                    Words { text: qsTr("If one of these isn’t there at that time, the run is skipped and noted. It isn’t counted as a failure.") }
                    Flow {
                        width: parent.width; spacing: 6
                        Choice { label: qsTr("The network"); check: true; on: page.waitNetwork; onPicked: page.waitNetwork = !page.waitNetwork }
                        Choice { label: qsTr("Mains power"); check: true; on: page.needPower; onPicked: page.needPower = !page.needPower }
                        Choice { label: qsTr("A network that isn’t metered"); check: true; on: page.avoidMetered; onPicked: page.avoidMetered = !page.avoidMetered }
                    }
                }
            }
            Card {
                title: qsTr("Tell me"); icon: "bell"; hue: "#DB2777"
                Column {
                    width: parent.width; spacing: 8
                    Words { text: qsTr("After the first failure Zirah stays quiet until it works again. Failures always show in the app and on its dock icon.") }
                    Flow {
                        width: parent.width; spacing: 6
                        Repeater {
                            model: [{ label: qsTr("The first time it fails"), v: "first" }, { label: qsTr("Every time"), v: "every" }, { label: qsTr("Every run"), v: "all" }, { label: qsTr("Never"), v: "never" }]
                            delegate: Choice { required property var modelData; label: modelData.label; on: page.notify === modelData.v; onPicked: page.notify = modelData.v }
                        }
                    }
                }
            }
        }
    }
}
