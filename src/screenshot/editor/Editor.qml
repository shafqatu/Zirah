import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Draw
import "EditorIcons.js" as EIcons

// The screenshot editor, as the design's "Mark up" and "Copy text" steps:
// the title, a toolbar (colours, width, undo, then Copy text, Pin, Copy,
// Send and Save), the tools down the left, the picture with its marks, the
// status line, and the side panel with the text found in the picture.
// Marks stay editable until the window closes; Save writes "… (edited).png"
// next to the shot, so the shot itself is never changed.
Window {
    id: editor
    property string source: ""                  // the picture (path or file: URL)
    property string startMode: "markup"         // "markup" or "text" (Copy text open)
    property bool sampleMarks: false            // tests: a few marks of each kind
    property string savedPath: ""               // the edited copy, once saved
    readonly property alias canvas: canvas
    readonly property DrawDocument document: canvas.document
    readonly property alias ocrEngine: ocr
    readonly property alias contextMenu: menu
    property bool ocrOn: false

    width: Math.min(1300, Screen.desktopAvailableWidth > 200 ? Screen.desktopAvailableWidth - 60 : 1300)
    height: Math.min(800, Screen.desktopAvailableHeight > 200 ? Screen.desktopAvailableHeight - 60 : 800)
    // (the toolbar's marks at the left, with fill and style for shapes, and Copy text, Pin,
    // Copy, Send and Save at the right, as icons, side by side without meeting)
    minimumWidth: 940
    minimumHeight: 480
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("%1 — Screenshot").arg(fileName || qsTr("Picture"))

    // The Screenshot app (pin, Files, Mail); the editor also opens without it, in tests
    readonly property bool hasApp: typeof ScreenshotApp !== "undefined" && ScreenshotApp !== null
    // Inside the app its main window already ties the theme to the desktop's look;
    // on its own, the editor does it. (Two windows binding the same singleton would
    // undo each other's bindings as they close.)
    readonly property bool standalone: !hasApp || typeof ScreenshotApp.paintWhole !== "function"
    Binding { when: editor.standalone; target: Theme; property: "name"; value: Appearance.theme }
    Binding { when: editor.standalone; target: Theme; property: "night"; value: Appearance.dark }
    Binding { when: editor.standalone; target: Theme; property: "level"; value: Appearance.level }
    Binding { when: editor.standalone; target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { when: editor.standalone; target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { when: editor.standalone; target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { when: editor.standalone; target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { when: editor.standalone; target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property string fileName: EditorFiles.fileName(source)
    readonly property bool loaded: document.hasBackground
    readonly property bool modal: confirm.visible || saveAs.visible || menu.visible
    // The desk the picture lies on (the design's colours; the dark versions use their sidebar's)
    readonly property color deskColor: t.night ? t.sideSolid
        : ({ mono: "#FFFFFF", unix: "#9EA3B2", gray: "#C8C8C8", gel: "#D5DCE6", glass: "#CBD5E1" })[t.style] || "#E2E8F0"

    // ---- the picture -----------------------------------------------------------------------------
    property string formatName: ""
    property string sizeText: ""
    function load() {
        if (source === "") return
        if (!document.load(source)) return
        document.markSaved()
        formatName = EditorFiles.formatName(source)
        sizeText = EditorFiles.sizeText(EditorFiles.fileSize(source))
        if (sampleMarks) addSampleMarks()
    }
    onSourceChanged: if (ready) { savedPath = ""; load() }
    property bool ready: false
    Component.onCompleted: {
        // Complete frames with the software renderer (see src/common/fullframes.h)
        if (!standalone) ScreenshotApp.paintWhole(editor)
        if (mono) canvas.color = "#000000"
        load()
        ready = true
        if (startMode === "text") setOcr(true)
        canvas.forceActiveFocus()
    }

    // ---- tools and the marks' look ---------------------------------------------------------------
    function chooseTool(id) {
        if (ocrOn) setOcr(false)
        canvas.tool = id
        canvas.forceActiveFocus()
    }
    function toolForKey(k) {
        const list = rail.tools
        for (let i = 0; i < list.length; ++i) if (list[i].key === k) return list[i].id
        return ""
    }

    // ---- messages ----------------------------------------------------------------------------------
    property string statusNote: ""
    function note(text) { statusNote = text; noteTimer.restart() }
    Timer { id: noteTimer; interval: 4500; onTriggered: editor.statusNote = "" }
    property string message: ""
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: editor.message = "" }

    readonly property string statusText: {
        if (!loaded) return document.error
        const r = document.exportRect
        const parts = [qsTr("%1 × %2").arg(Math.round(r.width)).arg(Math.round(r.height))]
        if (formatName !== "") parts.push(formatName)
        if (ocrOn) {
            if (ocr.busy) parts.push(qsTr("Reading text…"))
            else if (ocr.error !== "") parts.push(ocr.error)
            else if (ocrDone) parts.push(ocrLines.length === 0 ? qsTr("No text found")
                                         : (ocrLines.length === 1 ? qsTr("1 line of text found") : qsTr("%1 lines of text found").arg(ocrLines.length)))
            return parts.join(" · ")
        }
        if (sizeText !== "") parts.push(sizeText)
        const n = document.count
        if (savedPath !== "" && !document.modified) parts.push(qsTr("Saved as “%1”").arg(EditorFiles.fileName(savedPath)))
        else if (n > 0) parts.push(n === 1 ? qsTr("1 mark, still editable") : qsTr("%1 marks, still editable").arg(n))
        return parts.join(" · ")
    }

    // ---- saving and handing over --------------------------------------------------------------------
    function save(then) {
        if (!loaded) return
        const path = savedPath !== "" ? savedPath : EditorFiles.editedPathFor(source)
        saveTo(path, then)
    }
    function saveTo(path, then) {
        const err = document.saveImage(path)
        if (err !== "") { toast(err); return false }
        savedPath = path
        document.markSaved()
        note(qsTr("Saved as “%1”").arg(EditorFiles.fileName(path)))
        if (then) then()
        return true
    }
    // The picture as it is now, as a file another app can take: the shot
    // itself while nothing is marked, else a private copy
    function handOffPath() {
        if (document.count === 0 && !document.hasCrop) return EditorFiles.localPath(source)
        if (savedPath !== "" && !document.modified) return savedPath
        const temp = EditorFiles.tempPathFor(EditorFiles.fileName(EditorFiles.editedPathFor(source)))
        const err = document.saveImage(temp)
        if (err !== "") { toast(err); return "" }
        return temp
    }
    function copyPicture() {
        if (!loaded) return
        if (document.copyImage()) note(qsTr("Copied the picture"))
    }
    function pin() {
        if (!hasApp || !loaded) return
        const path = handOffPath()
        if (path !== "") ScreenshotApp.pin(path)
    }
    function sendByMail() {
        if (!hasApp || !loaded) return
        const path = handOffPath()
        if (path !== "") ScreenshotApp.sendByMail(path)
    }
    // The Whiteboard app takes a copy of the picture into the open board (it
    // copies the file, so a private copy may go once the command has returned)
    function sendToWhiteboard() {
        if (!hasApp || !loaded || !ScreenshotApp.whiteboardAvailable) return
        const path = handOffPath()
        if (path !== "") ScreenshotApp.sendToWhiteboard(path)
    }
    function showInFiles() {
        if (!hasApp) return
        ScreenshotApp.showInFiles(savedPath !== "" ? savedPath : EditorFiles.localPath(source))
    }
    function openSendMenu(item) {
        const p = item.mapToItem(frame, 0, item.height + 4)
        menu.menuWidth = 220
        menu.openAt(p.x, p.y, [
            { id: "mail", label: qsTr("Send by Mail…"), enabled: hasApp && loaded }
        ].concat(hasApp && ScreenshotApp.whiteboardAvailable
                 ? [{ id: "whiteboard", label: qsTr("Send to Whiteboard"), enabled: loaded }] : []).concat([
            { id: "files", label: qsTr("Show in Files"), enabled: hasApp },
            { separator: true },
            { id: "saveAs", label: qsTr("Save a Copy As…"), shortcut: "Ctrl+Shift+S", enabled: loaded }
        ]))
    }

    // ---- Copy text ---------------------------------------------------------------------------------
    property var ocrLines: []
    property bool ocrDone: false
    property string ocrLang: "eng"
    property point ocrOrigin: Qt.point(0, 0)
    property int selFrom: -1
    property int selTo: -1
    property string copiedNote: ""
    property int copiedFrom: -1
    property int copiedTo: -1
    Ocr {
        id: ocr
        // Lines come in the read picture's pixels; it starts at the saved
        // area's corner (a crop), the overlay counts from the whole picture's
        onDone: (lines) => {
            const dx = editor.ocrOrigin.x, dy = editor.ocrOrigin.y
            editor.ocrLines = (dx === 0 && dy === 0) ? lines : lines.map(l => Object.assign({}, l, {
                x: l.x + dx, y: l.y + dy,
                words: (l.words || []).map(w => Object.assign({}, w, { x: w.x + dx, y: w.y + dy }))
            }))
            editor.ocrDone = true
        }
        onFailed: (message) => { editor.ocrLines = []; editor.ocrDone = true }
    }
    // Marks changed after the text was read (something newly pixelated, a
    // crop): read it again next time Copy text is turned on
    Connections {
        target: editor.document
        function onChanged() { if (!editor.ocrOn) editor.ocrDone = false }
    }
    function setOcr(on) {
        if (on === ocrOn) return
        canvas.finishEditing()
        ocrOn = on
        if (on && !ocrDone && !ocr.busy) runOcr()
        canvas.forceActiveFocus()
    }
    function runOcr() {
        if (!loaded) return
        ocrLines = []
        ocrDone = false
        selFrom = selTo = -1
        copiedNote = ""
        copiedFrom = copiedTo = -1
        // Read the picture as it would be saved, marks included: text that was
        // blurred or pixelated stays hidden here too
        ocrOrigin = Qt.point(Math.round(document.exportRect.x), Math.round(document.exportRect.y))
        ocr.recognize(document.renderImage(), ocrLang)
    }
    function pickLines(a, b, copyNow) {
        if (a < 0 || ocrLines.length === 0) return
        selFrom = Math.max(0, Math.min(a, b))
        selTo = Math.min(ocrLines.length - 1, Math.max(a, b))
        if (copyNow) copyLines(selFrom, selTo, false)
    }
    function copyLines(a, b, all) {
        const text = ocr.joinLines(ocrLines, a, b)
        if (!standalone) ScreenshotApp.copyText(text)
        else Clipboard.copy(text)
        const n = b - a + 1
        copiedNote = all ? (n === 1 ? qsTr("Copied the line") : qsTr("Copied all %1 lines").arg(n))
                         : (n === 1 ? qsTr("Copied 1 line") : qsTr("Copied %1 lines").arg(n))
        copiedFrom = a
        copiedTo = b
    }
    function copyAllText() { if (ocrLines.length > 0) copyLines(0, ocrLines.length - 1, true) }
    function copySelectedText() { if (selFrom >= 0) copyLines(selFrom, selTo, false) }

    // ---- the commands: one list for the menu card (F10), the top bar and search ----------------------
    CommandList {
        id: commands
        window: editor
        appName: qsTr("Screenshot")
        helpAbout: "app:org.zirah.Screenshot"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("tools")]
        entries: () => editor.commandEntries()
        onTriggered: (id) => editor.run(id)
    }
    // The keys, once: the list, the shortcuts below and the tool bar's tips read them
    readonly property var keys: ({ save: "Ctrl+S", saveAs: "Ctrl+Shift+S", pin: "Ctrl+Shift+P", copy: "Ctrl+C", ocr: "Ctrl+T",
                                   selectAll: "Ctrl+A", undo: "Ctrl+Z", redo: "Ctrl+Shift+Z", duplicate: "Ctrl+D", zoomOut: "Ctrl+-" })
    function tip(id) { return commands.std(id).label }      // (undo, redo: the standard words)
    function tipOf(id) { return commands.tipOf(id) }        // the tool bar's tips (HoverTip)
    function commandEntries() {
        const noPicture = qsTr("The picture couldn't be opened")
        const marking = !ocrOn
        const selected = canvas.selectedId >= 0
        const kind = canvas.selectedKind
        const offText = qsTr("Turn off Copy Text first")
        const pickMark = qsTr("Select a mark first")
        const list = [
            commands.std("save", { shortcut: keys.save, enabled: loaded, reason: noPicture }),
            { id: "saveAs", menu: "file", label: qsTr("Save a Copy As…"), shortcut: keys.saveAs, enabled: loaded, reason: noPicture,
              words: qsTr("copy rename export") },
            { separator: true, menu: "file" }]
        if (hasApp) {
            list.push({ id: "pin", menu: "file", label: qsTr("Pin on Top"), shortcut: keys.pin, enabled: loaded, reason: noPicture,
                        words: qsTr("float keep above every window") },
                      { id: "mail", menu: "file", label: qsTr("Send by Mail…"), enabled: loaded, reason: noPicture, words: qsTr("email attach share") })
            if (ScreenshotApp.whiteboardAvailable)
                list.push({ id: "whiteboard", menu: "file", label: qsTr("Send to Whiteboard"), enabled: loaded, reason: noPicture, words: qsTr("board share") })
            list.push({ id: "files", menu: "file", label: qsTr("Show in Files"), words: qsTr("folder reveal") })
        }
        list.push(
            commands.std("undo", { shortcut: keys.undo, enabled: marking && document.canUndo, reason: marking ? qsTr("Nothing to undo") : offText }),
            commands.std("redo", { shortcut: keys.redo, enabled: marking && document.canRedo, reason: marking ? qsTr("Nothing to redo") : offText }),
            { separator: true, menu: "edit" },
            { id: "copy", menu: "edit", label: ocrOn ? qsTr("Copy Text") : qsTr("Copy Picture"), shortcut: keys.copy, enabled: loaded,
              reason: noPicture, words: qsTr("clipboard") },
            { id: "duplicate", menu: "edit", label: qsTr("Duplicate"), shortcut: keys.duplicate, enabled: marking && selected && kind !== "crop",
              reason: marking ? pickMark : offText, words: qsTr("copy again") },
            commands.std("delete", { enabled: marking && selected && kind !== "crop", reason: marking ? pickMark : offText }),
            { separator: true, menu: "edit" },
            { id: "edit", menu: "edit", label: qsTr("Edit Text"), shortcut: "Return", enabled: marking && selected && kind === "text",
              reason: qsTr("Select a text mark first"), words: qsTr("change words") },
            { id: "front", menu: "edit", label: qsTr("Bring to Front"), enabled: marking && selected && kind !== "crop",
              reason: marking ? pickMark : offText, words: qsTr("above order") },
            { id: "back", menu: "edit", label: qsTr("Send to Back"), enabled: marking && selected && kind !== "crop",
              reason: marking ? pickMark : offText, words: qsTr("below order") },
            { id: "removeCrop", menu: "edit", label: qsTr("Remove the Crop"), enabled: marking && document.hasCrop,
              reason: marking ? qsTr("Nothing is cropped") : offText, words: qsTr("uncrop whole picture") },
            { id: "deselect", menu: "edit", label: qsTr("Deselect"), shortcut: "Esc", enabled: marking && selected, reason: qsTr("Nothing is selected"),
              words: qsTr("select none") },
            { separator: true, menu: "edit" },
            { id: "selectAll", menu: "edit", label: qsTr("Select All Lines"), shortcut: keys.selectAll, enabled: ocrOn && ocrLines.length > 0,
              reason: ocrOn ? qsTr("No text found") : qsTr("Turn on Copy Text first"), words: qsTr("text everything") },
            { id: "copyAll", menu: "edit", label: qsTr("Copy All Lines"), enabled: ocrOn && ocrLines.length > 0,
              reason: ocrOn ? qsTr("No text found") : qsTr("Turn on Copy Text first"), words: qsTr("text clipboard") },
            { id: "copySelected", menu: "edit", label: qsTr("Copy Selected Lines"), enabled: ocrOn && selFrom >= 0,
              reason: ocrOn ? qsTr("Pick lines first") : qsTr("Turn on Copy Text first"), words: qsTr("text clipboard") },
            commands.std("zoomIn"),
            commands.std("zoomOut", { shortcut: keys.zoomOut }),
            { separator: true, menu: "view" },
            { id: "fit", menu: "view", label: qsTr("Fit to Window"), shortcut: "Ctrl+0", checked: canvas.fit, words: qsTr("zoom whole") },
            { id: "actual", menu: "view", label: qsTr("Actual Size"), shortcut: "Ctrl+1", words: qsTr("zoom reset 100%") },
            { id: "ocr", menu: "tools", label: qsTr("Copy Text"), shortcut: keys.ocr, checked: ocrOn, enabled: loaded, reason: noPicture,
              words: qsTr("read recognise words OCR") })
        const codes = ocr.languages()
        list.push({ id: "ocrLanguage", menu: "tools", label: qsTr("Text Language"), enabled: ocrOn, reason: qsTr("Turn on Copy Text first"),
                    words: qsTr("read recognise"),
                    submenu: (codes.length > 0 ? codes : ["eng"]).map(code => ({ id: "lang:" + code, label: ocr.languageName(code), checked: ocrLang === code })) },
                  { separator: true, menu: "tools" })
        for (const t of rail.tools) {
            if (t.sep) list.push({ separator: true, menu: "tools" })
            list.push({ id: "tool:" + t.id, menu: "tools", label: rail.nameOf(t.id), shortcut: t.key || "", checked: marking && canvas.tool === t.id })
        }
        list.push({ separator: true, menu: "tools" },
                  { id: "recogniseShapes", menu: "tools", label: qsTr("Recognise Shapes"), checked: canvas.shapeDetection,
                    enabled: marking && canvas.tool === "pen", reason: qsTr("Pick the Pen first"), words: qsTr("tidy pen rough") })
        return list
    }

    // ---- actions -----------------------------------------------------------------------------------
    function run(id) {
        switch (id) {
        case "save": save(null); break
        case "saveAs": if (loaded) saveAs.start(); break
        case "copy": if (ocrOn && ocrLines.length > 0) { if (selFrom >= 0) copySelectedText(); else copyAllText() } else copyPicture(); break
        case "pin": pin(); break
        case "mail": sendByMail(); break
        case "whiteboard": sendToWhiteboard(); break
        case "files": showInFiles(); break
        case "ocr": setOcr(!ocrOn); break
        case "duplicate": canvas.duplicateSelected(); break
        case "front": canvas.bringToFront(); break
        case "back": canvas.sendToBack(); break
        case "delete": canvas.deleteSelected(); break
        case "edit": canvas.editText(canvas.selectedId); break
        case "fit": canvas.fitToView(); break
        case "actual": canvas.zoomTo(100); break
        case "removeCrop":
            for (const m of document.markList()) if (m.kind === "crop") document.removeMark(m.id)
            break
        case "close": editor.close(); break
        case "undo": canvas.undo(); break
        case "redo": canvas.redo(); break
        case "deselect": canvas.clearSelection(); break
        case "selectAll": pickLines(0, ocrLines.length - 1, false); break
        case "copyAll": copyAllText(); break
        case "copySelected": copySelectedText(); break
        case "zoomIn": canvas.zoomIn(); break
        case "zoomOut": canvas.zoomOut(); break
        case "recogniseShapes": canvas.shapeDetection = !canvas.shapeDetection; break
        default:
            if (id.startsWith("tool:")) chooseTool(id.slice(5))
            else if (id.startsWith("lang:")) { ocrLang = id.slice(5); runOcr() }
        }
        if (!modal) canvas.forceActiveFocus()
    }
    function canvasMenu(x, y, id) {
        const p = canvas.mapToItem(frame, x, y)
        const list = []
        if (id >= 0) {
            const kind = canvas.selectedKind
            if (kind === "text") list.push({ id: "edit", label: qsTr("Edit Text") })
            if (kind !== "crop") {
                list.push({ id: "duplicate", label: qsTr("Duplicate"), shortcut: "Ctrl+D" })
                list.push({ id: "front", label: qsTr("Bring to Front") })
                list.push({ id: "back", label: qsTr("Send to Back") })
                list.push({ separator: true })
                list.push({ id: "delete", label: qsTr("Delete"), shortcut: "Delete", danger: true })
            } else {
                list.push({ id: "removeCrop", label: qsTr("Remove the Crop"), danger: true })
            }
        } else {
            list.push({ id: "copy", label: qsTr("Copy Picture"), shortcut: "Ctrl+C", enabled: loaded })
            list.push({ separator: true })
            list.push({ id: "fit", label: qsTr("Fit to Window"), shortcut: "Ctrl+0" })
            list.push({ id: "actual", label: qsTr("Actual Size"), shortcut: "Ctrl+1" })
        }
        menu.menuWidth = 220
        menu.openAt(p.x, p.y, list)
    }

    // Closing with marks not saved asks first
    property bool closing: false
    onClosing: (close) => {
        if (closing || !document.modified) return
        close.accepted = false
        confirm.ask(qsTr("Save the marks on “%1”?").arg(fileName),
                    qsTr("If you don't save, they're lost. Saving makes a copy next to the shot; the shot itself stays as it was."),
                    qsTr("Save"), () => save(() => { editor.closing = true; editor.close() }),
                    { danger: false, alt: qsTr("Don't Save"), onAlt: () => { editor.closing = true; editor.close() } })
    }

    // For tests (sampleMarks): marks of each kind, the curved arrow selected
    function addSampleMarks() {
        const s = document.size
        const u = document.unitScale
        const w = s.width, h = s.height
        const add = (m) => document.addMark(Object.assign({ color: "#DC2626", width: 4 * u }, m))
        add({ kind: "pixelate", points: [[w * 0.2, h * 0.08], [w * 0.36, h * 0.14]], width: 4 * u })
        add({ kind: "rect", points: [[w * 0.02, h * 0.18], [w * 0.2, h * 0.27]] })
        add({ kind: "highlighter", color: "#FACC15", points: [[w * 0.62, h * 0.36], [w * 0.7, h * 0.36]] })
        add({ kind: "step", points: [[w * 0.76, h * 0.2]], fontSize: 28 * u, number: 1 })
        add({ kind: "step", points: [[w * 0.18, h * 0.08]], fontSize: 28 * u, number: 2 })
        add({ kind: "text", points: [[w * 0.6, h * 0.6], [w * 0.92, h * 0.6]], fontSize: 21 * u,
              text: qsTr("Drag Tunes onto Applications to install it") })
        const arrow = add({ kind: "arrow", points: [[w * 0.66, h * 0.22], [w * 0.21, h * 0.12], [w * 0.42, h * 0.06]] })
        canvas.tool = "arrow"
        canvas.selectMark(arrow)
    }

    // ---- keys ----------------------------------------------------------------------------------------
    component Key: Shortcut { enabled: !editor.modal }
    Key { sequence: StandardKey.Save; onActivated: editor.run("save") }
    Key { sequence: editor.keys.saveAs; onActivated: editor.run("saveAs") }
    Key { sequences: [StandardKey.Copy]; enabled: !editor.modal && !canvas.editingText; onActivated: editor.run("copy") }
    Key { sequence: editor.keys.ocr; onActivated: editor.run("ocr") }
    Key { sequence: editor.keys.pin; onActivated: editor.run("pin") }
    Key { sequence: "Ctrl+W"; onActivated: editor.run("close") }
    Key { sequence: StandardKey.SelectAll; enabled: editor.ocrOn && !editor.modal; onActivated: editor.run("selectAll") }

    // ---- window --------------------------------------------------------------------------------------
    Item {
        id: frame
        anchors.fill: parent
        // Single letters pick tools (the canvas passes on keys it doesn't use)
        Keys.onPressed: (e) => {
            if (editor.modal || canvas.editingText) return
            if (e.modifiers !== Qt.NoModifier && e.modifiers !== Qt.ShiftModifier) return
            if (e.key === Qt.Key_Escape && editor.ocrOn) { editor.setOcr(false); e.accepted = true; return }
            const tool = editor.toolForKey(e.text.toUpperCase())
            if (tool !== "") { editor.chooseTool(tool); e.accepted = true }
        }

        // Page background, rounded like the window
        Rectangle { anchors.fill: parent; radius: editor.radius; color: editor.t.cBg }

        TitleBar {
            id: titleBar
            width: parent.width
            title: editor.document.modified ? qsTr("%1 — Edited").arg(editor.fileName) : editor.fileName
            active: editor.active
            maximized: editor.maximized
            radius: editor.radius
            commands: commands
            onCloseClicked: editor.close()
            onMinimizeClicked: WindowControl.minimize(editor)
            onMaximizeClicked: WindowControl.toggleMaximize(editor)
            onDragStarted: WindowControl.startMove(editor)
        }

        EditorToolbar {
            id: toolbar
            editor: editor
            anchors.top: titleBar.bottom
            width: parent.width
        }

        Item {
            id: body
            anchors.top: toolbar.bottom
            anchors.bottom: statusBar.top
            width: parent.width

            ToolRail {
                id: rail
                height: parent.height
                current: editor.ocrOn ? "select" : canvas.tool
                onPicked: (id) => editor.chooseTool(id)
            }

            TextPanel {
                id: panel
                editor: editor
                anchors.right: parent.right
                visible: editor.ocrOn
                width: visible ? 340 : 0
                height: parent.height
            }

            Rectangle {
                id: desk
                anchors.left: rail.right
                anchors.right: panel.left
                height: parent.height
                color: editor.deskColor
                clip: true

                DrawCanvas {
                    id: canvas
                    anchors.fill: parent
                    padding: 34
                    interactive: !editor.ocrOn
                    accent: editor.mono ? "#000000" : editor.c.accent
                    squareHandles: editor.c.square
                    focus: true
                    onShapeRecognized: (name) => editor.note(qsTr("Turned into a %1. Undo gives the freehand line back.").arg(editor.shapeName(name)))
                    onContextMenuRequested: (x, y, id) => editor.canvasMenu(x, y, id)
                    onEscapePressed: if (editor.ocrOn) editor.setOcr(false)
                }

                TextOverlay {
                    anchors.fill: parent
                    visible: editor.ocrOn
                    editor: editor
                    canvas: canvas
                }

                // Blur and pixelate: say what saving does to those pixels
                Rectangle {
                    id: effectChip
                    readonly property string kind: canvas.selectedKind
                    readonly property rect area: canvas.selectionRect
                    visible: !editor.ocrOn && (kind === "pixelate" || kind === "blur") && area.width > 0
                    x: Math.max(6, Math.min(area.x + area.width - width / 2, desk.width - width - 6))
                    y: Math.max(6, Math.min(area.y + area.height + 8, desk.height - height - 6))
                    width: chipRow.implicitWidth + 16
                    height: 22
                    radius: editor.c.square ? 0 : 5
                    color: editor.mono ? "#000000" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.86)
                    border.width: editor.mono ? 1 : 0
                    border.color: "#FFFFFF"
                    Row {
                        id: chipRow
                        anchors.centerIn: parent
                        spacing: 5
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.4; path: EIcons.lock; color: "#FFFFFF" }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            text: effectChip.kind === "blur" ? qsTr("Blurred: replaced in the saved file") : qsTr("Pixelated: replaced in the saved file")
                            color: "#FFFFFF"
                            font.family: editor.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                }

                // The picture couldn't be opened
                Column {
                    anchors.centerIn: parent
                    visible: !editor.loaded
                    width: Math.min(380, parent.width - 40)
                    spacing: 10
                    PathIcon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        size: 44; lineWidth: 1.4
                        path: EIcons.picture
                        color: editor.c.muted
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: editor.document.error !== "" ? editor.document.error : qsTr("No picture to mark up")
                        color: editor.c.text; font.family: editor.t.font; font.pixelSize: Theme.fs(14)
                    }
                }
            }
        }

        // Status line: the picture, then the zoom
        Item {
            id: statusBar
            anchors.bottom: parent.bottom
            width: parent.width
            height: Theme.footerHeight   // (every app's footer)
            Rectangle { width: parent.width; height: 1; color: editor.c.divider }
            Text {
                x: 14
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - zoomText.width - 50
                elide: Text.ElideRight
                text: editor.statusNote !== "" ? editor.statusNote : editor.statusText
                color: editor.t.cMuted
                font.family: editor.t.font; font.pixelSize: Theme.fs(11.5)
                font.features: { "tnum": 1 }
            }
            Text {
                id: zoomText
                anchors.right: parent.right; anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                text: (canvas.fit ? qsTr("Fit · %1%") : "%1%").arg(Math.round(canvas.zoomPercent))
                color: zoomMouse.containsMouse ? editor.c.text : editor.t.cMuted
                font.family: editor.t.font; font.pixelSize: Theme.fs(11.5)
                font.features: { "tnum": 1 }
                Accessible.role: Accessible.Button
                Accessible.name: canvas.fit ? qsTr("Show at actual size") : qsTr("Fit to window")
                MouseArea {
                    id: zoomMouse
                    anchors.fill: parent; anchors.margins: -6
                    hoverEnabled: true
                    onClicked: { if (canvas.fit) canvas.zoomTo(100); else canvas.fitToView(); canvas.forceActiveFocus() }
                }
                HoverTip { target: zoomText; hovered: zoomMouse.containsMouse; command: canvas.fit ? "actual" : "fit"; text: canvas.fit ? qsTr("Show at actual size") : qsTr("Fit to window") }
            }
        }

        // Errors and the like
        Glass {
            kind: "menu"
            z: 90
            visible: editor.message !== ""
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: statusBar.top; anchors.bottomMargin: 14
            width: Math.min(messageText.implicitWidth + 32, frame.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, frame.width - 72)
                wrapMode: Text.Wrap
                text: editor.message
                color: editor.t.text; font.family: editor.t.font; font.pixelSize: Theme.fs(13)
            }
            MouseArea { anchors.fill: parent; onClicked: editor.message = "" }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: editor.message
        }

        // Outline for the rounded themes (the compositor draws the classic ones)
        Rectangle {
            anchors.fill: parent
            z: 120
            visible: editor.t.appDrawsOutline && !editor.maximized
            radius: editor.radius
            color: "transparent"
            border.width: 1
            border.color: editor.t.winOutline
        }

        SaveAsSheet { id: saveAs; editor: editor; onClosed: canvas.forceActiveFocus() }
        ContextMenu {
            id: menu
            menuWidth: 220
            onChosen: (id) => editor.run(id)
            onClosed: canvas.forceActiveFocus()
        }
        ConfirmDialog { id: confirm; onClosed: canvas.forceActiveFocus() }
    }

    function shapeName(name) {
        return ({ line: qsTr("line"), arrow: qsTr("arrow"), rectangle: qsTr("rectangle"), square: qsTr("square"),
                  ellipse: qsTr("ellipse"), circle: qsTr("circle"), triangle: qsTr("triangle"), diamond: qsTr("diamond") })[name] || name
    }
}
