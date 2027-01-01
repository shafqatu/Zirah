import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Jobs

// Zirah Jobs, as on the design's boards: the sidebar (the next 24 hours, the
// week, your jobs, system jobs, what needs a look, Run while logged out) and
// the page on the right, floating as panels on the theme's backdrop like USB
// Maker.
Window {
    id: win
    width: 1240; height: 820
    // (a small screen at 150 %, 1440 × 900: 960 × 566 between the top bar and
    // the bottom; under 1040 the sidebar floats over the page)
    minimumWidth: 800; minimumHeight: 540
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Zirah Jobs")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    property alias menu: menu

    // Where we are: next, week, yours, system, failed, paused, job (jobKey), edit (editKey, newAs)
    property string page: "next"
    property string jobKey: ""
    property string editKey: ""
    property string newWhat: ""            // a new job: "lockers" for Back up lockers
    property var newLockers: []
    property string newAs: "yours"
    property string editTab: "when"
    property var trail: []
    property string pendingDelete: ""
    // Under 1040 wide the sidebar isn't beside the page: the Sidebar button in the
    // window's row floats it over the page (Control Panel's way); a pick, Esc or
    // a click outside puts it away
    readonly property bool narrow: width < 1040
    property bool sideOpen: false
    onNarrowChanged: sideOpen = false
    readonly property string sideCurrent: {
        if (page === "job" || page === "edit") {
            // From the key itself: a job saved a moment ago isn't in the list yet
            const key = page === "job" ? jobKey : editKey
            if (key.startsWith("s:") || key.startsWith("own:")) return "system"
            if (key.startsWith("u:") || key.startsWith("hand:")) return "yours"
            if (page === "edit" && !editKey) return newAs === "system" ? "system" : "yours"
            return trail.length ? trail[trail.length - 1].side : "yours"
        }
        return page
    }

    function go(p) { trail = []; page = p }
    function push() { const t = trail.slice(); t.push({ page: page, jobKey: jobKey, editKey: editKey, side: sideCurrent }); trail = t }
    function openJob(key) { if (!key) return; if (page !== "job" || jobKey !== key) push(); jobKey = key; page = "job" }
    function editJob(key) { push(); editKey = key; editTab = "when"; page = "edit" }
    function newJob(as) { push(); editKey = ""; newAs = as || "yours"; newWhat = ""; newLockers = []; editTab = "when"; page = "edit" }
    // A "Back up lockers" job, from Lockers' Copies (zirah-jobs --page new-lockers --lockers a,b)
    function newLockersJob(names) {
        // One such job is enough: its page, if there is one
        const have = (Jobs.list || []).find(j => j.kind === "yours" && /^\s*(?:\/usr\/bin\/)?zirah-lockers\s+backup(\s|$)/.test(j.command || ""))
        if (have && !(names || []).length) { openJob(have.key); return }
        if (have) { editJob(have.key); demoTimer.addLockers = names; demoTimer.restart(); return }
        push(); editKey = ""; newAs = "yours"; newWhat = "lockers"; newLockers = names || []; editTab = "when"; page = "edit"
    }
    function back() {
        if (trail.length === 0) { go("next"); return }
        const t = trail.slice()
        const last = t.pop()
        trail = t
        jobKey = last.jobKey; editKey = last.editKey; page = last.page
    }
    // Leaving the editor (Esc, Alt+Left, Cancel Editing, another page, Ctrl+N) with changes asks first
    function leaveEditor(then) {
        const ed = page === "edit" ? pageLoader.item : null
        if (ed && ed.modified === true)
            confirm.ask(qsTr("Leave without saving?"), qsTr("Your changes to “%1” are lost.").arg(ed.name.trim() || qsTr("New job")), qsTr("Leave"), then,
                        { danger: true, cancel: qsTr("Cancel") })
        else then()
    }
    function showPage(p) {
        if (!p) return
        if (page === "edit") { leaveEditor(() => { page = "next"; showPage(p) }); return }
        if (p === "new") newJob("yours")
        else if (p === "new-system") newJob("system")
        else if (p === "import") { go("yours"); importSheet.open("") }
        else if (p === "new-lockers" || p.startsWith("new-lockers=")) newLockersJob(p.indexOf("=") > 0 ? p.slice(p.indexOf("=") + 1).split(",").filter(n => n !== "") : [])
        else if (["next", "week", "yours", "system", "failed", "paused"].includes(p)) go(p)
    }
    function bringForward() {
        if (!visible) visible = true
        if (visibility === Window.Minimized) showNormal()
        raise(); requestActivate()
    }
    function openImport(withText) { importSheet.open(withText || "") }
    function askDelete(key) {
        const j = Jobs.job(key)
        if (!j || !j.key) return
        pendingDelete = key
        confirm.ask(qsTr("Delete “%1”?").arg(j.name),
                    (j.kind === "system" ? qsTr("It’s a system job, so the administrator’s password is needed.") + "\n\n" : "")
                    + qsTr("It won’t run again; its schedule and settings go.") + "\n" + qsTr("Its log stays in Console until it’s 30 days old.") + "\n" + qsTr("Nothing it did is undone.")
                    + (j.kind === "yours" ? "\n" + qsTr("It’s your own job, so no password is needed.") : ""),
                    qsTr("Delete"), () => { Jobs.remove(key) }, { alt: j.paused || j.kind === "own" ? "" : qsTr("Pause instead"), onAlt: () => Jobs.pause(key, true), cancel: qsTr("Cancel") })
    }
    Connections { target: confirm; function onClosed() { win.pendingDelete = "" } }

    // Messages at the bottom
    property string message: ""
    function toast(text) { if (!text) return; message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }

    Connections {
        target: Jobs
        function onDone(kind, ok, text, key) {
            if (!ok) { if (text) win.toast(text); return }
            const j = Jobs.job(key)
            const name = (j && j.name) || ""
            if (kind === "save") {
                // Back from the editor to the job's page
                if (win.page === "edit") { const t = win.trail.slice(); t.pop(); win.trail = t }
                win.page = "job"; win.jobKey = key
                win.toast(qsTr("Saved."))
            } else if (kind === "delete") {
                if (win.page === "job" && win.jobKey === key) win.back()
                win.toast(qsTr("“%1” was deleted.").arg(name || qsTr("The job")))
            } else if (kind === "run") win.toast(qsTr("“%1” is running.").arg(name))
            else if (kind === "stop") win.toast(qsTr("Stopped."))
            else if (kind === "pause") win.toast(qsTr("“%1” is paused. Resume it any time.").arg(name))
            else if (kind === "resume") win.toast(qsTr("“%1” runs again on its schedule.").arg(name))
            else if (kind === "imported") { win.go("yours"); win.toast(text) }
        }
    }

    // A button's tip: its command's name and keys (HoverTip asks, only while it shows)
    function tipOf(id) { return commands.tipOf(id) }

    // ---- commands: one list (src/ui/CommandList.qml) for the menu button, F10,
    // the top bar's card and the check; every key and button runs run(id) ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Jobs")
        helpAbout: "app:org.zirah.Jobs"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go"),
                { id: "job", title: qsTr("Job", "Zirah Jobs: a task that runs by itself at set times"), icon: Look.icons.jobs }, commands.stdMenu("tools")]
        entries: () => {
            const open = win.page === "job" && win.jobKey !== ""
            const j = open ? (Jobs.job(win.jobKey) || {}) : {}
            const busy = (Jobs.busy || []).includes(win.jobKey)
            const editing = win.page === "edit"
            const shown = pageLoader.item
            const lines = open && shown && shown.lines ? shown.lines : []
            const sched = open ? win.scheduleLines(j) : []
            const noJob = qsTr("Open a job first")
            const why = (own) => open ? own : noJob
            const side = win.sideCurrent
            return [
                { id: "newJob", menu: "file", label: qsTr("New Job"), shortcut: "Ctrl+N", words: qsTr("add schedule cron timer") },
                { id: "newSystemJob", menu: "file", label: qsTr("New System Job"), words: qsTr("add schedule administrator root") },
                { id: "importCrontab", menu: "file", label: qsTr("Import a Crontab…"), words: qsTr("cron file") },
                { separator: true, menu: "file" },
                { id: "save", menu: "file", label: qsTr("Save Job"), enabled: editing && !(Jobs.busy || []).length,
                  reason: editing ? qsTr("Wait for the last change to finish") : qsTr("Only while editing a job") },
                { id: "cancelEdit", menu: "file", label: qsTr("Cancel Editing"), shortcut: "Esc", enabled: editing,
                  reason: qsTr("Only while editing a job"), words: qsTr("discard") },

                { id: "copySchedule", menu: "edit", label: qsTr("Copy a Schedule Line"), enabled: open && sched.length > 0,
                  reason: why(qsTr("This job has no schedule line")), words: qsTr("cron calendar systemd"),
                  submenu: sched.slice(0, 60).map((l, i) => ({ id: "copySchedule:" + i, label: l.text })) },
                { id: "copyLog", menu: "edit", label: qsTr("Copy Log"), enabled: lines.length > 0, reason: why(qsTr("Nothing in its log yet")) },

                { id: "showOwn", menu: "view", label: qsTr("Show Zirah’s Own"), checked: win.page === "week" && !!shown && shown.showOwn === true,
                  enabled: win.page === "week", reason: qsTr("Open Week first"), words: qsTr("system built-in") },
                { separator: true, menu: "view" },
                { id: "refresh", menu: "view", label: qsTr("Refresh"), shortcut: "F5", words: qsTr("reload update again") },
                { separator: true, menu: "view" },
                { id: "sidebar", menu: "view", label: qsTr("Sidebar"), checked: !win.narrow || win.sideOpen, enabled: win.narrow,
                  reason: qsTr("Shown beside the page") },

                { id: "back", menu: "go", label: qsTr("Back"), shortcut: "Alt+Left", enabled: open || editing, reason: qsTr("Nothing to go back to") },
                { separator: true, menu: "go" },
                { id: "goNext", menu: "go", label: qsTr("Next 24 Hours"), checked: side === "next", words: qsTr("today coming") },
                { id: "goWeek", menu: "go", label: qsTr("Week"), checked: side === "week" },
                { id: "goYours", menu: "go", label: qsTr("Your Jobs"), checked: side === "yours" },
                { id: "goSystem", menu: "go", label: qsTr("System Jobs"), checked: side === "system" },
                { id: "goFailed", menu: "go", label: qsTr("Didn’t Finish"), checked: side === "failed", words: qsTr("failed errors") },
                { id: "goPaused", menu: "go", label: qsTr("Paused"), checked: side === "paused" },

                { id: "runNow", menu: "job", label: qsTr("Run Now"), enabled: open && !j.running && j.canRun !== false && !busy,
                  reason: why(j.running ? qsTr("It’s running") : busy ? qsTr("Wait for the last change to finish") : qsTr("This job can’t be run from here")),
                  words: qsTr("start again") },
                { id: "stop", menu: "job", label: qsTr("Stop"), enabled: open && j.running === true, reason: why(qsTr("It isn’t running")) },
                { id: "pause", menu: "job", label: j.paused ? qsTr("Resume") : qsTr("Pause"), enabled: open && j.canPause === true,
                  reason: why(qsTr("This job can’t be paused")) },
                { separator: true, menu: "job" },
                { id: "edit", menu: "job", label: qsTr("Edit"), enabled: open && j.editable === true, reason: why(qsTr("Zirah’s own jobs can’t be changed")),
                  words: qsTr("change") },
                { id: "delete", menu: "job", label: qsTr("Delete…"), enabled: open && j.canDelete === true, reason: why(qsTr("Zirah’s own jobs can’t be deleted")),
                  words: qsTr("remove") },
                { separator: true, menu: "job" },
                { id: "openWorkflow", menu: "job", label: qsTr("Open in Zirah Workflows"), enabled: open && (j.workflowId || "") !== "",
                  reason: why(qsTr("Not made by a workflow")) },
                { id: "openConsole", menu: "job", label: qsTr("Open in Console"), enabled: open, reason: noJob, words: qsTr("log journal") },
                { id: "openLockersCopies", menu: "job", label: qsTr("Open in Lockers"), enabled: open && !!shown && shown.lockerRows !== undefined && shown.lockerRows.length > 0 && !Jobs.sample,
                  reason: why(qsTr("Only for a job that backs up lockers")), words: qsTr("copies backup") },

                { id: "runLoggedOut", menu: "tools", label: qsTr("Run While Logged Out"), checked: Jobs.linger === true, words: qsTr("linger start-up") }
            ]
        }
        onTriggered: (id) => win.run(id)
    }
    readonly property var goIds: ({ next: "goNext", week: "goWeek", yours: "goYours", system: "goSystem", failed: "goFailed", paused: "goPaused" })
    function run(id) {
        const key = jobKey
        const shown = pageLoader.item
        switch (id) {
        case "sidebar": sideOpen = narrow && !sideOpen; break
        case "newJob": leaveEditor(() => newJob("yours")); break
        case "newSystemJob": leaveEditor(() => newJob("system")); break
        case "importCrontab": leaveEditor(() => { go("yours"); openImport() }); break
        case "save": if (shown && typeof shown.save === "function") shown.save(); break
        case "cancelEdit": case "back": leaveEditor(() => back()); break
        case "copyLog": if (shown && shown.lines) { Jobs.copy(shown.lines.map(l => l.t + "  " + l.text).join("\n")); toast(qsTr("Copied.")) } break
        case "showOwn": if (shown && shown.showOwn !== undefined) shown.showOwn = !shown.showOwn; break
        case "refresh": Jobs.refresh(); break
        case "goNext": leaveEditor(() => go("next")); break
        case "goWeek": leaveEditor(() => go("week")); break
        case "goYours": leaveEditor(() => go("yours")); break
        case "goSystem": leaveEditor(() => go("system")); break
        case "goFailed": leaveEditor(() => go("failed")); break
        case "goPaused": leaveEditor(() => go("paused")); break
        case "runNow": Jobs.runNow(key); break
        case "stop": Jobs.stop(key); break
        case "pause": { const j = Jobs.job(key) || {}; Jobs.pause(key, !j.paused) } break
        case "edit": editJob(key); break
        case "delete": askDelete(key); break
        case "openWorkflow": { const j = Jobs.job(key) || {}; Jobs.openWorkflow(j.workflowId) } break
        case "openConsole": Jobs.openConsole(); break
        case "openLockersCopies": Jobs.openLockersCopies(); break
        case "runLoggedOut": Jobs.setLinger(!Jobs.linger); break
        default:
            if (id.startsWith("copySchedule:")) {
                const l = scheduleLines(Jobs.job(key) || {})[Number(id.slice(13))]
                if (l) { Jobs.copy(l.text); toast(qsTr("Copied.")) }
            }
        }
    }
    // A job's schedule as its page shows it: the cron line, then systemd's
    function scheduleLines(j) {
        const out = []
        if (j.cron) out.push({ kind: "cron", text: j.cron })
        const cal = j.calendar || []
        cal.forEach((c, i) => out.push({ kind: i === 0 ? "systemd" : "", text: c }))
        return out
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+N"; onActivated: win.run("newJob") }
    Shortcut { sequences: ["F5", "Ctrl+R"]; onActivated: win.run("refresh") }
    Shortcut { sequences: ["Alt+Left"]; enabled: win.page === "job" || win.page === "edit"; onActivated: win.run("back") }

    Item {
        id: frame
        anchors.fill: parent
        focus: true
        readonly property real gap: win.t.panelGap
        Keys.onEscapePressed: if (win.page === "job" || win.page === "edit") win.run("back")

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
            commands: commands
            leading: [
                SideButton {
                    visible: win.narrow
                    ink: titleBar.ink
                    checked: win.sideOpen
                    commands: commands
                    onClicked: win.run("sidebar")
                }
            ]
        }

        Panel {
            id: sidePanel
            kind: "side"
            visible: !win.narrow || win.sideOpen
            z: win.narrow ? 61 : 0
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 236
            height: frame.height - y - frame.gap
            Sidebar {
                anchors.fill: parent
                current: win.sideCurrent
                onPicked: (p) => { win.sideOpen = false; win.run(win.goIds[p] || "") }
                onNewJob: { win.sideOpen = false; win.run(win.sideCurrent === "system" ? "newSystemJob" : "newJob") }
            }
        }

        SideShade { panel: sidePanel; shown: win.narrow && win.sideOpen; onDismissed: win.sideOpen = false }

        Panel {
            id: contentPanel
            anchors.left: win.narrow ? parent.left : sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height

            Text {
                anchors.centerIn: parent
                visible: !Jobs.loaded
                text: qsTr("Reading your jobs…")
                color: Theme.c.muted; font.family: win.t.font; font.pixelSize: Theme.fs(14)
            }
            Loader {
                id: pageLoader
                anchors.fill: parent
                active: Jobs.loaded
                sourceComponent: ({ next: nextPage, week: weekPage, job: jobPage, edit: editPage })[win.page] || listPage
            }
            Component { id: nextPage; NextPage {} }
            Component { id: weekPage; WeekPage {} }
            Component { id: listPage; ListPage { mode: ["yours", "system", "failed", "paused"].includes(win.page) ? win.page : "yours" } }
            Component { id: jobPage; JobPage { key: win.jobKey } }
            Component { id: editPage; EditPage { key: win.editKey; startAs: win.newAs; startWhat: win.newWhat; startLockers: win.newLockers; tab: win.editTab; onKindChanged: if (!key) win.newAs = kind } }
        }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 60
            anchors.horizontalCenter: contentPanel.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 30
            width: Math.min(messageText.implicitWidth + 32, contentPanel.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, contentPanel.width - 72)
                wrapMode: Text.Wrap
                text: win.message
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            MouseArea { anchors.fill: parent; onClicked: win.message = "" }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: win.message
        }

        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }

        ImportSheet { id: importSheet; anchors.fill: parent; z: 75 }
        ContextMenu { id: menu; z: 90 }
        ConfirmDialog { id: confirm; z: 80 }
    }

    // Pictures of each state, with the sample (zirah-jobs --demo WHAT)
    function demo(what) {
        const [kind, a, b] = String(what).split(":")
        if (kind === "page") showPage(a)
        else if (kind === "job") openJob(a + (b ? ":" + b : ""))
        else if (kind === "edit") {
            if (a === "new") { newJob("yours"); demoTimer.fill = ["every weekday at 9:00", "words", "Weekly sales report", "python3 ~/bin/report.py --week", "when", "box", "debian-apps"] }
            else if (a === "cron") { newJob("yours"); demoTimer.fill = ["0 9 1 * 1", "cron", "Send the invoices", "~/bin/invoices.sh --send", "when", "zirah", ""] }
            else if (a === "system") { newJob("system"); demoTimer.fill = ["every day at 1:30", "words", "Night backup to the USB drive", "~/bin/usb-backup.sh", "when", "system", ""] }
            else if (a === "lockers") { newLockersJob(["fedora-45", "electronics", "postgres", "project:shop", "win11"]); return }
            else { editJob(a + ":" + b); if (what.endsWith(":wrong")) demoTimer.fill = [undefined, "", undefined, undefined, "wrong"] }
            demoTimer.start()
        } else if (kind === "import") { go("yours"); importSheet.open("MAILTO=alex@example.com\n# m h dom mon dow command\n*/10 * * * * ~/bin/check-site.sh\n0 8 * * 1-5 ~/bin/standup-note.sh\n@reboot ~/bin/start-sync.sh\n30 2 * * 0 /usr/local/bin/backup.sh\n15 3 * * * ~/bin/rotate.sh > /dev/null 2>&1\n0 4 * * 1 sudo apt-get update\n") }
        else if (kind === "delete") { go("yours"); askDelete(a + ":" + b) }
    }
    // For the sample's pictures of the editor: fill in a state
    Timer {
        id: demoTimer
        property var fill: []
        property var addLockers: []     // newLockersJob on a job that's there: tick these too
        interval: 150
        onTriggered: {
            const p = win.findEdit(frame)
            if (p && addLockers.length) {
                p.lockerNames = p.lockerNames.concat(addLockers.filter(n => !p.lockerNames.includes(n)))
                addLockers = []
                return
            }
            if (!p || !fill.length) return
            const [typed, mode, name, command, tab, where, target] = fill
            if (name !== undefined) p.name = name
            if (command !== undefined) p.command = command
            if (mode) p.mode = mode
            if (typed !== undefined) p.typed = typed
            if (tab) p.tab = tab
            if (where) { p.where = where; p.target = target || ""; p.kind = where === "system" ? "system" : "yours" }
            if (where === "system") p.wake = true
        }
    }
    function findEdit(item) {
        if (!item) return null
        if (item.toString().indexOf("EditPage") === 0) return item
        for (let i = 0; i < item.children.length; i++) { const f = findEdit(item.children[i]); if (f) return f }
        return null
    }
}
