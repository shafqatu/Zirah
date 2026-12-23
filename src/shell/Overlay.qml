import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// Above everything: the dialogs the desktop itself shows, and menus that
// don't fit in a small surface (the dock's).
//   - Uninstall: "Uninstall Tunes?" with the administrator's password in the
//     same card (Uninstall), then a note when it's done or can't be done.
//   - Admin: any other program asking polkit for an administrator (pkexec…).
//   - The right-click menu of an app in the dock or the launcher.
//
// Like the panels (see Popup.qml) the surface is on the screen only while it
// shows something (Presence.qml): a dialog's card, a menu, a note or a flash.
Window {
    id: win
    color: "transparent"
    flags: Qt.FramelessWindowHint
    visible: false
    width: Screen.width; height: Screen.height
    readonly property var t: Theme.t

    readonly property string uState: Uninstall.state
    readonly property var info: Uninstall.info
    // Uninstalling in a box can take minutes, so its card can be put away meanwhile (uBehind);
    // the note says when it's done, and the card comes back if it didn't work
    property bool uBehind: false
    readonly property bool uninstallOpen: uState === "loading" || uState === "ask" || (uState === "busy" && !uBehind)
    Connections { target: Uninstall; function onStillBusy() { win.uBehind = false } }
    readonly property bool adminOpen: !uninstallOpen && Admin.request.message !== undefined
    readonly property bool noteOpen: uState === "done" || uState === "builtin"
    // The power menu's question: log out, restart or shut down (with a countdown)
    // (Only while it asks: once confirmed, apps are asked to close and may ask
    // about unsaved work, which they must be free to do)
    readonly property bool powerOpen: !uninstallOpen && !adminOpen && Shell.powerStage === "asking"
    // A Wi-Fi network's password (the shell is iwd's agent), and Bluetooth
    // pairing codes (BlueZ's agent), whichever app started the joining
    readonly property bool wifiOpen: !uninstallOpen && !adminOpen && WifiAgent.request.kind !== undefined
    readonly property bool btOpen: !uninstallOpen && !adminOpen && !wifiOpen && BtAgent.request.kind !== undefined
    // Signing in to a VPN (Zirah's security service asks:
    // NetExtras.vpnAsk; VpnSignIn.qml). The newest question wins
    property string vpnAskId: ""
    property var vpnQuestion: ({})
    readonly property bool vpnOpen: !uninstallOpen && !adminOpen && !powerOpen && !wifiOpen && !btOpen && vpnAskId !== ""
    Connections {
        target: NetExtras
        function onVpnAsk(id, question) { win.vpnQuestion = question; win.vpnAskId = id }
        function onVpnAskDone(id) { if (id === win.vpnAskId) win.vpnAskId = "" }
    }
    onVpnOpenChanged: if (vpnOpen) vpnCard.start(); else vpnCard.clear()
    onVpnAskIdChanged: if (vpnOpen) vpnCard.start()   // asked again while it was up
    readonly property bool modal: uninstallOpen || adminOpen || powerOpen || wifiOpen || btOpen || vpnOpen
    readonly property bool menuOpen: menu.visible
    // A password or a pairing code on screen: this surface is drawn black in
    // every screenshot, recording and screen share until just after it goes
    // (the capture plugin; nothing happens without it)
    // (and the Lend sheet's password, on its own surface by the same name: LendHost.qml)
    readonly property bool secret: uninstallOpen || adminOpen || wifiOpen || btOpen || vpnOpen || LendDesk.secret
    onSecretChanged: Capture.protectOverlay(secret)

    Component.onCompleted: {
        Layer.setup(win, Layer.Overlay, Layer.AnchorTop | Layer.AnchorBottom | Layer.AnchorLeft | Layer.AnchorRight,
                    -1, Layer.KeyboardNone, "zirah-overlay")
        updateInput()
        presence.ready = true
    }
    Presence { id: presence; window: win; linger: 300; shown: win.modal || win.menuOpen || win.noteOpen || flash.active }
    function updateInput() {
        if (modal || menuOpen) Layer.setInputRect(win, 0, 0, width, height)
        else if (noteOpen) Layer.setInputRect(win, note.x, note.y, note.width, note.height)
        else Layer.setInputRect(win, 0, 0, 1, 1)
        // A menu takes the keyboard like the panels do (Esc, arrows, Enter)
        Layer.setKeyboard(win, modal ? Layer.KeyboardExclusive : menuOpen ? Layer.KeyboardOnDemand : Layer.KeyboardNone)
    }
    onModalChanged: {
        updateInput()
        if (modal) { password.text = ""; adminPassword.text = ""; repaint.kick() }
    }
    onMenuOpenChanged: updateInput()
    onNoteOpenChanged: { updateInput(); if (noteOpen) { noteTimer.restart(); repaint.kick() } }
    onUStateChanged: {
        uBehind = false
        if (uState === "ask") Qt.callLater(() => password.input.forceActiveFocus())
        if (uState === "ask" && Uninstall.error !== "") password.text = ""
    }
    onAdminOpenChanged: if (adminOpen) Qt.callLater(() => adminPassword.input.forceActiveFocus())
    onPowerOpenChanged: if (powerOpen) Qt.callLater(() => pCard.forceActiveFocus())
    onWifiOpenChanged: if (wifiOpen) { wifiPassword.text = ""; wifiUser.text = ""; wifiShow.checked = false; wifiAuto.checked = true
                                       Qt.callLater(() => (wifiUser.visible ? wifiUser : wifiPassword).input.forceActiveFocus()) }
    onBtOpenChanged: if (btOpen) { btCode.text = ""; Qt.callLater(() => btCode.visible ? btCode.input.forceActiveFocus() : btCard.forceActiveFocus()) }
    Connections { target: Admin; function onErrorChanged() { if (Admin.error !== "") adminPassword.text = "" } }

    Repainter { id: repaint }
    Connections { target: Shell; function onRepaintRequested() { repaint.kick() } }

    // Visual alerts: a flash of the window that rang, or of the screen, above
    // everything else here and taking no input (AlertFlash.qml, a11ykeys.h)
    AlertFlash { id: flash; anchors.fill: parent; z: 1000 }

    // ---- the app menu (dock, launcher) ------------------------------------------------
    property string menuApp: ""
    property string menuFrom: ""
    function openAppMenu(appId, x, y, from) {
        menuApp = appId
        menuFrom = from
        const pinned = Shell.pinned.indexOf(appId) >= 0
        const running = Shell.windows.some(w => w.app === appId)
        const list = [{ id: "open", label: running ? qsTr("New window") : qsTr("Open") },
                      { id: "pin", label: pinned ? qsTr("Remove from dock") : qsTr("Keep in dock") }]
        if (!appId.startsWith("org.zirah.") || appId.startsWith("org.zirah.Site.")) list.push({ separator: true }, { id: "uninstall", label: appId.startsWith("org.zirah.Site.") ? qsTr("Remove…") : qsTr("Uninstall…") })
        // An app in a locker: what it did today on top, then its diary and the way back (src/diary)
        const diary = Diary.keyFor(appId) !== ""
        if (diary) {
            Diary.look(appId)
            list.splice(0, 0, { id: "diary", label: qsTr("Diary…"), icon: "M5 4h11a3 3 0 0 1 3 3v13H8a3 3 0 0 1-3-3z M5 17a3 3 0 0 1 3-3h11 M9 8h6" },
                        { id: "putback", label: qsTr("Put it back to a day before…"), icon: "M4 12a8 8 0 1 0 2.6-5.9 M4 4v4.6h4.6 M12 8v4.5l3 1.8" }, { separator: true })
            list.splice(5, 0, { id: "mayuse", label: qsTr("What it may use…"), icon: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z" })
            if (running) list.push({ id: "quit", label: qsTr("Quit") })
        }
        menuName = diary ? Shell.app(appId).name || "" : ""
        menu.heading = diary ? peekPart : null
        // Taller than the others: above the dock all the same (from a side, beside it as ever)
        if (diary && from === "dock" && Shell.dockPosition === "bottom") y -= 92 + (running ? 129 : 99)
        menu.openAt(x, y, list)
    }
    property string menuName: ""
    Component { id: peekPart; DiaryPeek { name: win.menuName } }
    ContextMenu {
        id: menu
        menuWidth: heading !== null ? 280 : 230
        anchors.fill: parent
        onChosen: (id) => {
            if (id === "diary") Diary.openPage(win.menuApp)
            else if (id === "putback") Diary.openPage(win.menuApp, "back")
            else if (id === "mayuse") Diary.openMayUse(win.menuApp)
            else if (id === "quit") { for (const w of Shell.windows) if (w.app === win.menuApp) Shell.closeWindow(w.id) }
            if (id === "open") Shell.launch(win.menuApp)
            else if (id === "pin") Shell.togglePinned(win.menuApp)
            else if (id === "uninstall") Uninstall.ask(win.menuApp, win.menuFrom)
        }
    }

    // ---- the modal dialogs ---------------------------------------------------------------
    Item {
        anchors.fill: parent
        opacity: win.modal ? 1 : 0
        visible: opacity > 0
        Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.3) }
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal

        // Join a Wi-Fi network: its password (and user name for work networks)
        Glass {
            id: wCard
            kind: "menu"
            visible: win.wifiOpen
            anchors.centerIn: parent
            width: 480
            height: wCol.implicitHeight + 48
            Keys.onEscapePressed: WifiAgent.cancel()
            Accessible.role: Accessible.Dialog
            Accessible.name: wTitle.text
            readonly property var q: WifiAgent.request
            readonly property bool userPass: q.kind === "userpass"
            readonly property bool ready: wifiPassword.text.length >= (q.type === "psk" && q.kind === "passphrase" ? 8 : 1) && (!userPass || wifiUser.text.length > 0)
            function join() { if (ready) WifiAgent.answer(wifiPassword.text, wifiUser.text, wifiAuto.checked) }
            Column {
                id: wCol
                x: 24; y: 24
                width: parent.width - 48
                spacing: 14
                Row {
                    width: parent.width
                    spacing: 14
                    Rectangle {
                        width: 46; height: 46
                        radius: win.t.popRadius > 0 ? 11 : 0
                        color: Qt.alpha(win.t.accent, win.t.style === "mono" ? 0 : 0.12)
                        border.width: win.t.style === "mono" ? 1 : 0; border.color: win.t.text
                        PathIcon { anchors.centerIn: parent; size: 26; color: win.t.style === "mono" ? win.t.text : win.t.accent
                                   path: "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01" }
                    }
                    Column {
                        width: parent.width - 60
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Text {
                            id: wTitle
                            width: parent.width; elide: Text.ElideRight
                            text: wCard.q.kind === "passphrase" ? qsTr("Join “%1”").arg(wCard.q.name || "")
                                : wCard.q.kind === "keypass" ? qsTr("The key password for “%1”").arg(wCard.q.name || "")
                                : qsTr("Sign in to “%1”").arg(wCard.q.name || "")
                            color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                        }
                        Text {
                            text: wCard.q.type === "8021x" ? qsTr("A work network (WPA Enterprise)") : qsTr("A secured network (WPA Personal)")
                            color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                    }
                }
                Column {
                    visible: wCard.userPass
                    width: parent.width
                    spacing: 5
                    Text { text: qsTr("User name"); color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Field { id: wifiUser; width: parent.width; name: qsTr("User name"); onAccepted: wifiPassword.input.forceActiveFocus() }
                }
                Column {
                    width: parent.width
                    spacing: 5
                    Text { text: wCard.q.kind === "password" ? qsTr("Password for %1").arg(wCard.q.user || "") : qsTr("Password")
                           color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                    Row {
                        width: parent.width
                        spacing: 8
                        Field {
                            id: wifiPassword
                            width: parent.width - showButton.width - 8
                            name: qsTr("Password")
                            input.echoMode: wifiShow.checked ? TextInput.Normal : TextInput.Password
                            onAccepted: wCard.join()
                        }
                        PushButton { id: showButton; fontSize: 12; text: wifiShow.checked ? qsTr("Hide") : qsTr("Show"); onClicked: wifiShow.checked = !wifiShow.checked }
                        QtObject { id: wifiShow; property bool checked: false }
                    }
                }
                Row {
                    spacing: 8
                    Rectangle {
                        id: wifiAuto
                        property bool checked: true
                        width: 16; height: 16; y: 1
                        radius: win.t.popRadius > 0 ? 3 : 0
                        color: checked ? win.t.accent : "transparent"
                        border.width: checked ? 0 : 1.5; border.color: win.t.muted
                        PathIcon { anchors.centerIn: parent; visible: parent.checked; size: 12; color: "#FFFFFF"; path: "M5 12l5 5 9-10" }
                        Accessible.role: Accessible.CheckBox
                        Accessible.name: qsTr("Join by itself next time")
                        Accessible.checked: checked
                        MouseArea { anchors.fill: parent; anchors.margins: -4; onClicked: wifiAuto.checked = !wifiAuto.checked }
                    }
                    Text { text: qsTr("Join by itself next time"); color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                           MouseArea { anchors.fill: parent; onClicked: wifiAuto.checked = !wifiAuto.checked } }
                }
                Rectangle {
                    width: parent.width
                    height: wInfo.implicitHeight + 18
                    radius: win.t.popRadius > 0 ? 8 : 0
                    color: "transparent"
                    border.width: 1; border.color: Qt.alpha(win.t.text, 0.15)
                    Text {
                        id: wInfo
                        x: 12; y: 9
                        width: parent.width - 24; wrapMode: Text.Wrap; lineHeight: 1.15
                        text: qsTr("This computer uses a private hardware address on each network, so networks can’t follow it from place to place. The Wi-Fi service keeps the password, readable only by the system.")
                        color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { text: qsTr("Cancel"); onClicked: WifiAgent.cancel() }
                    PushButton { primary: true; enabled: wCard.ready; text: wCard.userPass ? qsTr("Sign in") : qsTr("Join"); onClicked: wCard.join() }
                }
            }
        }

        // Bluetooth pairing: a code to compare or to type, or a device asking
        Glass {
            id: btCard
            kind: "menu"
            visible: win.btOpen
            anchors.centerIn: parent
            width: 480
            height: bCol.implicitHeight + 48
            focus: visible
            Keys.onEscapePressed: BtAgent.reject()
            Keys.onReturnPressed: if (q.kind === "confirm" || q.kind === "authorize") BtAgent.accept()
            Accessible.role: Accessible.Dialog
            Accessible.name: bTitle.text
            readonly property var q: BtAgent.request
            readonly property bool keyboard: q.what === "keyboard"
            readonly property string spaced: (q.code || "").length === 6 ? q.code.slice(0, 3) + " " + q.code.slice(3) : (q.code || "")
            Column {
                id: bCol
                x: 24; y: 24
                width: parent.width - 48
                spacing: 14
                Row {
                    width: parent.width
                    spacing: 14
                    Rectangle {
                        width: 46; height: 46
                        radius: win.t.popRadius > 0 ? 11 : 0
                        color: Qt.alpha(win.t.accent, win.t.style === "mono" ? 0 : 0.12)
                        border.width: win.t.style === "mono" ? 1 : 0; border.color: win.t.text
                        PathIcon {
                            anchors.centerIn: parent; size: 26; color: win.t.style === "mono" ? win.t.text : win.t.accent
                            path: btCard.keyboard ? "M3 7h18v10H3z M6.5 10.5h.01 M9.5 10.5h.01 M12.5 10.5h.01 M15.5 10.5h.01 M18 10.5h.01 M7.5 14h9"
                                : btCard.q.what === "headphones" ? "M8 14a3 3 0 1 1 0-6 M8 8v9a2 2 0 0 0 4 0 M16 14a3 3 0 1 0 0-6 M16 8v9"
                                : btCard.q.what === "phone" ? "M8 2h8a1 1 0 0 1 1 1v18a1 1 0 0 1-1 1H8a1 1 0 0 1-1-1V3a1 1 0 0 1 1-1z M11 19h2"
                                : "M7 7l10 10-5 4V3l5 4L7 17"
                        }
                    }
                    Column {
                        width: parent.width - 60
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Text {
                            id: bTitle
                            width: parent.width; elide: Text.ElideRight
                            text: btCard.q.kind === "authorize" ? qsTr("“%1” wants to pair").arg(btCard.q.device || "") : qsTr("Pair “%1”").arg(btCard.q.device || "")
                            color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                        }
                        Text {
                            text: btCard.keyboard ? qsTr("Bluetooth keyboard") : btCard.q.what === "headphones" ? qsTr("Bluetooth headphones")
                                : btCard.q.what === "phone" ? qsTr("Phone") : qsTr("Bluetooth device")
                            color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: btCard.q.kind === "display" ? qsTr("Type this code on the keyboard, then press Enter:")
                        : btCard.q.kind === "confirm" ? qsTr("Check that it shows this code:")
                        : btCard.q.kind === "authorize" ? qsTr("Allow it only if you’re pairing it yourself, now.")
                        : qsTr("Type the code it shows:")
                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                }
                Rectangle {
                    visible: btCard.q.kind === "display" || btCard.q.kind === "confirm"
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: codeText.implicitWidth + 44; height: codeText.implicitHeight + 20
                    radius: win.t.popRadius > 0 ? 8 : 0
                    color: Qt.alpha(win.t.text, 0.07)
                    Text { id: codeText; anchors.centerIn: parent; text: btCard.spaced; color: win.t.text; font.family: "JetBrains Mono"; font.pixelSize: 30; font.letterSpacing: 6 }
                }
                Text {
                    visible: btCard.q.kind === "display" && (btCard.q.entered || 0) > 0
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("%1 of 6 typed").arg(btCard.q.entered || 0)
                    color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
                Field {
                    id: btCode
                    visible: btCard.q.kind === "pin" || btCard.q.kind === "passkey"
                    width: parent.width
                    mono: true
                    name: qsTr("Code")
                    onAccepted: BtAgent.accept(btCode.text)
                }
                Rectangle {
                    visible: btCard.keyboard
                    width: parent.width
                    height: bWarn.implicitHeight + 18
                    radius: win.t.popRadius > 0 ? 8 : 0
                    color: "transparent"
                    border.width: 1; border.color: Qt.alpha(win.t.text, 0.15)
                    Text {
                        id: bWarn
                        x: 12; y: 9
                        width: parent.width - 24; wrapMode: Text.Wrap; lineHeight: 1.15
                        text: qsTr("A keyboard can type commands as if it were you. Pair only a keyboard you’re holding: the code proves it’s that one.")
                        color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { text: btCard.q.kind === "authorize" ? qsTr("Don’t allow") : qsTr("Cancel"); onClicked: BtAgent.reject() }
                    PushButton {
                        visible: btCard.q.kind !== "display"
                        primary: true
                        text: btCard.q.kind === "authorize" ? qsTr("Allow") : qsTr("Pair")
                        onClicked: BtAgent.accept(btCode.text)
                    }
                }
            }
        }

        // Signing in to a VPN
        VpnSignIn {
            id: vpnCard
            visible: win.vpnOpen
            anchors.centerIn: parent
            askId: win.vpnAskId
            question: win.vpnQuestion
            onFinished: win.vpnAskId = ""
        }

        // Log out, restart or shut down: asks once, then goes by itself after a minute
        Glass {
            id: pCard
            kind: "menu"
            visible: win.powerOpen
            anchors.centerIn: parent
            width: 460
            height: pCol.implicitHeight + 48
            focus: visible
            Keys.onEscapePressed: Shell.cancelPower()
            Keys.onReturnPressed: Shell.confirmPower()
            Keys.onEnterPressed: Shell.confirmPower()
            Accessible.role: Accessible.AlertMessage
            Accessible.name: pTitle.text
            readonly property string what: Shell.powerAsk
            // Shutting down with an alarm or timer due within a day (Zirah Clocks): no countdown, Sleep instead
            readonly property var alarm: what === "shutdown" ? Clocks.shutdownAlarm : ({})
            readonly property bool alarmDue: !!alarm.at && Shell.powerSeconds === 0
            readonly property var openApps: {
                const names = []
                for (const w of Shell.windows) if (w.name && names.indexOf(w.name) < 0) names.push(w.name)
                return names
            }
            Column {
                id: pCol
                x: 24; y: 24
                width: parent.width - 48
                spacing: 14
                Row {
                    width: parent.width
                    spacing: 14
                    Rectangle {
                        width: 48; height: 48
                        radius: win.t.popRadius > 0 ? 11 : 0
                        color: Qt.alpha(win.t.danger, win.t.style === "mono" ? 0 : 0.14)
                        border.width: win.t.style === "mono" ? 1 : 0
                        border.color: win.t.danger
                        PathIcon {
                            anchors.centerIn: parent
                            size: 26
                            color: win.t.danger
                            path: pCard.what === "logout" ? "M15 4h4v16h-4 M10 8l-4 4 4 4 M6 12h10"
                                : pCard.what === "restart" ? "M20 11a8 8 0 1 0-2.3 5.7 M20 5v6h-6" : "M12 3v8 M6.4 6.4a8 8 0 1 0 11.2 0"
                        }
                    }
                    Column {
                        width: parent.width - 62
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        Text {
                            id: pTitle
                            width: parent.width; wrapMode: Text.Wrap
                            text: pCard.alarmDue ? (pCard.alarm.timer ? qsTr("Your timer can’t ring while the computer is off") : qsTr("Your alarm at %1 can’t ring while the computer is off").arg(Say.date(new Date(pCard.alarm.at), "HH:mm")))
                                : pCard.what === "logout" ? qsTr("Log out now?") : pCard.what === "restart" ? qsTr("Restart now?") : qsTr("Shut down now?")
                            color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            readonly property string secs: Shell.powerSeconds === 1 ? qsTr("1 second") : qsTr("%1 seconds").arg(Shell.powerSeconds)
                            text: pCard.alarmDue ? (pCard.alarm.name ? "“" + pCard.alarm.name + "”, " : "") + (new Date(pCard.alarm.at).toDateString() === new Date().toDateString() ? qsTr("today") : qsTr("tomorrow"))
                                                   + ". " + qsTr("Asleep, the computer wakes for it.")
                                                   + (Shell.battery.present ? " " + qsTr("Sleep uses about 1% of the battery an hour here; you have %1%.").arg(Shell.battery.percent) : "")
                                : pCard.what === "logout" ? qsTr("Zirah logs you out by itself in %1.").arg(secs)
                                : pCard.what === "restart" ? qsTr("The computer restarts by itself in %1.").arg(secs)
                                : qsTr("The computer shuts down by itself in %1.").arg(secs)
                            color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
                    // Trying Zirah from the install stick: nothing the guest made is kept
                    text: (Shell.userName === "zirah-guest"
                           ? qsTr("You’re trying Zirah: nothing you made is kept. Save what you want onto a stick or a cloud drive first.")
                           : qsTr("Open apps are asked to close first, so they can save your work."))
                          + (pCard.openApps.length ? " " + qsTr("Open now: %1.").arg(pCard.openApps.join(", ")) : "")
                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                }
                // Why not start the computer for the alarm? (Zirah Clocks)
                Rectangle {
                    visible: pCard.alarmDue
                    width: parent.width; height: whyText.implicitHeight + 20
                    radius: win.t.popRadius > 0 ? 8 : 0
                    color: "transparent"; border.width: 1; border.color: win.t.divider
                    Text {
                        id: whyText
                        x: 10; y: 10; width: parent.width - 20; wrapMode: Text.Wrap
                        text: qsTr("Why not start the computer for the alarm? Some computers can switch themselves on at a set time, many laptops can’t, and the disk unlock and login would come first. Zirah doesn’t promise what the hardware decides.")
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
                Rectangle {
                    visible: !pCard.alarmDue
                    width: parent.width; height: 4; radius: win.t.popRadius > 0 ? 2 : 0
                    color: Qt.alpha(win.t.text, 0.12)
                    Rectangle { height: 4; radius: parent.radius; color: win.t.danger; width: parent.width * Shell.powerSeconds / 60 }
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { text: qsTr("Cancel"); onClicked: Shell.cancelPower() }
                    PushButton {
                        danger: !pCard.alarmDue
                        text: pCard.alarmDue ? qsTr("Shut down anyway") : pCard.what === "logout" ? qsTr("Log out now") : pCard.what === "restart" ? qsTr("Restart now") : qsTr("Shut down now")
                        onClicked: Shell.confirmPower()
                    }
                    PushButton {
                        visible: pCard.alarmDue
                        primary: true
                        text: qsTr("Sleep instead")
                        onClicked: { Shell.cancelPower(); Shell.suspend() }
                    }
                }
            }
        }

        // Uninstall
        Glass {
            id: uCard
            kind: "menu"
            visible: win.uninstallOpen
            // An app in a box the person made in Lockers (uninstall.cpp): boxState is what the box said
            readonly property bool ownBox: win.info.kind === "ownbox"
            readonly property string boxState: ownBox ? (win.info.boxState || "") : ""
            readonly property bool entryOnly: ownBox && boxState !== "" && boxState !== "package" && !win.info.blocked
            // "a, b, c and 4 more"
            function some(list) {
                return list.length <= 6 ? list.join(", ") : qsTr("%1 and %n more", "", list.length - 5).arg(list.slice(0, 5).join(", "))
            }
            anchors.centerIn: parent
            width: 460
            height: uCol.implicitHeight + 44
            readonly property bool canGoBehind: win.uState === "busy" && (ownBox || win.info.kind === "box")
            function away() { if (canGoBehind) win.uBehind = true; else Uninstall.cancel() }
            Keys.onEscapePressed: away()
            Accessible.role: Accessible.Dialog
            Accessible.name: uTitle.text
            Column {
                id: uCol
                x: 22; y: 22
                width: parent.width - 44
                spacing: 12
                Row {
                    width: parent.width
                    spacing: 14
                    AppTile { appId: win.info.appId || ""; icon: win.info.icon || ""; size: 52 }
                    Column {
                        width: parent.width - 66
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        Text {
                            id: uTitle
                            width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText   // (names and words from an app or a box)
                            text: win.uState === "loading" ? qsTr("Looking at %1…").arg(win.info.name || "") : (win.info.kind === "windows" ? qsTr("Remove %1 and its files?") : win.info.kind === "site" || win.info.kind === "box" || uCard.entryOnly ? qsTr("Remove %1?") : qsTr("Uninstall %1?")).arg(win.info.name || "")
                            color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                            visible: text !== ""
                            text: [((win.info.name || "") + (win.info.version ? " " + win.info.version : "")), win.info.kindText || "", (win.info.sizeText || "").replace(" ", "\u00a0")].filter(s => s !== "")
                                // (each piece with its own direction, or "49 MB" falls apart between words read from the right)
                                .map((s, i) => Say.rightToLeft ? (i ? "" : "\u200f") + "\u2068" + s + "\u2069" : s).join(" · ")
                            color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                // An app in the person's own box: what goes, and what stays
                Row {
                    id: goesStays
                    visible: win.uState !== "loading" && ["package", "hand", "vital"].indexOf(uCard.boxState) >= 0
                    width: parent.width
                    spacing: 10
                    readonly property int cell: (width - spacing) / 2
                    readonly property int tall: Math.max(goesCol.implicitHeight, staysCol.implicitHeight) + 22
                    // (an inline component sees only what it's given, and singletons)
                    component Side: Rectangle {
                        radius: Theme.t.popRadius > 0 ? Math.min(10, Theme.t.popRadius) : 0
                        color: Theme.t.fieldBg
                        border.width: 1; border.color: Theme.t.fieldBorder
                    }
                    component Head: Text { font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                    component What: Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; color: Theme.t.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    component More: Text { textFormat: Text.PlainText; width: parent.width; wrapMode: Text.Wrap; color: Theme.t.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
                    Side {
                        width: goesStays.cell; height: goesStays.tall
                        AppTile { x: 11; y: 11; appId: win.info.appId || ""; icon: win.info.icon || ""; size: 30 }
                        Column {
                            id: goesCol
                            x: 51; y: 11; width: parent.width - 62
                            spacing: 2
                            Head { text: qsTr("Goes"); color: win.t.danger }
                            What { text: uCard.boxState === "package" ? (win.info.name || "") : qsTr("Its place in Applications") }
                            More {
                                readonly property int parts: win.info.parts || 0
                                visible: text !== ""
                                text: uCard.boxState !== "package" ? "" : win.info.someParts ? qsTr("and the parts only it needed") : parts === 0 ? "" : parts === 1 ? qsTr("and the 1 part only it needed") : qsTr("and the %1 parts only it needed").arg(parts)
                            }
                        }
                    }
                    Side {
                        width: goesStays.cell; height: goesStays.tall
                        Rectangle {
                            x: 11; y: 11; width: 30; height: 30
                            radius: win.t.popRadius > 0 ? 8 : 0
                            color: win.t.style === "mono" ? "#000000" : (win.info.hue || "#64748B")
                            Text { anchors.centerIn: parent; text: win.info.letter || (win.info.box || "?").charAt(0).toUpperCase(); color: "#FFFFFF"; font.family: win.t.font; font.pixelSize: 16; font.weight: Font.Bold }
                        }
                        Column {
                            id: staysCol
                            x: 51; y: 11; width: parent.width - 62
                            spacing: 2
                            Head { text: qsTr("Stays"); color: win.t.muted }
                            What { text: uCard.boxState === "package" ? qsTr("Your box %1").arg(win.info.box || "") : qsTr("The program, in %1").arg(win.info.box || "") }
                            More { text: uCard.boxState === "package" ? qsTr("and your files") : (win.info.boxSystem || ""); visible: text !== "" }
                        }
                    }
                }
                Text {
                    visible: win.uState !== "loading"
                    width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: {
                        const name = win.info.name || ""
                        if (uCard.ownBox) {
                            const b = win.info.box || ""
                            switch (uCard.boxState) {
                            case "package": {
                                const needs = win.info.needsIt || [], others = win.info.otherApps || []
                                let s = qsTr("Zirah uninstalls it in your box %1 and takes it out of Applications and the dock.").arg(b)
                                if (needs.length) s += " " + qsTr("These need it, so they go too: %1.").arg(uCard.some(needs))
                                if (others.length) s += " " + (others.length === 1 ? qsTr("This app goes with it: %1.") : qsTr("These apps go with it: %1.")).arg(uCard.some(others))
                                return s + " " + qsTr("No password: the box is yours.")
                            }
                            case "gone": return qsTr("It’s already gone from your box %1. Only its place in Applications and on the dock is left to clear.").arg(b)
                            case "nobox": return qsTr("Its box %1 isn’t there any more. Only its place in Applications and on the dock is left to clear.").arg(b)
                            case "hand": return qsTr("It was put into your box %1 by hand, not by the box’s software manager, so Zirah can’t uninstall it there.").arg(b)
                            case "vital": return qsTr("Your box %1 needs it to run, so Zirah doesn’t uninstall it there.").arg(b)
                            case "stuck": return qsTr("The software manager in your box %1 can’t uninstall it right now.").arg(b) + (win.info.why ? " " + qsTr("It says: %1").arg(win.info.why) : "")
                            default: return qsTr("Your box %1 didn’t start, so nothing can be uninstalled in it right now.").arg(b) + (win.info.why ? " " + qsTr("It says: %1").arg(win.info.why) : "")
                            }
                        }
                        if (win.info.kind === "site")
                            return win.info.own ? qsTr("It leaves your apps, and its sign-in goes with it. You can make it again from Firefox.")
                                                : qsTr("It leaves your dock. You can add it again any time in Control Panel › Web Apps.")
                        if (win.info.kind === "windows") {
                            // One app, maybe several programs in Applications: they all go
                            const others = (win.info.programs || 1) - 1
                            return (others <= 0 ? qsTr("%1 leaves your apps and the dock, with its C: drive: its own settings and anything it saved in there.").arg(name)
                                  : others === 1 ? qsTr("%1 and its other program leave your apps and the dock, with its C: drive: its own settings and anything it saved in there.").arg(name)
                                  : qsTr("%1 and its %2 other programs leave your apps and the dock, with its C: drive: its own settings and anything it saved in there.").arg(name).arg(others))
                                + " " + qsTr("Files in your own folders stay where they are. No password: it’s yours.")
                        }
                        if (win.info.kind === "local")
                            return win.info.appFile ? qsTr("%1 goes to the Trash, so you can still put it back.").arg(name)
                                                    : qsTr("Its entry goes to the Trash, so you can still put it back.")
                        if (win.info.kind === "box") {
                            const parts = win.info.parts || 0
                            let s = win.info.appImage ? qsTr("Zirah takes %1 out of the %2.").arg(name).arg(win.info.boxTitle || "")
                                  : parts === 0 ? qsTr("Zirah takes it out of the %1.").arg(win.info.boxTitle || "")
                                  : parts === 1 ? qsTr("Zirah takes it out of the %1, with the 1 part it needed.").arg(win.info.boxTitle || "")
                                  : qsTr("Zirah takes it out of the %1, with the %2 parts it needed.").arg(win.info.boxTitle || "").arg(parts)
                            if (win.info.repo) s = s.replace(/\.$/, "") + " " + qsTr("and its own repository.")
                            if (win.info.lastApp) s += " " + qsTr("It’s the box’s last app, so the box goes too.")
                            return s + " " + qsTr("Your files in your folders stay where they are. No password: the box is yours.")
                        }
                        if (win.info.kind === "flatpak")
                            return win.info.system ? qsTr("%1 is removed for everyone on this computer. You can install it again from Zirah Store.").arg(name)
                                                   : qsTr("%1 is removed from your account; you installed it just for you, so no password.").arg(name)
                        const onlyIt = (win.info.onlyIt || []).length
                        const needsIt = win.info.needsIt || []
                        let s = onlyIt === 0 ? qsTr("%1 is removed for everyone on this computer.").arg(name)
                              : onlyIt === 1 ? qsTr("%1 and the 1 package only it uses are removed for everyone on this computer.").arg(name)
                                             : qsTr("%1 and the %2 packages only it uses are removed for everyone on this computer.").arg(name).arg(onlyIt)
                        if (needsIt.length) s += " " + qsTr("These need it, so they go too: %1.").arg(needsIt.join(", "))
                        return s + " " + qsTr("There is no undo; you can install it again from Software.")
                    }
                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
                }
                // Settings and data in the home folder
                Item {
                    visible: win.uState !== "loading" && (win.info.dataFolders || []).length > 0
                    width: parent.width
                    height: dataCol.implicitHeight
                    Rectangle {
                        id: box
                        y: 1
                        width: 18; height: 18; radius: win.t.popRadius > 0 ? 4 : 0
                        color: deleteData.checked ? (win.t.style === "mono" ? "#000000" : win.t.accent) : win.t.fieldBg
                        border.width: 1; border.color: deleteData.checked ? color : win.t.fieldBorder
                        PathIcon { anchors.centerIn: parent; visible: deleteData.checked; size: 12; lineWidth: 3; path: "M5 12l5 5L20 7"; color: "#FFFFFF" }
                    }
                    Column {
                        id: dataCol
                        x: 28; width: parent.width - 28
                        spacing: 2
                        Text { width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: win.info.kind === "site" ? qsTr("Also sign out") : win.info.kind === "box" || uCard.ownBox ? qsTr("Also remove its settings, in the box’s home") : qsTr("Also delete my %1 settings and data").arg(win.info.name || ""); color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: win.info.kind === "site" ? qsTr("Forgets its sign-in and settings. Leave this off to come back signed in.")
                                : win.info.kind === "box" || uCard.ownBox ? qsTr("%1 in the box’s home. They go to the Trash only if you tick this.").arg(win.info.dataText || "")
                                : qsTr("%1 in your home folder. They go to the Trash. Leave this off to keep them if you reinstall.").arg(win.info.dataText || "")
                            color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    MouseArea {
                        id: deleteData
                        property bool checked: false
                        anchors.fill: parent
                        onClicked: checked = !checked
                        Connections { target: win; function onUninstallOpenChanged() { deleteData.checked = false } }
                        Accessible.role: Accessible.CheckBox
                        Accessible.checked: checked
                        Accessible.name: qsTr("Also delete my settings and data")
                    }
                }
                // The administrator's password
                Column {
                    visible: win.uState !== "loading" && win.info.needsAdmin === true
                    width: parent.width
                    spacing: 8
                    Rectangle { width: parent.width; height: 1; color: win.t.divider }
                    Row {
                        spacing: 8
                        PathIcon { y: 1; size: 16; path: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3"; color: win.t.text }
                        Text { text: qsTr("An administrator’s password is needed"); color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: win.info.admin ? qsTr("Password for %1 (administrator)").arg(win.info.admin)
                                             : qsTr("This computer has no administrator yet, so this app can’t be uninstalled here.")
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Field {
                        id: password
                        visible: !!win.info.admin
                        width: parent.width
                        name: qsTr("Administrator’s password")
                        warn: Uninstall.error !== ""
                        input.echoMode: TextInput.Password
                        input.enabled: win.uState === "ask"
                        onAccepted: uninstallButton.clicked()
                        Keys.onEscapePressed: uCard.away()
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        readonly property string where: ({ Trash: qsTr("the Trash"), dock: qsTr("the dock"), launcher: qsTr("the launcher"), Software: qsTr("Control Panel") })[win.info.from] || qsTr("the desktop")
                        text: win.info.kind === "flatpak" ? qsTr("Asked by Zirah Store’s helper, from %1 · removes %2 for every account").arg(where).arg(win.info.appId || "")
                            : qsTr("Asked by Zirah’s Software helper, from %1 · removes the package “%2”").arg(where).arg(win.info.package || "")
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                Text {
                    visible: Uninstall.error !== ""
                    width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: Uninstall.error
                    color: win.t.danger; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
                Item {
                    width: parent.width; height: 34
                    Text {
                        visible: win.uState === "busy"
                        anchors.verticalCenter: parent.verticalCenter
                        text: Admin.checking ? qsTr("Checking the password…") : qsTr("Uninstalling…")
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Row {
                        anchors.right: parent.right
                        spacing: 8
                        FButton { text: win.info.blocked || uCard.canGoBehind ? qsTr("Close") : qsTr("Cancel"); enabled: win.uState !== "busy" || uCard.canGoBehind; onClicked: uCard.away() }
                        FButton {
                            visible: !!win.info.blocked
                            text: qsTr("Open Lockers")
                            onClicked: { Uninstall.cancel(); Shell.launch("org.zirah.Lockers") }
                        }
                        FButton {
                            id: uninstallButton
                            visible: !win.info.blocked
                            text: win.info.kind === "site" || win.info.kind === "box" || win.info.kind === "windows" || uCard.entryOnly ? qsTr("Remove") : qsTr("Uninstall")
                            danger: true
                            enabled: win.uState === "ask" && (win.info.needsAdmin !== true || (!!win.info.admin && password.text !== ""))
                            onClicked: if (enabled) Uninstall.confirm(password.text, deleteData.checked)
                        }
                    }
                }
            }
        }

        // Any other program asking for an administrator. sudo (run0) says what
        // is being approved: the app it was started from and the command, read
        // by the agent from the process polkit names (polkitagent.cpp)
        Glass {
            id: adminCard
            kind: "menu"
            visible: win.adminOpen
            anchors.centerIn: parent
            width: 420
            height: aCol.implicitHeight + 44
            readonly property bool sudo: Admin.request.command !== undefined
            readonly property string asker: Admin.request.app || qsTr("A program")
            readonly property string asWhom: Admin.request.asUser || ""
            // Their own password, not an administrator's (clearing their older versions, their fingerprints)
            readonly property bool own: Admin.request.own === true
            readonly property string title: own ? qsTr("Your password is needed") : !sudo ? qsTr("An administrator’s password is needed")
                : Admin.request.doubt || Admin.request.unsaid ? (asWhom ? qsTr("%1 wants to run something as %2").arg(asker).arg(asWhom)
                                                : qsTr("%1 wants to run something as administrator").arg(asker))
                : Admin.request.shell ? (asWhom ? qsTr("%1 wants a shell as %2").arg(asker).arg(asWhom)
                                                : qsTr("%1 wants a shell as administrator").arg(asker))
                : (asWhom ? qsTr("%1 wants to run as %2:").arg(asker).arg(asWhom)
                          : qsTr("%1 wants to run as administrator:").arg(asker))
            property bool showAll: false
            property bool showDetails: false
            onVisibleChanged: { showAll = false; showDetails = false }
            Accessible.role: Accessible.Dialog
            Accessible.name: title
            Accessible.description: Admin.request.unsaid === true ? (unsaid.text + " " + Admin.request.command).trim()
                : sudo && !Admin.request.shell ? Admin.request.command : (Admin.request.message || "")
            Column {
                id: aCol
                x: 22; y: 22
                width: parent.width - 44
                spacing: 10
                Row {
                    width: parent.width
                    spacing: 14
                    Rectangle {
                        width: 44; height: 44; radius: win.t.tileRadius
                        color: win.t.style === "mono" ? "#FFFFFF" : win.t.accent
                        border.width: win.t.style === "mono" ? 1 : 0; border.color: "#000000"
                        PathIcon { anchors.centerIn: parent; size: 22; lineWidth: 2; path: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3"; color: win.t.style === "mono" ? "#000000" : "#FFFFFF" }
                    }
                    Column {
                        width: parent.width - 58
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 3
                        Text { width: parent.width; wrapMode: Text.Wrap; text: adminCard.title; color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: !adminCard.sudo ? (Admin.request.message || "")
                                  : adminCard.asWhom ? qsTr("With %1’s files and rights. Allow it only if you started it.").arg(adminCard.asWhom)
                                  : qsTr("With full control of this computer. Allow it only if you started it.")
                            color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                // Something reached into run0 (traced, its own libraries): the command can't be vouched for
                Text {
                    visible: adminCard.sudo && Admin.request.doubt === true
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Another program is reaching into this request, so Zirah can’t say what it will really run. Cancel unless you’re sure.")
                    color: win.t.danger; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                }
                // A service of the program's own, or a long command that pkexec shortened
                Text {
                    id: unsaid
                    visible: adminCard.sudo && Admin.request.unsaid === true && Admin.request.doubt !== true
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Zirah can’t say what it will really run. Cancel unless you’re sure.")
                    color: win.t.danger; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                }
                // The command, as run0 sent it: two lines, then "Show all"
                Rectangle {
                    visible: adminCard.sudo && Admin.request.shell !== true && Admin.request.command !== ""
                    z: cmdHover.containsMouse ? 5 : 0   // its tip over the fields below
                    width: parent.width
                    height: cmdText.height + 16 + (cmdMore.visible ? cmdMore.height + 4 : 0)
                    radius: win.t.style === "mono" || win.t.style === "unix" || win.t.style === "gray" ? 0 : Math.min(8, win.t.tileRadius)
                    color: win.t.style === "mono" ? "#FFFFFF" : (win.t.dark ? Qt.rgba(1, 1, 1, 0.07) : Qt.rgba(0, 0, 0, 0.05))
                    border.width: 1
                    border.color: win.t.style === "mono" ? "#000000" : Qt.alpha(win.t.text, 0.14)
                    Text {
                        id: cmdText
                        x: 10; y: 8
                        width: parent.width - 20
                        text: Admin.request.command || ""
                        textFormat: Text.PlainText
                        wrapMode: Text.WrapAnywhere
                        maximumLineCount: adminCard.showAll ? 400 : 2
                        elide: Text.ElideRight
                        opacity: Admin.request.doubt === true ? 0.6 : 1
                        color: win.t.text
                        font.family: win.t.monoFont || "DejaVu Sans Mono"
                        font.pixelSize: Theme.fs(13)
                        // The whole command on hover, when it doesn't fit
                        MouseArea { id: cmdHover; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.NoButton }
                    }
                    Text {
                        id: cmdMore
                        visible: cmdText.truncated || adminCard.showAll
                        x: 10; anchors.top: cmdText.bottom; anchors.topMargin: 4
                        text: adminCard.showAll ? qsTr("Show less") : qsTr("Show all")
                        color: win.t.accent; font.family: win.t.font; font.pixelSize: Theme.fs(11); font.underline: moreMouse.containsMouse
                        Accessible.role: Accessible.Button
                        Accessible.name: text
                        MouseArea { id: moreMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: adminCard.showAll = !adminCard.showAll }
                    }
                    Rectangle {
                        visible: cmdHover.containsMouse && cmdText.truncated
                        z: 10
                        x: 0; y: parent.height + 4
                        width: parent.width
                        height: cmdTip.implicitHeight + 16
                        radius: parent.radius
                        color: win.t.style === "mono" ? "#FFFFFF" : (win.t.dark ? "#2A2C31" : "#FBFBFC")
                        border.width: 1
                        border.color: win.t.style === "mono" ? "#000000" : Qt.alpha(win.t.text, 0.2)
                        Text {
                            id: cmdTip
                            x: 10; y: 8
                            width: parent.width - 20
                            text: Admin.request.command || ""
                            textFormat: Text.PlainText
                            wrapMode: Text.WrapAnywhere
                            color: win.t.text
                            font.family: win.t.monoFont || "DejaVu Sans Mono"
                            font.pixelSize: Theme.fs(13)
                        }
                    }
                }
                // Fingerprint login: a finger answers this card too (at Standard;
                // never for changing fingers or passwords: the broker decides)
                Rectangle {
                    visible: Admin.finger !== ""
                    width: parent.width
                    height: adminFinger.implicitHeight + 20
                    radius: win.t.tileRadius
                    color: win.t.style === "mono" ? "#FFFFFF" : Qt.alpha(adminFinger.ink, win.t.dark ? 0.10 : 0.06)
                    border.width: 1
                    border.color: win.t.style === "mono" ? "#000000" : Qt.alpha(adminFinger.ink, 0.35)
                    FingerZone {
                        id: adminFinger
                        x: 10; y: 10
                        width: parent.width - 20
                        compact: true
                        state: Admin.finger
                        tries: Admin.fingerTries
                        text: (adminCard.own ? qsTr("%1 · or type the password below, whichever comes first") : qsTr("%1 (administrator) · or type the password below, whichever comes first")).arg(Admin.request.user || "")
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: (adminCard.own ? qsTr("Password for %1") : qsTr("Password for %1 (administrator)")).arg(Admin.request.user || "")
                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
                Field {
                    id: adminPassword
                    width: parent.width
                    name: adminCard.own ? qsTr("Your password") : qsTr("Administrator’s password")
                    warn: Admin.error !== ""
                    input.echoMode: TextInput.Password
                    input.enabled: !Admin.checking
                    onAccepted: allowButton.clicked()
                    Keys.onEscapePressed: Admin.cancel()
                }
                Text {
                    visible: Admin.error !== ""
                    width: parent.width; wrapMode: Text.Wrap
                    text: Admin.error
                    color: win.t.danger; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
                // Who asks; polkit's own names for it only when wanted
                Row {
                    width: parent.width
                    spacing: 8
                    Text {
                        id: askedBy
                        visible: text !== ""
                        width: Math.min(implicitWidth, parent.width - askedMore.implicitWidth - 8)
                        wrapMode: Text.Wrap
                        text: Admin.request.action === "org.zirah.software.box"
                              ? qsTr("Asked by the Installer · puts an app Zirah can’t check into your apps box")
                              : Admin.request.action === "org.zirah.software.windows"
                              ? qsTr("Asked by the Installer · adds a Windows app, walled off on its own C: drive")
                              : adminCard.sudo ? ""   // (the title says it)
                              : Admin.request.app || Admin.request.program ? qsTr("Asked by %1").arg(Admin.request.app || Admin.request.program) : ""
                        color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Text {
                        id: askedMore
                        text: qsTr("Details")
                        color: win.t.accent; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.underline: askedMouse.containsMouse
                        Accessible.role: Accessible.Button
                        Accessible.name: text
                        Accessible.onPressAction: adminCard.showDetails = !adminCard.showDetails
                        MouseArea { id: askedMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: adminCard.showDetails = !adminCard.showDetails }
                    }
                }
                Text {
                    visible: adminCard.showDetails
                    width: parent.width; wrapMode: Text.WrapAnywhere
                    textFormat: Text.PlainText
                    text: Admin.request.program === "run0" ? qsTr("sudo (run0) · runs as its own system service · %1").arg(Admin.request.action || "")
                          : (Admin.request.program ? Admin.request.program + " · " : "") + (Admin.request.action || "")
                    color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(11)
                }
                Item {
                    width: parent.width; height: 34
                    Row {
                        anchors.right: parent.right
                        spacing: 8
                        FButton { text: qsTr("Cancel"); onClicked: Admin.cancel() }
                        FButton {
                            id: allowButton
                            text: Admin.checking ? qsTr("Checking…") : qsTr("Allow")
                            primary: true
                            enabled: !Admin.checking && adminPassword.text !== ""
                            onClicked: if (enabled) Admin.respond(adminPassword.text)
                        }
                    }
                }
            }
        }
    }

    // ---- notes: done, or part of Zirah ---------------------------------------------------
    Timer { id: noteTimer; interval: 9000; onTriggered: if (!noteMouse.containsMouse) Uninstall.dismiss(); else restart() }
    Glass {
        id: note
        kind: "menu"
        opacity: win.noteOpen ? 1 : 0
        visible: opacity > 0
        width: 380
        height: nCol.implicitHeight + 32
        x: Math.round((win.width - width) / 2)
        y: win.height - height - (Shell.dockPosition === "bottom" ? 104 : 24)
        onXChanged: win.updateInput()
        onYChanged: win.updateInput()
        onWidthChanged: win.updateInput()
        onHeightChanged: win.updateInput()
        MouseArea { id: noteMouse; anchors.fill: parent; hoverEnabled: true }
        Row {
            id: nCol
            x: 16; y: 16
            width: parent.width - 32
            spacing: 12
            AppTile { appId: win.info.appId || ""; icon: win.info.icon || ""; size: 40 }
            Column {
                width: parent.width - 52 - 26
                spacing: 3
                Text {
                    width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    text: win.uState === "done" ? (win.info.kind === "windows" || uCard.entryOnly ? qsTr("%1 was removed") : qsTr("%1 was uninstalled")).arg(win.info.name || "") : qsTr("%1 is part of Zirah").arg(win.info.name || "")
                    color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText
                    visible: text !== ""
                    text: win.uState === "done" ? Uninstall.doneText
                          : (win.info.reason || (Shell.pinned.indexOf(win.info.appId) >= 0 ? qsTr("It can’t be uninstalled. You can take it off the dock instead.")
                                                                                           : qsTr("It can’t be uninstalled.")))
                    color: win.t.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
                FButton {
                    visible: win.uState === "builtin" && Shell.pinned.indexOf(win.info.appId) >= 0
                    text: qsTr("Remove from dock")
                    onClicked: { Shell.togglePinned(win.info.appId); Uninstall.dismiss() }
                }
            }
            Item {
                width: 14; height: 14
                PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.2; path: "M6 6l12 12 M18 6L6 18"; color: win.t.muted }
                MouseArea { anchors.fill: parent; anchors.margins: -8; onClicked: Uninstall.dismiss() }
                Accessible.role: Accessible.Button
                Accessible.name: qsTr("Close")
            }
        }
    }
}
