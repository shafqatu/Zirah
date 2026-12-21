import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Workflows
import "Icons.js" as Icons

// Zirah Workflows, as the canvas board "Workflows" draws it (USB Maker's
// frame: the theme's backdrop with floating panels). The sidebar is the
// app's own list, or in a workflow its actions and the picked box; the
// content is your workflows, or the diagram with what's under it: trying it
// with a file, a run box by box, or what a workflow from someone else can
// reach. Sheets: what starts it, and Describe it.
Window {
    id: root
    objectName: "main"
    readonly property var demo: Workflows.demo
    readonly property bool demoMode: demo.step !== undefined
    readonly property string demoStep: demoMode ? demo.step : ""
    width: 1068
    height: 742
    minimumWidth: 820; minimumHeight: 560
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: Workflows.view === "editor" && editor.valid ? qsTr("%1 — Zirah Workflows").arg(editor.name) : qsTr("Zirah Workflows")

    // The desktop's look, live (or the one --screenshot asks for)
    Binding { target: Theme; property: "name"; value: root.demoMode ? root.demo.theme : Appearance.theme }
    Binding { target: Theme; property: "night"; value: root.demoMode ? root.demo.dark === true : Appearance.dark }
    Binding { target: Theme; property: "level"; value: root.demoMode ? "Basic" : Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            if (root.demoMode) return ""
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: root.demoMode ? "" : Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: root.demoMode ? true : Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: root.demoMode ? "" : Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: root.demoMode ? "" : Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: root.demoMode ? 1.0 : Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property var editor: Workflows.editor
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius

    // What shows: sheets over the window, the sidebar's tab, what's under the diagram
    property string sheet: ""                  // starters | describe | delete
    property string sideTab: "actions"         // actions | box
    property string under: "runs"              // runs | try | run | reach
    property var shownRun: null                // a run shown box by box
    function showRun(run) { shownRun = run; under = run ? "run" : "runs" }
    function toast(text) { toaster.show(text) }

    Connections {
        target: Workflows
        function onMessage(text) { root.toast(text) }
        function onViewChanged() {
            root.sheet = ""
            root.under = root.editor.viewOnly ? "reach" : "runs"
            root.shownRun = null
        }
    }
    // A different workflow (opened from the library, from Zirah Jobs or Files,
    // or straight at start): its own panel underneath, "What it can reach" for
    // one from someone else
    property string shownId: ""
    Connections {
        target: root.editor
        function onChanged() {
            if (root.editor.id === root.shownId) return
            root.shownId = root.editor.id
            root.sheet = ""
            root.under = root.editor.viewOnly ? "reach" : "runs"
            root.shownRun = null
        }
        function onMessage(text) { root.toast(text) }
        function onTryChanged() { if (!root.editor.trying && root.editor.tryResult.file !== undefined) root.under = "try" }
        function onSelectionChanged() { if (root.editor.selected !== "") root.sideTab = "box" }
    }

    // The design's steps, for screenshots: open what each one shows
    Component.onCompleted: {
        // Opened straight into a workflow (--open, a .fxflow): its panel too
        if (root.editor.valid && root.shownId !== root.editor.id) {
            root.shownId = root.editor.id
            root.under = root.editor.viewOnly ? "reach" : "runs"
        }
        if (!demoMode) return
        const s = demoStep
        const lib = Workflows.library
        function find(test) { for (let i = 0; i < lib.length; ++i) if (test(lib[i])) return lib[i].id; return "" }
        if (s === "Your workflows" || s === "Describe it") {
            if (s === "Describe it") root.sheet = "describe"
            return
        }
        if (s === "From someone else") {
            const id = find((w) => !w.allowed)
            if (id) Workflows.open(id)
            root.under = "reach"
            const cmd = root.editor.nodes.find((n) => n.hazard)
            if (cmd) root.editor.selected = cmd.id
            return
        }
        const id = find((w) => w.starterKinds.indexOf("drop") >= 0) || (lib.length ? lib[0].id : "")
        if (!id) return
        Workflows.open(id)
        if (s === "The diagram" || s === "Starts when") {
            const resize = root.editor.nodes.find((n) => n.action === "pictures.resize")
            if (resize) root.editor.selected = resize.id
            if (root.demo.tryFile) root.editor.tryWith(root.demo.tryFile)
            if (s === "Starts when") root.sheet = "starters"
        } else if (s === "Connecting") {
            root.sideTab = "actions"
            board.demoConnect = true
        } else if (s === "Didn’t finish" || s === "Didn't finish") {
            const bad = root.editor.runs.find((r) => !r.ok)
            if (bad) root.showRun(bad)
            const save = root.editor.nodes.find((n) => n.action === "files.save")
            if (save) root.editor.selected = save.id
        }
    }

    // ---- keys ---------------------------------------------------------------------------------------
    readonly property bool typing: activeFocusItem !== null && activeFocusItem.hasOwnProperty("cursorPosition")
    Shortcut { sequences: [StandardKey.Undo]; enabled: !root.typing && Workflows.view === "editor"; onActivated: root.editor.undo() }
    Shortcut {
        sequences: [StandardKey.Delete, "Backspace"]
        enabled: !root.typing && Workflows.view === "editor" && root.editor.selected !== "" && !root.editor.viewOnly
        onActivated: root.editor.removeNode(root.editor.selected)
    }
    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (root.sheet !== "") root.sheet = ""
            else if (board && board.picking) board.cancelPick()
            else if (root.editor.selected !== "") root.editor.selected = ""
            else if (Workflows.view === "editor") Workflows.view = "library"
        }
    }
    Shortcut { sequences: [StandardKey.New]; onActivated: Workflows.open(Workflows.newWorkflow("")) }

    property alias board: editorPage.board

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: root.t.panelGap
        WindowBackdrop { anchors.fill: parent; radius: root.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: root.title
            clear: true
            active: root.active || root.demoMode
            maximized: root.maximized
            radius: root.radius
            onCloseClicked: root.close()
            onMinimizeClicked: WindowControl.minimize(root)
            onMaximizeClicked: WindowControl.toggleMaximize(root)
            onDragStarted: WindowControl.startMove(root)
        }

        Item {
            id: panels
            x: frame.gap
            y: titleBar.height + (root.t.titleClear ? 0 : frame.gap)
            width: parent.width - 2 * frame.gap
            height: parent.height - y - frame.gap

            Panel {
                id: sidePanel
                kind: "side"
                width: 236; height: parent.height
                Sidebar {
                    anchors.fill: parent
                    app: root
                }
            }
            Panel {
                id: contentPanel
                x: sidePanel.width + frame.gap
                width: parent.width - x; height: parent.height
                LibraryPage {
                    anchors.fill: parent
                    visible: Workflows.view !== "editor"
                    app: root
                }
                EditorPage {
                    id: editorPage
                    anchors.fill: parent
                    visible: Workflows.view === "editor"
                    app: root
                }
            }
        }
    }

    // ---- sheets -----------------------------------------------------------------------------------------
    Rectangle {
        anchors.fill: parent
        visible: root.sheet !== ""
        radius: root.radius
        color: Tokens.dim
        MouseArea { anchors.fill: parent; onClicked: root.sheet = "" }
    }
    StartersSheet {
        visible: root.sheet === "starters"
        anchors.centerIn: parent
        app: root
    }
    DescribeSheet {
        visible: root.sheet === "describe"
        anchors.centerIn: parent
        app: root
    }

    // Files dropped on the window: a workflow file comes in (view only); in a
    // workflow, another file is tried
    DropArea {
        anchors.fill: parent
        keys: ["text/uri-list"]
        onDropped: (drop) => {
            if (!drop.hasUrls) return
            const path = Workflows.urlToPath(drop.urls[0])
            if (path.endsWith(".fxflow")) {
                const id = Workflows.importFile(path)
                if (id) Workflows.open(id)
            } else if (Workflows.view === "editor") {
                root.editor.tryWith(path)
            }
        }
    }

    Toast { id: toaster; anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 22 }
}
