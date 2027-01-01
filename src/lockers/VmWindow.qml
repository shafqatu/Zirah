import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Lockers

// A virtual machine's own window, in Zirah's frame (zirah-lockers --vm
// NAME): its screen through QEMU's D-Bus display, the keyboard going in only
// while it has the focus, and a bar with shared folders, USB devices, a
// snapshot, full screen, pause and shut down.
Window {
    id: win
    property string vmName: ""
    readonly property var v: Machines.revision >= 0 ? Machines.machine(vmName) : ({})
    width: 1100; height: 760
    minimumWidth: 640; minimumHeight: 460
    visible: true
    // F1 belongs to the machine while its screen has the keyboard (src/common/helpmark.h)
    readonly property bool helpOff: vmScreen.activeFocus
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: vmName + (v.os ? " — " + v.os : "")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const w = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return w === "pattern" ? "" : w
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property bool full: visibility === Window.FullScreen
    readonly property bool maximized: visibility === Window.Maximized || full
    readonly property real radius: maximized ? 0 : t.appRadius
    property bool panel: false               // Shared folders & USB
    property bool barShown: !full

    property string message: ""
    function toast(text) { if (!text) return; message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }
    Connections { target: Machines; function onDone(what, ok, text) { if (text !== "") win.toast(text) } }

    // ---- commands: one list (src/ui/CommandList.qml) for the menu button and
    // the top bar's card. The screen takes every key while it has the
    // keyboard, so F10 is off here (menuKey); the menu button works ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Lockers")
        helpAbout: "app:org.zirah.Lockers"
        menuKey: false
        menus: [{ id: "machine", title: qsTr("Machine"), icon: Look.icons.vm }, commands.stdMenu("view"),
                { id: "devices", title: qsTr("Devices"), icon: Look.icons.usb }]
        entries: () => {
            const on = win.v.running === true
            const startFirst = qsTr("Start it first")
            return [
                { id: "machineStart", menu: "machine", label: qsTr("Start"), enabled: !on && !win.v.starting,
                  reason: win.v.starting ? qsTr("It’s starting") : qsTr("It’s running") },
                { id: "machinePause", menu: "machine", label: win.v.paused ? qsTr("Carry On") : qsTr("Pause"), enabled: on, reason: startFirst,
                  words: qsTr("resume suspend") },
                { id: "takeSnapshot", menu: "machine", label: qsTr("Take a Snapshot"), enabled: on, reason: startFirst, words: qsTr("save state") },
                { separator: true, menu: "machine" },
                { id: "sendCtrlAltDel", menu: "machine", label: qsTr("Send Ctrl+Alt+Delete"), enabled: on, reason: startFirst, words: qsTr("keys sign in task manager") },
                { id: "releaseKeyboard", menu: "machine", label: qsTr("Let the Keyboard Go"), shortcut: "Ctrl+Alt", enabled: vmScreen.grabbed,
                  reason: qsTr("The keyboard isn’t in it"), words: qsTr("release grab") },
                { id: "machineEject", menu: "machine", label: qsTr("Take the Disc Out"), enabled: !!win.v.disc, reason: qsTr("No disc in it"), words: qsTr("eject iso") },
                { separator: true, menu: "machine" },
                { id: "machineShutDown", menu: "machine", label: qsTr("Shut Down, as With Its Power Button"), enabled: on, reason: startFirst,
                  words: qsTr("power off stop") },
                { id: "machineForceStop", menu: "machine", label: qsTr("Turn Off Now…"), enabled: on, reason: startFirst, words: qsTr("force stop kill plug") },

                { id: "fullScreen", menu: "view", label: qsTr("Full Screen"), checked: win.full },
                { id: "followWindow", menu: "view", label: qsTr("Screen Follows the Window"), checked: vmScreen.followWindow, words: qsTr("resize size") },

                { id: "sharedFolders", menu: "devices", label: qsTr("Shared Folders"), checked: win.panel, enabled: on, reason: startFirst, words: qsTr("share folder") },
                { id: "usbDevices", menu: "devices", label: qsTr("USB Devices"), enabled: on, reason: startFirst, words: qsTr("usb give take back") },
                { id: "shareFolder", menu: "devices", label: qsTr("Share a Folder…"), enabled: on, reason: startFirst }
            ]
        }
        onTriggered: (id) => win.run(id)
    }
    property alias commandList: commands
    function run(id) {
        switch (id) {
        case "machineStart": Machines.start(vmName); break
        case "machinePause": if (v.paused) Machines.resume(vmName); else Machines.pause(vmName); break
        case "takeSnapshot": Machines.takeSnapshot(vmName, ""); break
        case "sendCtrlAltDel": vmScreen.sendCtrlAltDel(); break
        case "releaseKeyboard": vmScreen.letGo(); break
        case "machineEject": Machines.setDisc(vmName, ""); break
        case "machineShutDown": Machines.shutDown(vmName); break
        case "machineForceStop":
            confirmDialog.ask(qsTr("Turn %1 off now?").arg(vmName), qsTr("Like pulling the plug: what wasn’t saved inside is lost."), qsTr("Turn off"), () => Machines.forceStop(vmName))
            break
        case "fullScreen": if (full) showNormal(); else showFullScreen(); vmScreen.forceActiveFocus(); break
        case "followWindow": vmScreen.followWindow = !vmScreen.followWindow; break
        // (one panel for both, opened or closed by either button)
        case "sharedFolders": panel = !panel; if (panel) sharePanel.show("share"); break
        case "usbDevices": panel = !panel; if (panel) sharePanel.show("usb"); break
        case "shareFolder": if (!panel) { panel = true; sharePanel.show("share") } sharePanel.picking = true; break
        }
    }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.full ? 0 : win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius; visible: !win.full }
        Rectangle { anchors.fill: parent; color: "#000000"; visible: win.full }

        TitleBar {
            id: titleBar
            visible: !win.full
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
        }

        // ---- the bar ----
        Panel {
            id: bar
            visible: win.barShown
            z: 5
            x: frame.gap; y: win.full ? 0 : titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: frame.width - 2 * frame.gap; height: 42
            Rectangle {
                id: grabPill
                x: 8; anchors.verticalCenter: parent.verticalCenter
                // (never under the tools: its words are cut short when even their pictures leave too little room)
                width: Math.min(grabRow.implicitWidth + 20, bar.width - tools.width - 8 - 8 - 12); height: 26
                clip: true
                radius: Look.pillR
                color: vmScreen.grabbed ? (Look.mono ? Look.ink : Look.heroOf("#0E7490").soft) : Look.iconBg
                border.width: Look.mono ? 1 : 0; border.color: Look.ink
                Row {
                    id: grabRow
                    anchors.centerIn: parent
                    spacing: 6
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; path: "M3 7h18v10H3z M6 10h.01 M9 10h.01 M12 10h.01 M15 10h.01 M18 10h.01 M7 14h10"; size: 14; lineWidth: 2; color: vmScreen.grabbed && Look.mono ? Look.paper : (vmScreen.grabbed ? Look.heroOf("#0E7490").ink : Theme.c.text) }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: vmScreen.grabbed ? qsTr("The keyboard goes to %1").arg(win.vmName) : qsTr("Click the screen to type in %1").arg(win.vmName)
                        color: vmScreen.grabbed && Look.mono ? Look.paper : (vmScreen.grabbed ? Look.heroOf("#0E7490").ink : Theme.c.text)
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                    }
                    Text {
                        visible: vmScreen.grabbed
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Ctrl+Alt lets it go")
                        color: Look.mono ? Look.paper : Look.heroOf("#0E7490").ink; opacity: 0.8
                        font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
            }
            Row {
                id: tools
                anchors.right: parent.right; anchors.rightMargin: 8
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                // In a narrow window the tools show their pictures only (their names in
                // the tips), so the keyboard's words beside them stay whole
                FontMetrics { id: toolMetrics; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                readonly property real fullWidth: toolRepeater.model.reduce((w, m) => w + toolMetrics.advanceWidth(m.label) + 38, 0) + 2 * (toolRepeater.model.length - 1)
                readonly property bool compact: bar.width - 16 < fullWidth + grabRow.implicitWidth + 20 + 12
                Repeater {
                    id: toolRepeater
                    model: [
                        { id: "sharedFolders", label: qsTr("Shared folders"), icon: Look.icons.folder, on: win.panel },
                        { id: "usbDevices", label: qsTr("USB"), icon: Look.icons.usb, on: false },
                        { id: "takeSnapshot", label: qsTr("Snapshot"), icon: "M4 7h3l2-3h6l2 3h3v12H4z M12 10a3 3 0 1 0 0 6a3 3 0 1 0 0-6z", on: false },
                        { id: "fullScreen", label: win.full ? qsTr("Leave full screen") : qsTr("Full screen"), icon: "M4 9V4h5 M20 9V4h-5 M4 15v5h5 M20 15v5h-5", on: false },
                        { id: "machinePause", label: win.v.paused ? qsTr("Carry on") : qsTr("Pause"), icon: win.v.paused ? Look.icons.play : "M8 5h3v14H8z M13 5h3v14h-3z", on: !!win.v.paused },
                        { id: "power", label: qsTr("Shut down"), icon: "M12 3v9 M6.3 6.3a8 8 0 1 0 11.4 0", on: false }
                    ]
                    delegate: Rectangle {
                        id: tool
                        required property var modelData
                        readonly property bool usable: modelData.id === "fullScreen" || !!win.v.running
                        // The window's command (Shut down only opens its menu)
                        readonly property string command: modelData.id === "power" ? "" : modelData.id
                        width: toolRow.implicitWidth + 18; height: 30
                        radius: Look.square ? 0 : 6
                        color: modelData.on ? Look.accentSoft : (toolMouse.containsMouse && usable ? Theme.c.hover : "transparent")
                        opacity: usable ? 1 : 0.45
                        Row {
                            id: toolRow
                            anchors.centerIn: parent
                            spacing: 6
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; path: tool.modelData.icon; size: 14; lineWidth: 2; color: tool.modelData.on ? Look.accent : Theme.c.text }
                            Text { visible: !tools.compact; anchors.verticalCenter: parent.verticalCenter; text: tool.modelData.label; color: tool.modelData.on ? Look.accent : Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12) }
                        }
                        MouseArea {
                            id: toolMouse
                            anchors.fill: parent; hoverEnabled: true; enabled: tool.usable; cursorShape: Qt.PointingHandCursor
                            onClicked: win.tool(tool.modelData.id, tool)
                        }
                        HoverTip { target: tool; hovered: toolMouse.containsMouse && tools.compact; commands: win.commandList; command: tool.command; text: tool.modelData.label }
                        Accessible.role: Accessible.Button; Accessible.name: modelData.label
                    }
                }
            }
        }

        // ---- the screen ----
        Rectangle {
            id: screenPanel
            x: frame.gap
            y: win.full ? 0 : bar.y + bar.height + frame.gap
            width: frame.width - 2 * frame.gap
            height: frame.height - y - frame.gap
            radius: win.full ? 0 : win.t.panelRadius
            color: Look.mono ? "#000000" : "#0B0F14"
            border.width: win.full ? 0 : 1
            border.color: Look.mono ? Look.ink : Qt.rgba(1, 1, 1, 0.08)
            clip: true

            VmScreen {
                id: vmScreen
                anchors.fill: parent
                anchors.margins: win.full ? 0 : 1
                name: win.vmName
                focus: true
            }
            // Stopped, or connecting
            Column {
                anchors.centerIn: parent
                width: Math.min(420, parent.width - 40)
                spacing: 12
                visible: vmScreen.status !== "on"
                PathIcon { anchors.horizontalCenter: parent.horizontalCenter; path: Look.icons.vm; size: 44; color: "#94A3B8"; lineWidth: 1.6 }
                Text {
                    width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: win.v.starting ? qsTr("%1 is starting…").arg(win.vmName) : vmScreen.status === "connecting" ? vmScreen.statusText
                          : vmScreen.status === "error" ? vmScreen.statusText : qsTr("%1 is stopped.").arg(win.vmName)
                    color: "#E2E8F0"; font.family: Theme.t.font; font.pixelSize: Theme.fs(14)
                }
                Text {
                    visible: !!win.v.lastError && !win.v.running && !win.v.starting
                    width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap
                    text: win.v.lastError || ""
                    color: "#FCA5A5"; font.family: Theme.t.font; font.pixelSize: Theme.fs(12)
                }
                PushButton {
                    anchors.horizontalCenter: parent.horizontalCenter
                    visible: !win.v.running && !win.v.starting
                    text: qsTr("Start %1").arg(win.vmName); primary: true
                    readonly property string command: "machineStart"
                    onClicked: win.run(command)
                }
            }
            // Paused
            Rectangle {
                anchors.fill: parent
                visible: !!win.v.paused && vmScreen.status === "on"
                color: Qt.rgba(0, 0, 0, 0.35)
                Text { anchors.centerIn: parent; text: qsTr("Paused"); color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
            }
            // What it uses, and the size of its screen
            Rectangle {
                visible: vmScreen.status === "on" && !win.full
                anchors.right: parent.right; anchors.bottom: parent.bottom; anchors.margins: 10
                width: statText.implicitWidth + 16; height: 22
                radius: Look.pillR
                color: Qt.rgba(0, 0, 0, 0.55)
                Text {
                    id: statText
                    anchors.centerIn: parent
                    text: ((win.v.cores || 0) === 1 ? qsTr("1 core") : qsTr("%1 cores").arg(win.v.cores || 0)) + " · " + Machines.niceSize(win.v.mem || 0) + " · "
                          + qsTr("%1 × %2").arg(vmScreen.guestWidth).arg(vmScreen.guestHeight) + (vmScreen.followWindow ? qsTr(", follows the window") : "")
                          + (win.v.emulated ? qsTr(" · emulated") : "")
                    color: "#E2E8F0"; font.family: Theme.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }

        // In full screen the bar comes back at the top edge
        MouseArea {
            visible: win.full
            anchors.top: parent.top; width: parent.width; height: 4
            hoverEnabled: true
            onEntered: { win.barShown = true; hideBar.restart() }
        }
        Timer { id: hideBar; interval: 3000; onTriggered: if (win.full && !barHover.containsMouse) win.barShown = false }
        MouseArea { id: barHover; anchors.fill: bar; hoverEnabled: true; acceptedButtons: Qt.NoButton; visible: win.full }

        // ---- Shared folders and USB ----
        VmSharePanel {
            id: sharePanel
            visible: win.panel
            z: 20
            v: win.v
            x: Math.max(frame.gap + 10, frame.width - width - 30)
            y: bar.y + bar.height + 8
            onClosed: win.panel = false
        }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 60
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 30
            width: Math.min(messageText.implicitWidth + 32, parent.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, frame.width - 72)
                wrapMode: Text.Wrap
                text: win.message
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: win.message
            MouseArea { anchors.fill: parent; onClicked: win.message = "" }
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
        ConfirmDialog { id: confirmDialog; z: 80 }
    }
    Connections {
        target: menu
        function onChosen(id) { win.run(id) }
    }

    // The bar's tools: the window's commands, and Shut down's menu (its entries are commands too)
    function tool(id, item) {
        if (id !== "power") { run(id); return }
        const p = item.mapToItem(frame, 0, item.height + 4)
        menu.openAt(Math.min(p.x, frame.width - menu.menuWidth - 10), p.y, [
            { id: "machineShutDown", label: qsTr("Shut down, as with its power button") },
            { id: "sendCtrlAltDel", label: qsTr("Send Ctrl+Alt+Delete") },
            { id: "followWindow", label: vmScreen.followWindow ? qsTr("Keep its screen size") : qsTr("Screen follows the window") },
            { id: "machineEject", label: qsTr("Take the disc out"), enabled: !!v.disc },
            { separator: true },
            { id: "machineForceStop", label: qsTr("Turn off now…"), danger: true }])
    }
    Component.onCompleted: vmScreen.forceActiveFocus()
}
