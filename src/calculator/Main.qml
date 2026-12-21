import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Calculator

// Calculator: a simple keypad for everyone that opens up, in the same
// window, into a worksheet with graphs, solving, units and programmer tools.
// Which one you used last, and each one's size, are remembered.
Window {
    id: win
    readonly property string firstMode: Calc.startMode !== "" ? Calc.startMode : String(Calc.setting("mode", "simple"))
    property string mode: firstMode === "advanced" ? "advanced" : "simple"
    readonly property bool simple: mode === "simple"
    function sizeFor(m) {
        return Qt.size(Number(Calc.setting(m + "/width", m === "simple" ? 340 : 990)),
                       Number(Calc.setting(m + "/height", m === "simple" ? 560 : 850)))
    }
    width: sizeFor(mode).width
    height: sizeFor(mode).height
    minimumWidth: simple ? 300 : 860
    minimumHeight: simple ? 480 : 600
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
        if (maximized) WindowControl.toggleMaximize(win)
        const size = sizeFor(m)
        mode = m
        Calc.setSetting("mode", m)
        width = size.width
        height = size.height
        if (m === "simple") simpleView.forceActiveFocus()
        else advancedView.worksheet.focusInput()
    }
    onClosing: rememberSize()

    Component.onCompleted: {
        if (["graph", "solve", "units", "programmer"].indexOf(Calc.startTab) >= 0) advancedView.tab = Calc.startTab
        else advancedView.tab = String(Calc.setting("tab", "graph"))
        if (Calc.demo) advancedView.graph.plot.setView(-2, 12, -1, 1)
        if (simple) simpleView.forceActiveFocus()
        else advancedView.worksheet.focusInput()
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
        const p = from.mapToItem(menu, 0, from.height + 4)
        menu.menuWidth = 320
        menu.openAt(Math.min(p.x, frame.width - 330), p.y, entries, false)
    }
    Connections {
        target: menu
        function onChosen(id) {
            if (!id.startsWith("h:")) return
            if (id === "h:clear") {
                confirmDialog.ask(qsTr("Clear the history?"), qsTr("The last %1 sums are forgotten.").arg(Calc.history.length),
                                  qsTr("Clear History"), () => Calc.clearHistory())
                return
            }
            const h = Calc.history[parseInt(id.slice(2))]
            if (!h) return
            if (win.simple) {
                if (!simpleView.useNumber(h.result)) simpleView.paste(h.expr)
                simpleView.forceActiveFocus()
            } else {
                advancedView.worksheet.insert(h.expr)
            }
        }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequence: "Ctrl+Q"; onActivated: win.close() }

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
            onClearAsked: confirmDialog.ask(qsTr("Clear the worksheet?"), qsTr("All %1 lines are removed.").arg(worksheet.lines.length),
                                            qsTr("Clear"), () => advancedView.worksheet.clearAll())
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
            anchors.bottom: parent.bottom; anchors.bottomMargin: win.simple ? 66 : 32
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
            onClosed: if (win.simple) simpleView.forceActiveFocus(); else advancedView.worksheet.focusInput()
        }
        ConfirmDialog { id: confirmDialog }
    }
}
