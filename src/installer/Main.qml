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
    // As tall as the step it shows, and not resizable
    readonly property int contentHeight: Math.ceil(stepPanel.y + stepHeight + t.panelGap)
    readonly property real stepHeight: step === "package" ? (windows ? windowsView.implicitHeight : packageView.implicitHeight)
                                     : step === "store" ? storeView.implicitHeight
                                     : step === "ask" ? askView.implicitHeight
                                     : step === "cant" ? cantView.implicitHeight
                                     : step === "virus" || step === "away" ? virusView.implicitHeight
                                     : step === "locked" ? lockedView.implicitHeight
                                     : step === "busy" ? busyView.implicitHeight : doneView.implicitHeight
    width: 540
    height: contentHeight
    minimumWidth: 540; maximumWidth: 540
    minimumHeight: contentHeight; maximumHeight: contentHeight
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: step === "package" || step === "store" || step === "cant" || step === "locked" || step === "virus" || step === "away" ? appName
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
        if (step === "busy") {
            close.accepted = false
            if (!Installer.waitingForPassword) { Installer.carryOnHidden(); win.visible = false }
        }
    }
    Connections {
        target: Installer
        function onRaiseRequested() { win.visible = true; win.raise(); win.requestActivate() }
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
        }

        Panel {
            id: stepPanel
            x: win.t.panelGap; y: titleBar.height + (win.t.titleClear ? 0 : win.t.panelGap)
            width: parent.width - 2 * win.t.panelGap
            height: win.stepHeight

        PackageView {
            id: packageView
            visible: win.step === "package" && !win.windows
            focus: visible
            width: parent.width
            info: win.info
            box: Installer.box
            onAskRequested: {
                // A single-file app kept in Apps: its own window was the question
                if (win.info.kind === "appimage") Installer.install()
                else Installer.ask()
            }
            onOnceRequested: Installer.openOnce()
            onCloseRequested: win.close()
        }

        WindowsView {
            id: windowsView
            visible: win.step === "package" && win.windows
            focus: visible
            width: parent.width
            info: win.info
            onCloseRequested: win.close()
        }

        StoreView {
            id: storeView
            visible: win.step === "store"
            focus: visible
            width: parent.width
            info: win.info
            store: Installer.store
            box: Installer.box
            onBoxRequested: Installer.ask()
            onStoreRequested: Installer.getFromStore()
            onCloseRequested: win.close()
        }

        AskView {
            id: askView
            visible: win.step === "ask"
            focus: visible
            width: parent.width
            info: win.info
            box: Installer.box
            onCancelRequested: {
                if (win.info.checked && !win.info.canInstall) win.close()
                else Installer.back()
            }
        }

        CantView {
            id: cantView
            visible: win.step === "cant"
            focus: visible
            width: parent.width
            info: win.info
            onCloseRequested: win.close()
            onOtherWayRequested: Installer.openOtherWay()
            onBackRequested: Installer.back()
        }

        VirusView {
            id: virusView
            visible: win.step === "virus" || win.step === "away"
            away: win.step === "away"
            focus: visible
            width: parent.width
            info: win.info
            onCloseRequested: win.close()
        }

        LockedView {
            id: lockedView
            visible: win.step === "locked"
            focus: visible
            width: parent.width
            info: win.info
            onCloseRequested: win.close()
            onDownloadsRequested: Installer.openDownloads()
        }

        BusyView {
            id: busyView
            visible: win.step === "busy"
            width: parent.width
            info: win.info
            box: Installer.box
            onHideRequested: { Installer.carryOnHidden(); win.visible = false }
        }

        DoneView {
            id: doneView
            visible: win.step === "done"
            focus: visible
            width: parent.width
            info: win.info
            box: Installer.box
            onCloseRequested: win.close()
            onOpenRequested: { if (Installer.openApp()) win.close(); else doneView.failedToOpen() }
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
