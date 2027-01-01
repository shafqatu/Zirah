import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Installer

// The window a software package opens in: the package (the app beside
// Applications), the question, the progress, and the note when it's done.
// It is as tall as its step; the theme follows the desktop's. The window as
// USB Maker draws it: the theme's backdrop with the step floating on it as a
// panel.
Window {
    id: win
    readonly property var info: Installer.info
    readonly property string appName: info.name || qsTr("Software package")
    readonly property string step: Installer.state
    // A Windows program has its own card (its choices are on it)
    readonly property bool windows: info.kind === "windows"
    // Lent to a child, or without new apps (src/lend): the package's steps say why instead
    // Lent (src/lend): a child, or without new apps; or any borrower and a package Zirah can't check
    readonly property bool lentOff: Installer.lentOff !== "" && ["package", "store", "ask"].includes(step)
    // As tall as the step it shows, and not resizable
    readonly property int contentHeight: Math.ceil(stepPanel.y + stepHeight + t.panelGap)
    readonly property real stepHeight: lentOff ? lentView.implicitHeight
                                     : step === "package" ? (windows ? windowsView.implicitHeight : packageView.implicitHeight)
                                     : step === "store" ? storeView.implicitHeight
                                     : step === "ask" ? askView.implicitHeight
                                     : step === "printbox" ? printBoxView.implicitHeight
                                     : step === "cant" ? cantView.implicitHeight
                                     : step === "virus" || step === "away" ? virusView.implicitHeight
                                     : step === "locked" ? lockedView.implicitHeight
                                     : step === "part" ? partView.implicitHeight
                                     : step === "busy" ? busyView.implicitHeight : doneView.implicitHeight
    width: 540
    height: contentHeight
    minimumWidth: 540; maximumWidth: 540
    minimumHeight: contentHeight; maximumHeight: contentHeight
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: step === "part" ? qsTr("A part of Windows")
         : step === "package" || step === "store" || step === "cant" || step === "locked" || step === "virus" || step === "away" ? appName
         : step === "busy" ? (Installer.windowsAction === "once" ? qsTr("Opening %1").arg(appName)
                              : Installer.windowsAction === "keep" ? qsTr("Adding %1").arg(appName) : qsTr("Installing %1").arg(appName))
         : qsTr("Install %1").arg(appName)

    // The desktop's look, live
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
    readonly property var c: Theme.c
    readonly property real radius: t.appRadius

    // Closing while it installs hides the window: Zirah carries on and says when it's ready
    onClosing: (close) => {
        // A part of Windows' card: Not now (or Stop), and the program doesn't start
        if (step === "part") { close.accepted = false; Installer.closePart(); return }
        if (step === "busy") {
            close.accepted = false
            if (!Installer.waitingForPassword) { Installer.carryOnHidden(); win.visible = false }
        }
    }
    Connections {
        target: Installer
        function onRaiseRequested() { win.visible = true; win.raise(); win.requestActivate() }
    }

    // ---- commands: the step's buttons, in the menu button's card and the top bar's menus ----
    function run(id) {
        if (id.startsWith("windows:")) { Installer.runWindows(id.slice(8)); return }
        switch (id) {
        // (a single-file app kept in Apps: its own window was the question)
        case "install":
            if (step === "ask") { if (askView.can && !askView.busy) Installer.install() }
            else if (step === "printbox") Installer.install()
            else if (info.kind === "appimage") Installer.install()
            else Installer.ask()
            break
        case "once": Installer.openOnce(); break
        case "fromStore": Installer.getFromStore(); break
        case "boxInstead": Installer.ask(); break
        case "otherWay": Installer.openOtherWay(); break
        case "tryAgain": Installer.back(); break
        case "lockAway": Installer.lockAway(); break
        case "virusOnce": Installer.openVirusOnce(); break
        case "downloads": Installer.openDownloads(); break
        case "hide": Installer.carryOnHidden(); win.visible = false; break
        case "openApp": if (Installer.openApp()) win.close(); else doneView.failedToOpen(); break
        }
    }
    CommandList {
        id: commands
        window: win
        appName: qsTr("Installer")
        helpAbout: "app:org.zirah.Installer"
        menus: [commands.stdMenu("file")]
        entries: () => win.commandEntries()
        onTriggered: (id) => win.run(id)
    }
    function commandEntries() {
        const f = (id, label, enabled, reason, words) => ({ id: id, menu: "file", label: label, enabled: enabled, reason: reason || "", words: words || "" })
        const looking = qsTr("Wait until Zirah has looked at it")
        switch (step) {
        case "package":
            if (windows) {
                const titles = { install: qsTr("Install"), keep: qsTr("Keep as an App"), once: qsTr("Open Just This Once"), start: qsTr("Open Once"),
                                 run: qsTr("Open %1").arg(((info.windows || {}).shortcutApp || {}).name || windowsView.exeName) }
                const waiting = Installer.virus.waiting === true
                return windowsView.choices.map((c) => f("windows:" + c, titles[c] || c, windowsView.can && !(c !== "once" && waiting),
                                                        !windowsView.checked ? looking : qsTr("Wait until the check for viruses is done"), qsTr("windows program exe")))
            }
            return [f("install", packageView.single ? qsTr("Keep in Apps") : qsTr("Install…"), true, "", qsTr("add box apps")),
                    f("once", qsTr("Open Just This Once"), Installer.onceOffered, qsTr("Not for this package"), qsTr("try run locker"))]
        case "store":
            return [f("fromStore", qsTr("Get It from Zirah Store"), true, "", qsTr("flathub walled")),
                    f("boxInstead", storeView.windows ? qsTr("Use the Windows Program Instead") : qsTr("Install This File Instead"), true, "", qsTr("box file"))]
        case "ask":
            return [f("install", askView.newFedora ? qsTr("Make the Box and Install") : qsTr("Install"), askView.can && !askView.busy,
                      !askView.checked ? looking : qsTr("It can’t be installed"), qsTr("add password"))]
        case "cant":
            return (cantView.failed && cantView.failCode !== "runtime" ? [f("tryAgain", qsTr("Try Again"), true, "", qsTr("again"))] : [])
                   .concat(cantView.hasWay ? [f("otherWay", cantView.chosen.button, true, "", qsTr("other way instead"))] : [])
        case "virus":
            return [f("lockAway", qsTr("Lock It Away"), virusView.v.busy !== true, qsTr("One moment"), qsTr("virus quarantine")),
                    f("virusOnce", qsTr("Open Just This Once Anyway"), Installer.onceOffered && virusView.v.busy !== true,
                      Installer.onceOffered ? qsTr("One moment") : qsTr("Not for this file"), qsTr("virus run locker"))]
        case "locked":
            return [f("downloads", qsTr("Open Downloads"), true, "", qsTr("checksum download again"))]
        case "busy":
            return Installer.once ? [] : [f("hide", qsTr("Hide"), !Installer.waitingForPassword, qsTr("Answer the password question first"), qsTr("background carry on"))]
        case "done":
            return doneView.canOpen && !doneView.several ? [f("openApp", qsTr("Open"), true, "", qsTr("start run"))] : []
        }
        return []
    }

    Item {
        id: frame
        anchors.fill: parent

        // The window as USB Maker draws it: the theme's backdrop with the step
        // floating on it as a panel
        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            radius: win.radius
            active: win.active
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: {}
            onDragStarted: WindowControl.startMove(win)
            commands: commands
        }

        Panel {
            id: stepPanel
            x: win.t.panelGap; y: titleBar.height + (win.t.titleClear ? 0 : win.t.panelGap)
            width: parent.width - 2 * win.t.panelGap
            height: win.stepHeight

        PackageView {
            id: packageView
            visible: win.step === "package" && !win.windows && !win.lentOff
            focus: visible
            width: parent.width
            info: win.info
            box: Installer.box
            onAskRequested: win.run("install")
            onOnceRequested: win.run("once")
            onCloseRequested: win.close()
        }

        WindowsView {
            id: windowsView
            visible: win.step === "package" && win.windows && !win.lentOff
            focus: visible
            width: parent.width
            info: win.info
            onCloseRequested: win.close()
            onRunRequested: (choice) => win.run("windows:" + choice)
        }

        StoreView {
            id: storeView
            visible: win.step === "store" && !win.lentOff
            focus: visible
            width: parent.width
            info: win.info
            store: Installer.store
            box: Installer.box
            onBoxRequested: win.run("boxInstead")
            onStoreRequested: win.run("fromStore")
            onCloseRequested: win.close()
        }

        AskView {
            id: askView
            visible: win.step === "ask" && !win.lentOff
            focus: visible
            width: parent.width
            info: win.info
            box: Installer.box
            onCancelRequested: {
                if (win.info.checked && !win.info.canInstall) win.close()
                else Installer.back()
            }
            onInstallRequested: win.run("install")
        }

        PrintBoxView {
            id: printBoxView
            visible: win.step === "printbox" && !win.lentOff
            focus: visible
            width: parent.width
            info: win.info
            box: Installer.box
            onCancelRequested: win.close()
            onInstallRequested: win.run("install")
        }

        LentView {
            id: lentView
            visible: win.lentOff
            focus: visible
            width: parent.width
            info: win.info
            unchecked: Installer.lentOff === "unchecked"
            onCloseRequested: win.close()
            onStoreRequested: win.run("fromStore")
        }

        CantView {
            id: cantView
            visible: win.step === "cant"
            focus: visible
            width: parent.width
            info: win.info
            onCloseRequested: win.close()
            onOtherWayRequested: win.run("otherWay")
            onBackRequested: win.run("tryAgain")
        }

        VirusView {
            id: virusView
            visible: win.step === "virus" || win.step === "away"
            away: win.step === "away"
            focus: visible
            width: parent.width
            info: win.info
            onCloseRequested: win.close()
            onChosen: (way) => win.run(way === "once" ? "virusOnce" : "lockAway")
        }

        LockedView {
            id: lockedView
            visible: win.step === "locked"
            focus: visible
            width: parent.width
            info: win.info
            onCloseRequested: win.close()
            onDownloadsRequested: win.run("downloads")
        }

        PartView {
            id: partView
            visible: win.step === "part"
            focus: visible
            width: parent.width
            info: win.info
            onCloseRequested: Installer.closePart()
        }

        BusyView {
            id: busyView
            visible: win.step === "busy"
            width: parent.width
            info: win.info
            box: Installer.box
            onHideRequested: win.run("hide")
        }

        DoneView {
            id: doneView
            visible: win.step === "done"
            focus: visible
            width: parent.width
            info: win.info
            box: Installer.box
            onCloseRequested: win.close()
            onOpenRequested: win.run("openApp")
        }

        }

        // Outline for the rounded themes (the compositor draws the classic ones)
        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }
    }
}
