import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Print
import Zirah.Office

// Zirah Office, as on the design's boards ("Next: Documents, like office"):
// the sidebar (New, Home, Recent, Templates, places and kinds, where editing
// happens) and the page (home, templates, getting the editor, the safe
// viewer), floating as panels on the theme's backdrop like USB Maker.
Window {
    id: win
    width: 1280; height: 820
    // (a small screen at 150 %, 1440 × 900: 960 × 566 between the top bar and
    // the bottom; under 1000 the sidebar floats over the page)
    minimumWidth: 760; minimumHeight: 540
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: page === "viewer" && viewing ? viewing.name + qsTr(" — Zirah Office") : qsTr("Zirah Office")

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
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius

    // ---- where we are ----
    property string page: "home"            // home, templates, getting, viewer
    property string filter: ""              // "" (recent), Documents, Desktop, Downloads, Mail, document, sheet, slides
    // Under 1000 wide the sidebar isn't beside the page: the Sidebar button in the
    // window's row floats it over the page (Control Panel's way); a pick, Esc or
    // a click outside puts it away
    readonly property bool narrow: width < 1000
    property bool sideOpen: false
    onNarrowChanged: sideOpen = false
    property var viewing: null              // the file in the viewer (Office.describe)
    property string returnTo: "home"
    property string message: ""

    function showPage(p) {
        if (p === "home" || p === "recent") { filter = ""; page = "home" }
        else if (p === "templates" || p === "getting") page = p
    }
    function showFilter(f) { filter = f; page = "home" }
    function openFile(path) {
        const r = Office.open(path)
        if (r === "viewer") viewFile(path)
        else if (r === "getting") page = "getting"
    }
    function viewFile(path) {
        if (page !== "viewer") returnTo = page
        viewing = Office.describe(path)
        page = "viewer"
    }
    function editFile(path) {
        const r = Office.edit(path)
        if (r === "getting") page = "getting"
        else if (r === "edit") toast(qsTr("Opening “%1” in LibreOffice…").arg(String(path).split("/").pop()))
    }
    function newDocument(kind) {
        const r = Office.newDocument(kind)
        if (r === "getting") page = "getting"
    }
    function closeViewer() { viewing = null; page = returnTo === "viewer" ? "home" : returnTo }
    function bringForward() { win.raise(); win.requestActivate() }
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 4200; onTriggered: win.message = "" }
    function printFile(path) {
        printOverlay.open({ title: String(path).split("/").pop(), remakes: true, appName: qsTr("Zirah Office") })
        printOverlay.path = path
    }

    Connections {
        target: Office
        function onToast(text) { win.toast(text) }
        function onFileChosen(path) { win.openFile(path) }
        function onEditorReady() {
            if (Office.pending !== "") {
                win.toast(qsTr("The editor is here. Opening your document…"))
                Office.runPending()
            } else win.toast(qsTr("The editor is here. Editing works now, no restart needed."))
        }
    }

    // ---- every command, in one list (src/ui/CommandList.qml): the menu button (F10), the top bar ----
    // The viewer's pages as they are now: read, and nothing wrong with them
    readonly property var viewer: page === "viewer" && pageLoader.item && pageLoader.item.facts !== undefined ? pageLoader.item : null
    readonly property bool pagesReady: !!viewer && !!viewing && !viewer.loading && viewer.problem === ""
    CommandList {
        id: commands
        window: win
        appName: qsTr("Zirah Office")
        helpAbout: "app:org.zirah.Office"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("tools")]
        entries: () => win.commandEntries()
        onTriggered: (id) => win.run(id)
    }
    // A button's tip: its command's name and keys (HoverTip asks the window)
    function tipOf(id) { return commands.tipOf(id) }
    function commandEntries() {
        const inViewer = page === "viewer" && !!viewing
        const noFile = qsTr("Open a file in the viewer first")
        const place = (id, label, f) => ({ id: id, menu: "view", label: label, checked: page === "home" && filter === f })
        const editor = Office.editor.state || "none"
        const ai = Office.ai || {}
        return [
            commands.std("open", { icon: Look.icons.folder }),
            { separator: true, menu: "file" },
            { id: "newDocument", menu: "file", label: qsTr("New Text Document"), shortcut: "Ctrl+N", icon: Look.icons.doc, words: qsTr("Writer Word") },
            { id: "newSpreadsheet", menu: "file", label: qsTr("New Spreadsheet"), icon: Look.icons.sheet, words: qsTr("Calc Excel") },
            { id: "newPresentation", menu: "file", label: qsTr("New Presentation"), icon: Look.icons.slides, words: qsTr("Impress PowerPoint slides") },
            { id: "templates", menu: "file", label: qsTr("New from a Template…"), icon: Look.icons.templates },
            { separator: true, menu: "file" },
            { id: "editAnyway", menu: "file", label: qsTr("Edit Anyway"), enabled: inViewer, reason: noFile, words: qsTr("LibreOffice") },
            { id: "saveAsPdf", menu: "file", label: qsTr("Save as PDF"), icon: Look.icons.pdf, enabled: pagesReady, reason: noFile },
            { id: "stripCopy", menu: "file", label: qsTr("Save a Copy Without Macros"), enabled: inViewer && !!(viewer && viewer.facts.canStrip),
              reason: inViewer ? qsTr("This file has no macros") : noFile, words: qsTr("macros code") },
            commands.std("print", { enabled: pagesReady, reason: noFile }),
            { separator: true, menu: "file" },
            commands.std("close", { label: qsTr("Close the Viewer"), shortcut: "Esc", enabled: inViewer, reason: noFile }),
            commands.std("find", { label: qsTr("Search Names"), enabled: page === "home", reason: qsTr("Go to Home first", "Zirah Office's start page") }),
            place("home", qsTr("Home", "Zirah Office's start page with all your documents (not the home folder)"), ""),
            { id: "showTemplates", menu: "view", label: qsTr("Templates"), checked: page === "templates" },
            { separator: true, menu: "view" },
            place("place:Documents", qsTr("Documents"), "Documents"),
            place("place:Desktop", qsTr("Desktop"), "Desktop"),
            place("place:Downloads", qsTr("Downloads"), "Downloads"),
            place("place:Mail", qsTr("From Mail"), "Mail"),
            { separator: true, menu: "view" },
            place("place:document", qsTr("Text Documents"), "document"),
            place("place:sheet", qsTr("Spreadsheets"), "sheet"),
            place("place:slides", qsTr("Presentations"), "slides"),
            { separator: true, menu: "view" },
            { id: "refresh", menu: "view", label: qsTr("Refresh"), shortcut: "F5", words: qsTr("reload look again") },
            { separator: true, menu: "view" },
            { id: "sidebar", menu: "view", label: qsTr("Sidebar"), checked: !win.narrow || win.sideOpen, enabled: win.narrow,
              reason: qsTr("Shown beside the page") },
            { id: "getEditor", menu: "tools", label: editor === "installing" ? qsTr("Show Progress") : qsTr("Get the Editor"),
              enabled: editor !== "on", reason: qsTr("The editor is here already"), words: qsTr("LibreOffice install") },
            { id: "aiMenu", menu: "tools", label: qsTr("AI Writing Help"), words: qsTr("professor"), submenu: [
                { id: "aiOff", label: qsTr("Turn off for Zirah Office"), enabled: ai.show === true, reason: qsTr("It's off already") },
                { id: "aiHow", label: qsTr("How it works") },
                { id: "aiHide", label: qsTr("Hide"), enabled: ai.show === true, reason: qsTr("It's off already") }] }
        ]
    }
    // Every command goes through here: the list, the sidebar, the pages, the keys
    function run(id) {
        if (id.startsWith("place:")) { showFilter(id.slice(6)); return }
        switch (id) {
        case "sidebar": sideOpen = narrow && !sideOpen; break
        case "open": Office.chooseFile(); break
        case "newDocument": newDocument("writer"); break
        case "newSpreadsheet": newDocument("calc"); break
        case "newPresentation": newDocument("impress"); break
        case "templates": case "showTemplates": showPage("templates"); break
        case "home": showFilter(""); break
        case "editAnyway": if (viewing) { const p = viewing.path; editFile(p); if (Office.editor.state === "on") closeViewer() } break
        case "saveAsPdf": if (viewing) Office.saveAsPdf(viewing.path); break
        case "stripCopy": if (viewing) { const c = Office.stripCopy(viewing.path); if (c !== "") viewFile(c) } break
        case "print": if (viewing) printFile(viewing.path); break
        case "close": if (page === "viewer") closeViewer(); break
        case "find": if (page === "home" && pageLoader.item && pageLoader.item.focusSearch) pageLoader.item.focusSearch(); break
        case "refresh": Office.rescan(); break
        case "getEditor": showPage("getting"); break
        case "aiOff": Office.aiCard("off"); break
        case "aiHow": Office.aiCard("how"); break
        case "aiHide": Office.aiCard("hide"); break
        }
    }

    Shortcut { sequence: StandardKey.Open; onActivated: commands.run("open") }
    Shortcut { sequence: "Ctrl+N"; onActivated: win.run("newDocument") }
    Shortcut { sequence: "Ctrl+P"; enabled: win.pagesReady; onActivated: win.run("print") }
    Shortcut { sequence: "Ctrl+F"; enabled: win.page === "home"; onActivated: win.run("find") }
    Shortcut { sequence: "Escape"; enabled: win.page === "viewer" && !win.sideOpen; onActivated: win.run("close") }
    Shortcut { sequence: "F5"; onActivated: win.run("refresh") }

    Item {
        id: frame
        anchors.fill: parent
        focus: true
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
            leading: [
                SideButton {
                    visible: win.narrow
                    ink: titleBar.ink
                    checked: win.sideOpen
                    commands: commands
                    onClicked: win.run("sidebar")
                }
            ]
        }

        Panel {
            id: sidePanel
            kind: "side"
            visible: !win.narrow || win.sideOpen
            z: win.narrow ? 61 : 0
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 244
            height: frame.height - y - frame.gap
            Sidebar {
                anchors.fill: parent
                page: win.page
                filter: win.filter
                viewing: win.page === "viewer" ? win.viewing : null
                facts: win.page === "viewer" && pageLoader.item && pageLoader.item.facts !== undefined ? pageLoader.item.facts : ({})
                onPicked: (p, f) => { win.sideOpen = false; if (p === "home") win.showFilter(f); else win.showPage(p) }
                onNewKind: (k) => { win.sideOpen = false; win.newDocument(k) }
                onGetting: { win.sideOpen = false; win.run("getEditor") }
                onBack: { win.sideOpen = false; win.run("close") }
            }
        }

        SideShade { panel: sidePanel; shown: win.narrow && win.sideOpen; onDismissed: win.sideOpen = false }

        Panel {
            id: contentPanel
            anchors.left: win.narrow ? parent.left : sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height
            Loader {
                id: pageLoader
                anchors.fill: parent
                sourceComponent: win.page === "templates" ? templatesPage : win.page === "getting" ? gettingPage
                               : win.page === "viewer" ? viewerPage : homePage
            }
        }

        Component {
            id: homePage
            HomePage {
                filter: win.filter
                onOpenFile: (p) => win.openFile(p)
                onViewFile: (p) => win.viewFile(p)
                onNewKind: (k) => win.newDocument(k)
                onUseTemplate: (tpl) => { win.showPage("templates"); Qt.callLater(() => { if (pageLoader.item && pageLoader.item.pick) pageLoader.item.pick(tpl.id) }) }
                onShowTemplates: win.run("templates")
            }
        }
        Component {
            id: templatesPage
            TemplatesPage {
                onUsed: (path) => { if (Office.editor.state !== "on") win.showPage("getting"); else win.toast(qsTr("Made “%1” in Documents. Opening it in LibreOffice…").arg(path.split("/").pop())) }
                onCancelled: win.showPage("home")
            }
        }
        Component {
            id: gettingPage
            GettingPage { onDone: win.showPage("home") }
        }
        Component {
            id: viewerPage
            ViewerPage {
                file: win.viewing
                onEdit: (p) => win.run("editAnyway")
                onPrint: (p) => win.run("print")
                onSavePdf: win.run("saveAsPdf")
                onStrip: win.run("stripCopy")
                onClosed: win.run("close")
                onOpenCopy: (p) => win.viewFile(p)
            }
        }

        // A word at the bottom: what just happened
        Rectangle {
            visible: win.message !== ""
            anchors.horizontalCenter: contentPanel.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 26
            width: Math.min(toastText.implicitWidth + 36, contentPanel.width - 60)
            height: toastText.implicitHeight + 18
            radius: Look.square ? 0 : 10
            color: Look.mono ? "#000000" : (Look.dark ? "#F4F4F5" : "#1F2937")
            z: 60
            Text {
                id: toastText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, contentPanel.width - 96)
                wrapMode: Text.Wrap
                text: win.message
                color: Look.mono ? "#FFFFFF" : (Look.dark ? "#18181B" : "#FFFFFF")
                font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            MouseArea { anchors.fill: parent; onClicked: win.message = "" }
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

        PrintOverlay {
            id: printOverlay
            anchors.fill: parent
            property string path: ""
            onWantDocument: (o, forPrint) => printOverlay.deliver(Office.pdfFor(printOverlay.path), forPrint)
        }
    }

    // ---- pictures of each state (zirah-office --demo WHAT) ----
    function demo(what) {
        const [kind, a] = String(what).split("=")
        if (kind === "home") { showFilter(a || "") }
        else if (kind === "templates") { showPage("templates"); if (a) Qt.callLater(() => pageLoader.item.pick(a)) }
        else if (kind === "getting") { Office.demoEditor(a || "none"); showPage("getting") }
        else if (kind === "viewer") viewFile(a)
    }
}
