import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Terminal
import "Looks.js" as Looks

// Zirah Terminal: the Zirah title bar (with buttons for Find, Split,
// Commands, Open in Files, Colours, Settings and a new tab), and the terminal
// page in the terminal's own colours and type, floating on the theme's
// backdrop as a panel (as USB Maker draws its window), with tabs at its top
// once there is more than one. A tab holds one shell, or two side by side or
// one above the other (Split). Wayfire adds the theme's outline, shadow and
// resize margin.
Window {
    id: win
    property string startDirectory: ""
    property var startCommand: []
    width: 860; height: 540
    minimumWidth: 360; minimumHeight: 220
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: (current && current.title) ? current.title : qsTr("Terminal")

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
    // The colours: the desktop's look, or a scheme from the Colours sheet
    // (the one the pointer is on while the sheet is open)
    readonly property var baseLook: Looks.look(Theme.name, Theme.level, Qt.lighter(t.accent, 1.45).toString(), Theme.night)
    readonly property string savedScheme: TerminalApp.pairOn ? (Theme.night ? TerminalApp.nightScheme : TerminalApp.dayScheme) : TerminalApp.scheme
    property var triedScheme: undefined
    readonly property var look: Looks.withScheme(baseLook, triedScheme !== undefined ? triedScheme : savedScheme)
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property color pageColor: Qt.rgba(Qt.color(look.bg).r, Qt.color(look.bg).g, Qt.color(look.bg).b, look.alpha)
    property bool closing: false

    // ---- tabs ------------------------------------------------------------------
    // Each tab is a page of one or two panes (Split); current is the pane last typed in
    ListModel { id: tabs }
    property int currentIndex: 0
    property int nextId: 1
    readonly property var currentPage: views.count > 0 ? views.itemAt(currentIndex) : null
    readonly property var current: currentPage ? currentPage.focused : null

    function newTab(directory, command) {
        // (the command as JSON: a ListModel can't hold a list of strings)
        tabs.append({ uid: nextId++, dir: directory || "", cmd: JSON.stringify(command || []) })
        currentIndex = tabs.count - 1
        Qt.callLater(focusCurrent)
    }
    function indexOfUid(uid) {
        for (let i = 0; i < tabs.count; ++i) if (tabs.get(i).uid === uid) return i
        return -1
    }
    function removeTab(i) {
        if (i < 0 || i >= tabs.count) return
        const wasCurrent = i === currentIndex
        tabs.remove(i)
        if (tabs.count === 0) { closing = true; win.close(); return }
        if (i < currentIndex || currentIndex >= tabs.count) currentIndex = Math.max(0, currentIndex - 1)
        if (wasCurrent) Qt.callLater(focusCurrent)
    }
    // Ask first when a program (not just the shell) would be stopped
    function closeTab(i) {
        const p = views.itemAt(i)
        if (p && p.busy()) {
            confirm.ask(qsTr("Close this tab?"),
                        qsTr("“%1” is still running in it and will be stopped.").arg(p.foregroundName()),
                        qsTr("Close Tab"), () => removeTab(i))
            return
        }
        removeTab(i)
    }
    // Close the pane being typed in, when the tab is split
    function closePane() {
        const p = currentPage, v = current
        if (!p || !v) return
        if (!p.split) { closeTab(currentIndex); return }
        if (v.busy()) {
            confirm.ask(qsTr("Close this side?"),
                        qsTr("“%1” is still running in it and will be stopped.").arg(v.foregroundName()),
                        qsTr("Close"), () => p.removeView(v))
            return
        }
        p.removeView(v)
    }
    function focusCurrent() { if (current) current.forceActiveFocus() }
    function switchTab(step) {
        if (tabs.count < 2) return
        currentIndex = (currentIndex + step + tabs.count) % tabs.count
        focusCurrent()
    }
    function moveTab(step) {
        const to = currentIndex + step
        if (to < 0 || to >= tabs.count) return
        tabs.move(currentIndex, to, 1)
        currentIndex = to
    }
    function busyNames() {
        const names = []
        for (let i = 0; i < views.count; ++i) {
            const p = views.itemAt(i)
            if (p) names.push(...p.busyNames())
        }
        return names
    }
    onClosing: (close) => {
        if (closing) return
        const names = busyNames()
        if (names.length) {
            close.accepted = false
            confirm.ask(qsTr("Close this window?"),
                        names.length === 1 ? qsTr("“%1” is still running and will be stopped.").arg(names[0])
                                           : qsTr("%1 programs are still running and will be stopped.").arg(names.length),
                        qsTr("Close Window"), () => { closing = true; win.close() })
        }
    }
    Component.onCompleted: newTab(startDirectory, startCommand)

    function zoomBy(step) { TerminalApp.zoom = Math.max(50, Math.min(300, TerminalApp.zoom + step)) }

    // ---- the title bar's cards (Colours, Settings, Commands, the box) ------------------------
    property string openTool: ""
    property string lastClosedTool: ""
    property double lastClosedAt: 0
    function closeTool(refocus) {
        if (openTool === "") return
        lastClosedTool = openTool
        lastClosedAt = Date.now()
        openTool = ""
        triedScheme = undefined
        if (refocus !== false) Qt.callLater(focusCurrent)
    }
    function toggleTool(name) {
        if (openTool === name) { closeTool(); return }
        // The press that closed it (outside the card) was on its own button
        if (lastClosedTool === name && Date.now() - lastClosedAt < 400) return
        openTool = name
        Qt.callLater(() => {
            const card = name === "colours" ? coloursSheet : name === "settings" ? settingsCard : name === "cmds" ? commandsLoader.item
                       : name === "box" ? boxLoader.item : null
            if (card) card.forceActiveFocus()
        })
    }
    function showToast(text) { toast.text = text; toastTimer.restart() }

    // ---- find ------------------------------------------------------------------------
    property bool findOpen: false
    property bool findCase: false
    property Item findView: null
    function openFind() {
        findOpen = true
        const v = current
        if (v && v.hasSelection) {
            const s = v.selectedText()
            if (s.indexOf("\n") < 0 && s.length <= 200) findInput.text = s
        }
        findInput.forceActiveFocus()
        findInput.selectAll()
        if (findInput.text !== "") runFind(true)
    }
    function closeFind() {
        findOpen = false
        if (findView) findView.clearFind()
        findView = null
        focusCurrent()
    }
    // backward: up, to the older output; a new or changed text starts at the newest match
    function runFind(backward) {
        const v = current
        if (findView && findView !== v) findView.clearFind()
        findView = v
        if (v) v.find(findInput.text, backward, findCase)
    }
    onCurrentChanged: if (findOpen && findView !== current) runFind(true)

    // ---- split -----------------------------------------------------------------------
    function split(vertical) {
        const p = currentPage
        if (!p) return
        if (p.split) { p.vertical = vertical; return }
        p.vertical = vertical
        p.addPane(current ? current.workingDirectory : "")
    }
    function openSplitMenu() {
        const p = currentPage
        const at = splitButton.mapToItem(frame, splitButton.width, splitButton.height + 4)
        const split = !!p && p.split
        menu.openAt(Math.max(8, at.x - 250), at.y, [
            { id: "splitSide", label: qsTr("Side by Side"), shortcut: split ? "" : "Ctrl+Shift+D", checked: split && !p.vertical },
            { id: "splitStack", label: qsTr("One Above the Other"), checked: split && p.vertical },
            { separator: true },
            { id: "otherPane", label: qsTr("Go to the Other Side"), shortcut: "Ctrl+Shift+D", enabled: split },
            { id: "closePane", label: qsTr("Close This Side"), shortcut: "Ctrl+Shift+W", enabled: split } ])
    }

    // ---- commands --------------------------------------------------------------------
    function typeCommand(command) {
        closeTool(false)
        const v = current
        if (!v) return
        v.scrollToBottom()
        v.sendText(command)          // no Enter: the person runs it
        v.forceActiveFocus()
    }
    function openSaveCommand() {
        closeTool(false)
        const v = current
        let text = v && v.hasSelection ? v.selectedText().split("\n")[0].trim() : ""
        if (text === "") text = TerminalApp.lastCommand()
        saveDialog.open(text)
    }

    // ---- menu --------------------------------------------------------------------
    function openMenu(x, y) {
        const v = current
        const split = !!currentPage && currentPage.split
        // A selected word: Zirah Dictionary's card
        const word = v && v.hasSelection ? TerminalApp.lookUpWord(v.selectedText()) : ""
        menu.openAt(x, y, (word !== "" ? [{ id: "lookUp", label: qsTr("Look Up “%1”").arg(word) }, { separator: true }] : []).concat([
            { id: "copy", label: qsTr("Copy"), shortcut: "Ctrl+Shift+C", enabled: !!v && v.hasSelection },
            { id: "paste", label: qsTr("Paste"), shortcut: "Ctrl+Shift+V" },
            { id: "selectAll", label: qsTr("Select All"), shortcut: "Ctrl+Shift+A" },
            { id: "find", label: qsTr("Find…"), shortcut: "Ctrl+Shift+F" },
            { separator: true },
            { id: "newTab", label: qsTr("New Tab"), shortcut: "Ctrl+Shift+T" },
            { id: "newWindow", label: qsTr("New Window"), shortcut: "Ctrl+Shift+N" },
            split ? { id: "closePane", label: qsTr("Close This Side"), shortcut: "Ctrl+Shift+W" }
                  : { id: "splitSide", label: qsTr("Split"), shortcut: "Ctrl+Shift+D" },
            { id: "files", label: qsTr("Open in Files") },
            { separator: true },
            { id: "zoomIn", label: qsTr("Zoom In"), shortcut: "Ctrl++" },
            { id: "zoomOut", label: qsTr("Zoom Out"), shortcut: "Ctrl+−" },
            { id: "zoomReset", label: qsTr("Actual Size"), shortcut: "Ctrl+0" },
            { separator: true },
            { id: "clear", label: qsTr("Clear Scrollback"), shortcut: "Ctrl+Shift+K" },
            { id: "closeTab", label: qsTr("Close Tab"), shortcut: split ? "" : "Ctrl+Shift+W" } ]))
    }
    function run(id) {
        const v = current
        switch (id) {
        case "copy": if (v) v.copy(); break
        case "lookUp": if (v) TerminalApp.lookUp(v.selectedText()); break
        case "paste": if (v) v.paste(); break
        case "selectAll": if (v) v.selectAll(); break
        case "find": openFind(); break
        case "newTab": newTab(v ? v.workingDirectory : ""); break
        case "newWindow": TerminalApp.newWindow(v ? v.workingDirectory : ""); break
        case "splitSide": split(false); break
        case "splitStack": split(true); break
        case "splitKey":
            if (currentPage && currentPage.split) currentPage.focusOther()
            else split(false)
            break
        case "otherPane": if (currentPage) currentPage.focusOther(); break
        case "closePane": closePane(); break
        case "commands": toggleTool("cmds"); break
        case "files":
            if (v) {
                TerminalApp.openInFiles(v.workingDirectory)
                showToast(qsTr("Opened %1 in Files").arg(TerminalApp.displayPath(v.workingDirectory || TerminalApp.homePath())))
            }
            break
        case "zoomIn": zoomBy(10); break
        case "zoomOut": zoomBy(-10); break
        case "zoomReset": TerminalApp.zoom = 100; break
        case "clear": if (v) v.clearScrollback(); break
        case "closeTab":
            // With the tab split, the keys close the side being typed in
            if (currentPage && currentPage.split && menuChosen !== "closeTab") closePane()
            else closeTab(currentIndex)
            break
        case "closeWindow": win.close(); break
        }
        menuChosen = ""
    }
    property string menuChosen: ""

    component Key: Shortcut { enabled: !confirm.visible && !saveDialog.visible }
    Key { sequence: "Ctrl+Shift+C"; onActivated: win.run("copy") }
    Key { sequence: "Ctrl+Shift+V"; onActivated: win.run("paste") }
    Key { sequence: "Ctrl+Shift+A"; onActivated: win.run("selectAll") }
    Key { sequence: "Ctrl+Shift+F"; onActivated: win.run("find") }
    Key { sequence: "Ctrl+Shift+D"; onActivated: win.run("splitKey") }
    Key { sequence: "Ctrl+Shift+P"; onActivated: win.run("commands") }
    Key { sequence: "Ctrl+Shift+T"; onActivated: win.run("newTab") }
    Key { sequence: "Ctrl+Shift+N"; onActivated: win.run("newWindow") }
    Key { sequence: "Ctrl+Shift+W"; onActivated: win.run("closeTab") }
    Key { sequence: "Ctrl+Shift+Q"; onActivated: win.run("closeWindow") }
    Key { sequence: "Ctrl+Shift+K"; onActivated: win.run("clear") }
    Key { sequences: ["Ctrl+PgDown"]; onActivated: win.switchTab(1) }
    Key { sequences: ["Ctrl+PgUp"]; onActivated: win.switchTab(-1) }
    Key { sequence: "Ctrl+Shift+PgDown"; onActivated: win.moveTab(1) }
    Key { sequence: "Ctrl+Shift+PgUp"; onActivated: win.moveTab(-1) }
    Key { sequences: ["Ctrl+=", "Ctrl++", "Ctrl+Shift+="]; onActivated: win.run("zoomIn") }
    Key { sequence: "Ctrl+-"; onActivated: win.run("zoomOut") }
    Key { sequence: "Ctrl+0"; onActivated: win.run("zoomReset") }

    // A title-bar button: a line icon, with its name (and keys) after a moment's pointing
    component ToolButton: Rectangle {
        id: tb
        property string path: ""
        property string tip: ""
        property string keys: ""
        property bool on: false
        signal clicked()
        readonly property color ink: win.t.titleClear ? win.t.winText : win.t.toolText
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        width: 28; height: 28
        radius: win.t.appRadius > 0 ? 6 : 0
        color: on ? Qt.rgba(ink.r, ink.g, ink.b, 0.2) : tbMouse.containsMouse ? Qt.rgba(ink.r, ink.g, ink.b, 0.12) : "transparent"
        border.width: on && win.t.style === "mono" ? 1 : 0
        border.color: ink
        Accessible.role: Accessible.Button
        Accessible.name: tip
        Accessible.checked: on
        PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 1.9; path: tb.path; color: tb.ink }
        MouseArea { id: tbMouse; anchors.fill: parent; hoverEnabled: true; onClicked: tb.clicked() }
        Timer { id: tipWait; interval: 650; running: tbMouse.containsMouse && !tbMouse.pressed }
        Glass {
            kind: "menu"
            visible: tbMouse.containsMouse && !tipWait.running && win.openTool === ""
            x: tb.width - width
            y: tb.height + 6
            width: tipText.implicitWidth + 18; height: tipText.implicitHeight + 10
            Text {
                id: tipText
                anchors.centerIn: parent
                text: tb.keys !== "" ? tb.tip + "   " + tb.keys : tb.tip
                color: win.t.text
                font.family: win.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    // A button on the Find bar: a line icon, or "Aa" without one
    component FindButton: Rectangle {
        id: fb
        property string path: ""
        property string label: ""
        property bool on: false
        signal clicked()
        anchors.verticalCenter: parent ? parent.verticalCenter : undefined
        width: 30; height: 28
        radius: win.t.appRadius > 0 ? 6 : 0
        color: on ? win.t.cSelBg : fbMouse.containsMouse ? win.t.hover : "transparent"
        PathIcon { anchors.centerIn: parent; size: 14; lineWidth: 2.2; path: fb.path; color: fb.on ? win.t.cSelText : win.t.text; visible: fb.path !== "" }
        Text {
            anchors.centerIn: parent; visible: fb.path === ""
            text: "Aa"; color: fb.on ? win.t.cSelText : win.t.text
            font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
        }
        MouseArea { id: fbMouse; anchors.fill: parent; hoverEnabled: true; onClicked: fb.clicked() }
        Accessible.role: Accessible.Button
        Accessible.name: label
    }

    // ---- window --------------------------------------------------------------------
    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            z: 5                      // its tooltips over the page
            width: parent.width
            title: win.title
            titleSlides: true
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)

            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                // Which Linux box answers in this folder (Lockers' boxes; not there without one)
                Rectangle {
                    id: boxButton
                    readonly property var here: BoxFolders.boxes ? BoxFolders.here(win.current ? win.current.workingDirectory : "") : ({})
                    readonly property string box: here.box || ""
                    readonly property bool on: win.openTool === "box"
                    readonly property color ink: win.t.titleClear ? win.t.winText : win.t.toolText
                    // (a tab that is a shell inside a box, or another program, has no folder to choose for)
                    visible: BoxFolders.boxes.length > 0 && !(win.current && win.currentPage.ownCommand(win.current))
                    anchors.verticalCenter: parent.verticalCenter
                    width: boxRow.implicitWidth + 16; height: 28
                    radius: win.t.appRadius > 0 ? 6 : 0
                    color: on ? Qt.rgba(ink.r, ink.g, ink.b, 0.2) : boxMouse.containsMouse ? Qt.rgba(ink.r, ink.g, ink.b, 0.12) : "transparent"
                    border.width: on && win.t.style === "mono" ? 1 : 0
                    border.color: ink
                    Accessible.role: Accessible.Button
                    Accessible.name: box ? qsTr("This folder uses %1").arg(box) : qsTr("Box for this folder: as usual")
                    Row {
                        id: boxRow
                        x: 8
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 6
                        PathIcon {
                            visible: boxButton.box === ""
                            anchors.verticalCenter: parent.verticalCenter
                            size: 17; lineWidth: 1.9; color: boxButton.ink
                            path: "M12 3l8 4.2v9.6L12 21l-8-4.2V7.2z M4 7.2l8 4.3l8-4.3 M12 11.5V21"
                        }
                        BoxTile {
                            visible: boxButton.box !== ""
                            anchors.verticalCenter: parent.verticalCenter
                            size: 18; letter: boxButton.here.letter || "?"; hue: boxButton.here.hue || "#475569"
                        }
                        Text {
                            visible: frame.width > 640
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, 150); elide: Text.ElideRight
                            text: boxButton.box || qsTr("As usual")
                            color: boxButton.ink
                            font.family: win.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                        }
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.6; path: "M6 9.5l6 6l6-6"; color: boxButton.ink }
                    }
                    MouseArea { id: boxMouse; anchors.fill: parent; hoverEnabled: true; onClicked: win.toggleTool("box") }
                    Timer { id: boxTip; interval: 650; running: boxMouse.containsMouse && !boxMouse.pressed }
                    Glass {
                        kind: "menu"
                        visible: boxMouse.containsMouse && !boxTip.running && win.openTool === ""
                        x: 0; y: boxButton.height + 6
                        width: boxTipText.implicitWidth + 18; height: boxTipText.implicitHeight + 10
                        Text {
                            id: boxTipText
                            anchors.centerIn: parent
                            text: qsTr("The Linux box this folder uses")
                            color: win.t.text
                            font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                }
                ToolButton {
                    tip: qsTr("Find"); keys: "Ctrl+Shift+F"; on: win.findOpen
                    path: "M16.5 10.5a6 6 0 1 1-12 0a6 6 0 1 1 12 0 M15 15l5 5"
                    onClicked: win.findOpen ? win.closeFind() : win.openFind()
                }
                ToolButton {
                    id: splitButton
                    tip: qsTr("Split"); keys: "Ctrl+Shift+D"; on: !!win.currentPage && win.currentPage.split
                    path: "M5.5 4.5h13a2 2 0 0 1 2 2v11a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2v-11a2 2 0 0 1 2-2z M12 4.5v15"
                    onClicked: win.openSplitMenu()
                }
                ToolButton {
                    id: commandsButton
                    tip: qsTr("Commands"); keys: "Ctrl+Shift+P"; on: win.openTool === "cmds"
                    path: "M5 7l4 4-4 4 M11 17h8 M14 7h5"
                    onClicked: win.toggleTool("cmds")
                }
                ToolButton {
                    tip: qsTr("Open in Files")
                    path: "M3.5 7.5a2 2 0 0 1 2-2h4l2 2h7a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2h-13a2 2 0 0 1-2-2z"
                    onClicked: win.run("files")
                }
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 9; height: 18; color: "transparent"
                    Rectangle {
                        anchors.centerIn: parent; width: 1; height: parent.height
                        color: win.t.titleClear ? win.t.winText : win.t.toolText; opacity: 0.25
                    }
                }
                ToolButton {
                    tip: qsTr("Colours"); on: win.openTool === "colours"
                    path: "M12 3.5a8.5 8.5 0 1 0 0 17c1.2 0 1.8-0.8 1.8-1.7c0-1.3-1-1.6-1-2.6c0-0.9 0.7-1.5 1.6-1.5H17a3.5 3.5 0 0 0 3.5-3.5c0-4.3-3.8-7.7-8.5-7.7z M8.8 11a1 1 0 1 1-2 0a1 1 0 1 1 2 0 M11.5 7.5a1 1 0 1 1-2 0a1 1 0 1 1 2 0 M16 7.8a1 1 0 1 1-2 0a1 1 0 1 1 2 0"
                    onClicked: win.toggleTool("colours")
                }
                ToolButton {
                    id: settingsButton
                    tip: qsTr("Settings"); on: win.openTool === "settings"
                    path: "M4 7h10 M18 7h2 M4 17h4 M12 17h8 M18 7a2 2 0 1 1-4 0a2 2 0 1 1 4 0 M12 17a2 2 0 1 1-4 0a2 2 0 1 1 4 0"
                    onClicked: win.toggleTool("settings")
                }
                ToolButton {
                    tip: qsTr("New Tab"); keys: "Ctrl+Shift+T"
                    path: "M12 5v14 M5 12h14"
                    onClicked: win.run("newTab")
                }
            }
        }

        // The terminal's panel: the page in its own colour, edge to edge
        Panel {
            id: sheet
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: parent.width - 2 * frame.gap; height: parent.height - y - frame.gap

            Rectangle {
                anchors.fill: parent
                radius: Math.max(0, win.t.panelRadius - 1)
                color: win.pageColor
            }

            TabStrip {
                id: strip
                width: parent.width
                visible: tabs.count > 1
                height: visible ? 36 : 0
                model: tabs
                views: views
                currentIndex: win.currentIndex
                pageColor: win.look.bg
                pageText: win.look.fg
                onSelected: (i) => { win.currentIndex = i; win.focusCurrent() }
                onCloseRequested: (i) => win.closeTab(i)
            }

            // The tabs; only the current one shows
            Item {
                id: page
                anchors.top: strip.bottom
                anchors.bottom: parent.bottom
                width: parent.width

                // Right click (programs that use the mouse get it themselves)
                MouseArea {
                    anchors.fill: parent
                    acceptedButtons: Qt.RightButton
                    onPressed: (e) => {
                        win.focusCurrent()
                        const p = mapToItem(frame, e.x, e.y)
                        win.openMenu(p.x, p.y)
                    }
                }

                Repeater {
                    id: views
                    model: tabs
                    // A tab: one pane, or two with a line between them to drag
                    delegate: Item {
                        id: tabPage
                        required property int index
                        required property int uid
                        required property string dir
                        required property string cmd
                        anchors.fill: parent
                        visible: index === win.currentIndex
                        property bool vertical: false     // one above the other
                        property real ratio: 0.5
                        property int nextPane: 1
                        property Item focused: null       // the TerminalView last typed in
                        readonly property bool split: panes.count > 1
                        readonly property string title: focused ? focused.title : ""
                        readonly property string workingDirectory: focused ? focused.workingDirectory : ""
                        readonly property real line: split ? (vertical ? height : width) * ratio : (vertical ? height : width)

                        function viewAt(i) { const b = paneBoxes.itemAt(i); return b ? b.view : null }
                        function busy() { return busyNames().length > 0 }
                        function busyNames() {
                            const names = []
                            for (let i = 0; i < paneBoxes.count; ++i) {
                                const v = viewAt(i)
                                if (v && v.busy()) names.push(v.foregroundName())
                            }
                            return names
                        }
                        function ownCommand(v) {
                            for (let i = 0; i < paneBoxes.count; ++i) if (viewAt(i) === v) return paneBoxes.itemAt(i).own
                            return false
                        }
                        function foregroundName() { const n = busyNames(); return n.length ? n[0] : "" }
                        function addPane(directory) {
                            panes.append({ pid: nextPane++, pdir: directory || "", pcmd: "[]" })
                        }
                        function removeView(v) {
                            for (let i = 0; i < paneBoxes.count; ++i) {
                                if (viewAt(i) !== v) continue
                                if (focused === v) focused = viewAt(i === 0 ? 1 : 0)
                                panes.remove(i)
                                break
                            }
                            if (panes.count === 0) { win.removeTab(win.indexOfUid(uid)); return }
                            if (visible) Qt.callLater(win.focusCurrent)
                        }
                        function focusOther() {
                            if (!split) return
                            const other = viewAt(viewAt(0) === focused ? 1 : 0)
                            if (other) other.forceActiveFocus()
                        }

                        ListModel { id: panes }
                        Component.onCompleted: panes.append({ pid: nextPane++, pdir: dir, pcmd: cmd })

                        Repeater {
                            id: paneBoxes
                            model: panes
                            delegate: Item {
                                id: box
                                required property int index
                                required property int pid
                                required property string pdir
                                required property string pcmd
                                readonly property alias view: view
                                // Started with a command of its own (a shell inside a box, from Lockers)
                                readonly property bool own: pcmd !== "[]"
                                readonly property bool second: index === 1
                                readonly property real cut: Math.round(tabPage.line)
                                x: second && !tabPage.vertical ? cut + 1 : 0
                                y: second && tabPage.vertical ? cut + 1 : 0
                                width: !tabPage.split || tabPage.vertical ? tabPage.width : (second ? tabPage.width - cut - 1 : cut)
                                height: !tabPage.split || !tabPage.vertical ? tabPage.height : (second ? tabPage.height - cut - 1 : cut)

                                TerminalView {
                                    id: view
                                    anchors.fill: parent
                                    anchors.rightMargin: 10   // room for the scroll bar
                                    fillBackground: false
                                    monochrome: Theme.name === "Mono" && !win.look.scheme
                                    background: win.look.bg
                                    foreground: win.look.fg
                                    palette: win.look.palette
                                    cursorColor: win.look.cursor
                                    cursorText: win.look.cursorText
                                    cursorShape: TerminalApp.cursorShape !== "" ? TerminalApp.cursorShape : win.look.cursorShape
                                    cursorBlink: TerminalApp.cursorBlink
                                    scrollbackLimit: TerminalApp.scrollbackLines
                                    selectionColor: win.look.selection
                                    selectionText: win.look.selectionText !== "" ? win.look.selectionText : "transparent"   // transparent: keep the text's colours
                                    fontFamily: TerminalApp.fontFamily !== "" ? TerminalApp.fontFamily : win.t.monoFont
                                    fontSize: TerminalApp.fontSize > 0 ? Math.round(TerminalApp.fontSize * TerminalApp.zoom / 100)
                                                                       : Math.round(win.look.size * TerminalApp.zoom / 100 * Theme.textScale)
                                    lineHeight: win.look.lineHeight
                                    padding: 12
                                    onActiveFocusChanged: if (activeFocus) tabPage.focused = view
                                    Component.onCompleted: {
                                        if (!start(box.pdir, JSON.parse(box.pcmd))) {
                                            Qt.callLater(() => tabPage.removeView(view))
                                            return
                                        }
                                        // A new pane is where typing goes
                                        tabPage.focused = view
                                        if (tabPage.visible) Qt.callLater(win.focusCurrent)
                                    }
                                    onFinished: tabPage.removeView(view)
                                    onBell: {
                                        if (TerminalApp.bell === "flash") bellFlash.restart()
                                        else if (TerminalApp.bell === "sound") TerminalApp.ringBell()
                                    }
                                }

                                // Which side is being typed in, when there are two
                                Rectangle {
                                    visible: tabPage.split && tabPage.focused === view
                                    width: parent.width; height: 2
                                    color: win.look.cursor
                                    opacity: 0.85
                                }

                                // Scroll position, when there is history to scroll, with
                                // Find's matches marked beside it
                                Item {
                                    id: scrollTrack
                                    readonly property int total: view.scrollback + view.rows
                                    property var marks: []
                                    function updateMarks() { marks = view.matchCount > 0 ? view.matchFractions() : [] }
                                    Connections {
                                        target: view
                                        function onMatchesChanged() { scrollTrack.updateMarks() }
                                        function onScrollChanged() { if (view.matchCount > 0) scrollTrack.updateMarks() }
                                    }
                                    visible: view.scrollback > 0
                                    anchors.right: parent.right; anchors.rightMargin: 2
                                    anchors.top: parent.top; anchors.topMargin: 4
                                    anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                                    width: 8
                                    Rectangle {
                                        readonly property real len: Math.max(24, scrollTrack.height * view.rows / Math.max(1, scrollTrack.total))
                                        readonly property real travel: scrollTrack.height - len
                                        width: parent.width
                                        height: len
                                        y: view.scrollback > 0 ? travel * (1 - view.scrollOffset / view.scrollback) : travel
                                        radius: win.t.appRadius > 0 ? width / 2 : 0
                                        color: win.look.fg
                                        opacity: dragArea.pressed || dragArea.containsMouse ? 0.55 : 0.25
                                    }
                                    Repeater {
                                        model: scrollTrack.marks
                                        Rectangle {
                                            required property var modelData
                                            x: -1; width: scrollTrack.width + 2; height: modelData.current ? 4 : 3
                                            y: Math.min(scrollTrack.height - height, modelData.at * scrollTrack.height)
                                            radius: 1
                                            color: modelData.current ? "#FF9E4F" : "#F5CE7A"
                                        }
                                    }
                                    MouseArea {
                                        id: dragArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                        function scrollTo(y) {
                                            const frac = Math.max(0, Math.min(1, y / height))
                                            view.scrollOffset = Math.round((1 - frac) * view.scrollback)
                                        }
                                        onPressed: (e) => scrollTo(e.y)
                                        onPositionChanged: (e) => { if (pressed) scrollTo(e.y) }
                                    }
                                }

                                // A soft flash for the bell
                                Rectangle {
                                    anchors.fill: parent
                                    radius: Math.max(0, win.t.panelRadius - 1)
                                    color: win.look.fg
                                    opacity: 0
                                    SequentialAnimation on opacity {
                                        id: bellFlash
                                        running: false
                                        NumberAnimation { to: 0.08; duration: 60 }
                                        NumberAnimation { to: 0; duration: 160 }
                                    }
                                }
                            }
                        }

                        // The line between the two sides, to drag
                        Rectangle {
                            visible: tabPage.split
                            x: tabPage.vertical ? 0 : Math.round(tabPage.line)
                            y: tabPage.vertical ? Math.round(tabPage.line) : 0
                            width: tabPage.vertical ? tabPage.width : 1
                            height: tabPage.vertical ? 1 : tabPage.height
                            color: win.look.fg
                            opacity: divider.pressed || divider.containsMouse ? 0.45 : 0.18
                            MouseArea {
                                id: divider
                                anchors.centerIn: parent
                                width: tabPage.vertical ? parent.width : 9
                                height: tabPage.vertical ? 9 : parent.height
                                hoverEnabled: true
                                cursorShape: tabPage.vertical ? Qt.SplitVCursor : Qt.SplitHCursor
                                onPositionChanged: (e) => {
                                    if (!pressed) return
                                    const p = mapToItem(tabPage, e.x, e.y)
                                    const whole = tabPage.vertical ? tabPage.height : tabPage.width
                                    const at = tabPage.vertical ? p.y : p.x
                                    const least = Math.min(0.45, 120 / Math.max(1, whole))
                                    tabPage.ratio = Math.max(least, Math.min(1 - least, at / Math.max(1, whole)))
                                }
                                onDoubleClicked: tabPage.ratio = 0.5
                                Accessible.role: Accessible.Separator
                                Accessible.name: qsTr("Drag to resize the two sides")
                            }
                        }
                    }
                }

                // Find: over the page's top right corner
                Glass {
                    id: findBar
                    kind: "menu"
                    visible: win.findOpen
                    z: 20
                    anchors.right: parent.right; anchors.rightMargin: 18
                    y: 8
                    width: Math.min(420, page.width - 36)
                    height: 38
                    readonly property var v: win.current
                    Accessible.role: Accessible.ToolBar
                    Accessible.name: qsTr("Find")

                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        x: 8
                        spacing: 4
                        Rectangle {
                            id: findField
                            anchors.verticalCenter: parent.verticalCenter
                            width: findBar.width - 8 - countText.width - 4 * 30 - 6 * 4
                            height: 28
                            radius: win.t.appRadius > 0 ? 6 : 0
                            color: Theme.c.fieldBg
                            border.width: 1
                            border.color: findInput.activeFocus ? Theme.c.accent : Theme.c.fieldBorder
                            PathIcon {
                                x: 8; anchors.verticalCenter: parent.verticalCenter
                                size: 14; lineWidth: 2; color: Theme.c.muted
                                path: "M16.5 10.5a6 6 0 1 1-12 0a6 6 0 1 1 12 0 M15 15l5 5"
                            }
                            TextInput {
                                id: findInput
                                x: 28; width: parent.width - 34
                                anchors.verticalCenter: parent.verticalCenter
                                clip: true
                                color: Theme.c.fieldText
                                selectionColor: Theme.c.accent
                                selectedTextColor: "white"
                                font.family: win.t.font; font.pixelSize: Theme.fs(13)
                                Accessible.role: Accessible.EditableText
                                Accessible.name: qsTr("Find")
                                onTextEdited: findTyping.restart()
                                Keys.onEscapePressed: win.closeFind()
                                Keys.onUpPressed: win.runFind(true)
                                Keys.onDownPressed: win.runFind(false)
                                Keys.onReturnPressed: (e) => win.runFind(!(e.modifiers & Qt.ShiftModifier))
                                Keys.onEnterPressed: (e) => win.runFind(!(e.modifiers & Qt.ShiftModifier))
                                Text {
                                    visible: findInput.text === ""
                                    text: qsTr("Find in the output")
                                    color: Theme.c.muted
                                    font: findInput.font
                                }
                            }
                            Timer { id: findTyping; interval: 140; onTriggered: win.runFind(true) }
                        }
                        Text {
                            id: countText
                            anchors.verticalCenter: parent.verticalCenter
                            width: 74
                            horizontalAlignment: Text.AlignHCenter
                            text: !findBar.v || findInput.text === "" ? ""
                                : findBar.v.matchCount === 0 ? qsTr("No matches")
                                : qsTr("%1 of %2").arg(findBar.v.matchIndex + 1).arg(findBar.v.matchCount >= 10000 ? "10000+" : findBar.v.matchCount)
                            color: win.t.muted
                            font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                        FindButton { label: qsTr("Previous (older)"); path: "M6 15l6-6l6 6"; onClicked: win.runFind(true) }
                        FindButton { label: qsTr("Next (newer)"); path: "M6 9l6 6l6-6"; onClicked: win.runFind(false) }
                        FindButton {
                            label: qsTr("Match case"); on: win.findCase
                            onClicked: { win.findCase = !win.findCase; if (win.findView) win.findView.clearFind(); win.runFind(true) }
                        }
                        FindButton { label: qsTr("Close Find"); path: "M6 6L18 18 M18 6L6 18"; onClicked: win.closeFind() }
                    }
                }
            }

            // Colours, along the right of the page
            ColoursSheet {
                id: coloursSheet
                visible: win.openTool === "colours"
                z: 30
                anchors.right: parent.right; anchors.rightMargin: 8
                anchors.top: page.top; anchors.topMargin: 8
                anchors.bottom: parent.bottom; anchors.bottomMargin: 8
                width: Math.min(318, parent.width - 40)
                themeName: Theme.name + (Theme.night ? " " + qsTr("at night") : "")
                onTried: (name) => win.triedScheme = name
                onCloseRequested: win.closeTool()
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

        // A press outside Settings, Commands or the box's card closes it (and goes on to what's under it)
        MouseArea {
            anchors.fill: parent
            z: 40
            visible: win.openTool === "settings" || win.openTool === "cmds" || win.openTool === "box"
            onPressed: (e) => { win.closeTool(); e.accepted = false }
        }
        SettingsCard {
            id: settingsCard
            z: 41
            visible: win.openTool === "settings"
            x: Math.max(8, frame.width - width - 12)
            y: titleBar.height + 2
            menu: listMenu
            themeFont: win.t.monoFont
            themeSize: Math.round(win.look.size * Theme.textScale)
            themeCursor: win.look.cursorShape
            onCloseRequested: win.closeTool()
        }
        Loader {
            id: commandsLoader
            z: 41
            active: win.openTool === "cmds"
            x: Math.max(8, frame.width - 380 - 12 - 96)
            y: titleBar.height + 2
            sourceComponent: CommandsCard {
                onTypeCommand: (command) => win.typeCommand(command)
                onSaveRequested: win.openSaveCommand()
                onCloseRequested: win.closeTool()
            }
        }

        Loader {
            id: boxLoader
            z: 41
            active: win.openTool === "box"
            x: under(frame.width, win.openTool)
            function under(width, tool) {       // (where the button is, each time it's opened)
                return Math.max(8, Math.min(boxButton.mapToItem(frame, 0, 0).x, width - 408 - 12))
            }
            y: titleBar.height + 2
            sourceComponent: BoxCard {
                directory: win.current ? win.current.workingDirectory : ""
                onOpenInside: (box) => {
                    const dir = directory
                    win.closeTool(false)
                    win.newTab(dir, ["box", box])
                }
                onCloseRequested: win.closeTool()
            }
        }

        // What a button did, for a moment
        Glass {
            id: toastBox
            kind: "menu"
            z: 45
            visible: toastTimer.running
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 24
            width: Math.min(toast.implicitWidth + 32, frame.width - 40)
            height: toast.implicitHeight + 18
            Text {
                id: toast
                anchors.centerIn: parent
                width: Math.min(implicitWidth, frame.width - 72)
                elide: Text.ElideMiddle
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            Timer { id: toastTimer; interval: 2600 }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: toast.text
        }

        // Save a command (from the Commands card)
        Item {
            id: saveDialog
            anchors.fill: parent
            z: 90
            visible: false
            function open(command) {
                nameField.text = ""
                commandField.text = command
                visible = true
                Qt.callLater(() => (command !== "" ? nameField : commandField).input.forceActiveFocus())
            }
            function close() { visible = false; win.focusCurrent() }
            function save() {
                if (commandField.text.trim() === "") return
                TerminalApp.saveCommand(nameField.text, commandField.text)
                close()
                win.showToast(qsTr("Saved. It’s in Commands (Ctrl+Shift+P)."))
            }
            Keys.onEscapePressed: close()
            Rectangle { anchors.fill: parent; radius: win.radius; color: Qt.rgba(0, 0, 0, 0.3) }
            MouseArea { anchors.fill: parent; onPressed: saveDialog.close() }
            Glass {
                kind: "menu"
                anchors.centerIn: parent
                width: Math.min(440, frame.width - 40)
                height: saveCol.height + 36
                MouseArea { anchors.fill: parent }        // presses on the card stay on it
                Column {
                    id: saveCol
                    x: 20; y: 18
                    width: parent.width - 40
                    spacing: 10
                    Text {
                        text: qsTr("Save a command")
                        color: win.t.text
                        font.family: win.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: qsTr("Commands types it at the prompt for you; it runs when you press Enter.")
                        color: win.t.muted
                        font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    Field {
                        id: nameField
                        width: parent.width
                        name: qsTr("Name")
                        placeholder: qsTr("Name, like “Run the tests”")
                        onAccepted: saveDialog.save()
                    }
                    Field {
                        id: commandField
                        width: parent.width
                        mono: true
                        name: qsTr("Command")
                        placeholder: qsTr("The command")
                        onAccepted: saveDialog.save()
                    }
                    Row {
                        anchors.right: parent.right
                        spacing: 8
                        FButton { text: qsTr("Cancel"); onClicked: saveDialog.close() }
                        FButton { text: qsTr("Save"); primary: true; enabled: commandField.text.trim() !== ""; onClicked: saveDialog.save() }
                    }
                }
            }
        }

        ContextMenu {
            id: menu; menuWidth: 250
            onChosen: (id) => { win.menuChosen = id; win.run(id) }
            onClosed: win.focusCurrent()
        }
        // The Settings card's lists (a menu of their own: they set its width)
        ContextMenu { id: listMenu }
        ConfirmDialog { id: confirm; onClosed: win.focusCurrent() }
    }
}
