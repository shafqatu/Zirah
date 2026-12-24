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
    width: 1180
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
    property string sheet: ""                  // starters | describe | share
    property string sideTab: "actions"         // actions | box
    property string under: "runs"              // runs | try | run | reach
    property var shownRun: null                // a run shown box by box
    function showRun(run) { shownRun = run; under = run ? "run" : "runs" }
    // The Gallery, with one ready-made workflow picked ("" for the first)
    function showTemplate(id) {
        if (id !== "") { galleryPage.group = "all"; galleryPage.picked = id; galleryPage.looking = false }
        Workflows.view = "gallery"
    }
    function toast(text) { toaster.show(text) }

    Connections {
        target: Workflows
        function onMessage(text) { root.toast(text) }
        function onChosen(purpose, paths) {
            if (purpose !== "import" || !paths.length) return
            const id = Workflows.importFile(paths[0])
            if (id) Workflows.open(id)
        }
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
        if (s === "Gallery") { Workflows.view = "gallery"; return }
        if (s === "Runs") { Workflows.view = "runs"; return }
        if (s === "Share") {
            const shared = find((w) => w.allowed && w.name === "Receipts into one PDF") || find((w) => w.allowed)
            if (shared) Workflows.open(shared)
            root.sheet = "share"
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
        if (s === "Try again" || s === "Run tests" || s === "Look inside") {
            const tests = find((w) => w.name === "Run tests when I save")
            if (!tests) return
            Workflows.open(tests)
            const box = root.editor.nodes.find((n) => n.action === "box.run")
            if (box) root.editor.selected = box.id
            if (s === "Look inside") {
                const bad = root.editor.runs.find((r) => !r.ok || r.failed > 0)
                if (bad) { root.showRun(bad); Qt.callLater(() => editorPage.report.lookInside(bad.failedAt || bad.stoppedAt || "")) }
            }
            if (s === "Run tests") { const bad = root.editor.runs.find((r) => !r.ok || r.failed > 0); if (bad) root.showRun(bad) }
            return
        }
        if (s === "Web hook") {
            const pick = find((w) => w.allowed && w.name === "Pretty JSON") || find((w) => w.allowed)
            if (pick) Workflows.open(pick)
            root.editor.setStarter("hook", true, {})
            root.sheet = "starters"
            Qt.callLater(() => { startersSheet.focusKind = "hook" })
            return
        }
        if (s === "Starters") {
            const pick = find((w) => w.allowed && w.starterKinds.indexOf("folder") >= 0) || (lib.length ? lib[0].id : "")
            if (pick) Workflows.open(pick)
            root.sheet = "starters"
            return
        }
        const id = find((w) => w.allowed && w.starterKinds.indexOf("files") >= 0) || find((w) => w.allowed) || (lib.length ? lib[0].id : "")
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

    // ---- every command in one list (src/ui/CommandList.qml): the menu button and F10,
    // the top bar's menus, search and the check ----
    readonly property alias commandList: commands
    function run(id) {
        const e = editor
        if (id.startsWith("template.")) { showTemplate(id.slice(9)); return }
        if (id.startsWith("filter.")) { Workflows.filter = id.slice(7); Workflows.view = "library"; return }
        if (id.startsWith("go.")) { Workflows.view = id.slice(3); return }
        if (id.startsWith("add.")) {
            const a = id.slice(4)
            if (e.selected !== "") e.addAfter(e.selected, 0, a, 0, 0) || e.addNode(a, 300, 300)
            else e.addNode(a, 300, 300)
            return
        }
        const runs = e.runs, at = shownRun ? runs.findIndex((r) => r.run === shownRun.run) : -1
        switch (id) {
        case "new": { const w = Workflows.newWorkflow(""); if (w) Workflows.open(w) } break
        case "describe": sheet = "describe"; break
        case "library": Workflows.filter = "all"; Workflows.view = "library"; break
        case "openFile": Workflows.choose("import", qsTr("Open a workflow"), false, false, ""); break
        case "pasteFlow": {
            const id = Workflows.importText(Workflows.clipboardText())
            if (id) Workflows.open(id)
        } break
        case "share": sheet = "share"; break
        case "undo": e.undo(); break
        case "delete": if (e.selected !== "") e.removeNode(e.selected); break
        case "nameColour": e.selected = ""; sideTab = "box"; break
        case "tidy": e.tidy(); Qt.callLater(board.fit); break
        case "zoomIn": board.zoom = Math.min(1.5, Math.round((board.zoom + 0.1) * 10) / 10); break
        case "zoomOut": board.zoom = Math.max(0.5, Math.round((board.zoom - 0.1) * 10) / 10); break
        case "fit": board.fit(); break
        case "sideActions": sideTab = "actions"; break
        case "sideBox": sideTab = "box"; break
        case "note": board.addNoteHere(); break
        case "run": editorPage.runClicked(); break
        case "tryFile": editorPage.tryDialog.open(); break
        case "closeTry": e.clearTry(); under = "runs"; break
        case "starters": sheet = "starters"; break
        case "allRuns": showRun(null); break
        case "olderRun": if (at >= 0 && at < runs.length - 1) showRun(runs[at + 1]); break
        case "newerRun": if (at > 0) showRun(runs[at - 1]); break
        case "runAgain": if (shownRun) e.runAgain(shownRun.run); break
        case "changeBox": if (shownRun && shownRun.stoppedAt !== undefined) { e.selected = shownRun.stoppedAt; sideTab = "box" } break
        case "showInFiles": if (shownRun && (shownRun.outputs || []).length) Workflows.openFolderOf(shownRun.outputs[0]); break
        case "lookInside": if (shownRun && shownRun.ok === true && (shownRun.failed || 0) > 0) editorPage.report.lookInside(shownRun.failedAt); break
        case "boxByBox": editorPage.report.looking = ""; break
        case "addTemplate": if (Workflows.view === "gallery" && galleryPage.tpl) galleryPage.addIt(); break
        case "allow": editorPage.reach.allowIt(); break
        case "allowAsIs": editorPage.reach.allowAll(); break
        case "deleteIt": Workflows.remove(e.id); break
        }
    }
    CommandList {
        id: commands
        window: root
        appName: qsTr("Zirah Workflows")
        helpAbout: "app:org.zirah.Workflows"
        spelling: true     // Edit › Next Misspelt Word, Check Spelling Here (SpellCheck.qml)
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go"), commands.stdMenu("insert"),
                { id: "workflow", title: qsTr("Workflow"), icon: Icons.flow }]
        entries: () => root.commandEntries()
        onTriggered: (id) => root.run(id)
    }
    function commandEntries() {
        const e = editor
        const inEditor = Workflows.view === "editor" && e.valid
        const can = inEditor && !e.viewOnly
        const sel = e.selection || ({})
        const noFlow = qsTr("Open a workflow first")
        const why = !inEditor ? noFlow : qsTr("It’s view only until you allow it")
        const run = under === "run" && shownRun ? shownRun : null
        const runs = e.runs || []
        const at = run ? runs.findIndex((r) => r.run === run.run) : -1
        const noRun = qsTr("Show a run first")
        const filters = [["all", qsTr("All Workflows")], ["today", qsTr("Ran Today")], ["look", qsTr("Need a Look")], null,
                         ["keys", qsTr("Keys and Search")], ["files", qsTr("Files and Folders")], ["drives", qsTr("Drives and Phone")],
                         ["network", qsTr("Network")], ["times", qsTr("Set Times")], ["programs", qsTr("Terminal and Hooks")],
                         null, ["failed", qsTr("Didn’t Finish")], ["waiting", qsTr("Waiting for Your OK")]]
        return [
            { id: "new", menu: "file", label: qsTr("New Workflow"), shortcut: "Ctrl+N", words: qsTr("make create blank") },
            { id: "templates", menu: "file", label: qsTr("New from the Gallery"), words: qsTr("start from example template ready-made"),
              submenu: [{ id: "go.gallery", label: qsTr("Open the Gallery…") }].concat(...Workflows.templateGroups.filter((g) => g.id !== "all").map((g) =>
                  [{ separator: true }].concat(Workflows.templates.filter((x) => x.group === g.id).map((x) => ({ id: "template." + x.id, label: x.title, words: x.sub }))))) },
            { id: "describe", menu: "file", label: qsTr("Describe It…"), words: qsTr("ai draws it professor words") },
            // The Gallery's Add it: the one shown there, with its answers
            { id: "addTemplate", menu: "file", label: qsTr("Add to Your Workflows"), enabled: Workflows.view === "gallery" && !!galleryPage.tpl,
              reason: qsTr("Pick one in the Gallery first"), words: qsTr("templates ready-made examples") },
            { separator: true, menu: "file" },
            { id: "openFile", menu: "file", label: qsTr("Open a Workflow File…"), shortcut: "Ctrl+O", words: qsTr("import fxflow someone sent") },
            { id: "pasteFlow", menu: "file", label: qsTr("Paste a Workflow"), words: qsTr("import text clipboard someone sent") },
            { id: "share", menu: "file", label: qsTr("Share…"), enabled: inEditor && !e.viewOnly, reason: inEditor ? qsTr("Allow it first") : noFlow,
              words: qsTr("send export nearby file copy as text") },
            commands.std("undo", { enabled: can && e.canUndo, reason: can ? qsTr("Nothing to undo") : why }),
            { separator: true, menu: "edit" },
            commands.std("delete", { label: qsTr("Take This Box Out"), enabled: can && sel.id !== undefined && sel.isStart !== true,
              reason: !can ? why : sel.isStart === true ? qsTr("The start stays") : qsTr("Pick a box first"), words: qsTr("remove delete box") }),
            { id: "nameColour", menu: "edit", label: qsTr("Name and Colour…"), enabled: can, reason: why, words: qsTr("rename title hue") },
            { id: "tidy", menu: "edit", label: qsTr("Tidy Up"), enabled: can, reason: why, words: qsTr("arrange layout neat") },
            commands.std("zoomIn", { shortcut: "", enabled: inEditor && board.zoom < 1.5, reason: inEditor ? qsTr("As large as it goes") : noFlow }),
            commands.std("zoomOut", { shortcut: "", enabled: inEditor && board.zoom > 0.5, reason: inEditor ? qsTr("As small as it goes") : noFlow }),
            { id: "fit", menu: "view", label: qsTr("Zoom to Fit"), enabled: inEditor, reason: noFlow, words: qsTr("whole diagram all boxes") },
            { separator: true, menu: "view" },
            { id: "sideActions", menu: "view", label: qsTr("Actions"), checked: inEditor && sideTab === "actions", enabled: inEditor, reason: noFlow, words: qsTr("sidebar palette") },
            { id: "sideBox", menu: "view", label: qsTr("This Box"), checked: inEditor && sideTab === "box", enabled: inEditor, reason: noFlow, words: qsTr("sidebar settings inspector") },
            { separator: true, menu: "view" },
            { id: "filters", menu: "view", label: qsTr("Show"), words: qsTr("filter"),
              submenu: filters.map((f) => f ? ({ id: "filter." + f[0], label: f[1], checked: Workflows.view !== "editor" && Workflows.filter === f[0] }) : ({ separator: true })) },
            { id: "library", menu: "go", label: qsTr("Your Workflows"), checked: Workflows.view === "library", words: qsTr("back library all") },
            { id: "go.gallery", menu: "go", label: qsTr("Gallery"), checked: Workflows.view === "gallery", words: qsTr("templates ready-made examples") },
            { id: "go.runs", menu: "go", label: qsTr("Runs"), checked: Workflows.view === "runs", words: qsTr("history log failed look inside") },
            { id: "note", menu: "insert", label: qsTr("Note"), enabled: can, reason: why, words: qsTr("sticky comment") },
            { separator: true, menu: "insert" },
            ...Workflows.catalog.map((g) => ({ id: "group." + g.id, menu: "insert", label: g.name, enabled: can, reason: why,
                                               submenu: g.actions.map((a) => ({ id: "add." + a.id, label: a.title, words: a.help || "" })) })),
            { id: "run", menu: "workflow", label: e.running ? qsTr("Running…") : qsTr("Run"), enabled: inEditor && !e.running,
              reason: inEditor ? qsTr("It’s running") : noFlow, words: qsTr("start go") },
            { id: "tryFile", menu: "workflow", label: qsTr("Try with a File…"), enabled: inEditor && !e.trying, reason: inEditor ? qsTr("Trying it now") : noFlow,
              words: qsTr("test preview see what happens") },
            { id: "closeTry", menu: "workflow", label: qsTr("Close the Try"), enabled: inEditor && under === "try", reason: qsTr("Nothing is being tried") },
            { id: "starters", menu: "workflow", label: qsTr("Change What Starts It…"), enabled: can, reason: why, words: qsTr("starter trigger when schedule watch folder") },
            { separator: true, menu: "workflow" },
            { id: "allRuns", menu: "workflow", label: qsTr("All Runs"), enabled: !!run, reason: noRun, words: qsTr("history list") },
            { id: "olderRun", menu: "workflow", label: qsTr("Older Run"), enabled: !!run && at >= 0 && at < runs.length - 1, reason: run ? qsTr("It’s the oldest") : noRun },
            { id: "newerRun", menu: "workflow", label: qsTr("Newer Run"), enabled: !!run && at > 0, reason: run ? qsTr("It’s the newest") : noRun },
            { id: "runAgain", menu: "workflow", label: qsTr("Run Again from Here"), enabled: !!run && run.ok === false && run.kept === true && !e.running,
              reason: run ? qsTr("Only for a run that didn’t finish") : noRun },
            { id: "changeBox", menu: "workflow", label: qsTr("Change That Box"), enabled: !!run && run.ok === false && run.stoppedAt !== undefined,
              reason: run ? qsTr("Only for a run that didn’t finish") : noRun },
            { id: "showInFiles", menu: "workflow", label: qsTr("Show in Files"), enabled: !!run && run.ok === true && (run.outputs || []).length > 0,
              reason: run ? qsTr("It made no files") : noRun },
            // The run's Look inside (a finished run where some items didn't work) and its ‹ back
            { id: "lookInside", menu: "workflow", label: qsTr("Look Inside"), enabled: !!run && run.ok === true && (run.failed || 0) > 0 && editorPage.report.looking === "",
              reason: !run ? noRun : editorPage.report.looking !== "" ? qsTr("Inside it now") : qsTr("Only for a run where something didn’t work"),
              words: qsTr("history log failed look inside") },
            { id: "boxByBox", menu: "workflow", label: qsTr("Back to Box by Box"), enabled: !!run && editorPage.report.looking !== "",
              reason: run ? qsTr("Look inside a box first") : noRun },
            { separator: true, menu: "workflow" },
            { id: "allow", menu: "workflow", label: e.hasCommands ? qsTr("Take Out the Command, Then Allow") : qsTr("Allow It"),
              enabled: inEditor && e.viewOnly, reason: inEditor ? qsTr("It’s allowed already") : noFlow, words: qsTr("trust from someone else") },
            { id: "allowAsIs", menu: "workflow", label: qsTr("Allow As It Is…"), enabled: inEditor && e.viewOnly, reason: inEditor ? qsTr("It’s allowed already") : noFlow },
            { id: "deleteIt", menu: "workflow", label: qsTr("Delete This Workflow"), enabled: inEditor && e.viewOnly,
              reason: inEditor ? qsTr("Only one from someone else can be deleted here") : noFlow, words: qsTr("remove") }
        ]
    }

    // ---- keys ---------------------------------------------------------------------------------------
    readonly property bool typing: activeFocusItem !== null && activeFocusItem.hasOwnProperty("cursorPosition")
    Shortcut { sequences: [StandardKey.Undo]; enabled: !root.typing && Workflows.view === "editor"; onActivated: root.run("undo") }
    Shortcut {
        sequences: [StandardKey.Delete, "Backspace"]
        enabled: !root.typing && Workflows.view === "editor" && root.editor.selected !== "" && !root.editor.viewOnly
        onActivated: root.run("delete")
    }
    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (root.sheet !== "") root.sheet = ""
            else if (board && board.picking) board.cancelPick()
            else if (root.editor.selected !== "") root.editor.selected = ""
            else if (Workflows.view !== "library") Workflows.view = "library"
        }
    }
    Shortcut { sequences: [StandardKey.New]; onActivated: root.run("new") }
    Shortcut { sequences: [StandardKey.Open]; onActivated: root.run("openFile") }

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
            commands: commands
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
                    visible: Workflows.view === "library"
                    app: root
                }
                GalleryPage {
                    id: galleryPage
                    anchors.fill: parent
                    visible: Workflows.view === "gallery"
                    app: root
                }
                RunsPage {
                    anchors.fill: parent
                    visible: Workflows.view === "runs"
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
        id: startersSheet
        visible: root.sheet === "starters"
        anchors.centerIn: parent
        app: root
    }
    DescribeSheet {
        visible: root.sheet === "describe"
        anchors.centerIn: parent
        app: root
    }
    ShareSheet {
        visible: root.sheet === "share"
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
