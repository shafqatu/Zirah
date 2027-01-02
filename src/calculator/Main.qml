import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Calculator

// Calculator: a desk calculator for everyone that opens up, in the same
// window, into a scientific calculator (with the worksheet on its LCD) beside
// a small computer for graphs, solving, units, bits and programs. Which one
// you used last, and each one's size, are remembered.
Window {
    id: win
    readonly property string firstMode: Calc.startMode !== "" ? Calc.startMode : String(Calc.setting("mode", "simple"))
    property string mode: firstMode === "advanced" ? "advanced" : "simple"
    readonly property bool simple: mode === "simple"
    function minFor(m) { return m === "simple" ? Qt.size(320, 540) : Qt.size(900, 540) }
    function sizeFor(m) {
        const least = minFor(m)
        return Qt.size(Math.max(least.width, Number(Calc.setting(m + "/width", m === "simple" ? 360 : 1040))),
                       Math.max(least.height, Number(Calc.setting(m + "/height", m === "simple" ? 640 : 820))))
    }
    width: sizeFor(mode).width
    height: sizeFor(mode).height
    minimumWidth: minFor(mode).width
    minimumHeight: minFor(mode).height
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Calculator")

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
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius

    function rememberSize() {
        if (maximized) return
        Calc.setSetting(mode + "/width", width)
        Calc.setSetting(mode + "/height", height)
    }
    function setMode(m) {
        if (m === mode) return
        rememberSize()
        const size = sizeFor(m)
        mode = m
        Calc.setSetting("mode", m)
        if (maximized) {
            // The new size once it's no longer maximized: set now, the size it
            // had before being maximized came back over it (24 Dec 2026)
            sizeAfter = size
            maximizedSize = Qt.size(width, height)
            WindowControl.toggleMaximize(win)
        } else {
            width = size.width
            height = size.height
        }
        if (m === "simple") simpleView.forceActiveFocus()
        else focusAdvanced()
    }
    property size sizeAfter: Qt.size(0, 0)
    property size maximizedSize: Qt.size(0, 0)
    // (Qt says it's no longer maximized first, before `maximized` follows, and
    // then gives the size it had before; the new one goes after that)
    function sizeBack() {
        if (sizeAfter.width <= 0 || visibility === Window.Maximized || visibility === Window.FullScreen) return
        if (width === maximizedSize.width && height === maximizedSize.height) return
        Qt.callLater(takeSizeAfter)
    }
    function takeSizeAfter() {
        // (The numbers, not sizeAfter itself: a size read from a property follows it)
        const w = sizeAfter.width, h = sizeAfter.height
        if (w <= 0) return
        sizeAfter = Qt.size(0, 0)
        width = Math.max(w, minimumWidth)
        height = Math.max(h, minimumHeight)
    }
    // (And if the size it gets back is the maximized one, a moment later anyway)
    Timer { id: sizeLater; interval: 400; onTriggered: win.takeSizeAfter() }
    onVisibilityChanged: {
        if (sizeAfter.width > 0 && visibility === Window.Windowed) sizeLater.restart()
        sizeBack()
    }
    onWidthChanged: sizeBack()
    onHeightChanged: sizeBack()
    // From main.cpp (--add, or AddLines on the session bus): the sums go on the
    // worksheet, so the bigger view is shown. main.cpp has kept only plain sums
    function addLines(lines) {
        const l = Array.from(lines || []).filter(s => typeof s === "string" && s.trim() !== "")
        if (l.length === 0) return
        setMode("advanced")
        advancedView.worksheet.addLines(l)
    }
    function focusAdvanced() {
        if (advancedView.tab === "program") advancedView.programs.focusEditor()
        else advancedView.worksheet.focusInput()
    }
    onClosing: rememberSize()

    Component.onCompleted: {
        const tabs = ["graph", "solve", "units", "programmer", "program"]
        const start = Calc.startTab === "bits" ? "programmer" : Calc.startTab
        const kept = String(Calc.setting("tab", "graph"))
        advancedView.tab = tabs.indexOf(start) >= 0 ? start : (tabs.indexOf(kept) >= 0 ? kept : "graph")
        if (Calc.demo) advancedView.graph.plot.setView(-2, 12, -1, 1)
        if (simple) simpleView.forceActiveFocus()
        else focusAdvanced()
    }

    property string message: ""
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 4000; onTriggered: win.message = "" }

    // History: the last sums, newest first
    function openHistory(from) {
        const entries = Calc.history.slice(0, 14).map((h, i) => {
            const label = h.expr + " = " + h.result
            return { id: "h:" + i, label: label.length > 38 ? label.slice(0, 37) + "…" : label }
        })
        if (entries.length === 0) entries.push({ id: "none", label: qsTr("Nothing here yet"), enabled: false })
        entries.push({ separator: true })
        entries.push({ id: "h:clear", label: qsTr("Clear history"), enabled: Calc.history.length > 0, danger: true })
        // (from the menu card or the top bar: at the top of the window)
        const p = from ? from.mapToItem(menu, 0, from.height + 4) : Qt.point(frame.width - 330, titleBar.height + 4)
        menu.menuWidth = 320
        menu.openAt(Math.min(p.x, frame.width - 330), p.y, entries, false)
    }
    // A button's tip: its command's name and keys (HoverTip asks, only while it shows)
    function tipOf(id) { return commands.tipOf(id) }
    // ---- every command, in one list (src/ui/CommandList.qml): the menu button (F10), the top bar ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Calculator")
        helpAbout: "app:org.zirah.Calculator"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("tools"),
                { id: "worksheet", title: qsTr("Worksheet"), icon: "M5 4h14v16H5z M8 8h8 M8 12h8 M8 16h5" },
                { id: "program", title: qsTr("Program"), icon: "M8 7l-5 5 5 5 M16 7l5 5-5 5 M14 4l-4 16" }]
        entries: () => win.commandEntries()
        onTriggered: (id) => win.run(id)
    }
    function commandEntries() {
        const sheet = advancedView.worksheet
        const lastLine = sheet.lines.length - 1
        const lastResult = lastLine >= 0 && Calc.sheetRevision >= 0 ? sheet.resultAt(lastLine) : null
        const keypad = qsTr("Only on the keypad")
        const noLines = qsTr("The worksheet is empty")
        const tab = (id, label) => ({ id: "tab:" + id, menu: "view", label: label, checked: !simple && advancedView.tab === id })
        return [
            commands.std("copy", { id: "copyAnswer", label: qsTr("Copy Answer"), shortcut: simple ? "Ctrl+C" : "",
                                   enabled: simple ? simpleView.error === "" : !!(lastResult && lastResult.result),
                                   reason: simple ? "" : noLines }),
            commands.std("paste"),
            { separator: true, menu: "edit" },
            { id: "clear", menu: "edit", label: qsTr("Clear"), shortcut: "Esc", enabled: simple, reason: keypad, words: qsTr("reset C") },
            { id: "negate", menu: "edit", label: qsTr("Change Sign"), shortcut: "F9", enabled: simple, reason: keypad, words: qsTr("minus negative ±") },
            { id: "simple", menu: "view", label: qsTr("Simple"), checked: simple, words: qsTr("keypad") },
            { id: "advanced", menu: "view", label: qsTr("Science, Graphs and Units"), checked: !simple, words: qsTr("worksheet advanced") },
            { separator: true, menu: "view" },
            tab("graph", qsTr("Graph")), tab("solve", qsTr("Solve")), tab("units", qsTr("Units")), tab("programmer", qsTr("Programmer")),
            tab("program", qsTr("Program")),
            { separator: true, menu: "view" },
            { id: "degrees", menu: "view", label: qsTr("Degrees"), checked: Calc.degrees, words: qsTr("Radians angles") },
            { id: "resetGraph", menu: "view", label: qsTr("Reset View"), enabled: !simple && advancedView.tab === "graph",
              reason: qsTr("Show the graph first"), words: qsTr("Graph zoom") },
            { id: "stop", menu: "tools", label: qsTr("Stop"), enabled: Calc.busy || Calc.programRunning, reason: qsTr("Nothing is being worked out") },
            { id: "updateRates", menu: "tools", label: qsTr("Update Currency Rates"),
              enabled: !Calc.updatingRates && Calc.rates.canFetch !== false, reason: Calc.updatingRates ? qsTr("Updating…") : "",
              words: qsTr("money exchange") },
            { id: "history", menu: "worksheet", label: qsTr("History…"), words: qsTr("Earlier sums") },
            { id: "h:clear", menu: "worksheet", label: qsTr("Clear History…"), enabled: Calc.history.length > 0, reason: qsTr("No history yet") },
            { separator: true, menu: "worksheet" },
            { id: "previousSum", menu: "worksheet", label: qsTr("Previous Sum"), shortcut: "Up", enabled: !simple, reason: qsTr("Open the worksheet first") },
            { id: "nextSum", menu: "worksheet", label: qsTr("Next Sum"), shortcut: "Down", enabled: !simple && sheet.recalled >= 0,
              reason: simple ? qsTr("Open the worksheet first") : "" },
            { separator: true, menu: "worksheet" },
            { id: "lineChange", menu: "worksheet", label: qsTr("Change the Last Line"), enabled: lastLine >= 0, reason: noLines },
            { id: "lineCopy", menu: "worksheet", label: qsTr("Copy the Last Line"), enabled: lastLine >= 0, reason: noLines },
            { id: "lineDelete", menu: "worksheet", label: qsTr("Delete the Last Line"), enabled: lastLine >= 0, reason: noLines },
            { id: "clearWorksheet", menu: "worksheet", label: qsTr("Clear the Worksheet…"), enabled: lastLine >= 0, reason: noLines },
            { id: "prog:run", menu: "program", label: qsTr("Run Program"), shortcut: "F5", enabled: !Calc.programRunning,
              reason: qsTr("The program is running"), words: qsTr("start go") },
            { id: "prog:stop", menu: "program", label: qsTr("Stop Program"), shortcut: "Esc", enabled: Calc.programRunning,
              reason: qsTr("No program is running") },
            { separator: true, menu: "program" },
            { id: "prog:examples", menu: "program", label: qsTr("Examples"), enabled: Calc.programExamples.length > 0,
              submenu: Calc.programExamples.map((e, i) => ({ id: "prog:example:" + i, label: e.title })) },
            commands.std("open", { id: "prog:open", menu: "program", label: qsTr("Open Program…") }),
            commands.std("save", { id: "prog:save", menu: "program", label: qsTr("Save Program") }),
            commands.std("saveAs", { id: "prog:saveAs", menu: "program", label: qsTr("Save Program As…") }),
            { separator: true, menu: "program" },
            { id: "prog:clearOutput", menu: "program", label: qsTr("Clear the Output"), enabled: Calc.programOutput.length > 0,
              reason: qsTr("Nothing printed yet") }
        ]
    }
    // Every command goes through here: the list, the history and line menus, the keys
    function run(id) {
        const sheet = advancedView.worksheet
        if (id.startsWith("tab:")) { setMode("advanced"); advancedView.tab = id.slice(4); return }
        if (id.startsWith("ws:")) { sheet.lineAction(id, sheet.menuLine); return }
        if (id.startsWith("prog:")) {
            setMode("advanced")
            advancedView.tab = "program"
            if (id === "prog:clearOutput") Calc.clearProgramOutput()
            else advancedView.programs.action(id)
            return
        }
        if (id.startsWith("h:") && id !== "h:clear") {
            const h = Calc.history[parseInt(id.slice(2))]
            if (!h) return
            if (win.simple) {
                if (!simpleView.useNumber(h.result)) simpleView.paste(h.expr)
                simpleView.forceActiveFocus()
            } else {
                advancedView.worksheet.insert(h.expr)
            }
            return
        }
        switch (id) {
        case "copyAnswer": if (simple) simpleView.copyAnswer(); else sheet.lineAction("ws:copy", sheet.lines.length - 1); break
        case "paste": if (simple) simpleView.pasteClipboard(); else sheet.pasteIn(); break
        case "clear": simpleView.press("C"); break
        case "negate": simpleView.press("±"); break
        case "simple": setMode("simple"); break
        case "advanced": setMode("advanced"); break
        case "degrees": Calc.degrees = !Calc.degrees; break
        case "resetGraph": advancedView.graph.plot.resetView(); break
        case "stop": Calc.stop(); Calc.stopProgram(); break
        case "updateRates": Calc.updateRates(); break
        case "history": openHistory(null); break
        case "h:clear":
            confirmDialog.ask(qsTr("Clear the history?"), qsTr("The last %1 sums are forgotten.").arg(Calc.history.length),
                              qsTr("Clear History"), () => Calc.clearHistory())
            break
        case "previousSum": sheet.focusInput(); sheet.recall(1); break
        case "nextSum": sheet.focusInput(); sheet.recall(-1); break
        case "lineChange": sheet.lineAction("ws:edit", sheet.lines.length - 1); break
        case "lineCopy": sheet.lineAction("ws:copyLine", sheet.lines.length - 1); break
        case "lineDelete": sheet.lineAction("ws:delete", sheet.lines.length - 1); break
        case "clearWorksheet":
            confirmDialog.ask(qsTr("Clear the worksheet?"), qsTr("All %1 lines are removed.").arg(sheet.lines.length),
                              qsTr("Clear"), () => advancedView.worksheet.clearAll())
            break
        }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }
    // The program's keys, while it is on the screen (Ctrl+Enter runs it too, in its editor)
    readonly property bool programShown: !simple && advancedView.tab === "program"
    Shortcut { sequence: "F5"; enabled: win.programShown && !Calc.programRunning; onActivated: win.run("prog:run") }
    Shortcut { sequence: "Esc"; enabled: win.programShown && Calc.programRunning; onActivated: win.run("prog:stop") }
    Shortcut { sequence: "Ctrl+O"; enabled: win.programShown; onActivated: win.run("prog:open") }
    Shortcut { sequence: "Ctrl+S"; enabled: win.programShown; onActivated: win.run("prog:save") }
    Shortcut { sequence: "Ctrl+Shift+S"; enabled: win.programShown; onActivated: win.run("prog:saveAs") }

    // The window as USB Maker draws it: the theme's backdrop, with the
    // calculator's parts floating on it as panels
    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            commands: commands
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }

        SimpleView {
            id: simpleView
            visible: win.simple
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: parent.width - 2 * frame.gap; height: parent.height - y - frame.gap
            onMoreClicked: win.setMode("advanced")
            onEarlierClicked: (from) => win.openHistory(from)
            onToast: (text) => win.toast(text)
        }
        AdvancedView {
            id: advancedView
            visible: !win.simple
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: parent.width - 2 * frame.gap; height: parent.height - y - frame.gap
            menu: menu
            onSimpleClicked: win.setMode("simple")
            onHistoryClicked: (from) => win.openHistory(from)
            onToast: (text) => win.toast(text)
            onTabChanged: Calc.setSetting("tab", tab)
            onClearAsked: win.run("clearWorksheet")
            onConfirm: (title, body, action, accept) => confirmDialog.ask(title, body, action, accept)
        }

        Text {
            visible: Calc.failed
            anchors.centerIn: parent
            width: parent.width - 60
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            text: qsTr("The calculator couldn't load its units and functions (libqalculate's data files are missing).")
            color: win.c.bad
            font.family: win.t.font; font.pixelSize: Theme.fs(13)
        }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 50
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: win.simple ? 90 : 100
            width: Math.min(messageText.implicitWidth + 32, frame.width - 40)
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
        }

        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }
        ContextMenu {
            id: menu
            onChosen: (id) => win.run(id)
            onClosed: if (win.simple) simpleView.forceActiveFocus(); else win.focusAdvanced()
        }
        ConfirmDialog { id: confirmDialog }
    }
}
