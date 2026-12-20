import QtQuick
import QtQuick.Window
import Ferrix.Ui
import Ferrix.App
import Ferrix.Whiteboard
import Ferrix.Print
import "WbIcons.js" as Icons

// Ferrix Whiteboard (canvas boards Whiteboard and WhiteboardMore): the title
// area with the board's name and whether it's saved, the tools, the endless
// board with its cards (Pen, Style, Detect shapes, Frames, Shapes) and the
// zoom card, and the sheets (New board, Open, Export, Add a picture).
// Wayfire adds the theme's outline, shadow and resize margin around it. In the
// Mac app (~/work/whiteboard) the window has the Mac's own frame and buttons
// instead, and its menu bar drives run().
Window {
    id: win
    width: 1320; height: 760
    minimumWidth: 760; minimumHeight: 460
    visible: true
    color: "transparent"
    // The system's own frame around our title area, when the app starts us with its flags
    property int nativeFlags: 0
    readonly property bool nativeFrame: nativeFlags !== 0
    flags: nativeFrame ? nativeFlags : Qt.Window | Qt.FramelessWindowHint
    title: qsTr("%1 — Whiteboard").arg(board.name)

    // The desktop's look, live
    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property Board board: WhiteboardApp.board
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized || nativeFrame ? 0 : t.appRadius
    readonly property bool sheetOpen: newSheet.visible || openSheet.visible || exportSheet.visible || picker.visible || question.visible || printOverlay.visible
                                      || shareSheet.visible || joinSheet.visible || aiSheet.visible
                                      || mermaidSheet.visible || mermaidFiles.visible
    property bool detectOpen: false
    property bool framesOpen: false
    // The sidebar (Pages or Shapes): open once a board has more than one page, unless closed by hand
    readonly property bool pagesOpen: WhiteboardApp.settings.pagesOpen === true
                                      || (WhiteboardApp.settings.pagesOpen !== false && board.pageCount > 1)
    readonly property string sideTab: WhiteboardApp.settings.sideTab === "shapes" ? "shapes" : "pages"
    readonly property bool pagesShown: pagesOpen && sideTab === "pages"
    readonly property bool shapesShown: pagesOpen && sideTab === "shapes"
    // The toolbar, when the window is too narrow for every tool: the lesser ones go in a menu
    readonly property bool narrow: width < 1010
    readonly property bool tight: width < 900          // …and Hand, Undo and Redo too
    property int menuPage: 0     // the page a page's menu is for
    property bool renaming: false
    // The Mermaid editor: open while a diagram's text is in it; beside or below the board
    readonly property bool editorOpen: mermaid.diagramId !== 0
    readonly property string editorPlace: WhiteboardApp.settings.mermaidPlace === "below" ? "below" : "side"
    property real editorSide: WhiteboardApp.settings.mermaidSide || 460
    property real editorBelow: WhiteboardApp.settings.mermaidBelow || 264
    property Item mermaidButton: null

    // Sharing (share.h): hosting, or on someone else's board as a guest
    readonly property var share: WhiteboardApp.share
    readonly property var ai: WhiteboardApp.ai
    readonly property bool onShared: share.state === "guest"
    readonly property bool viewOnly: onShared && !share.canEdit
    readonly property bool mayKeep: !onShared || share.canKeep
    // Others are on the board with one: pointers, and Follow me
    readonly property bool together: share.state === "guest" || (share.state === "hosting" && share.joined > 0)
    // A slide being presented, with room around it as the board shows a frame
    function slideView(a) { return Qt.rect(a.x - 40, a.y - 60, a.width + 80, a.height + 100) }

    Component.onCompleted: {
        WhiteboardApp.canvas = canvas
        canvas.forceActiveFocus()
        const link = WhiteboardApp.takePendingLink()
        if (link) Qt.callLater(() => joinSheet.openWith(link))
    }
    onClosing: { mermaid.flush(); WhiteboardApp.saveNow() }

    MermaidEditor {
        id: mermaid
        objectName: "mermaidEditor"
        canvas: canvas
        colours: Tokens.codeColours
    }
    // A diagram's text in the editor, and the diagram where it can be seen
    function openEditor(id) {
        textEditor.finish()
        mermaid.open(id)
        canvas.selectDiagram(id)
        Qt.callLater(() => {
            // The board got narrower (or shorter): all of the diagram in what's left
            canvas.showDiagram(id)
            editorPanel.focusText()
        })
    }
    function closeEditor() { mermaid.close(); canvas.forceActiveFocus() }
    function newDiagram() {
        const id = canvas.addDiagram(qsTr("flowchart TD\n  start([Start]) --> step[First step]\n  step --> done([Done])\n"), -1, -1, true, -1)
        if (id) openEditor(id)
    }
    function openMermaidMenu() {
        textEditor.finish()
        const b = win.mermaidButton
        const p = b ? b.mapToItem(boardArea, 0, 0) : Qt.point(12, 0)
        mermaidMenu.open(p.x, 4)
    }
    function mermaidChosen(id) {
        switch (id) {
        case "new": newDiagram(); break
        case "template": mermaidSheet.openGallery(); break
        case "paste": canvas.pasteMermaid(); canvas.forceActiveFocus(); break
        case "file": mermaidFiles.open(); break
        }
    }

    Connections {
        target: WhiteboardApp
        function onToast(text, path) { win.toast(text, path) }
        function onRaiseRequested() { win.show(); win.raise(); win.requestActivate() }
        function onJoinRequested(link) { win.show(); win.raise(); win.requestActivate(); joinSheet.openWith(link) }
    }

    // Another page shown: the Mermaid editor was for a diagram on the last one
    Connections {
        target: WhiteboardApp.board
        function onPageChanged() { if (win.editorOpen) win.closeEditor() }
    }

    Connections {
        target: win.share
        function onStateChanged() {
            if (win.share.state === "ended" && !joinSheet.visible) joinSheet.showEnded()
            if (win.share.state !== "hosting") win.knocking = []
            if (win.share.state === "guest") canvas.showEverything()
            if (win.share.active) win.share.moveView(presenter.active ? win.slideView(presenter.item.area) : canvas.viewArea)
        }
        function onLeaderViewChanged() { win.followPage() }
        function onLeaderChanged() {
            win.followPage()
            const now = win.share.leader
            if (now === win.lastLeader) return
            if (now >= 0 && !win.share.leading) win.toast(qsTr("%1 asked everyone to follow. Move the board to look around on your own.").arg(win.share.leaderName), "")
            else if (now < 0 && win.lastLeader >= 0 && !win.wasLeading && win.share.active) win.toast(qsTr("No one is leading now."), "")
            win.lastLeader = now
            win.wasLeading = win.share.leading
        }
        function onNotice(text) { win.toast(text, "") }
        function onKnocked(peer, name) { if (!shareSheet.visible) win.knocking = win.knocking.concat([{ peer: peer, name: name }]) }
        function onPeopleChanged() {
            const waiting = win.share.people.filter((p) => p.waiting).map((p) => p.peer)
            win.knocking = win.knocking.filter((k) => waiting.indexOf(k.peer) >= 0)
        }
    }
    property var knocking: []    // [{peer, name}]: asking to join, shown over the board
    property int lastLeader: -1
    property bool wasLeading: false

    // ---- messages ------------------------------------------------------------------
    property string toastText: ""
    property string toastPath: ""
    function toast(text, path) { toastText = text; toastPath = path || ""; toastTimer.restart() }
    Timer { id: toastTimer; interval: 5000; onTriggered: win.toastText = "" }
    property string detected: ""
    property int pastedDiagram: 0
    Timer { id: pastedTimer; interval: 8000; onTriggered: win.pastedDiagram = 0 }
    property point detectedAt
    Timer { id: detectedTimer; interval: 3500; onTriggered: win.detected = "" }

    // A PNG exported with its board inside: open that board, or just add the picture?
    function askAboutPicture(path, x, y) {
        question.ask(qsTr("This picture carries a board"),
                     qsTr("It was exported from Whiteboard with its board inside. Open the board to change it, or add the picture to this board as it is."),
                     qsTr("Open the Board"), () => WhiteboardApp.openBoard(path),
                     { danger: false, alt: qsTr("Add as Picture"), onAlt: () => canvas.addPictureFile(path, x, y) })
    }

    // ---- what the board does -----------------------------------------------------------
    // The sidebar on a tab; toggling: the same tab again closes it
    function openSide(tab, toggle) {
        if (toggle && pagesOpen && sideTab === tab) { WhiteboardApp.set("pagesOpen", false); return }
        if (sideTab !== tab) WhiteboardApp.set("sideTab", tab)
        if (!pagesOpen) WhiteboardApp.set("pagesOpen", true)
    }
    function pickTool(id) {
        textEditor.finish()   // words being typed are kept, not dropped
        // A tool is for the board: what covers it closes, as with a click on the dimmed board
        for (const s of [newSheet, openSheet, exportSheet, shareSheet, joinSheet, aiSheet, mermaidSheet, mermaidFiles]) s.close()
        if (id === "picture") { picker.open(); return }
        if (id === "shapes" || id === "library") { openSide("shapes", true); return }
        if (id === "mermaid") { mermaidMenu.visible ? mermaidMenu.close() : openMermaidMenu(); return }
        if (id === "frame" && canvas.tool === "frame") { canvas.tool = "select"; return }
        canvas.tool = id
        canvas.forceActiveFocus()
    }
    function present() {
        textEditor.finish()
        // From the frame chosen, or the page shown
        const frames = board.frames
        let frame = 0
        for (let i = 0; i < frames.length; ++i) if (canvas.selection.indexOf(frames[i].id) >= 0) frame = frames[i].id
        presenter.active = true
        presenter.item.startSlide = board.slideFor(frame)
        board.page = presenter.item.page
        if (share.active) share.moveView(slideView(presenter.item.area))
    }

    // ---- pages ---------------------------------------------------------------------------
    // Each window shows a page of its own; going to another stops following whoever leads
    function goToPage(key) {
        textEditor.finish()
        if (share.following) share.following = false
        board.page = key
        canvas.forceActiveFocus()
    }
    function goToPageAt(i) { if (i >= 0 && i < board.pageCount) goToPage(board.pages[i].key) }
    function newPage(index) {
        textEditor.finish()
        if (share.following) share.following = false
        board.addPage(index)
        canvas.forceActiveFocus()
    }
    function deletePage(key) {
        const p = board.pages.find((x) => x.key === key)
        if (!p || board.pageCount < 2) return
        if (p.count === 0) { board.removePage(key); return }
        question.ask(qsTr("Delete “%1”?").arg(p.name), qsTr("Everything on it goes with it. Undo brings it back."),
                     qsTr("Delete Page"), () => board.removePage(key), { danger: true })
    }
    function renamePage(key) {
        openSide("pages", false)
        Qt.callLater(() => side.pages.rename(key))
    }
    function pageEntries(key) {
        const i = board.pages.findIndex((p) => p.key === key)
        const last = board.pageCount - 1
        return [
            { id: "pageRename", label: qsTr("Rename…"), enabled: !viewOnly },
            { id: "pageDuplicate", label: qsTr("Duplicate"), enabled: !viewOnly },
            { separator: true },
            { id: "pageUp", label: qsTr("Move Up"), enabled: !viewOnly && i > 0 },
            { id: "pageDown", label: qsTr("Move Down"), enabled: !viewOnly && i < last },
            { separator: true },
            { id: "pageDelete", label: qsTr("Delete Page"), enabled: !viewOnly && last > 0 }
        ]
    }
    // Following: on the leader's page
    function followPage() {
        if (share.following && share.leaderView.width > 0 && board.page !== share.leaderPage) board.page = share.leaderPage
    }
    function run(id) {
        textEditor.finish()
        switch (id) {
        case "new": newSheet.sketchy = canvas.defaults.style !== "normal"; newSheet.hand = canvas.defaults.text !== "normal"; newSheet.open(); break
        case "open": openSheet.open(); break
        case "rename": renaming = true; nameField.text = board.name; nameField.input.forceActiveFocus(); nameField.input.selectAll(); break
        case "showInFiles": WhiteboardApp.showInFiles(board.path || WhiteboardApp.boardsFolder); break
        case "olderVersions": WhiteboardApp.olderVersions(board.path); break
        case "export": exportSheet.open(); break
        case "print": printOverlay.open({ title: board.name, remakes: true, landscape: true }); break
        case "present": present(); break
        case "share": if (onShared) share.leave(); else shareSheet.open(); break
        case "join": joinSheet.openWith(""); break
        case "connectAI": aiSheet.open(); break
        case "lead": if (share.leading) share.stopLeading(); else share.lead(); break
        case "frames": framesOpen = !framesOpen; break
        case "pages": openSide("pages", true); break
        case "shapes": openSide("shapes", true); break
        case "rotate": canvas.rotateSelection(90); break
        case "rotateBack": canvas.rotateSelection(-90); break
        case "flipH": canvas.flipSelection(true); break
        case "flipV": canvas.flipSelection(false); break
        case "tool:highlighter": pickTool("highlighter"); break
        case "tool:hand": pickTool("hand"); break
        case "undo": canvas.undo(); break
        case "redo": canvas.redo(); break
        case "tool:picture": pickTool("picture"); break
        case "tool:frame": pickTool("frame"); break
        case "newPage": newPage(-1); break
        case "nextPage": goToPageAt(board.pageIndex + 1); break
        case "previousPage": goToPageAt(board.pageIndex - 1); break
        case "renamePage": renamePage(board.page); break
        case "duplicatePage": board.duplicatePage(board.page); break
        case "deletePage": deletePage(board.page); break
        case "pageRename": renamePage(menuPage); break
        case "pageDuplicate": board.duplicatePage(menuPage); break
        case "pageUp": board.movePage(menuPage, board.pages.findIndex((p) => p.key === menuPage) - 1); break
        case "pageDown": board.movePage(menuPage, board.pages.findIndex((p) => p.key === menuPage) + 1); break
        case "pageDelete": deletePage(menuPage); break
        case "grid": canvas.grid = !canvas.grid; break
        case "everything": canvas.showEverything(); break
        case "zoomIn": canvas.zoomIn(); break
        case "zoomOut": canvas.zoomOut(); break
        case "zoom100": canvas.zoomTo(100); break
        case "cut": canvas.cut(); break
        case "copy": canvas.copy(); break
        case "paste": canvas.paste(); break
        case "duplicate": canvas.duplicate(); break
        case "delete": canvas.deleteSelected(); break
        case "front": canvas.bringToFront(); break
        case "back": canvas.sendToBack(); break
        case "group": canvas.selectionGrouped ? canvas.ungroup() : canvas.group(); break
        case "lock": canvas.toggleLock(); break
        case "picture": canvas.copyAsPicture(); break
        case "selectAll": canvas.selectAll(); break
        case "frameIt": canvas.addFrame(); break
        }
    }
    // A menu as this computer has it: the Mac's own key signs, and none of Ferrix's own entries
    function forHere(entries) {
        if (!Tokens.mac) return entries
        const keys = (k) => k === "F5" ? "⌥⌘P" : Tokens.keys(k)
        return entries.filter((e) => e.id !== "olderVersions").map((e) => e.shortcut ? Object.assign({}, e, { shortcut: keys(e.shortcut) }) : e)
    }
    readonly property var boardMenu: [
        { id: "new", label: qsTr("New Board…"), shortcut: "Ctrl+N" },
        { id: "open", label: qsTr("Open a Board…"), shortcut: "Ctrl+O" },
        { separator: true },
        { id: "rename", label: qsTr("Rename…") },
        { id: "showInFiles", label: Tokens.showInFiles, enabled: board.path !== "" },
        { id: "olderVersions", label: qsTr("Older Versions…"), enabled: board.path !== "" },
        { separator: true },
        { id: "pages", label: qsTr("Pages"), checked: pagesShown },
        { id: "shapes", label: qsTr("Shapes"), checked: shapesShown },
        { id: "newPage", label: qsTr("New Page"), shortcut: "Ctrl+Shift+N", enabled: !viewOnly },
        { id: "frames", label: qsTr("Frames"), checked: framesOpen },
        { id: "grid", label: qsTr("Dot Grid"), checked: canvas.grid },
        { separator: true },
        { id: "export", label: qsTr("Export…"), shortcut: "Ctrl+E", enabled: mayKeep },
        { id: "print", label: qsTr("Print…"), shortcut: "Ctrl+P", enabled: mayKeep },
        { id: "present", label: qsTr("Present"), shortcut: "F5" },
        { separator: true },
        { id: "share", label: onShared ? qsTr("Leave This Board") : share.state === "hosting" ? qsTr("Sharing…") : qsTr("Share…") },
        { id: "lead", label: share.leading ? qsTr("Stop Leading") : qsTr("Follow Me"), enabled: share.leading || (together && share.mayLead && share.leader < 0) },
        { id: "join", label: qsTr("Join a Board…"), enabled: !share.active },
        { separator: true },
        { id: "connectAI", label: qsTr("Connect to AI…"), enabled: WhiteboardApp.policy.allowAI }
    ]
    function contextEntries(onSelection) {
        if (!onSelection) return [
            { id: "paste", label: qsTr("Paste"), shortcut: "Ctrl+V" },
            { id: "selectAll", label: qsTr("Select All"), shortcut: "Ctrl+A" },
            { separator: true },
            { id: "everything", label: qsTr("Show Everything"), shortcut: "Shift+1" },
            { id: "grid", label: qsTr("Dot Grid"), checked: canvas.grid }]
        const locked = canvas.selectionLocked
        return [
            { id: "cut", label: qsTr("Cut"), shortcut: "Ctrl+X", enabled: !locked },
            { id: "copy", label: qsTr("Copy"), shortcut: "Ctrl+C" },
            { id: "paste", label: qsTr("Paste"), shortcut: "Ctrl+V" },
            { id: "duplicate", label: qsTr("Duplicate"), shortcut: "Ctrl+D", enabled: !locked },
            { id: "delete", label: qsTr("Delete"), shortcut: "Del", enabled: !locked },
            { separator: true },
            { id: "front", label: qsTr("Bring to Front"), shortcut: "Ctrl+Shift+]", enabled: !locked },
            { id: "back", label: qsTr("Send to Back"), shortcut: "Ctrl+Shift+[", enabled: !locked },
            { id: "group", label: canvas.selectionGrouped ? qsTr("Ungroup") : qsTr("Group", "verb"), shortcut: canvas.selectionGrouped ? "Ctrl+Shift+G" : "Ctrl+G",
              enabled: !locked && (canvas.selectionGrouped || canvas.selectionCount > 1) },
            { id: "lock", label: locked ? qsTr("Unlock") : qsTr("Lock"), shortcut: "Ctrl+Shift+L" },
            { separator: true },
            { id: "frameIt", label: qsTr("Put in a Frame") },
            { id: "picture", label: qsTr("Copy as Picture"), shortcut: "Ctrl+Shift+C" }]
    }

    // Window-wide keys (the board handles its own); the Mac app's menu bar has them instead
    component Key: Shortcut { enabled: !win.nativeFrame && !win.sheetOpen && canvas.editingId === 0 }
    Key { sequence: "Ctrl+N"; onActivated: win.run("new") }
    Key { sequence: StandardKey.Open; onActivated: win.run("open") }
    Key { sequence: "Ctrl+E"; onActivated: win.run("export") }
    Key { sequence: StandardKey.Print; onActivated: win.run("print") }
    Key { sequence: "F5"; onActivated: win.run("present") }
    Key { sequence: StandardKey.Save; onActivated: { WhiteboardApp.saveNow(); win.toast(qsTr("Saved in %1").arg(board.path ? qsTr("Documents › Boards") : ""), "") } }
    Key { sequence: "Ctrl+W"; onActivated: win.close() }
    Key { sequence: "Ctrl+Shift+N"; enabled: !win.nativeFrame && !win.sheetOpen && canvas.editingId === 0 && !win.viewOnly; onActivated: win.run("newPage") }
    Key { sequence: "Ctrl+PgDown"; onActivated: win.run("nextPage") }
    Key { sequence: "Ctrl+PgUp"; onActivated: win.run("previousPage") }

    // ---- window -------------------------------------------------------------------------
    Item {
        id: frame
        anchors.fill: parent

        Item {
            anchors.fill: parent
            clip: true
            Rectangle { y: -win.radius - 1; width: parent.width; height: parent.height + win.radius + 1; radius: win.radius; color: win.t.cBg }
        }

        TitleBar {
            id: titleBar
            width: parent.width
            height: win.nativeFrame ? 32 : 38   // a Mac's title bar: its buttons in the middle of ours
            title: ""
            active: win.active
            maximized: win.maximized
            radius: win.radius
            windowButtons: !win.nativeFrame
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }
        // The board's name (a menu: new, open, rename…) and whether it's saved
        Item {
            id: titleArea
            anchors.centerIn: titleBar
            width: titleRow.implicitWidth + 16; height: 28
            visible: !win.renaming
            Rectangle {
                anchors.fill: parent
                radius: Tokens.btnRadius
                color: titleMouse.containsMouse ? win.t.cHover : (win.t.stripeA !== "" ? win.t.toolBg : "transparent")
            }
            Row {
                id: titleRow
                anchors.centerIn: parent
                spacing: 8
                Text {
                    anchors.baseline: parent.children[1].baseline
                    text: board.name
                    color: win.t.toolText
                    opacity: win.active ? 1 : 0.6
                    font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    // Someone else's board isn't saved here: whose it is instead
                    text: win.onShared ? qsTr("Shared by %1").arg(win.share.hostName)
                        : ({ saved: qsTr("Saved"), saving: qsTr("Saving…"), edited: qsTr("Edited"), "new": qsTr("New"),
                             error: qsTr("Not saved") })[board.saveState] || ""
                    color: board.saveState === "error" ? win.t.danger : win.t.toolMuted
                    font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
                PathIcon {
                    anchors.verticalCenter: parent.verticalCenter
                    size: 12; lineWidth: 2.4
                    path: Icons.icons.chevron
                    color: win.t.toolMuted
                }
            }
            MouseArea {
                id: titleMouse
                anchors.fill: parent
                hoverEnabled: true
                onClicked: menu.openAt(titleArea.x, titleArea.y + titleArea.height + 4, win.forHere(win.boardMenu), false)
                onDoubleClicked: win.run("rename")
            }
            Accessible.role: Accessible.ButtonMenu
            Accessible.name: board.name
        }
        Field {
            id: nameField
            visible: win.renaming
            anchors.centerIn: titleBar
            width: 280; height: 28
            name: qsTr("Board name")
            onAccepted: { board.rename(text); win.renaming = false; canvas.forceActiveFocus() }
            Keys.onEscapePressed: { win.renaming = false; canvas.forceActiveFocus() }
            input.onActiveFocusChanged: if (!input.activeFocus && win.renaming) { board.rename(text); win.renaming = false }
        }

        // ---- tools, shape detection, zoom, undo, Present, Export ------------------------------
        Rectangle {
            id: toolbar
            anchors.top: titleBar.bottom
            width: parent.width; height: 50
            color: win.t.cBg
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: Tokens.line }
            // The Pages sidebar, open or closed
            ToolButton {
                id: pagesToggle
                objectName: "pagesToggle"
                x: 10; anchors.verticalCenter: parent.verticalCenter
                icon: Icons.icons.pages
                tip: qsTr("Pages")
                checked: win.pagesShown
                onClicked: win.run("pages")
            }
            Rectangle { x: pagesToggle.x + pagesToggle.width + 6; anchors.verticalCenter: parent.verticalCenter; width: 1; height: 22; color: Tokens.line }
            Text {
                visible: win.viewOnly
                x: 62; anchors.verticalCenter: parent.verticalCenter
                text: qsTr("View only: %1 is sharing this board").arg(win.share.hostName)
                color: Tokens.muted; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            Row {
                x: 58; anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                visible: !win.viewOnly
                Repeater {
                    model: Icons.tools
                    delegate: Row {
                        id: toolSlot
                        required property var modelData
                        spacing: 2
                        visible: (!toolSlot.modelData.minor || !win.narrow) && (toolSlot.modelData.id !== "hand" || !win.tight)
                        Rectangle {
                            visible: !!toolSlot.modelData.sep
                            anchors.verticalCenter: parent.verticalCenter
                            width: win.tight ? 7 : 13; height: 22; color: "transparent"
                            Rectangle { anchors.centerIn: parent; width: 1; height: 22; color: Tokens.line }
                        }
                        ToolButton {
                            id: toolBtn
                            icon: toolSlot.modelData.path
                            tip: qsTranslate("Whiteboard", toolSlot.modelData.name)
                            key: toolSlot.modelData.key
                            Component.onCompleted: if (toolSlot.modelData.id === "mermaid") win.mermaidButton = toolBtn
                            checked: toolSlot.modelData.id === "mermaid" ? mermaidMenu.visible || mermaidSheet.visible || mermaidFiles.visible
                                   : toolSlot.modelData.id === "picture" ? picker.visible
                                   : toolSlot.modelData.id === "shapes" ? win.shapesShown
                                   : (toolSlot.modelData.id === "frame" ? canvas.tool === "frame" || win.framesOpen : canvas.tool === toolSlot.modelData.id)
                            onClicked: win.pickTool(toolSlot.modelData.id)
                        }
                    }
                }
                Rectangle { width: win.tight ? 7 : 13; height: 22; color: "transparent"; anchors.verticalCenter: parent.verticalCenter
                    Rectangle { anchors.centerIn: parent; width: 1; height: 22; color: Tokens.line } }
                // The lesser tools, when the window is narrow
                ToolButton {
                    objectName: "moreTools"
                    visible: win.narrow
                    icon: Icons.icons.more
                    tip: qsTr("More Tools")
                    checked: canvas.tool === "highlighter" || canvas.tool === "frame" || picker.visible
                    onClicked: {
                        const p = mapToItem(win.contentItem, 0, height + 4)
                        const lesser = [
                            { id: "tool:highlighter", label: qsTranslate("Whiteboard", "Highlighter"), checked: canvas.tool === "highlighter" },
                            { id: "tool:picture", label: qsTranslate("Whiteboard", "Picture") },
                            { id: "tool:frame", label: qsTranslate("Whiteboard", "Frame"), shortcut: "F", checked: canvas.tool === "frame" || win.framesOpen }
                        ]
                        const more = win.tight ? [
                            { id: "tool:hand", label: qsTranslate("Whiteboard", "Hand"), shortcut: "H", checked: canvas.tool === "hand" },
                            { separator: true },
                            { id: "undo", label: qsTr("Undo"), shortcut: "Ctrl+Z", enabled: board.canUndo },
                            { id: "redo", label: qsTr("Redo"), shortcut: "Ctrl+Shift+Z", enabled: board.canRedo },
                            { separator: true }] : []
                        menu.openAt(p.x, p.y, win.forHere(more.concat(lesser)), false)
                    }
                }
                // Detect shapes: lit while on; its card has the switch and what it finds
                ToolButton {
                    id: detectButton
                    objectName: "detectButton"
                    icon: Icons.icons.detect
                    tip: canvas.detectShapes ? qsTr("Detect shapes: on") : qsTr("Detect shapes: off")
                    checked: canvas.detectShapes
                    onClicked: win.detectOpen = !win.detectOpen
                }
            }
            Row {
                anchors.right: parent.right; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                ToolButton { visible: !win.tight; width: 32; height: 30; iconSize: 16; icon: Icons.icons.undo; tip: qsTr("Undo"); key: "Ctrl+Z"; enabled: board.canUndo; onClicked: canvas.undo() }
                ToolButton { visible: !win.tight; width: 32; height: 30; iconSize: 16; icon: Icons.icons.redo; tip: qsTr("Redo"); key: "Ctrl+Shift+Z"; enabled: board.canRedo; onClicked: canvas.redo() }
                Item { width: 6; height: 1 }
                ToolButton {
                    objectName: "presentButton"
                    anchors.verticalCenter: parent.verticalCenter
                    icon: Icons.icons.present
                    tip: qsTr("Present")
                    key: Tokens.mac ? "Ctrl+Alt+P" : "F5"
                    tipLeft: true
                    onClicked: win.present()
                }
                ToolButton {
                    objectName: "shareButton"
                    anchors.verticalCenter: parent.verticalCenter
                    icon: win.onShared ? Icons.icons.leave : Icons.icons.share
                    tip: win.onShared ? qsTr("Leave this board")
                       : win.share.state === "hosting" ? (win.share.waiting > 0 ? qsTr("Sharing: %n waiting to join", "", win.share.waiting) : qsTr("Sharing"))
                       : win.share.state === "joining" ? qsTr("Joining…")
                       : qsTr("Share")
                    tipLeft: true
                    checked: win.share.state === "hosting"
                    dot: win.share.state === "hosting" || win.onShared ? "#22C55E" : win.share.state === "joining" ? "#F59E0B" : "transparent"
                    badge: win.share.state === "hosting" && win.share.waiting > 0 ? String(win.share.waiting) : ""
                    onClicked: win.share.state === "joining" ? joinSheet.openWith("") : win.run("share")
                }
                Item { width: 6; height: 1; visible: win.mayKeep }
                PushButton {
                    anchors.verticalCenter: parent.verticalCenter
                    visible: win.mayKeep
                    primary: true
                    text: qsTr("Export")
                    padding: 16
                    onClicked: win.run("export")
                }
            }
        }

        // ---- the board ---------------------------------------------------------------------
        SidePanel {
            id: side
            anchors.top: toolbar.bottom
            anchors.bottom: parent.bottom
            anchors.bottomMargin: win.radius / 2
            visible: win.pagesOpen
            tab: win.sideTab
            board: WhiteboardApp.board
            canvas: canvas
            boardItem: boardArea
            editable: !win.viewOnly
            onPickTab: (tab) => win.openSide(tab, false)
            onPick: (key) => win.goToPage(key)
            onAdd: (index) => win.newPage(index)
            onMenuAsked: (key, x, y) => {
                win.menuPage = key
                menu.openAt(x + side.x, y + side.y, win.forHere(win.pageEntries(key)), false)
            }
        }
        Item {
            id: boardArea
            anchors.top: toolbar.bottom
            anchors.bottom: parent.bottom
            anchors.bottomMargin: win.radius / 2
            anchors.left: side.visible ? side.right : parent.left
            anchors.right: parent.right
            clip: true

            BoardCanvas {
                id: canvas
                width: parent.width - (win.editorOpen && win.editorPlace === "side" ? win.editorSide : 0)
                height: parent.height - (win.editorOpen && win.editorPlace === "below" ? win.editorBelow : 0)
                board: WhiteboardApp.board
                focus: true
                darkPaper: Tokens.dark
                accent: Tokens.hi
                squareHandles: Tokens.square
                normalFont: win.t.font
                handFont: WhiteboardApp.handFont
                onToolDone: tool = "select"
                onShapeDetected: (name, x, y) => {
                    win.detected = name
                    win.detectedAt = Qt.point(x, y)
                    detectedTimer.restart()
                }
                onContextMenuRequested: (x, y, onSelection) => menu.openAt(x + boardArea.x, y + boardArea.y, win.forHere(win.contextEntries(onSelection)), false)
                onMessage: (text) => win.toast(text, "")
                onToolChanged: {
                    if (tool !== "select") win.detectOpen = false
                    // The old Shapes library tool: the sidebar's Shapes tab now
                    if (tool === "library") { tool = "select"; win.openSide("shapes", false) }
                }
                onShapesRequested: { win.openSide("shapes", false); Qt.callLater(side.shapes.focusSearch) }
                onWaveTextRequested: Qt.callLater(stylePanel.focusWaveText)
                onQuickAddRequested: (x, y) => quickAdd.openAt(x, y)
                onMermaidMenuRequested: win.openMermaidMenu()
                onDiagramEditRequested: (id) => win.openEditor(id)
                onDiagramPasted: (id) => { win.pastedDiagram = id; pastedTimer.restart() }
                // With the editor open, choosing another diagram puts its text in the editor
                onSelectionChanged: if (win.editorOpen && diagramId !== 0 && diagramId !== mermaid.diagramId) mermaid.open(diagramId)
                // Sharing: where one points and looks, and following whoever leads
                followArea: win.share.following && win.share.leaderView.width > 0 ? win.share.leaderView : Qt.rect(0, 0, 0, 0)
                onBrokeAway: win.share.following = false
                onPointerMoved: (x, y) => win.share.movePointer(x, y)
                onPointerLeft: win.share.hidePointer()
                onViewChanged: if (win.share.active && !presenter.active) win.share.moveView(viewArea)
            }

            // The others' pointers, with their names
            Item {
                objectName: "pointers"
                anchors.fill: canvas
                clip: true
                visible: win.together
                Repeater {
                    model: win.share.present
                    delegate: PointerMark {
                        id: mark
                        required property var modelData
                        readonly property var at: win.share.pointers[String(modelData.peer)]
                        property real bx: at ? at.x : 0
                        property real by: at ? at.y : 0
                        Behavior on bx { enabled: mark.visible; NumberAnimation { duration: 60 } }
                        Behavior on by { enabled: mark.visible; NumberAnimation { duration: 60 } }
                        visible: !modelData.me && at !== undefined && at.page === board.page
                        name: modelData.name
                        colour: Tokens.mono ? Tokens.ink : modelData.colour
                        ink: Tokens.mono && Tokens.dark ? "#000000" : "#FFFFFF"
                        x: Math.round((bx - canvas.viewArea.x) * canvas.zoom)
                        y: Math.round((by - canvas.viewArea.y) * canvas.zoom)
                    }
                }
            }
            // A guest's watermark, when the host (or the organization) turned it on
            Watermark {
                objectName: "watermark"
                anchors.fill: canvas
                visible: win.share.state === "guest" && win.share.watermarked
                name: win.share.myName
            }
            // AI apps at work (aibridge.h): here, and on the others' Whiteboards while sharing
            Item {
                objectName: "bots"
                anchors.fill: canvas
                clip: true
                BotSign {
                    objectName: "botSign"
                    visible: win.ai.editing && win.ai.page === board.page
                    name: win.ai.client
                    step: win.ai.lastStep
                    x: Math.round((win.ai.x - canvas.viewArea.x) * canvas.zoom)
                    y: Math.round((win.ai.y - canvas.viewArea.y) * canvas.zoom)
                    opacity: visible ? 1 : 0
                    Behavior on opacity { NumberAnimation { duration: Theme.durSlow } }
                }
                Repeater {
                    model: Object.keys(win.share.bots)
                    delegate: BotSign {
                        required property string modelData
                        readonly property var bot: win.share.bots[modelData]
                        visible: bot !== undefined && bot.page === board.page
                        name: bot ? bot.name : ""
                        x: bot ? Math.round((bot.x - canvas.viewArea.x) * canvas.zoom) : 0
                        y: bot ? Math.round((bot.y - canvas.viewArea.y) * canvas.zoom) : 0
                    }
                }
            }
            // "Claude is changing the board · Stop", while it does
            Item {
                id: botPill
                objectName: "botPill"
                readonly property var others: Object.values(win.share.bots)
                readonly property bool here: win.ai.editing
                visible: here || others.length > 0
                anchors.horizontalCenter: canvas.horizontalCenter
                anchors.top: canvas.top; anchors.topMargin: 14
                width: botRow.implicitWidth + 16; height: 34
                z: 30
                Rectangle {
                    visible: Tokens.hardShadow
                    x: 2; y: 2; width: parent.width; height: parent.height
                    color: "#000000"; opacity: Tokens.mono ? 1 : 0.3
                }
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.square ? 0 : height / 2
                    color: Tokens.card
                    border.width: Tokens.mono ? 1 : 1.5
                    border.color: Tokens.mono ? Tokens.ink : "#8B5CF6"
                }
                Row {
                    id: botRow
                    x: 10; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 8; height: 8; radius: Tokens.square ? 0 : 4
                        color: Tokens.mono ? Tokens.ink : "#8B5CF6"
                        SequentialAnimation on opacity {
                            running: botPill.visible && !Theme.reduceMotion
                            loops: Animation.Infinite
                            NumberAnimation { to: 0.3; duration: Theme.durBreath }
                            NumberAnimation { to: 1; duration: Theme.durBreath }
                        }
                    }
                    Text {
                        objectName: "botPillText"
                        anchors.verticalCenter: parent.verticalCenter
                        text: botPill.here
                              ? (win.ai.lastStep ? qsTr("%1 is changing the board: %2").arg(win.ai.client).arg(win.ai.lastStep)
                                                 : qsTr("%1 is changing the board").arg(win.ai.client))
                              : botPill.others.length > 0 ? qsTr("%1 is changing the board").arg(botPill.others[0].name) : ""
                        color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                        elide: Text.ElideRight
                        width: Math.min(implicitWidth, canvas.width - 160)
                    }
                    PushButton {
                        objectName: "botStop"
                        visible: botPill.here
                        anchors.verticalCenter: parent.verticalCenter
                        fontSize: 12; padding: 10
                        danger: true
                        text: qsTr("Stop")
                        onClicked: win.ai.stop()
                    }
                }
            }
            // Stopped: say so, and how to let it go on
            Item {
                objectName: "botStopped"
                visible: win.ai.stopped
                anchors.horizontalCenter: canvas.horizontalCenter
                anchors.top: canvas.top; anchors.topMargin: 14
                width: stoppedRow.implicitWidth + 16; height: 34
                z: 30
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.square ? 0 : height / 2
                    color: Tokens.card
                    border.width: 1; border.color: Tokens.cardBorder
                }
                Row {
                    id: stoppedRow
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("AI apps can't change the board")
                        color: Tokens.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    PushButton {
                        objectName: "botAllow"
                        anchors.verticalCenter: parent.verticalCenter
                        fontSize: 12; padding: 10
                        text: qsTr("Allow")
                        onClicked: win.ai.allow()
                    }
                }
            }
            // Leading, or following: the board edged in the leader's colour
            Rectangle {
                objectName: "followEdge"
                anchors.fill: canvas
                visible: win.share.following || win.share.leading
                color: "transparent"
                border.width: 3
                border.color: Tokens.mono ? Tokens.ink : win.share.leaderColour
            }

            // Dropped files: pictures go on the board; a board opens
            DropArea {
                anchors.fill: parent
                keys: ["text/uri-list"]
                onDropped: (drop) => {
                    let x = drop.x, y = drop.y
                    for (const u of drop.urls) {
                        const s = u.toString()
                        if (s.toLowerCase().endsWith(".fxboard")) { WhiteboardApp.openBoard(s); continue }
                        if (mermaid.isMermaidFile(s)) { mermaid.openFile(s, x, y); x += 40; y += 40; continue }
                        if (WhiteboardApp.pictureHasBoard(s)) { win.askAboutPicture(s, x, y); continue }
                        canvas.addPictureFile(s, x, y)
                        x += 24; y += 24
                    }
                    drop.accept()
                }
            }

            TextEditor { id: textEditor; canvas: canvas }
            QuickAdd {
                id: quickAdd
                canvas: canvas
                x: Math.max(8, Math.min(atX + 12, boardArea.width - width - 8))
                y: Math.max(8, Math.min(atY + 12, boardArea.height - height - 8))
                z: 20
            }

            // A shape just tidied: what it became, and how to get the drawing back
            BoardChip {
                objectName: "detectedChip"
                visible: win.detected !== ""
                x: Math.min(win.detectedAt.x, boardArea.width - width - 12)
                y: Math.min(win.detectedAt.y, boardArea.height - height - 60)    // (clear of the zoom bar)
                text: win.detected
                action: qsTr("Keep as drawn")
                onActionClicked: { canvas.keepAsDrawn(); win.detected = "" }
            }
            // While dragging: sizes, turns, where an arrow joins
            BoardChip {
                visible: canvas.hint !== ""
                x: Math.min(canvas.hintAt.x, boardArea.width - width - 12)
                y: Math.min(canvas.hintAt.y, boardArea.height - height - 12)
                text: canvas.hint
            }

            // The bar over a selected picture
            PictureBar {
                canvas: canvas
                visible: canvas.selectionType === "picture" && canvas.selectionCount === 1 && !canvas.selectionLocked && canvas.editingId === 0
                x: Math.max(8, Math.min(canvas.selectionBox.x, boardArea.width - width - 8))
                y: canvas.selectionBox.y - height - 14 > 8 ? canvas.selectionBox.y - height - 14 : canvas.selectionBox.y + canvas.selectionBox.height + 14
            }

            PenCard {
                canvas: canvas
                visible: (canvas.tool === "pen" || canvas.tool === "highlighter") && canvas.selectionCount === 0
                x: 12; y: 8
            }
            StylePanel {
                id: stylePanel
                canvas: canvas
                visible: canvas.editingId === 0 && !win.sheetOpen && !canvas.diagramWhole
                         && ((canvas.selectionCount > 0 && canvas.selectionType !== "picture" && canvas.selectionType !== "frame")
                             || (canvas.selectionCount === 0 && toolType !== ""))
                x: canvas.width - width - 14; y: 12
            }
            DetectCard {
                canvas: canvas
                visible: win.detectOpen
                x: Math.round((canvas.width - width) / 2); y: 8
            }
            FramesPanel {
                canvas: canvas
                board: WhiteboardApp.board
                visible: canvas.tool === "frame" || win.framesOpen
                x: 12; y: 12
                height: boardArea.height - 24 - 52
                onPresent: win.present()
            }
            // The shape from the library, where it would land (at the board's size)
            Item {
                id: dropGhost
                readonly property var lib: side.shapes
                visible: lib.dragging !== null && lib.dropAt.x >= 0 && lib.dropAt.y >= 0
                         && lib.dropAt.x < canvas.width && lib.dropAt.y < canvas.height
                x: lib.dropAt.x - width / 2; y: lib.dropAt.y - height / 2
                width: 240; height: 180
                BoardThumb {
                    anchors.fill: parent
                    paper: false
                    padding: 0
                    maxScale: canvas.zoom
                    item: dropGhost.lib.dragging ? dropGhost.lib.dragging.id : ""
                    itemSettings: dropGhost.lib.dragging ? dropGhost.lib.dragging.settings : ({})
                    sketchy: dropGhost.lib.sketchy
                    hand: dropGhost.lib.sketchy
                    opacity: 0.6
                    ink: dropGhost.lib.ink
                    darkPaper: Tokens.dark
                    normalFont: win.t.font
                    handFont: WhiteboardApp.handFont
                }
                BoardChip {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: parent.height + 4
                    text: dropGhost.lib.dragging ? qsTranslate("Whiteboard", dropGhost.lib.dragging.name) : ""
                    sub: qsTr("let go to add it")
                }
            }

            // Sharing: who's here, and Follow me
            Item {
                id: followPill
                objectName: "followPill"
                visible: win.together
                anchors.left: canvas.left; anchors.leftMargin: 16
                anchors.bottom: canvas.bottom; anchors.bottomMargin: 14
                width: followRow.implicitWidth + 8; height: 32
                readonly property var people: win.share.present
                readonly property string status: win.share.leading ? qsTr("Everyone is following you")
                    : win.share.leader < 0 ? ""
                    : win.share.following ? qsTr("Following %1").arg(win.share.leaderName)
                    : qsTr("%1 is leading").arg(win.share.leaderName)
                readonly property string action: win.share.leading ? qsTr("Stop")
                    : win.share.leader < 0 ? (win.share.mayLead ? qsTr("Follow Me") : "")
                    : win.share.following ? qsTr("Stop Following") : qsTr("Follow")
                function act() {
                    if (win.share.leading) win.share.stopLeading()
                    else if (win.share.leader < 0) win.share.lead()
                    else win.share.following = !win.share.following
                }
                Rectangle {
                    visible: Tokens.hardShadow
                    x: 2; y: 2; width: parent.width; height: parent.height
                    color: "#000000"; opacity: Tokens.mono ? 1 : 0.3
                }
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.radius
                    color: Tokens.card
                    border.width: 1; border.color: Tokens.cardBorder
                }
                Row {
                    id: followRow
                    x: 6; anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    // Everyone's first letter, in their colour (the first six)
                    Row {
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: -5
                        Repeater {
                            model: followPill.people.slice(0, 6)
                            delegate: Rectangle {
                                id: face
                                required property var modelData
                                width: 24; height: 24
                                radius: Tokens.square ? 0 : 12
                                color: Tokens.mono ? Tokens.ink : modelData.colour
                                border.width: 2; border.color: Tokens.card
                                Text {
                                    anchors.centerIn: parent
                                    text: (face.modelData.name || "?").charAt(0).toUpperCase()
                                    color: Tokens.mono && Tokens.dark ? "#000000" : "#FFFFFF"
                                    font.family: win.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                                }
                                MouseArea { id: faceMouse; anchors.fill: parent; hoverEnabled: true }
                                BoardChip {
                                    visible: faceMouse.containsMouse
                                    x: 0; y: -height - 8
                                    z: 10
                                    text: face.modelData.me ? qsTr("%1 (you)").arg(face.modelData.name) : face.modelData.name
                                    sub: face.modelData.host ? qsTr("sharing") : ""
                                }
                                Accessible.role: Accessible.StaticText
                                Accessible.name: face.modelData.name
                            }
                        }
                    }
                    Text {
                        visible: followPill.people.length > 6
                        anchors.verticalCenter: parent.verticalCenter
                        text: "+" + (followPill.people.length - 6)
                        color: Tokens.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Rectangle { visible: followPill.status !== "" || followPill.action !== ""; width: 1; height: 18; anchors.verticalCenter: parent.verticalCenter; color: Tokens.line }
                    Text {
                        visible: followPill.status !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        text: followPill.status
                        color: Tokens.text; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Item {
                        objectName: "followButton"
                        visible: followPill.action !== ""
                        anchors.verticalCenter: parent.verticalCenter
                        width: actionText.implicitWidth + 20; height: 26
                        Rectangle {
                            anchors.fill: parent; radius: Tokens.btnRadius
                            color: actionMouse.containsMouse ? Tokens.hover : "transparent"
                            border.width: 1; border.color: Tokens.line
                        }
                        Text {
                            id: actionText
                            anchors.centerIn: parent
                            text: followPill.action
                            color: Tokens.text; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                        }
                        MouseArea { id: actionMouse; anchors.fill: parent; hoverEnabled: true; onClicked: followPill.act() }
                        Accessible.role: Accessible.Button
                        Accessible.name: actionText.text
                        Accessible.onPressAction: followPill.act()
                    }
                }
            }

            // Zoom: −, how much, +, Show everything
            Item {
                anchors.right: canvas.right; anchors.rightMargin: 16
                anchors.bottom: canvas.bottom; anchors.bottomMargin: 14
                width: zoomRow.implicitWidth + 6; height: 32
                Rectangle {
                    visible: Tokens.hardShadow
                    x: 2; y: 2; width: parent.width; height: parent.height
                    color: "#000000"; opacity: Tokens.mono ? 1 : 0.3
                }
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.radius
                    color: Tokens.card
                    border.width: 1; border.color: Tokens.cardBorder
                }
                Row {
                    id: zoomRow
                    x: 3; anchors.verticalCenter: parent.verticalCenter
                    spacing: 2
                    ToolButton { width: 28; height: 26; iconSize: 14; icon: "M5 12h14"; tip: qsTr("Zoom out"); onClicked: canvas.zoomOut() }
                    // How much; a click: Zoom In, Zoom Out, Actual Size, Show Everything
                    Item {
                        objectName: "zoomFigure"
                        width: 48; height: 26
                        anchors.verticalCenter: parent.verticalCenter
                        Rectangle { anchors.fill: parent; radius: Tokens.btnRadius; color: zoomMouse.containsMouse ? Tokens.hover : "transparent" }
                        Text {
                            anchors.centerIn: parent
                            text: canvas.zoomPercent + "%"
                            color: Tokens.text; font.family: win.t.font; font.pixelSize: Theme.fs(12); font.features: { "tnum": 1 }
                        }
                        function openMenu() {
                            const at = mapToItem(frame, 0, 0)
                            menu.openAt(at.x - 40, at.y, win.forHere([
                                { id: "zoomIn", label: qsTr("Zoom In"), shortcut: "Ctrl++" },
                                { id: "zoomOut", label: qsTr("Zoom Out"), shortcut: "Ctrl+−" },
                                { id: "zoom100", label: qsTr("Actual Size"), shortcut: "Ctrl+0" },
                                { id: "everything", label: qsTr("Show Everything"), shortcut: "Shift+1" }]), false)
                        }
                        MouseArea { id: zoomMouse; anchors.fill: parent; hoverEnabled: true; onClicked: parent.openMenu() }
                        Accessible.role: Accessible.ButtonMenu
                        Accessible.name: qsTr("Zoom %1%").arg(canvas.zoomPercent)
                        Accessible.onPressAction: openMenu()
                    }
                    ToolButton { width: 28; height: 26; iconSize: 14; icon: Icons.icons.plus; tip: qsTr("Zoom in"); onClicked: canvas.zoomIn() }
                    Rectangle { width: 1; height: 18; anchors.verticalCenter: parent.verticalCenter; color: Tokens.line }
                    Item {
                        width: everyText.implicitWidth + 20; height: 26
                        Rectangle { anchors.fill: parent; radius: Tokens.btnRadius; color: everyMouse.containsMouse ? Tokens.hover : "transparent" }
                        Text {
                            id: everyText
                            anchors.centerIn: parent
                            text: qsTr("Show everything")
                            color: Tokens.text; font.family: win.t.font; font.pixelSize: Theme.fs(12)
                        }
                        MouseArea { id: everyMouse; anchors.fill: parent; hoverEnabled: true; onClicked: canvas.showEverything() }
                        Accessible.role: Accessible.Button
                        Accessible.name: everyText.text
                    }
                }
            }

            // Things to know: saved where, couldn't open…
            BoardChip {
                visible: win.toastText !== ""
                anchors.horizontalCenter: canvas.horizontalCenter
                anchors.bottom: canvas.bottom; anchors.bottomMargin: 60
                height: 30
                text: win.toastText
                action: win.toastPath !== "" ? Tokens.showInFiles : ""
                onActionClicked: WhiteboardApp.showInFiles(win.toastPath)
            }

            // A Mermaid diagram's toolbar, over its block
            DiagramBar {
                id: diagramBar
                objectName: "diagramBar"
                canvas: canvas
                visible: canvas.diagramWhole && canvas.editingId === 0 && !win.sheetOpen && canvas.diagramBox.width > 0
                x: Math.max(8, Math.min(canvas.diagramBox.x + canvas.diagramBox.width + 14 - width, canvas.width - width - 8))
                // Above the block's name tab; else below the block; else at the top of the board
                y: canvas.diagramBox.y - height - 46 > 8 ? canvas.diagramBox.y - height - 46
                 : canvas.diagramBox.y + canvas.diagramBox.height + 24 + height < canvas.height - 60 ? canvas.diagramBox.y + canvas.diagramBox.height + 24
                 : 8
                onEditRequested: (id) => win.openEditor(id)
            }
            // Mermaid text pasted with Ctrl+V: a diagram, unless words were wanted
            BoardChip {
                objectName: "pastedChip"
                visible: win.pastedDiagram !== 0 && canvas.diagramId === win.pastedDiagram
                x: Math.max(8, Math.min(canvas.diagramBox.x - 14, canvas.width - width - 8))
                y: Math.min(canvas.diagramBox.y + canvas.diagramBox.height + 26, canvas.height - height - 60)
                text: qsTr("Pasted as a Mermaid diagram")
                action: qsTr("Paste as text instead")
                onActionClicked: { canvas.pasteAsTextInstead(); win.pastedDiagram = 0 }
            }

            // The Mermaid editor, docked beside or below the board
            MermaidPanel {
                id: editorPanel
                objectName: "mermaidPanel"
                visible: win.editorOpen
                editor: mermaid
                place: win.editorPlace
                x: place === "side" ? canvas.width : 0
                y: place === "side" ? 0 : canvas.height
                width: place === "side" ? win.editorSide : boardArea.width
                height: place === "side" ? boardArea.height : win.editorBelow
                onCloseRequested: win.closeEditor()
                onLeaveRequested: canvas.forceActiveFocus()
                onPlacePicked: (p) => WhiteboardApp.set("mermaidPlace", p)
            }
            // Drag to resize it
            Item {
                visible: win.editorOpen
                readonly property bool side: win.editorPlace === "side"
                x: side ? canvas.width - 6 : 0
                y: side ? 0 : canvas.height - 6
                width: side ? 12 : boardArea.width
                height: side ? boardArea.height : 12
                z: 3
                Rectangle {
                    anchors.centerIn: parent
                    width: parent.side ? 6 : 40; height: parent.side ? 40 : 6
                    radius: 3
                    color: Tokens.mono ? Tokens.ink : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.3)
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: parent.side ? Qt.SplitHCursor : Qt.SplitVCursor
                    onPositionChanged: (m) => {
                        if (!pressed) return
                        const p = mapToItem(boardArea, m.x, m.y)
                        if (parent.side) win.editorSide = Math.max(300, Math.min(boardArea.width - 320, boardArea.width - p.x))
                        else win.editorBelow = Math.max(140, Math.min(boardArea.height - 160, boardArea.height - p.y))
                    }
                    onReleased: WhiteboardApp.set(parent.side ? "mermaidSide" : "mermaidBelow", Math.round(parent.side ? win.editorSide : win.editorBelow))
                }
                Accessible.role: Accessible.Separator
                Accessible.name: qsTr("Drag to resize the editor")
            }

            MermaidMenu {
                id: mermaidMenu
                objectName: "mermaidMenu"
                anchors.fill: parent
                onChosen: (id) => win.mermaidChosen(id)
                onClosed: canvas.forceActiveFocus()
            }
            MermaidSheet {
                id: mermaidSheet
                objectName: "mermaidSheet"
                anchors.fill: parent
                editor: mermaid
                canvas: canvas
                onClosed: canvas.forceActiveFocus()
                onAdded: (id) => win.openEditor(id)
                onOpenFileRequested: mermaidFiles.open()
            }
            MermaidFileSheet {
                id: mermaidFiles
                anchors.fill: parent
                editor: mermaid
                onClosed: canvas.forceActiveFocus()
            }

            NewBoardSheet { id: newSheet; objectName: "newSheet"; anchors.fill: parent; onClosed: canvas.forceActiveFocus(); onOpenBoardsRequested: openSheet.open() }
            OpenSheet { id: openSheet; anchors.fill: parent; onClosed: canvas.forceActiveFocus() }
            ExportSheet { id: exportSheet; anchors.fill: parent; canvas: canvas; onClosed: canvas.forceActiveFocus() }
            ShareSheet { id: shareSheet; objectName: "shareSheet"; anchors.fill: parent; onClosed: canvas.forceActiveFocus(); onVisibleChanged: if (visible) win.knocking = [] }
            JoinSheet { id: joinSheet; objectName: "joinSheet"; anchors.fill: parent; onClosed: canvas.forceActiveFocus() }
            ConnectAISheet { id: aiSheet; objectName: "aiSheet"; anchors.fill: parent; onClosed: canvas.forceActiveFocus() }

            // Someone asks to join while the Share sheet is shut
            Column {
                anchors.horizontalCenter: parent.horizontalCenter
                y: 12
                z: 40
                spacing: 8
                Repeater {
                    model: win.knocking
                    delegate: Popover {
                        id: knock
                        required property var modelData
                        required property int index
                        objectName: "knock_" + index
                        // What the host knows of them (share.h): the computer, whether it's the one they used before, a certificate
                        readonly property var who: win.share.people.find((p) => p.peer === modelData.peer) || ({})
                        readonly property bool warn: who.device === "other"
                        width: 400
                        padding: 12
                        Column {
                            width: parent.width
                            spacing: 8
                            Row {
                                width: parent.width
                                spacing: 8
                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    text: qsTr("Wants to join as")
                                    color: Tokens.muted; font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                                }
                                Field {
                                    id: knockName
                                    objectName: "knockName"
                                    width: parent.width - x
                                    name: qsTr("Name on the board")
                                    text: knock.modelData.name
                                    onAccepted: { win.share.rename(knock.modelData.peer, text); win.share.allow(knock.modelData.peer) }
                                }
                            }
                            Text {
                                objectName: "knockWho"
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: {
                                    const p = knock.who
                                    const l = []
                                    if (p.verified) l.push(p.issuer ? qsTr("✓ Certificate from %1").arg(p.issuer) : qsTr("✓ Organization certificate"))
                                    else if (p.device === "same") l.push(p.knownAs ? qsTr("The computer %1 used before").arg(p.knownAs) : qsTr("Same computer as before"))
                                    else if (p.device === "other") l.push(qsTr("⚠ Not the computer %1 used before").arg(p.knownAs))
                                    else if (p.device === "new") l.push(qsTr("First time from this computer"))
                                    if (p.computer) l.push(p.address ? qsTr("%1 (%2)").arg(p.computer).arg(p.address) : p.computer)
                                    if (p.typed && p.typed !== knockName.text) l.push(qsTr("typed “%1”").arg(p.typed))
                                    if (p.code) l.push(qsTr("code %1").arg(p.code.replace(" ", "\u00a0")))
                                    return l.join(" · ")
                                }
                                color: knock.warn ? Tokens.err : knock.who.verified ? Tokens.ok : Tokens.muted
                                font.family: win.t.font; font.pixelSize: Theme.fs(12)
                                font.weight: knock.warn ? Font.DemiBold : Font.Normal
                            }
                            Row {
                                anchors.right: parent.right
                                spacing: 8
                                PushButton { text: qsTr("Turn Away"); onClicked: win.share.turnAway(knock.modelData.peer) }
                                PushButton {
                                    objectName: "knockLetIn"
                                    text: qsTr("Let In"); primary: !knock.warn
                                    onClicked: { win.share.rename(knock.modelData.peer, knockName.text); win.share.allow(knock.modelData.peer) }
                                }
                            }
                        }
                    }
                }
            }
            // Print (Ctrl+P): Ferrix's one print sheet; frames one to a page, fitted to the paper
            PrintOverlay {
                id: printOverlay
                anchors.fill: parent
                onWantDocument: (o, forPrint) => printOverlay.deliver(WhiteboardApp.printPdf(o), forPrint)
                onDone: (r) => {
                    if (r.printed) win.toast(qsTr("Sent to %1").arg(r.printerLabel || r.printer), "")
                    else if (r.saved) win.toast(qsTr("Saved as “%1”").arg(r.saved), r.saved)
                    canvas.forceActiveFocus()
                }
            }
            PicturePicker { id: picker; anchors.fill: parent; canvas: canvas; onClosed: canvas.forceActiveFocus() }
        }

        // A dropped picture that carries a board: open the board, or just add the picture?
        ConfirmDialog { id: question; onClosed: canvas.forceActiveFocus() }

        ContextMenu {
            id: menu
            onChosen: (id) => win.run(id)
            onClosed: if (!win.renaming) canvas.forceActiveFocus()
        }
    }

    // Presenting: its own full-screen window
    Loader {
        id: presenter
        active: false
        sourceComponent: PresentWindow {
            board: WhiteboardApp.board
            visible: true
            // Sharing: followers see the slide, and the laser where it points
            onAreaChanged: {
                win.board.page = page   // the board behind shows the slide's page too
                if (win.share.active) win.share.moveView(win.slideView(area))
            }
            onPointerMoved: (x, y) => win.share.movePointer(x, y)
            onPointerLeft: win.share.hidePointer()
            onEnded: {
                presenter.active = false
                if (win.share.active) win.share.moveView(canvas.viewArea)
                win.requestActivate()
                canvas.forceActiveFocus()
            }
        }
    }
}
