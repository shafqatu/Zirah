import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Nearby
import "Glyphs.js" as G

// Nearby Share, as on the canvas board "Nearby Share", in the window USB
// Maker draws: the theme's backdrop with the sidebar and the page floating
// on it. Pages: Send (the room), Received, Devices you know, Who can send,
// How it works. Files dropped anywhere on the window are ready to send.
Window {
    id: win
    width: 1100; height: 720
    minimumWidth: 860; minimumHeight: 560
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Nearby Share")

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
    readonly property var c: Theme.c
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property bool mono: t.style === "mono"
    readonly property bool dark: Theme.dark
    readonly property var st: Nearby.status
    readonly property string mode: st.mode || "known"
    property real now: Date.now() / 1000
    property string sheet: ""            // "", text, code, address, pick, name
    property string pickFor: ""          // a device to send to once files are picked
    Timer { interval: 1000; repeat: true; running: true; onTriggered: win.now = Date.now() / 1000 }

    // Words and fills in a tone that reads on this theme's page
    function tone(name) {
        switch (name) {
        case "ok": return mono ? c.text : (dark ? Qt.lighter(c.ok, 1.25) : Qt.darker(c.ok, 1.35))
        case "warn": return mono ? c.text : (dark ? Qt.lighter(c.warn, 1.2) : Qt.darker(c.warn, 1.6))
        case "bad": return mono ? c.text : (dark ? Qt.lighter(c.bad, 1.3) : c.bad)
        case "accent": return mono ? c.text : (dark ? Qt.lighter(c.accent, 1.2) : Qt.darker(c.accent, 1.08))
        default: return c.text
        }
    }
    function fill(name) {
        return mono ? c.text : name === "ok" ? c.ok : name === "warn" ? c.warn : name === "bad" ? c.bad : c.accent
    }
    function soft(name, a) { return mono ? "transparent" : Qt.alpha(fill(name), a === undefined ? (dark ? 0.2 : 0.13) : a) }
    function ago(secs) {
        if (!secs) return ""
        const d = win.now - secs
        if (d < 60) return qsTr("now")
        if (d < 3600) return qsTr("%n min ago", "", Math.floor(d / 60))
        const when = new Date(secs * 1000), today = new Date()
        if (when.toDateString() === today.toDateString()) return Qt.formatTime(when, "hh:mm")
        return Qt.formatDate(when, "d MMM")
    }
    // "1 item", "5 items" (qsTr's %n needs a translation file to drop its "(s)")
    function plural(n, one, many) { return (n === 1 ? one : many).arg(n) }
    function deviceName(d) { return (d && (d.myName || d.alias)) || qsTr("A device") }
    // The job going to a device now, if any
    function jobFor(peerId) {
        for (const j of Nearby.jobs) if (j.peer === peerId) return j
        return null
    }
    readonly property var codeJob: {
        for (const j of Nearby.jobs) if (j.state === "code") return j
        return null
    }
    onCodeJobChanged: if (codeJob && sheet === "") { sheet = "code"; codeSheet.reset() }

    Connections {
        target: Nearby
        function onShowRequested() {
            if (win.visibility === Window.Minimized) win.showNormal()
            win.raise()
            win.requestActivate()
        }
        // A link from Firefox: in this window's sheet when the window was just
        // opened for it; else in a small window of its own, which comes to the
        // front (Firefox hands over no activation token, so this one can't)
        function onComposeRequested(text, title, here) {
            if (here) {
                win.sheet = "text"
                composeSheet.reset(text, title)
            } else {
                composeWindow.open(text, title)
            }
        }
    }
    // (made before this window's list, whose list then comes first for pictures: ZIRAH_COMMANDS_SHOW)
    ComposeWindow { id: composeWindow }

    // ---- commands: one list (CommandList.qml) for the menu button, F10, the top bar and the check ----
    // Received files act on the one chosen on the Received page; the devices
    // nearby and the devices you know are listed in submenus by name
    readonly property var received: Nearby.history.filter(h => h.dir === "in")
    // The received file chosen on the Received page ({item, entry}), or null
    readonly property var chosenFile: Nearby.page === "received" && pageLoader.item && pageLoader.item.selected ? pageLoader.item.selected : null
    CommandList {
        id: commands
        window: win
        appName: qsTr("Nearby Share")
        helpAbout: "app:org.zirah.Nearby"
        spelling: true     // Edit › Next Misspelt Word, Check Spelling Here (SpellCheck.qml)
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"),
                { id: "device", title: qsTr("Device"), icon: G.phone }]
        entries: () => {
            const peers = Nearby.peers
            const known = Nearby.known
            const pickFile = qsTr("Choose a received file on the Received page")
            const net = win.st.network || {}
            const here = (win.st.hereUntil || 0) > win.now
            const sending = peers.filter(p => p.job && (p.job.state === "asking" || p.job.state === "sending"))
            const stops = sending.length > 0
                ? sending.map(p => ({ id: "stop:" + p.job.id, menu: "device", label: qsTr("Stop Sending to %1").arg(win.deviceName(p)),
                                      words: qsTr("cancel") }))
                : [{ id: "stopSend", menu: "device", label: qsTr("Stop Sending"), enabled: false, reason: qsTr("Nothing is being sent"),
                     words: qsTr("cancel") }]
            const noKnown = qsTr("No devices you know yet")
            return [
                { id: "addFiles", menu: "file", label: qsTr("Add Files…"), shortcut: "Ctrl+O", words: qsTr("pick choose open photos") },
                { id: "sendText", menu: "file", label: qsTr("Send Text or a Link…"), words: qsTr("message url") },
                { id: "shareLink", menu: "file", label: qsTr("Share by Link…"), words: qsTr("qr code phone without localsend browser") },
                { id: "stopLink", menu: "file", label: qsTr("Stop Sharing by Link"), enabled: !!Nearby.link.open,
                  reason: qsTr("Nothing is shared by link") },
                { separator: true, menu: "file" },
                { id: "openReceived", menu: "file", label: qsTr("Open"), enabled: !!win.chosenFile, reason: pickFile },
                { id: "showReceived", menu: "file", label: qsTr("Show in Files"), enabled: !!win.chosenFile, reason: pickFile,
                  words: qsTr("folder reveal where") },
                { id: "trashReceived", menu: "file", label: qsTr("Move to Trash"), enabled: !!win.chosenFile && !!win.chosenFile.item.program,
                  reason: win.chosenFile ? qsTr("Only for a program that came in") : pickFile, words: qsTr("delete remove") },
                { separator: true, menu: "file" },
                { id: "openFolder", menu: "file", label: qsTr("Open the Received Folder"), words: qsTr("saved downloads where") },

                { id: "clearPending", menu: "edit", label: qsTr("Clear Picked Files"), enabled: Nearby.pending.length > 0,
                  reason: qsTr("Nothing is picked"), words: qsTr("remove empty") },
                { id: "clearHistory", menu: "edit", label: qsTr("Clear the Received List"), enabled: win.received.length > 0,
                  reason: qsTr("Nothing has come in"), words: qsTr("history forget") },

                { id: "page:send", menu: "view", label: qsTr("Send"), checked: Nearby.page === "send", words: qsTr("room nearby") },
                { id: "page:received", menu: "view", label: qsTr("Received", "Nearby Share: the list of what others sent to this computer"), checked: Nearby.page === "received", words: qsTr("history") },
                { id: "page:devices", menu: "view", label: qsTr("Devices You Know"), checked: Nearby.page === "devices", words: qsTr("known trusted") },
                { id: "page:who", menu: "view", label: qsTr("Who Can Send"), checked: Nearby.page === "who", words: qsTr("settings receive code") },
                { id: "page:how", menu: "view", label: qsTr("How It Works"), checked: Nearby.page === "how", words: qsTr("help") },

                // (search finds a submenu's own rows only: they say what they do)
                { id: "sendTo", menu: "device", label: qsTr("Send to a Device"), enabled: peers.length > 0, reason: qsTr("No device is nearby yet"),
                  submenu: peers.map(p => {
                      const busy = !!p.job && (p.job.state === "asking" || p.job.state === "sending")
                      return { id: "sendTo:" + p.id, label: (Nearby.pending.length > 0 ? qsTr("Send to %1") : qsTr("Send to %1…")).arg(win.deviceName(p)),
                               enabled: !busy, reason: qsTr("Sending to it now"), words: qsTr("phone computer share") }
                  }) },
                ...stops,
                { id: "lookHarder", menu: "device", label: qsTr("Look Harder"), words: qsTr("search scan find refresh") },
                { id: "byAddress", menu: "device", label: qsTr("Add by Address…"), words: qsTr("ip network manual") },
                { separator: true, menu: "device" },
                { id: "who", menu: "device", label: qsTr("Who Can Send"),
                  submenu: [{ id: "mode:off", label: qsTr("No One"), checked: win.mode === "off", words: qsTr("who can send receive off") },
                            { id: "mode:known", label: qsTr("Devices You Know"), checked: win.mode === "known", words: qsTr("who can send receive") },
                            { id: "mode:everyone", label: qsTr("Everyone Here for 10 Minutes"), checked: win.mode === "everyone",
                              words: qsTr("who can send receive code") }] },
                { id: "useHere", menu: "device", label: qsTr("Use Here for 10 Minutes"),
                  enabled: !!net.id && !net.trusted && !here && win.mode !== "off",
                  reason: !net.id ? qsTr("Not on a network") : net.trusted ? qsTr("This network is trusted already")
                        : here ? qsTr("Open here already") : qsTr("No one can send now"),
                  words: qsTr("untrusted network open") },
                { id: "yourName", menu: "device", label: qsTr("Your Name on Other Devices…"), words: qsTr("rename this computer") },
                { separator: true, menu: "device" },
                { id: "autoAccept", menu: "device", label: qsTr("Accept Without Asking"), enabled: known.length > 0, reason: noKnown,
                  submenu: known.map(k => ({ id: "auto:" + k.fingerprint, label: win.deviceName(k), checked: !!k.autoAccept,
                                             words: qsTr("accept without asking trust automatic") })) },
                { id: "rename", menu: "device", label: qsTr("Rename a Device"), enabled: known.length > 0, reason: noKnown,
                  submenu: known.map(k => ({ id: "rename:" + k.fingerprint, label: qsTr("Rename %1…").arg(win.deviceName(k)) })) },
                { id: "forget", menu: "device", label: qsTr("Forget a Device"), enabled: known.length > 0, reason: noKnown,
                  submenu: known.map(k => ({ id: "forget:" + k.fingerprint, label: qsTr("Forget %1", "Nearby Share: stop knowing a phone or computer (%1)").arg(win.deviceName(k)),
                                             words: qsTr("remove untrust") })) },
                { id: "keep", menu: "device", label: qsTr("Keep a Device"), enabled: Nearby.notKept.length > 0,
                  reason: qsTr("No device sent with the code lately"),
                  submenu: Nearby.notKept.map(k => ({ id: "keep:" + k.fingerprint, label: qsTr("Keep %1", "Nearby Share: keep knowing a phone or computer (%1)").arg(win.deviceName(k)),
                                                      words: qsTr("trust save code") })) }
            ]
        }
        onTriggered: (id) => win.run(id)
    }
    // A button's tip: its command's name and keys (HoverTip asks the window)
    function tipOf(id) { return commands.tipOf(id) }
    // Every command, from the menus, the buttons and the keys
    function run(id) {
        const at = id.indexOf(":")
        const what = at > 0 ? id.slice(0, at) : id
        const arg = at > 0 ? id.slice(at + 1) : ""
        switch (what) {
        case "addFiles": pickFor = ""; sheet = "pick"; break
        case "sendText": sheet = "text"; composeSheet.reset(); break
        case "shareLink": sheet = "link"; break
        case "stopLink": Nearby.stopLink(); break
        case "openReceived": if (chosenFile) Nearby.openFile(chosenFile.item.path); break
        case "showReceived": if (chosenFile) Nearby.showInFiles(chosenFile.item.path); break
        case "trashReceived": if (chosenFile && chosenFile.item.program) Nearby.trash(chosenFile.item.path); break
        case "openFolder": Nearby.showInFiles(st.saveDir || ""); break
        case "clearPending": Nearby.clearPending(); break
        case "clearHistory": Nearby.clearHistory(); break
        case "page": Nearby.page = arg; break
        case "sendTo":
            // As a click on the device: what's picked goes to it, or files are picked for it
            if (arg === "") break
            if (Nearby.pending.length > 0) { Nearby.send(arg); Nearby.clearPending(); break }
            pickFor = arg
            sheet = "pick"
            break
        case "stop": Nearby.cancel(arg); break
        case "lookHarder": Nearby.lookHarder(); break
        case "byAddress": sheet = "address"; addressSheet.reset(); break
        case "mode": Nearby.setMode(arg); break
        case "useHere": Nearby.useHere(); break
        case "yourName":
            Nearby.page = "who"
            Qt.callLater(() => { if (pageLoader.item && pageLoader.item.focusName) pageLoader.item.focusName() })
            break
        case "auto": {
            const k = Nearby.known.find(x => x.fingerprint === arg)
            if (k) Nearby.setAutoAccept(arg, !k.autoAccept)
            break
        }
        case "rename":
            if (arg === "") break
            Nearby.page = "devices"
            Qt.callLater(() => { if (pageLoader.item && pageLoader.item.startRename) pageLoader.item.startRename(arg) })
            break
        case "forget": if (arg !== "") Nearby.forget(arg); break
        case "keep": if (arg !== "") Nearby.keep(arg); break
        }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Escape"; enabled: win.sheet !== "" && !commands.shown; onActivated: win.sheet = "" }
    Shortcut { sequence: "Ctrl+O"; onActivated: win.run("addFiles") }

    component SideRow: Rectangle {
        id: row
        property bool on: false
        property string glyph: ""
        property string label: ""
        property string value: ""
        signal activated()
        readonly property color ink: on ? win.t.selText : win.t.sideText
        readonly property color flat: on ? win.t.selBg : (rowMouse.containsMouse || activeFocus ? win.t.sideHover : "transparent")
        width: parent ? parent.width : 0; height: 34
        radius: win.c.itemRadius
        gradient: Gradient {
            GradientStop { position: 0; color: row.on && win.t.selGrad.length === 2 ? win.t.selGrad[0] : row.flat }
            GradientStop { position: 1; color: row.on && win.t.selGrad.length === 2 ? win.t.selGrad[1] : row.flat }
        }
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: label + (value !== "" ? ", " + value : "")
        Keys.onReturnPressed: activated()
        Keys.onSpacePressed: activated()
        Rectangle {
            x: 6; anchors.verticalCenter: parent.verticalCenter
            width: 24; height: 24; radius: win.c.square ? 0 : 5
            color: row.on ? (win.mono ? win.t.selText : win.c.accent) : Qt.alpha(row.ink, win.mono ? 0 : 0.08)
            border.width: win.mono && !row.on ? 1 : 0; border.color: row.ink
            PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2.2; path: row.glyph; color: row.on ? (win.mono ? win.t.selBg : "#FFFFFF") : row.ink }
        }
        Text {
            x: 40; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - valueText.width - 14; elide: Text.ElideRight
            text: row.label; color: row.ink
            font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: row.on ? Font.DemiBold : Font.Normal
        }
        Text {
            id: valueText
            anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
            text: row.value; color: row.on ? win.t.selText : win.t.sideMuted
            font.family: win.t.font; font.pixelSize: Theme.fs(11.5)
        }
        MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; onClicked: row.activated() }
    }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            commands: commands
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }

        // ---- the sidebar
        Panel {
            id: sidebar
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 222
            height: frame.height - y - frame.gap
            Column {
                x: 10; y: 14
                width: parent.width - 20
                spacing: 2
                Item {
                    width: parent.width; height: 56
                    AppIcon { id: mark; x: 4; anchors.verticalCenter: parent.verticalCenter; appId: "org.zirah.Nearby"; size: 40 }
                    Column {
                        anchors.left: mark.right; anchors.leftMargin: 11; anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Nearby Share"); color: win.t.sideText
                               font.family: win.t.font; font.pixelSize: Theme.fs(15.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
                        Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; text: qsTr("Phones and computers nearby"); color: win.t.sideMuted
                               font.family: win.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                }
                Item { width: 1; height: 6 }
                SideRow { readonly property string command: "page:send"
                          glyph: G.radar; label: qsTr("Send"); value: Nearby.peers.length > 0 ? qsTr("%1 nearby").arg(Nearby.peers.length) : ""
                          on: Nearby.page === "send"; onActivated: win.run(command) }
                SideRow { readonly property string command: "page:received"
                          glyph: G.inbox; label: qsTr("Received", "Nearby Share: the list of what others sent to this computer"); value: win.received.length || ""
                          on: Nearby.page === "received"; onActivated: win.run(command) }
                SideRow { readonly property string command: "page:devices"
                          glyph: G.devices; label: qsTr("Devices you know"); value: Nearby.known.length || ""
                          on: Nearby.page === "devices"; onActivated: win.run(command) }
                Text { leftPadding: 8; topPadding: 14; bottomPadding: 4; text: qsTr("Settings"); color: win.t.sideMuted
                       font.family: win.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading }
                SideRow { readonly property string command: "page:who"
                          glyph: G.people; label: qsTr("Who can send"); on: Nearby.page === "who"; onActivated: win.run(command) }
                SideRow { readonly property string command: "page:how"
                          glyph: G.book; label: qsTr("How it works"); on: Nearby.page === "how"; onActivated: win.run(command) }
            }

            // Receiving, as Quick settings shows it too
            Rectangle {
                id: recv
                x: 10; width: parent.width - 20
                y: parent.height - height - 10
                height: recvCol.implicitHeight + 22
                radius: win.c.square ? 0 : 9
                color: win.dark ? Qt.rgba(1, 1, 1, 0.06) : win.mono ? "transparent" : Qt.rgba(1, 1, 1, 0.62)
                border.width: 1
                border.color: win.dark ? Qt.rgba(1, 1, 1, 0.1) : win.mono ? win.t.sideText : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)
                readonly property bool everyone: win.mode === "everyone"
                Column {
                    id: recvCol
                    x: 11; y: 11; width: parent.width - 22
                    spacing: 8
                    Row {
                        spacing: 8
                        Rectangle {
                            width: 10; height: 10; radius: win.c.square ? 0 : 5; anchors.verticalCenter: parent.verticalCenter
                            color: win.mode === "off" || !win.st.listening ? (win.mono ? "transparent" : "#94A3B8") : win.fill(recv.everyone ? "warn" : "ok")
                            border.width: win.mono ? 1 : 0; border.color: win.t.sideText
                        }
                        Text {
                            text: win.mode === "off" ? qsTr("Off")
                                : recv.everyone ? qsTr("Everyone · %1 left").arg(Qt.formatTime(new Date(Math.max(0, (win.st.everyoneUntil || 0) - win.now) * 1000), "m:ss"))
                                : qsTr("Devices you know")
                            color: win.t.sideText; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        }
                    }
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        color: win.t.sideMuted; font.family: win.t.font; font.pixelSize: Theme.fs(11)
                        text: !Nearby.running ? qsTr("Starting…")
                            : win.mode === "off" ? qsTr("Nothing can reach this computer. You can still send.")
                            : win.st.listening ? (win.st.network && win.st.network.trusted ? qsTr("Listening on %1, a network you trust").arg(win.st.network.name)
                                                                                            : qsTr("Open on %1 for a while, with the code").arg(win.st.network ? win.st.network.name : ""))
                            : win.st.network && win.st.network.id ? qsTr("Shut on %1: not a network you trust").arg(win.st.network.name)
                            : qsTr("Not on a network")
                    }
                    Segmented {
                        width: Math.min(implicitWidth, parent.width)
                        itemHeight: 24; fontSize: 11
                        options: [{ label: qsTr("Off"), value: "off" }, { label: qsTr("Known"), value: "known" }, { label: qsTr("Everyone"), value: "everyone" }]
                        current: win.mode
                        onPicked: (v) => win.run("mode:" + v)
                    }
                    Text {
                        width: parent.width; elide: Text.ElideRight
                        text: qsTr("Others see “%1”").arg(win.st.name || "")
                        color: win.t.sideMuted; font.family: win.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
            }
        }

        // ---- the page
        Panel {
            id: content
            x: sidebar.x + sidebar.width + frame.gap
            y: sidebar.y
            width: frame.width - x - frame.gap
            height: sidebar.height
            Loader {
                id: pageLoader
                anchors.fill: parent
                anchors.margins: 18
                anchors.topMargin: 14
                source: Nearby.page === "received" ? "ReceivedPage.qml"
                      : Nearby.page === "devices" ? "DevicesPage.qml"
                      : Nearby.page === "who" ? "WhoPage.qml"
                      : Nearby.page === "how" ? "HowPage.qml"
                      : "SendPage.qml"
            }
        }

        // Files dropped anywhere: ready to send
        DropArea {
            anchors.fill: parent
            z: -1   // under the page: a device in the room takes files dropped on it
            enabled: win.sheet === ""
            onDropped: (drop) => {
                if (!drop.hasUrls) return
                Nearby.addFiles(drop.urls)
                Nearby.page = "send"
                drop.accept()
            }
        }

        ComposeSheet { id: composeSheet; anchors.topMargin: titleBar.height; visible: win.sheet === "text"; onDismissed: win.sheet = "" }
        CodeSheet { id: codeSheet; anchors.topMargin: titleBar.height; visible: win.sheet === "code"; job: win.codeJob; onDismissed: win.sheet = "" }
        AddressSheet { id: addressSheet; anchors.topMargin: titleBar.height; visible: win.sheet === "address"; onDismissed: win.sheet = "" }
        LinkSheet { id: linkSheet; anchors.topMargin: titleBar.height; visible: win.sheet === "link"; onDismissed: win.sheet = "" }
        PickSheet {
            id: pickSheet
            anchors.topMargin: titleBar.height
            visible: win.sheet === "pick"
            onDismissed: win.sheet = ""
            onPicked: (paths) => {
                Nearby.addFiles(paths)
                if (win.pickFor !== "") { Nearby.send(win.pickFor); Nearby.clearPending() }
                win.pickFor = ""
                win.sheet = ""
            }
        }
    }
}
