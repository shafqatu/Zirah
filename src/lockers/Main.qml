import QtQuick
import QtQuick.Window
import Ferrix.Ui
import Ferrix.App
import Ferrix.Lockers
import "trail.js" as Trail

// Lockers, as on the design's board: the sidebar (what is here: containers,
// Linux boxes, virtual machines, projects; what is stored) and the page on
// the right.
// The window as USB Maker draws it: the theme's backdrop with the sidebar and
// the page floating on it as panels.
Window {
    id: win
    width: 1240; height: 780
    minimumWidth: 980; minimumHeight: 620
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

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequences: ["F5", "Ctrl+R"]; onActivated: Lockers.refresh() }
    Shortcut { sequence: "Ctrl+N"; onActivated: win.newContainer("") }
    Shortcut { sequence: "Ctrl+F"; onActivated: sidebar.focusSearch() }
    readonly property bool asking: menu.visible || putBackSheet.visible || whoSheet.visible || confirmDialog.visible
    Shortcut { sequences: ["Alt+Left", "Back"]; enabled: win.canGoBack && !win.asking; onActivated: win.back() }

    Item {
        id: frame
        anchors.fill: parent
        focus: true
        readonly property real gap: win.t.panelGap
        Keys.onEscapePressed: if (win.section !== win.page) win.back()
        // The mouse's back button, anywhere in the window
        TapHandler {
            acceptedButtons: Qt.BackButton
            enabled: win.canGoBack && !win.asking
            onTapped: win.back()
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
        }

        Panel {
            id: sidePanel
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 236
            height: frame.height - y - frame.gap
            Sidebar {
                id: sidebar
                anchors.fill: parent
                current: win.section
                onPicked: (p) => win.go(p)
                onSearched: (text) => { win.filter = text; if (!["all", "containers", "boxes"].includes(win.page)) win.go("all") }
            }
        }

        Panel {
            id: contentPanel
            anchors.left: sidePanel.right; anchors.leftMargin: frame.gap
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
                sourceComponent: ({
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

    // A shell inside one opens in Ferrix Terminal, in a window of its own
    function boxTerminal(name) {
        Lockers.openTerminal(Boxes.terminalCommand(name), qsTr("sudo here works inside the box only"))
    }
    function containerTerminal(name) {
        Lockers.openTerminal(["podman", "exec", "-it", "--detach-keys=", name, "sh", "-c", "if command -v bash >/dev/null 2>&1; then exec bash; else exec sh; fi"],
                             qsTr("“root” here is root only inside %1, never on Ferrix").arg(name))
    }

    // A container's or box's menu (the "…" button in lists)
    function itemMenu(button, row) {
        const running = row.running
        const entries = row.kind === "box"
            ? [{ id: "open", label: qsTr("Open") }, { id: "terminal", label: qsTr("Terminal in it") },
               { separator: true }, { id: running ? "stop" : "start", label: running ? qsTr("Stop") : qsTr("Start") },
               { id: "remove", label: qsTr("Remove box…"), danger: true }]
            : [{ id: "open", label: qsTr("Overview") }, { id: "logs", label: qsTr("Logs and terminal") }, { id: "walls", label: qsTr("What it can reach") },
               { separator: true }, { id: running ? "stop" : "start", label: running ? qsTr("Stop") : qsTr("Start") },
               { id: "restart", label: qsTr("Restart"), enabled: running },
               { id: "remove", label: qsTr("Remove…"), danger: true }]
        popMenu(button, entries, (id) => {
            if (id === "open") win.open(row.name)
            else if (id === "logs") { win.go("item", row.name); win.tab = "logs" }
            else if (id === "walls") { win.go("item", row.name); win.tab = "walls" }
            else if (id === "terminal") win.boxTerminal(row.name)
            else if (id === "start") Lockers.start(row.name)
            else if (id === "stop") Lockers.stop(row.name)
            else if (id === "restart") Lockers.restart(row.name)
            else if (id === "remove") win.askRemove(row)
        })
    }
    // A virtual machine's menu
    function vmMenu(button, v) {
        popMenu(button, [
            { id: "window", label: qsTr("Open window"), enabled: !!v.running },
            { id: "snapshots", label: qsTr("Snapshots") },
            { id: "folder", label: qsTr("Show its files") },
            { separator: true },
            { id: "pause", label: v.paused ? qsTr("Carry on") : qsTr("Pause"), enabled: !!v.running },
            { id: "force", label: qsTr("Turn off now…"), enabled: !!v.running },
            { id: "remove", label: qsTr("Remove…"), danger: true }
        ], (id) => {
            if (id === "window") Machines.openWindow(v.name)
            else if (id === "snapshots") { win.go("vm", v.name); win.tab = "snapshots" }
            else if (id === "folder") Machines.openFolder(v.name)
            else if (id === "pause") v.paused ? Machines.resume(v.name) : Machines.pause(v.name)
            else if (id === "force") ask(qsTr("Turn %1 off now?").arg(v.name), qsTr("Like pulling the plug: what wasn’t saved inside it is lost."), qsTr("Turn off"), () => Machines.forceStop(v.name))
            else if (id === "remove") ask(qsTr("Remove %1?").arg(v.name),
                                          qsTr("Its disk (%1), its snapshots and its virtual security chip go for good. Shared folders stay as they are.").arg(Machines.niceSize(v.diskUsed || 0)),
                                          qsTr("Remove"), () => { Machines.remove(v.name); win.gone("vm", v.name) })
        })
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
