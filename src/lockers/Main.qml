import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Lockers
import "trail.js" as Trail

// Lockers, as on the design's board: the sidebar (what is here: containers,
// Linux boxes, virtual machines, projects; what is stored) and the page on
// the right.
// The window as USB Maker draws it: the theme's backdrop with the sidebar and
// the page floating on it as panels.
Window {
    id: win
    width: 1240; height: 780
    // (a small screen at 150 %, 1440 × 900: 960 × 566 between the top bar and
    // the bottom; under 980 the sidebar floats over the page)
    minimumWidth: 740; minimumHeight: 540
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Lockers")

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
    // Live numbers only while the window is shown. Only a hidden window can
    // be told: on Wayland Qt never reports Window.Minimized (xdg-shell has no
    // such state), so a minimised window goes on reading
    Binding { target: Lockers; property: "watching"; value: win.visible }
    Binding { target: Machines; property: "watching"; value: win.visible }

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius

    // Where we are: all, containers, boxes, projects, images, data, vms,
    // discs (lists); commands (Terminal commands; tabs commands, folders); item (a container), box, project, vm (a virtual
    // machine), newContainer, newBox, newVm
    property string page: "all"
    property string selected: ""            // the container, box or project open
    property string tab: "overview"         // a container's tab: overview, logs, walls
    property string startImage: ""          // New container: the image it starts with
    property string filter: ""              // the sidebar's search
    // Under 980 wide the sidebar isn't beside the page: the Sidebar button in the
    // window's row floats it over the page (Control Panel's way); a pick, Esc or
    // a click outside puts it away (the search in it keeps it while it's written in)
    readonly property bool narrow: width < 980
    property bool sideOpen: false
    onNarrowChanged: sideOpen = false
    readonly property string section: ({ item: "containers", box: "boxes", project: "projects", newContainer: "containers", newBox: "boxes", vm: "vms", newVm: "vms" })[page] || page
    // Virtual machines don't need Podman
    readonly property bool vmPage: ["vms", "vm", "newVm", "discs", "copies"].includes(page)
    property string newVmSource: ""         // New virtual machine: where it starts from
    property string newVmDisc: ""

    // Back (every page's arrow, Alt+Left, the mouse's back button, Esc on a
    // page of one thing): to the page before, on the tab it was on. With
    // nothing before it, one thing's page goes to the list it's in (trail.js).
    property var trail: []                  // the places before this one, oldest first
    readonly property bool canGoBack: trail.length > 0 || section !== page
    function place() { return { page: page, selected: selected, tab: tab, image: startImage, source: newVmSource, disc: newVmDisc } }
    // A container, box, machine or project can be removed meanwhile
    function stillHere(s) {
        if (s.page === "vm") return !!Machines.machine(s.selected).name
        if (Lockers.status !== "ok") return true
        if (s.page === "item" || s.page === "box") return !!Lockers.item(s.selected).name
        if (s.page !== "project") return true
        for (let i = 0; i < Lockers.projects.count; ++i) if (Lockers.projects.get(i).name === s.selected) return true
        return false
    }

    function go(p, name) {
        const before = place()
        page = p
        selected = name || ""
        if (p === "item" || p === "vm" || p === "box" || p === "commands") tab = "overview"
        if (p !== "newVm") { newVmSource = ""; newVmDisc = "" }
        if (p === "box") Boxes.current = selected
        trail = Trail.tidy(trail.concat([before]), place())
    }
    function back() {
        const step = Trail.back(trail, place(), stillHere)
        const to = step.to || { page: section !== page ? section : "all", selected: "", tab: "overview", image: "", source: "", disc: "" }
        startImage = to.image; newVmSource = to.source; newVmDisc = to.disc
        page = to.page
        selected = to.selected
        tab = to.tab
        if (page === "box") Boxes.current = selected
        trail = step.places
    }
    // Made: its own page, and the form that made it isn't a place to go back to
    function goMade(p, name, form) {
        go(p, name)
        trail = Trail.withoutPage(trail, place(), form)
    }
    // Removed: no place any more, and its own page goes back
    function gone(p, name) {
        trail = Trail.without(trail, place(), { page: p, selected: name })
        if (page === p && selected === name) back()
    }
    function open(name) {
        if (Machines.machine(name).name) { go("vm", name); return }
        const it = Lockers.item(name)
        if (!it.name) return
        go(it.kind === "box" ? "box" : "item", it.name)
    }
    // A locker's Copies tab (a project's copies are on the Copies page)
    function openCopies(name, kind) {
        if (kind === "project") { go("copies"); return }
        go(kind === "vm" ? "vm" : kind === "box" ? "box" : "item", name)
        tab = "copies"
    }
    function askPutBack(name, copy) { putBackSheet.open(name, copy) }
    function askWho(command) { whoSheet.open(command) }
    // --page commands --tab who:gcc shows the question for one command
    Timer {
        running: win.page === "commands" && win.tab.startsWith("who:")
        interval: 300
        onTriggered: { const c = win.tab.slice(4); win.tab = "overview"; win.askWho(c) }
    }
    // Pictures with the sample: --page copies --tab putback[:NAME] shows the Put back sheet
    Timer {
        running: Copies.sample && win.tab.startsWith("putback")
        interval: 400
        onTriggered: { const n = win.tab.split(":")[1] || "fedora-45"; win.askPutBack(n, Copies.locker(n).copies.find(c => c.complete)) }
    }
    function newContainer(image) { startImage = image || ""; go("newContainer") }
    // Lent to a child, or without new apps (src/lend): nothing new is made here
    readonly property bool noInstalls: Lend.borrower && (Lend.child || (Lend.status.switches || {}).installs === false)
    readonly property string lentReason: qsTr("Installing isn’t part of this lending")
    // Any lent account: no new Linux boxes (it has no ids to spare for one: src/lockers/lent.h)
    readonly property bool noBoxes: Lend.borrower
    readonly property string notLent: qsTr("Not while this computer is lent")
    function newVmFrom(source, disc) { newVmSource = source || ""; newVmDisc = disc || ""; go("newVm") }
    function startVm(name) { Machines.start(name); Machines.openWindow(name) }

    // A container just made: shown as soon as it is in the list
    property string pendingOpen: ""
    function openPending() {
        if (pendingOpen === "" || !Lockers.item(pendingOpen).name) return
        const n = pendingOpen
        pendingOpen = ""
        open(n)
        trail = Trail.withoutPage(trail, place(), "newContainer")
    }

    property string message: ""
    function toast(text) { if (!text) return; message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }

    Connections {
        target: Lockers
        function onDone(what, ok, text) { if (!ok || (text !== "" && what !== "openProject")) win.toast(text) }
        function onCreated(name) { win.pendingOpen = name; win.openPending() }
        function onItemsUpdated() { win.openPending() }
    }
    Connections {
        target: Machines
        function onDone(what, ok, text) { if (text !== "") win.toast(text) }
        function onMade(name) { win.toast(qsTr("%1 is made.").arg(name)); if (win.page === "newVm") win.goMade("vm", name, "newVm") }
    }
    Connections {
        target: Copies
        function onDone(what, ok, text) { win.toast(text) }
    }
    Connections {
        target: Boxes
        function onMessage(text) { win.toast(text) }
        function onMade(name) { win.toast(qsTr("%1 is ready. Its apps are listed below; switch on the ones you want in search or on the dock.").arg(name)); win.goMade("box", name, "newBox") }
    }
    Connections {
        target: Lockers
        function onShowRequested(what) {
            if (what === "vms") { win.go("vms"); win.raise(); win.requestActivate(); return }
            if (win.visibility === Window.Minimized) win.showNormal()
            win.raise(); win.requestActivate()
            if (what.startsWith("page:")) { if (what.slice(5) !== win.page) win.go(what.slice(5)) }
            else if (what !== "") win.open(what)
        }
    }

    // ---- commands: one list (src/ui/CommandList.qml) for the menu button, F10,
    // the top bar's card and the check; every key and button runs run(id).
    // Locker and Machine act on the page that is open; a row's own buttons
    // and its "…" menu act on that row ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Lockers")
        helpAbout: "app:org.zirah.Lockers"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go"),
                { id: "locker", title: qsTr("Locker"), icon: Look.icons.cube }, { id: "machine", title: qsTr("Machine"), icon: Look.icons.vm },
                commands.stdMenu("tools")]
        entries: () => win.commandEntries()
        onTriggered: (id) => win.run(id)
    }
    property alias commandList: commands
    // The copy picked on a Copies tab (CopiesTab.qml): Put Back… puts it back
    property var pickedCopy: null
    readonly property var goIds: ({ all: "goAll", containers: "goContainers", boxes: "goBoxes", vms: "goVms", projects: "goProjects",
                                    commands: "goCommands", images: "goImages", discs: "goDiscs", data: "goData", copies: "goCopies" })
    readonly property var tabIds: ({ overview: "tabOverview", logs: "tabLogs", copies: "tabCopies", walls: "tabWalls", snapshots: "tabSnapshots" })
    function webPort(pt) { return [80, 443, 8080, 8000, 3000, 5000, 8888, 8443].includes(pt.inside) || pt.host >= 3000 }
    function images(pick) {
        const out = []
        for (let i = 0; i < Lockers.images.count && out.length < 60; ++i) {
            const im = Lockers.images.get(i)
            if (pick(im)) out.push({ i: i, im: im })
        }
        return out
    }
    function commandEntries() {
        const ok = Lockers.status === "ok"
        const noPodman = qsTr("Podman isn’t answering")
        const shown = pageLoader.item
        const isItem = page === "item", isBox = page === "box", isVm = page === "vm"
        const isProject = page === "project" && selected !== ""
        const locker = isItem || isBox || isVm
        const row = isItem || isBox ? Lockers.item(selected) : {}
        const running = row.running === true
        const v = isVm ? Machines.machine(selected) : {}
        const vmRun = v.running === true
        const openOne = qsTr("Open a container or Linux box first")
        const openVm = qsTr("Open a virtual machine first")
        const startFirst = qsTr("Start it first")
        const p = isProject && shown && shown.project ? shown.project : null
        const up = !!p && p.running > 0       // (partly running too: it can be stopped)
        const logs = isItem && win.tab === "logs" && shown && shown.logStream ? shown.logStream : null
        const cmdsTab = page === "commands" && win.tab !== "folders"
        const snapPicked = isVm && !!shown && shown.picked !== undefined && shown.picked !== ""
        const copyInfo = locker ? Copies.locker(selected) : {}
        const copyKept = locker ? (copyInfo.copies || []).some(c => c.complete) : false
        const backUpList = page === "copies" && shown && shown.backUpList ? shown.backUpList() : locker ? [selected] : []
        const used = win.images(im => im.box === "" && im.pulling < -1)
        const unused = win.images(im => im.box === "" && !im.inUse && im.pulling < -1)
        // Saved data nothing uses (as the bin on Saved data)
        const volumes = []
        for (let i = 0; i < Lockers.volumes.count && volumes.length < 60; ++i) {
            const vol = Lockers.volumes.get(i)
            if (vol.usedBy === 0) volumes.push({ i: i, vol: vol })
        }
        // The ports a browser can open (as "Where it answers" shows the link)
        const ports = (isItem ? (row.ports || []) : []).map((pt, i) => ({ i: i, pt: pt })).filter(x => win.webPort(x.pt))
        const list = [
            { id: "newContainer", menu: "file", label: qsTr("New Container"), shortcut: "Ctrl+N", enabled: ok && !win.noInstalls, reason: win.noInstalls ? win.lentReason : noPodman, words: qsTr("make add podman docker") },
            { id: "newBox", menu: "file", label: qsTr("New Linux Box"), enabled: ok && !win.noBoxes, reason: win.noInstalls ? win.lentReason : win.noBoxes ? win.notLent : noPodman, words: qsTr("make add distrobox ubuntu fedora arch") },
            { id: "newVm", menu: "file", label: qsTr("New Virtual Machine"), enabled: !win.noInstalls, reason: win.lentReason, words: qsTr("make add vm qemu windows") },
            { id: "openProject", menu: "file", label: qsTr("Open a Project…"), enabled: ok, reason: noPodman, words: qsTr("compose yaml") },

            commands.std("find", { label: qsTr("Search Everything") }),
            { id: "findSoftware", menu: "edit", label: qsTr("Find Software in the Box"), enabled: isBox && Boxes.packageManager !== "" && running && !win.noInstalls,
              reason: win.noInstalls ? win.lentReason : isBox ? startFirst : qsTr("Open a Linux box first"), words: qsTr("package install program") },

            { id: "tabOverview", menu: "view", label: isBox ? qsTr("Apps") : qsTr("Overview"),
              checked: locker && !["logs", "walls", "snapshots", "copies"].includes(win.tab), enabled: locker, reason: qsTr("Open a locker first") },
            { id: "tabLogs", menu: "view", label: qsTr("Logs"), checked: isItem && win.tab === "logs", enabled: isItem, reason: qsTr("Open a container first") },
            { id: "tabSnapshots", menu: "view", label: qsTr("Snapshots"), checked: isVm && win.tab === "snapshots", enabled: isVm, reason: openVm },
            { id: "tabCopies", menu: "view", label: qsTr("Copies", "Lockers: the saved copies (backups) of a locker"), checked: locker && win.tab === "copies", enabled: locker, reason: qsTr("Open a locker first"),
              words: qsTr("backup") },
            { id: "tabWalls", menu: "view", label: isVm ? qsTr("Walls") : qsTr("What It Can Reach"), checked: (isItem || isVm) && win.tab === "walls",
              enabled: isItem || isVm, reason: qsTr("Open a container or virtual machine first"), words: qsTr("network firewall walls") },
            { id: "tabCommands", menu: "view", label: qsTr("Commands"), checked: cmdsTab, enabled: page === "commands", reason: qsTr("Open Terminal Commands first") },
            { id: "tabFolders", menu: "view", label: qsTr("Folders"), checked: page === "commands" && win.tab === "folders", enabled: page === "commands",
              reason: qsTr("Open Terminal Commands first") },
            { separator: true, menu: "view" },
            { id: "logLevel", menu: "view", label: qsTr("Show in the Log"), enabled: !!logs, reason: qsTr("Open a container’s Logs first"), submenu: [
                { id: "log:all", label: qsTr("All Lines"), checked: !!logs && logs.level === "all" },
                { id: "log:warnings", label: qsTr("Warnings"), checked: !!logs && logs.level === "warnings" },
                { id: "log:errors", label: qsTr("Errors"), checked: !!logs && logs.level === "errors" }] },
            { id: "followLog", menu: "view", label: qsTr("Follow New Lines"), checked: !!logs && logs.follow, enabled: !!logs, reason: qsTr("Open a container’s Logs first") },
            { id: "commandsShow", menu: "view", label: qsTr("Show Commands"), enabled: cmdsTab, reason: qsTr("Open Terminal Commands first"), submenu:
                [{ id: "show:often", label: qsTr("Often Used"), checked: BoxCommands.show === "often" }]
                .concat(BoxCommands.boxes.length > 1 ? [{ id: "show:two", label: qsTr("In More Than One"), checked: BoxCommands.show === "two" }] : [])
                .concat([{ id: "show:all", label: qsTr("All"), checked: BoxCommands.show === "all" }]) },
            { separator: true, menu: "view" },
            { id: "refresh", menu: "view", label: qsTr("Refresh"), shortcut: "F5", words: qsTr("reload update again") },
            { id: "sidebar", menu: "view", label: qsTr("Sidebar"), checked: !win.narrow || win.sideOpen, enabled: win.narrow,
              reason: qsTr("Shown beside the page") },
            { id: "discsLookAgain", menu: "view", label: qsTr("Look for Disc Images Again"), words: qsTr("iso refresh") },

            { id: "back", menu: "go", label: qsTr("Back"), shortcut: "Alt+Left", enabled: canGoBack && !asking, reason: qsTr("Nothing to go back to") },
            { separator: true, menu: "go" },
            { id: "goAll", menu: "go", label: qsTr("All"), checked: section === "all" },
            { id: "goContainers", menu: "go", label: qsTr("Containers"), checked: section === "containers" },
            { id: "goBoxes", menu: "go", label: qsTr("Linux Boxes"), checked: section === "boxes" },
            { id: "goVms", menu: "go", label: qsTr("Virtual Machines"), checked: section === "vms" },
            { id: "goProjects", menu: "go", label: qsTr("Projects"), checked: section === "projects" },
            { id: "goCommands", menu: "go", label: qsTr("Terminal Commands"), checked: section === "commands" },
            { separator: true, menu: "go" },
            { id: "goImages", menu: "go", label: qsTr("Images"), checked: section === "images" },
            { id: "goDiscs", menu: "go", label: qsTr("Disc Images"), checked: section === "discs" },
            { id: "goData", menu: "go", label: qsTr("Saved Data"), checked: section === "data", words: qsTr("volumes") },
            { id: "goCopies", menu: "go", label: qsTr("Copies", "Lockers: the saved copies (backups) of a locker"), checked: section === "copies", words: qsTr("backup") },

            { id: "start", menu: "locker", label: qsTr("Start"), enabled: (isItem || isBox) && !running, reason: isItem || isBox ? qsTr("It’s running") : openOne },
            { id: "stop", menu: "locker", label: qsTr("Stop"), enabled: (isItem || isBox) && running, reason: isItem || isBox ? qsTr("It isn’t running") : openOne },
            { id: "restart", menu: "locker", label: qsTr("Restart"), enabled: isItem && running, reason: isItem ? qsTr("It isn’t running") : qsTr("Open a container first") },
            { id: "terminal", menu: "locker", label: isBox ? qsTr("Terminal in It") : qsTr("Terminal"), enabled: isBox || (isItem && running),
              reason: isItem ? startFirst : openOne, words: qsTr("shell console") },
            { id: "diary", menu: "locker", label: qsTr("Diary"), enabled: isBox, reason: qsTr("Open a Linux box first"), words: qsTr("history log") },
            { id: "openInBrowser", menu: "locker", label: qsTr("Open in the Browser"), enabled: ports.length > 0,
              reason: isItem ? qsTr("It has no ports") : qsTr("Open a container first"), words: qsTr("web port localhost"),
              submenu: ports.slice(0, 60).map(x => ({ id: "browser:" + x.i, label: "localhost:" + x.pt.host })) },
            { id: "openBoxHome", menu: "locker", label: qsTr("Open Its Home in Files"), enabled: isBox, reason: qsTr("Open a Linux box first") },
            { id: "remove", menu: "locker", label: isBox ? qsTr("Remove Box…") : qsTr("Remove…"), enabled: isItem || isBox, reason: openOne, words: qsTr("delete") },
            { separator: true, menu: "locker" },
            { id: "projectStartStop", menu: "locker", label: up ? qsTr("Stop All") : qsTr("Start the Project"), enabled: !!p, reason: qsTr("Open a project first"),
              words: qsTr("compose up down") },
            { id: "projectUpdate", menu: "locker", label: qsTr("Update Images"), enabled: !!p && p.file !== "",
              reason: p ? qsTr("This project has no compose file") : qsTr("Open a project first") },
            { id: "projectFolder", menu: "locker", label: qsTr("Open Its Folder"), enabled: !!p && !!p.dir, reason: qsTr("Open a project first") },
            { id: "projectForget", menu: "locker", label: qsTr("Forget This Project"), enabled: !!p && p.total === 0,
              reason: p ? qsTr("Only before it was started") : qsTr("Open a project first") },
            { separator: true, menu: "locker" },
            { id: "newFromImage", menu: "locker", label: qsTr("New Container From an Image"), enabled: ok && used.length > 0,
              reason: ok ? qsTr("No images yet") : noPodman, submenu: used.map(x => ({ id: "newFromImage:" + x.i, label: x.im.name })) },
            { id: "removeImage", menu: "locker", label: qsTr("Remove an Unused Image"), enabled: ok && unused.length > 0,
              reason: ok ? qsTr("Every image is in use") : noPodman, submenu: unused.map(x => ({ id: "removeImage:" + x.i, label: x.im.name })) },
            { id: "removeVolume", menu: "locker", label: qsTr("Remove Saved Data"), enabled: ok && volumes.length > 0,
              reason: ok ? qsTr("No saved data that nothing uses") : noPodman, words: qsTr("volume delete"),
              submenu: volumes.map(x => ({ id: "removeVolume:" + x.i, label: qsTr("%1…").arg(x.vol.name) })) },
            { id: "forgetFolder", menu: "locker", label: qsTr("Forget a Folder"), enabled: BoxCommands.folders.length > 0,
              reason: qsTr("No folders chosen on Terminal Commands"), words: qsTr("terminal commands"),
              submenu: BoxCommands.folders.slice(0, 60).map((f, i) => ({ id: "forgetFolder:" + i, label: f.shown || f.path })) },

            { id: "machineStart", menu: "machine", label: qsTr("Start"), enabled: isVm && !vmRun && !v.starting && Machines.qemu,
              reason: !isVm ? openVm : !Machines.qemu ? qsTr("Get QEMU first") : v.starting ? qsTr("It’s starting") : qsTr("It’s running") },
            { id: "machineShutDown", menu: "machine", label: qsTr("Shut Down"), enabled: isVm && vmRun, reason: isVm ? qsTr("It isn’t running") : openVm,
              words: qsTr("power off stop") },
            { id: "machineWindow", menu: "machine", label: qsTr("Open Window"), enabled: isVm && vmRun, reason: isVm ? startFirst : openVm, words: qsTr("screen show") },
            { id: "machinePause", menu: "machine", label: v.paused ? qsTr("Carry On") : qsTr("Pause"), enabled: isVm && vmRun, reason: isVm ? startFirst : openVm,
              words: qsTr("resume suspend") },
            { id: "machineForceStop", menu: "machine", label: qsTr("Turn Off Now…"), enabled: isVm && vmRun, reason: isVm ? startFirst : openVm, words: qsTr("force stop kill") },
            { separator: true, menu: "machine" },
            { id: "machineFiles", menu: "machine", label: qsTr("Show Its Files"), enabled: isVm, reason: openVm, words: qsTr("folder disk") },
            { id: "machineNetwork", menu: "machine", label: v.network === "none" ? qsTr("Go Online") : qsTr("Go Offline"), enabled: isVm, reason: openVm,
              words: qsTr("network internet") },
            { id: "machineEject", menu: "machine", label: qsTr("Take the Disc Out"), enabled: isVm && !!v.disc, reason: isVm ? qsTr("No disc in it") : openVm,
              words: qsTr("eject iso") },
            { id: "machineRemove", menu: "machine", label: qsTr("Remove…"), enabled: isVm, reason: openVm, words: qsTr("delete virtual machine") },
            { separator: true, menu: "machine" },
            { id: "takeSnapshot", menu: "machine", label: qsTr("Take a Snapshot"), enabled: isVm, reason: openVm, words: qsTr("save state") },
            { id: "snapshotNowFirst", menu: "machine", label: qsTr("Take a Snapshot of Now First"), enabled: snapPicked,
              reason: isVm ? qsTr("Pick a snapshot first") : openVm },
            { id: "snapshotGoBack", menu: "machine", label: qsTr("Go Back to the Picked Snapshot"), enabled: snapPicked,
              reason: isVm ? qsTr("Pick a snapshot first") : openVm, words: qsTr("restore revert") },
            { id: "snapshotDelete", menu: "machine", label: qsTr("Delete the Picked Snapshot"), enabled: snapPicked,
              reason: isVm ? qsTr("Pick a snapshot first") : openVm },
            { separator: true, menu: "machine" },
            { id: "makeVm", menu: "machine", label: qsTr("Make a VM From a Disc Image"), enabled: Machines.discs.length > 0,
              reason: qsTr("No disc images in Downloads"), words: qsTr("iso"),
              submenu: Machines.discs.slice(0, 60).map((d, i) => ({ id: "makeVm:" + i, label: d.name || d.path })) },
            { id: "getQemu", menu: "machine", label: qsTr("Get QEMU"), enabled: !Machines.qemu, reason: qsTr("QEMU is here"), words: qsTr("download add-on") },

            { id: "checkNewerImages", menu: "tools", label: qsTr("Check for Newer Images"), enabled: ok, reason: noPodman, words: qsTr("update") },
            { id: "cleanUpImages", menu: "tools", label: qsTr("Clean Up Unused Images…"), enabled: ok && (Lockers.disk.unused || 0) > 0,
              reason: ok ? qsTr("No unused images") : noPodman, words: qsTr("remove space prune") },
            { separator: true, menu: "tools" },
            { id: "backUpNow", menu: "tools", label: qsTr("Back Up Now"), enabled: !Copies.busy && Copies.problem === "" && backUpList.length > 0,
              reason: Copies.busy ? qsTr("A backup is running") : Copies.problem !== "" ? Copies.problem : qsTr("Open Copies or a locker first"), words: qsTr("backup copy") },
            { id: "addToJob", menu: "tools", label: qsTr("Add to the Backup Job"), enabled: locker && !copyInfo.inJob,
              reason: locker ? qsTr("It’s in the job already") : qsTr("Open a locker first"), words: qsTr("backup every night jobs") },
            { id: "scheduleBackup", menu: "tools", label: Copies.job.id ? qsTr("Open the Backup Job in Jobs") : qsTr("Schedule Backups…"), words: qsTr("backup every night jobs") },
            { id: "putBack", menu: "tools", label: qsTr("Put Back…"), enabled: locker && copyKept && !Copies.busy && Copies.problem === "",
              reason: !locker ? qsTr("Open a locker first") : !copyKept ? qsTr("No copy kept yet") : Copies.busy ? qsTr("A backup is running") : Copies.problem,
              words: qsTr("restore backup") },
            { id: "stopBackup", menu: "tools", label: qsTr("Stop the Backup"), enabled: Copies.busy, reason: qsTr("No backup is running") },
            { id: "backupSettings", menu: "tools", label: qsTr("Backup Settings"), words: qsTr("control panel where") },
            { separator: true, menu: "tools" },
            { id: "openTerminalApp", menu: "tools", label: qsTr("Open Terminal"), words: qsTr("shell console") }
        ]
        // Under a sheet or a question the commands wait for it (Ctrl+N, Ctrl+F and F5 ran under them)
        return asking ? list.map(e => e.separator ? e : Object.assign({}, e, { enabled: false, reason: qsTr("Close the open sheet first") })) : list
    }
    function run(id) {
        const shown = pageLoader.item
        const name = selected
        const row = page === "item" || page === "box" ? Lockers.item(name) : {}
        const v = page === "vm" ? Machines.machine(name) : {}
        const p = page === "project" && shown && shown.project ? shown.project : null
        switch (id) {
        case "sidebar": sideOpen = narrow && !sideOpen; return
        case "newContainer": newContainer(""); return
        case "newBox": go("newBox"); return
        case "newVm": go("newVm"); return
        case "openProject": go("projects"); return
        case "find": if (narrow) sideOpen = true; Qt.callLater(sidebar.focusSearch); return
        case "findSoftware": if (shown && shown.findSoftware) shown.findSoftware(); return
        case "tabOverview": tab = "overview"; return
        case "tabLogs": tab = "logs"; return
        case "tabSnapshots": tab = "snapshots"; return
        case "tabCopies": tab = "copies"; return
        case "tabWalls": tab = "walls"; return
        case "tabCommands": tab = "overview"; return
        case "tabFolders": tab = "folders"; return
        case "followLog": if (shown && shown.logStream) shown.logStream.follow = !shown.logStream.follow; return
        case "refresh": Lockers.refresh(); return
        case "discsLookAgain": Machines.refreshDiscs(); return
        case "back": back(); return
        case "start": Lockers.start(name); return
        case "stop": Lockers.stop(name); return
        case "restart": Lockers.restart(name); return
        case "terminal": if (page === "box") boxTerminal(name); else containerTerminal(name); return
        case "diary": Boxes.openDiary(name); return
        case "openBoxHome": Qt.openUrlExternally("file://" + (row.boxHome || Boxes.homeOf(name))); return
        case "remove": askRemove(row); return
        case "projectStartStop":
            if (!p) return
            // A project's first start downloads its images
            if (p.running > 0) Lockers.projectStop(name)
            else if (p.total > 0) Lockers.projectUp(name)
            else whenDownloading(qsTr("the images for %1").arg(name), "", () => Lockers.projectUp(name))
            return
        case "projectUpdate":
            whenDownloading(qsTr("the newest images for %1").arg(name), "", () => { toast(qsTr("Getting newer images for %1…").arg(name)); Lockers.projectUpdate(name) })
            return
        case "projectFolder": if (p) Qt.openUrlExternally("file://" + p.dir); return
        case "projectForget": Lockers.forgetProject(name); gone("project", name); return
        case "machineStart": startVm(name); return
        case "machineShutDown": Machines.shutDown(name); return
        case "machineWindow": Machines.openWindow(name); return
        case "machinePause": if (v.paused) Machines.resume(name); else Machines.pause(name); return
        case "machineForceStop":
            ask(qsTr("Turn %1 off now?").arg(name), qsTr("Like pulling the plug: what wasn’t saved inside it is lost."), qsTr("Turn off"), () => Machines.forceStop(name))
            return
        case "machineFiles": Machines.openFolder(name); return
        case "machineNetwork": Machines.setNetwork(name, v.network === "none" ? "online" : "none"); toast(qsTr("From its next start.")); return
        case "machineEject": Machines.setDisc(name, ""); return
        case "machineRemove":
            ask(qsTr("Remove %1?").arg(name),
                qsTr("Its disk (%1), its snapshots and its virtual security chip go for good. Shared folders stay as they are.").arg(Machines.niceSize(v.diskUsed || 0)),
                qsTr("Remove"), () => { Machines.remove(name); gone("vm", name) })
            return
        case "takeSnapshot": if (shown && shown.takeSnapshot) shown.takeSnapshot(); return
        case "snapshotNowFirst": Machines.takeSnapshot(name, qsTr("Before going back")); return
        case "snapshotGoBack": if (shown && shown.picked) { Machines.goBack(name, shown.picked); shown.picked = "" } return
        case "snapshotDelete": if (shown && shown.picked) { Machines.deleteSnapshot(name, shown.picked); shown.picked = "" } return
        case "getQemu": {
            const a = Machines.addon || {}
            const size = a.downloadSize > 0 ? a.downloadSize : (Machines.hostArch === "aarch64" ? 21 : 25) * 1048576
            whenDownloading(qsTr("QEMU"), Machines.niceSize(size), () => Machines.getQemu())
            return
        }
        case "checkNewerImages": Lockers.checkForNewer(); toast(qsTr("Asking each image’s registry…")); return
        case "cleanUpImages":
            ask(qsTr("Remove the unused images?"),
                qsTr("Images no container or box uses are removed (%1). They can be downloaded again. Containers, boxes and saved data stay.").arg(Lockers.niceSize(Lockers.disk.unused || 0)),
                qsTr("Clean up"), () => Lockers.cleanUp())
            return
        case "backUpNow": Copies.backUpNow(page === "copies" && shown && shown.backUpList ? shown.backUpList() : [name]); return
        case "addToJob": Copies.addToJob(name); return
        case "scheduleBackup": Copies.openJob(); return
        case "putBack": {
            const kept = (Copies.locker(name).copies || []).filter(c => c.complete)
            askPutBack(name, pickedCopy && kept.some(c => c.id === pickedCopy.id) ? pickedCopy : kept[0])
            return
        }
        case "stopBackup": Copies.stop(); return
        case "backupSettings": Copies.openBackupSettings(); return
        case "openTerminalApp": Lockers.openTerminal(); return
        }
        const go_ = Object.keys(goIds).find(k => goIds[k] === id)
        if (go_) { go(go_); return }
        const colon = id.indexOf(":")
        const what = id.slice(0, colon), n = Number(id.slice(colon + 1))
        switch (what) {
        case "log": if (shown && shown.logStream) shown.logStream.level = id.slice(colon + 1); return
        case "show": if (shown && shown.showOnly) shown.showOnly(id.slice(colon + 1)); return
        case "browser": { const pt = (row.ports || [])[n]; if (pt) Qt.openUrlExternally("http://localhost:" + pt.host) } return
        case "newFromImage": { const im = Lockers.images.get(n); if (im && im.repo !== undefined) newContainer(im.registry + "/" + im.repo + ":" + im.tag) } return
        case "removeImage": { const im = Lockers.images.get(n); if (im && im.key) Lockers.removeImage(im.key) } return
        case "removeVolume": {
            const vol = Lockers.volumes.get(n)
            if (!vol || !vol.key || vol.usedBy !== 0) return
            ask(qsTr("Remove the saved data %1?").arg(vol.name), qsTr("What a container kept here is deleted for good (%1). This can’t be undone.").arg(vol.sizeText),
                qsTr("Remove for good"), () => Lockers.removeVolume(vol.key))
            return
        }
        case "forgetFolder": { const f = BoxCommands.folders[n]; if (f) BoxCommands.forgetFolder(f.path) } return
        case "makeVm": {
            const d = Machines.discs[n]
            if (d) newVmFrom(d.kind === "windows" ? "windows" : d.kind === "zirah" ? "zirah" : "disc", d.path)
            return
        }
        }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequences: ["F5", "Ctrl+R"]; onActivated: commands.run("refresh") }
    Shortcut { sequence: "Ctrl+N"; onActivated: commands.run("newContainer") }
    Shortcut { sequence: "Ctrl+F"; onActivated: commands.run("find") }
    readonly property bool asking: menu.visible || putBackSheet.visible || whoSheet.visible || confirmDialog.visible
    Shortcut { sequences: ["Alt+Left", "Back"]; enabled: win.canGoBack && !win.asking; onActivated: win.run("back") }

    Item {
        id: frame
        anchors.fill: parent
        focus: true
        readonly property real gap: win.t.panelGap
        // (not on a New form: an Esc meant for a field or a list threw away what was filled in;
        // its Cancel button and Back still leave it)
        Keys.onEscapePressed: if (win.section !== win.page && !["newContainer", "newBox", "newVm"].includes(win.page)) win.run("back")
        // The mouse's back button, anywhere in the window
        TapHandler {
            acceptedButtons: Qt.BackButton
            enabled: win.canGoBack && !win.asking
            onTapped: win.run("back")
        }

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
                id: sidebar
                anchors.fill: parent
                current: win.section
                onPicked: (p) => { win.sideOpen = false; win.run(win.goIds[p]) }
                onSearched: (text) => { win.filter = text; if (!["all", "containers", "boxes"].includes(win.page)) win.go("all") }
            }
        }

        SideShade { panel: sidePanel; shown: win.narrow && win.sideOpen; onDismissed: win.sideOpen = false }

        Panel {
            id: contentPanel
            anchors.left: win.narrow ? parent.left : sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height

            // Podman missing, or not answering
            Column {
                anchors.centerIn: parent
                width: Math.min(460, parent.width - 60)
                spacing: 10
                visible: Lockers.status !== "ok" && !win.vmPage
                PathIcon { anchors.horizontalCenter: parent.horizontalCenter; path: Look.icons.cube; size: 44; color: Theme.c.muted; lineWidth: 1.6 }
                Text {
                    width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: Lockers.status === "starting" ? qsTr("Asking Podman what is here…") : Lockers.statusText
                    color: Theme.c.text; font.family: win.t.font; font.pixelSize: Theme.fs(14)
                }
            }

            Loader {
                id: pageLoader
                anchors.fill: parent
                visible: Lockers.status === "ok" || win.vmPage
                active: Lockers.status === "ok" || win.vmPage
                sourceComponent: (win.noInstalls && ["newContainer", "newBox", "newVm"].includes(win.page)) || (win.noBoxes && win.page === "newBox") ? lentComp : ({
                    all: listPage, containers: listPage, boxes: listPage, images: imagesPage, data: dataPage, projects: projectsPage,
                    project: projectsPage, item: detailPage, box: boxPage, newContainer: newContainerPage, newBox: newBoxPage,
                    vms: vmsComp, vm: vmComp, newVm: newVmComp, discs: discsComp, copies: copiesComp,
                    commands: commandsComp
                })[win.page] || listPage
            }
            Component { id: listPage; AllPage { kind: win.page; filter: win.filter } }
            Component { id: imagesPage; ImagesPage {} }
            Component { id: dataPage; DataPage {} }
            Component { id: projectsPage; ProjectsPage { name: win.page === "project" ? win.selected : "" } }
            Component { id: detailPage; DetailPage { name: win.selected } }
            Component { id: boxPage; BoxPage { name: win.selected } }
            Component { id: newContainerPage; NewContainer { image: win.startImage } }
            Component { id: newBoxPage; NewBox {} }
            Component { id: vmsComp; VmsPage { filter: win.filter } }
            Component { id: vmComp; VmPage { name: win.selected } }
            Component { id: newVmComp; NewVm { startSource: win.newVmSource; startDisc: win.newVmDisc } }
            Component { id: discsComp; DiscsPage {} }
            Component { id: copiesComp; CopiesPage {} }
            Component { id: commandsComp; CommandsPage {} }
            Component { id: lentComp; LentPage { kind: win.page; boxesOnly: !win.noInstalls } }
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

        ContextMenu { id: menu; z: 70 }
        PutBackSheet { id: putBackSheet; confirm: confirmDialog }
        WhoAnswers { id: whoSheet }
        ConfirmDialog { id: confirmDialog; z: 90 }
    }

    // For pages: the window's menu and question
    function popMenu(item, entries, handler) {
        const p = item.mapToItem(frame, 0, item.height + 4)
        menuHandler = handler
        menu.openAt(Math.min(p.x, frame.width - menu.menuWidth - 10), p.y, entries)
    }
    property var menuHandler: null
    Connections { target: menu; function onChosen(id) { if (win.menuHandler) win.menuHandler(id) } }
    function ask(title, body, action, accept, options) { confirmDialog.ask(title, body, action, accept, options) }
    // On a metered network (the security service's word) a download asks first
    function whenDownloading(what, size, go) {
        const m = Lockers.metered()
        if (!m.ask) { go(); return }
        const shown = what.replace(/^docker\.io\/(library\/)?/, "")
        ask(qsTr("%1 is metered").arg(m.name),
            size !== "" ? qsTr("Download %1 (%2) anyway?").arg(shown).arg(size) : qsTr("Download %1 anyway?").arg(shown),
            qsTr("Download"), go, { danger: false, cancel: qsTr("Not now") })
    }

    // A shell inside one opens in Zirah Terminal, in a window of its own
    function boxTerminal(name) {
        Lockers.openTerminal(Boxes.terminalCommand(name), qsTr("sudo here works inside the box only"))
    }
    function containerTerminal(name) {
        Lockers.openTerminal(["podman", "exec", "-it", "--detach-keys=", name, "sh", "-c", "if command -v bash >/dev/null 2>&1; then exec bash; else exec sh; fi"],
                             qsTr("“root” here is root only inside %1, never on Zirah").arg(name))
    }

    // A container's or box's menu (the "…" button in lists): the window's
    // commands (same ids), for that row
    function itemMenu(button, row) {
        const running = row.running
        const entries = row.kind === "box"
            ? [{ id: "tabOverview", label: qsTr("Open") }, { id: "terminal", label: qsTr("Terminal in it") }, { id: "diary", label: qsTr("Diary") },
               { separator: true }, { id: running ? "stop" : "start", label: running ? qsTr("Stop") : qsTr("Start") },
               { id: "remove", label: qsTr("Remove box…"), danger: true }]
            : [{ id: "tabOverview", label: qsTr("Overview") }, { id: "tabLogs", label: qsTr("Logs") }, { id: "tabWalls", label: qsTr("What it can reach") },
               { id: "terminal", label: qsTr("Terminal"), enabled: running },
               { separator: true }, { id: running ? "stop" : "start", label: running ? qsTr("Stop") : qsTr("Start") },
               { id: "restart", label: qsTr("Restart"), enabled: running },
               { id: "remove", label: qsTr("Remove…"), danger: true }]
        popMenu(button, entries, (id) => {
            if (id === "tabOverview") win.open(row.name)
            else if (id === "tabLogs") { win.go("item", row.name); win.tab = "logs" }
            else if (id === "tabWalls") { win.go("item", row.name); win.tab = "walls" }
            else if (id === "terminal") { if (row.kind === "box") win.boxTerminal(row.name); else win.containerTerminal(row.name) }
            else if (id === "diary") Boxes.openDiary(row.name)
            else if (id === "start") Lockers.start(row.name)
            else if (id === "stop") Lockers.stop(row.name)
            else if (id === "restart") Lockers.restart(row.name)
            else if (id === "remove") win.askRemove(row)
        })
    }
    // A virtual machine's "More" menu (its page): the window's Machine commands
    function vmMenu(button, v) {
        popMenu(button, [
            { id: "machineWindow", label: qsTr("Open window"), enabled: !!v.running },
            { id: "tabSnapshots", label: qsTr("Snapshots") },
            { id: "machineFiles", label: qsTr("Show its files") },
            { separator: true },
            { id: "machinePause", label: v.paused ? qsTr("Carry on") : qsTr("Pause"), enabled: !!v.running },
            { id: "machineForceStop", label: qsTr("Turn off now…"), enabled: !!v.running },
            { id: "machineRemove", label: qsTr("Remove…"), danger: true }
        ], (id) => win.run(id))
    }
    function askRemove(row) {
        if (row.kind === "box") {
            ask(qsTr("Remove the box %1?").arg(row.name),
                qsTr("The box and the software in it go. Its apps leave search and the dock. Its home folder (Linux files › %1) stays unless you remove it too.").arg(row.name),
                qsTr("Remove box"), () => { Boxes.removeBox(row.name, false); win.gone("box", row.name) },
                { alt: qsTr("Remove with its home"), onAlt: () => { Boxes.removeBox(row.name, true); win.gone("box", row.name) } })
            return
        }
        ask(qsTr("Remove %1?").arg(row.name),
            row.project !== "" ? qsTr("It is part of the project %1; starting the project again makes it again. Saved data (volumes) stays.").arg(row.project)
                               : qsTr("The container and anything it changed inside itself go. Folders it used and saved data (volumes) stay."),
            qsTr("Remove"), () => { Lockers.remove(row.name); win.gone("item", row.name) })
    }
}
