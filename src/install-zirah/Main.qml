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
    minimumWidth: 960; minimumHeight: 680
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
    property string step: Setup.stickMode ? "where" : "before"   // before, where, secureboot, installing, done, restart, repair, copy, smaller
    property string mode: "erase"          // erase: the whole disk; beside: beside Windows
    property string diskPath: ""
    property real zirahBytes: 0
    readonly property int stepNumber: ({ before: 1, where: 2, secureboot: 3, installing: 4, done: 5, restart: 5, repair: 0, copy: 0, smaller: 0 })[step] ?? 1
    // From the stick's first-start screen: Where first, then Before you start
    readonly property bool stickMode: Setup.stickMode
    readonly property bool stickInstall: stickMode && ["repair", "copy", "smaller"].indexOf(step) < 0
    function forward(from) {
        if (stickMode) step = ({ where: "before", before: "secureboot" })[from] ?? step
        else step = ({ before: "where", where: "secureboot" })[from] ?? step
    }
    function backward(from) {
        if (stickMode && from === "where") { Setup.leave(10); return }   // Welcome's language step
        if (stickMode) step = ({ before: "where", secureboot: "before" })[from] ?? step
        else step = ({ where: "before", secureboot: "where" })[from] ?? step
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
        if (!disk || !disk.canInstallBeside) mode = "erase"
        zirahBytes = defaultShare(disk)
    }
    onCandidatesChanged: if ((!disk || !disk.canInstall) && candidates.length > 0) choose(candidates[0].path)

    function canGoTo(s) {
        if (Setup.running || Setup.finished) return s === step
        const order = stickMode ? { where: 1, before: 2, secureboot: 3 } : { before: 1, where: 2, secureboot: 3 }
        if (s === "repair") return !stickMode || step === "repair"
        if (s === "copy" || s === "smaller") return step === "repair" || step === s
        if (step === "repair" || step === "copy" || step === "smaller") return s === "before"
        return order[s] !== undefined && order[s] <= (order[step] ?? 4)
    }
    function go(s) { if (canGoTo(s) || s === step) step = s }
    function startInstall() {
        if (!disk || Setup.facts.sealed === false) return
        step = "installing"
        // Beside Windows, Zirah's own 1 GB start-up part comes on top when Windows' is too small
        const bootPart = disk.windows && disk.windows.espFree < 300e6 ? 1e9 : 0
        Setup.install(disk.path, mode, mode === "beside" ? zirahBytes + bootPart : 0)
    }
    function startRepair(path) {
        diskPath = path
        step = "installing"
        Setup.repair(path)
    }

    Component.onCompleted: {
        // --step for pictures; a suffix (-sboff, -trusted, -nosb) picks a Secure Boot case
        const s = Setup.startStep.replace(/-(sboff|trusted|nosb|beta)$/, "")
        if (s === "whole" || s === "where") { step = "where"; mode = "erase" }
        else if (s === "beside") { step = "where"; mode = "beside" }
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

    Shortcut { sequence: "Ctrl+W"; enabled: !win.stickMode; onActivated: win.close() }

    readonly property var pages: ({ before: "BeforePage.qml", where: "WherePage.qml", secureboot: "SecureBootPage.qml",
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
            readonly property var c: Setup.carry || ({})
            readonly property bool done: win.step === "restart"
            at: done ? 4 : 3
            reached: done ? 5 : 3
            subs: [qsTr("Install on this computer"),
                   c.languageLabel ? [c.languageLabel.replace(/ \(.*\)$/, ""), (c.keyboard || "us").toUpperCase()].join(" · ") : "",
                   done && win.disk ? (win.mode === "beside" ? qsTr("Beside Windows · %1").arg(Setup.gb(win.zirahBytes)) : qsTr("The whole disk · %1").arg(Setup.gb(win.disk.size)))
                        : qsTr("Where · Before you start · Copying"),
                   ""]
            canOpen: (n) => n <= 2 && !Setup.running && !Setup.finished
            onOpened: (n) => Setup.leave(n === 2 ? 10 : 11)
            footDone: done
            footTitle: done && win.disk ? qsTr("Zirah is on %1").arg(win.disk.model) : qsTr("From the USB stick")
            footSub: done ? [qsTr("Zirah %1").arg(Setup.version || Setup.facts.version || ""), win.mode === "beside" ? qsTr("beside Windows") : qsTr("the whole disk")].join(" · ")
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
