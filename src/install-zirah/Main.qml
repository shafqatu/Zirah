import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.InstallZirah

// Install Zirah: the steps down the side (Before you start, Where, Secure
// Boot, Installing, Done, and Repair), the step itself beside them, as the
// design board "Installer" draws it. The window as USB Maker draws it: the
// theme's backdrop with the sidebar and the page floating on it as panels.
// Wayfire adds the theme's outline, shadow and resize margin around it.
// Run by Welcome on the install stick (--stick), it is that first-start
// screen's step 3: full screen, Welcome's frame (FirstStartFrame) and its four
// stick steps (StickSteps), Where first, and step 4 (RestartPage) in place of Done.
Window {
    id: win
    width: 1068; height: 742
    minimumWidth: 960; minimumHeight: 540
    visible: true
    visibility: Setup.stickMode && !Setup.demo ? Window.FullScreen : Window.AutomaticVisibility
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: Setup.stickMode ? qsTr("Zirah") : qsTr("Install Zirah")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    // The wallpaper: on the Basic level the window's backdrop shows a softened copy (WindowBackdrop)
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v         // the theme's own drawing: no picture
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

    // ---- where we are ----------------------------------------------------------
    // before, where, room, parts, check (Choose my own), secureboot, installing, done, restart, repair, copy, smaller
    property string step: Setup.stickMode ? "where" : "before"
    property string mode: "erase"          // erase: the whole disk; beside: beside Windows; own: Choose my own
    property string diskPath: ""
    property real zirahBytes: 0
    // The swap part (0.9.6): what the person chose on Where's summary, or -1 for Zirah's choice
    property real swapAsked: -1
    // Zirah's choice there (install-helper's swapChoice): as big as the memory,
    // at most a quarter of the disk and what leaves Your files its least
    // (30 GB); none under 1 GB. Beside Windows it counts Zirah's own start-up
    // part, whether or not it's needed (the helper's may be a little more).
    readonly property real swapAuto: {
        if (!disk || ownMode) return 0
        const mib = 1048576, gib = 1073741824
        const room = mode === "beside" ? zirahBytes + (disk.windows && disk.windows.espFree < 300e6 ? 1e9 : 0) : disk.size
        const need = gib + 2 * (4 * gib + 64 * mib + mib) + (disk.filesMinBytes || 30e9) + 16 * mib + 8 * mib
        const s = Math.min(Setup.facts.memoryBytes || 0, Math.floor(disk.size / 4), Math.floor(Math.max(0, room - need) / mib) * mib)
        return s < 1e9 ? 0 : s
    }
    readonly property real swapBytes: swapAsked < 0 ? swapAuto : Math.min(swapAsked, swapAuto)
    onModeChanged: swapAsked = -1
    readonly property int stepNumber: ({ before: 1, where: 2, room: 2, parts: 2, check: 2, secureboot: 3, installing: 4, done: 5, restart: 5,
                                         repair: 0, copy: 0, smaller: 0 })[step] ?? 1
    // Choose my own: what was chosen for each part, Your files and the places
    readonly property OwnPlan own: OwnPlan { disk: win.disk }
    readonly property bool ownMode: mode === "own"
    // From the stick's first-start screen: Where first, then Before you start
    readonly property bool stickMode: Setup.stickMode
    readonly property bool stickInstall: stickMode && ["repair", "copy", "smaller"].indexOf(step) < 0
    // Where, then (Choose my own) the room, Zirah's parts and the check
    function forward(from) {
        if (from === "where" && ownMode) { step = "room"; return }
        if (from === "room" || from === "parts") { step = from === "room" ? "parts" : "check"; return }
        if (stickMode) step = ({ where: "before", check: "before", before: "secureboot" })[from] ?? step
        else step = ({ before: "where", where: "secureboot", check: "secureboot" })[from] ?? step
    }
    function backward(from) {
        if (stickMode && from === "where") { Setup.leave(10); return }   // Welcome's language step
        if (from === "room" || from === "parts" || from === "check") { step = ({ room: "where", parts: "room", check: "parts" })[from]; return }
        if (stickMode) step = ({ before: ownMode ? "check" : "where", secureboot: "before" })[from] ?? step
        else step = ({ where: "before", secureboot: ownMode ? "check" : "where" })[from] ?? step
    }
    // A step's eyebrow: "STEP 2 OF 5", or on the stick "INSTALL ZIRAH · WHERE"
    function eyebrow(n, name) {
        return stickMode ? qsTr("INSTALL ZIRAH · %1").arg(name.toUpperCase()) : qsTr("STEP %1 OF %2").arg(n).arg(5)
    }
    // The disks Zirah could go on (not the stick, big enough), the chosen one, the stick
    readonly property var candidates: (Setup.disks || []).filter(d => !d.isBootDisk && d.canInstall)
    readonly property var disk: {
        for (const d of (Setup.disks || [])) if (d.path === diskPath) return d
        return null
    }
    readonly property var stick: {
        for (const d of (Setup.disks || [])) if (d.isBootDisk && d.removable) return d
        for (const d of (Setup.disks || [])) if (d.isBootDisk) return d
        return null
    }
    // How much Zirah gets beside Windows by default: half of what Windows can spare
    function defaultShare(d) {
        if (!d || !d.besideMaxBytes) return 0
        const min = d.minBytes || 40e9
        return Math.max(min, Math.min(d.besideMaxBytes, Math.round(d.size / 2 / 1e9) * 1e9 - 6e9))
    }
    function choose(path) {
        diskPath = path
        swapAsked = -1
        if (!disk || (mode === "beside" && !disk.canInstallBeside) || (mode === "own" && disk.canInstallOwn === false)) mode = "erase"
        zirahBytes = defaultShare(disk)
    }
    onCandidatesChanged: if ((!disk || !disk.canInstall) && candidates.length > 0) choose(candidates[0].path)

    function canGoTo(s) {
        if (Setup.running || Setup.finished) return s === step
        const order = stickMode ? { where: 1, room: 1.1, parts: 1.2, check: 1.3, before: 2, secureboot: 3 }
                                : { before: 1, where: 2, room: 2.1, parts: 2.2, check: 2.3, secureboot: 3 }
        if (s === "repair") return !stickMode || step === "repair"
        if (s === "copy" || s === "smaller") return step === "repair" || step === s
        if (step === "repair" || step === "copy" || step === "smaller") return s === "before"
        return order[s] !== undefined && order[s] <= (order[step] ?? 4)
    }
    function go(s) { if (canGoTo(s) || s === step) step = s }
    function startInstall() {
        if (!disk || Setup.facts.sealed === false) return
        step = "installing"
        if (ownMode) { Setup.installOwn(disk.path, own.lines()); return }
        // Beside Windows, Zirah's own 1 GB start-up part comes on top when Windows' is too small
        const bootPart = disk.windows && disk.windows.espFree < 300e6 ? 1e9 : 0
        Setup.install(disk.path, mode, mode === "beside" ? zirahBytes + bootPart : 0, swapAsked < 0 ? -1 : Math.floor(swapBytes / 1e9) * 1e9)
    }
    function startRepair(path) {
        diskPath = path
        step = "installing"
        Setup.repair(path)
    }

    Component.onCompleted: {
        // --step for pictures; a suffix (-sboff, -trusted, -nosb) picks a Secure Boot case,
        // -rst and -rstonly an SSD that Intel RST hides
        const s = Setup.startStep.replace(/-(sboff|trusted|nosb|beta|rst|rstonly)$/, "")
        if (s === "whole" || s === "where") { step = "where"; mode = "erase" }
        else if (s === "beside") { step = "where"; mode = "beside" }
        // Choose my own, as the board draws it: Ubuntu removed, Your files 380 GB, one shared place
        else if (["own", "room", "parts", "check", "cant"].indexOf(s.replace(/-.*$/, "")) >= 0) {
            const at = s.replace(/-.*$/, "")
            if (!diskPath && candidates.length > 0) choose(candidates[0].path)
            mode = "own"
            step = at === "own" ? "where" : at === "cant" ? "room" : at
            if (at !== "own" && at !== "cant" && own.parts.length > 4) {
                own.choose(own.parts[4], "remove")
                own.places = [{ kind: "shared", name: qsTr("Shared"), bytes: 100e9 }]
                if (s.indexOf("-keep") >= 0) own.choose(own.parts[4], "keep")
                if (s.indexOf("-xfs") >= 0) own.format = "xfs"
                if (s.indexOf("-all") < 0) { own.ownSize = true; own.filesBytes = 380e9 }
                if (s.indexOf("-ticked") >= 0) own.ticked = true
            }
        }
        else if (s === "copy" || s === "copying" || s === "copied") step = "copy"
        else if (s === "smaller") { step = "smaller"; if (Setup.demo) Setup.filesRoom("", "") }
        else if (["before", "secureboot", "installing", "done", "repair"].indexOf(s) >= 0) step = s
        else if (s === "restart") step = stickMode ? "restart" : "done"
    }
    Connections {
        target: Setup
        function onRunChanged() {
            if (Setup.finished && !Setup.running && win.step === "installing" && !Setup.demo)
                win.step = win.stickMode && Setup.runKind === "install" ? "restart" : "done"
            // Closed while installing: back once it's done
            if (!Setup.running && !win.visible && Setup.runKind !== "") win.show()
        }
    }
    // Installing goes on when the window closes: it hides until the end
    onClosing: (close) => {
        if (stickMode) { close.accepted = false; return }   // it's the screen: Back, or the power menu
        if (Setup.running) {
            close.accepted = false
            win.hide()
        }
    }

    // The steps, in the menu button's card and the top bar's menus, and Ctrl+W: only as an app
    // (on the stick it's the whole screen, with no top bar, no menu button and nothing to close)
    Loader {
        id: commandsLoader
        active: !win.stickMode
        sourceComponent: Component {
            CommandList {
                id: commands
                window: win
                appName: qsTr("Install Zirah")
                helpAbout: "app:org.zirah.InstallZirah"
                closeKey: "Ctrl+W"
                menus: [commands.stdMenu("go")]
                entries: () => {
                    const at = (s, label, words, also) => ({ id: s, menu: "go", label: label, words: words,
                                                             checked: win.step === s || (also || []).indexOf(win.step) >= 0,
                                                             enabled: win.canGoTo(s),
                                                             reason: Setup.running ? qsTr("Wait until Zirah is installed") : qsTr("Not yet: one step after another") })
                    return [at("before", qsTr("Before You Start"), qsTr("checks start")),
                            at("where", qsTr("Where"), qsTr("disk whole beside windows own parts"), ["room", "parts", "check"]),
                            at("secureboot", qsTr("Secure Boot"), qsTr("code key mok")),
                            { menu: "go", separator: true },
                            at("repair", qsTr("Repair"), qsTr("won’t start fix copy smaller"), ["copy", "smaller"])]
                }
                onTriggered: (id) => win.go(id)
                Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }   // (Window › Close Window: closeKey)
            }
        }
    }

    readonly property var pages: ({ before: "BeforePage.qml", where: "WherePage.qml", room: "OwnRoomPage.qml", parts: "OwnPartsPage.qml",
                                    check: "OwnCheckPage.qml", secureboot: "SecureBootPage.qml",
                                    installing: "InstallingPage.qml", done: "DonePage.qml", restart: "RestartPage.qml",
                                    repair: "RepairPage.qml", copy: "CopyPage.qml", smaller: "ShrinkPage.qml" })

    // ---- on the stick's first-start screen (--stick) ----------------------------
    FirstStartFrame {
        visible: win.stickMode
        fullScreen: !Setup.demo || win.width > 1068
        title: win.title
        powerEnabled: !Setup.running
        onRestartAsked: Setup.restart()
        onPowerOffAsked: Setup.powerOff()
        sideBar: win.stickInstall ? stickSide : plainSide
        Loader {
            active: win.stickMode
            x: 24; y: 20
            width: parent.width - 48; height: parent.height - 36
            source: win.pages[win.step] ?? "WherePage.qml"
            onLoaded: item.host = win
        }
    }
    Component { id: plainSide; Sidebar { host: win } }
    Component {
        id: stickSide
        StickSteps {
            medium: Setup.medium
            readonly property var c: Setup.carry || ({})
            readonly property bool done: win.step === "restart"
            at: done ? 4 : 3
            reached: done ? 5 : 3
            subs: [qsTr("Install on this computer"),
                   c.languageLabel ? [c.languageLabel.replace(/ \(.*\)$/, ""), (c.keyboard || "us").toUpperCase()].join(" · ") : "",
                   done && win.disk ? (win.mode === "beside" ? qsTr("Beside Windows · %1").arg(Setup.gb(win.zirahBytes))
                                       : win.ownMode ? qsTr("Your own parts · %1").arg(Setup.gb(win.own.room.size))
                                       : qsTr("The whole disk · %1").arg(Setup.gb(win.disk.size)))
                        : qsTr("Where · Before you start · Copying"),
                   ""]
            canOpen: (n) => n <= 2 && !Setup.running && !Setup.finished
            onOpened: (n) => Setup.leave(n === 2 ? 10 : 11)
            footDone: done
            footTitle: done && win.disk ? qsTr("Zirah is on %1").arg(win.disk.model) : Setup.medium === "disc" ? qsTr("From the DVD") : qsTr("From the USB stick")
            footSub: done ? [qsTr("Zirah %1").arg(Setup.version || Setup.facts.version || ""),
                             win.mode === "beside" ? qsTr("beside Windows") : win.ownMode ? qsTr("your own parts") : qsTr("the whole disk")].join(" · ")
                          : [Setup.facts.version ? qsTr("Zirah %1").arg(Setup.facts.version) : "", Setup.running ? qsTr("installing") : qsTr("nothing changed yet")].filter(s => s !== "").join(" · ")
        }
    }

    // ---- window ----------------------------------------------------------------
    Item {
        id: frame
        anchors.fill: parent
        visible: !win.stickMode

        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        readonly property real gap: win.t.panelGap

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
            commands: commandsLoader.item as CommandList
        }
        readonly property real topY: titleBar.height + (win.t.titleClear ? 0 : gap)

        Panel {
            id: sidePanel
            kind: "side"
            x: frame.gap; y: frame.topY
            width: 236; height: parent.height - frame.topY - frame.gap
            Sidebar { anchors.fill: parent; host: win }
        }

        Panel {
            id: pagePanel
            x: sidePanel.x + sidePanel.width + frame.gap; y: frame.topY
            width: parent.width - x - frame.gap; height: parent.height - frame.topY - frame.gap
            Loader {
                id: page
                active: !win.stickMode
                x: 24; y: 20
                width: parent.width - 48; height: parent.height - 36
                source: win.pages[win.step] ?? "BeforePage.qml"
                onLoaded: item.host = win
            }
        }

        // Outline for the rounded themes (the compositor draws the classic ones)
        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }
    }

}
