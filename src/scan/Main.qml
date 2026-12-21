import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Scan
import "Icons.js" as Icons

// Zirah Scan (the board "Zirah Scan"): the window drawn as USB Maker draws its
// window, the theme's backdrop with floating panels. On the left the app and
// this scan's pages as they come in; in the middle the scanner and what it's
// doing (the glass with its quick look, the feeder, every page, a phone, or
// what was saved); on the right where pages come from, how they're scanned
// and, at the foot, how they're saved (or, for Zirah Reader, where in its PDF
// they go).
Window {
    id: root
    width: 1180; height: 780
    minimumWidth: 860; minimumHeight: 560
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Zirah Scan")

    // The desktop's look, live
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
    readonly property alias menuControl: menu
    readonly property alias chooser: chooser

    // ---- what is chosen, and where the pages go --------------------------------------------
    readonly property var scan: scanState
    readonly property bool phoneAvailable: true
    readonly property alias phone: phoneLink
    property var phoneAgain: ({})
    // Zirah Reader asked for these pages: {token, title, pages, page, signed}
    readonly property var forReader: ScanApp.forReader
    readonly property bool readerMode: forReader.token !== undefined
    QtObject {
        id: scanState
        property string source: "glass"       // glass, feeder, both, phone
        property string colours: "colour"     // colour, grey, bw
        property int dpi: 300
        property string paper: "find"         // find, a4, letter, glass
        property bool separate: false
        property bool skipBlank: true
        property string stage: "glass"        // glass, feeder, table, phone, saved
        property int picked: -1
        property int rescanRow: -1
        property string name: ""
        property bool lookedAt: false
        // Corners dragged on the quick look ([{x, y}×4], parts of the glass), or null: the paper's
        property var corners: null
        // Zirah Reader: where the pages go in its PDF
        property string where: "after"        // after, before, instead
        property int wherePage: 1
        property bool allSettings: false      // Reader's short "Colour · 300 dpi · Find it" opened up
        // What was saved last ({kind: pdf|pictures|reader, …}); null while the pages are new
        property var saved: null
        property bool saving: false
    }

    // Pages from a phone (scan with your phone): each photo becomes a page
    PhoneLink {
        id: phoneLink
        // A retaken page says which page it replaces just after it arrives
        onPageArrived: (path, n) => Qt.callLater(() => ScanSession.addPhonePhoto(path, n, root.phoneAgain[n] || 0))
        onPageRetaken: (n, replaces) => { const m = root.phoneAgain; m[n] = replaces; root.phoneAgain = m }
        onPageRefused: (n, why) => root.toast(why)
        onClosed: (why) => { if (why === "time") root.note(qsTr("The phone’s code ran out. Pick Phone again for a new one.")) }
    }

    function pagesText(n) { return n === 1 ? qsTr("1 page") : qsTr("%1 pages").arg(n) }
    function coloursName(id) { return ({ colour: qsTr("Colour"), grey: qsTr("Grey"), bw: qsTr("Black & white") })[id] || "" }
    function paperName(id) { return ({ find: qsTr("Find it"), a4: "A4", letter: qsTr("Letter"), glass: qsTr("All") })[id] || "" }

    // ---- scanning ------------------------------------------------------------------------------
    function lookAtGlass() {
        if (scan.stage === "glass" && scan.source === "glass" && Scanner.device !== "" && Scanner.state === "" && !scan.lookedAt) {
            scan.lookedAt = true
            scan.corners = null
            Scanner.runPreview()
        }
    }
    function pickSource(id) {
        if (id !== "phone" && phoneLink.state !== "") phoneLink.stop()
        scan.source = id
        scan.stage = id === "glass" ? "glass" : id === "phone" ? "phone" : "feeder"
        if (id === "phone" && phoneLink.state === "") phoneLink.start()
        lookAtGlass()
    }
    function startScan() {
        const how = { source: scan.source, colours: scan.colours, dpi: scan.dpi, paper: scan.separate ? "glass" : scan.paper,
                      separate: scan.separate, skipBlank: scan.skipBlank, replaceRow: scan.rescanRow }
        if (scan.corners && scan.source === "glass" && !scan.separate) how.corners = scan.corners
        Scanner.scan(how)
    }
    function scanAgain(row) {
        scan.rescanRow = row
        scan.stage = scan.source === "feeder" || scan.source === "both" ? "feeder" : "glass"
        note(qsTr("Put page %1 back, then Scan").arg(row + 1))
    }
    // Turn: the page picked in the column (or the last one) a quarter to the right
    function turnPage() {
        const row = scan.picked >= 0 ? scan.picked : ScanSession.count - 1
        if (row >= 0) ScanSession.turn(row, 90)
    }
    function backToScanning() {
        scan.stage = scan.source === "phone" ? "phone" : scan.source === "glass" ? "glass" : "feeder"
        lookAtGlass()
    }
    function newScan() {
        ScanSession.clear()
        scan.saved = null
        scan.picked = -1
        scan.rescanRow = -1
        scan.name = ScanApp.suggestedName(ScanApp.folder)
        scan.lookedAt = false
        backToScanning()
    }

    // ---- saving --------------------------------------------------------------------------------
    // The name without what Zirah Scan adds (".pdf"), and the PDF's own file name
    function cleanName() {
        let n = scan.name.trim().replace(/[\\/]/g, " ")
        if (n.toLowerCase().endsWith(".pdf")) n = n.slice(0, -4).trim()
        return n !== "" ? n : ScanApp.suggestedName(ScanApp.folder)
    }
    function save() {
        if (ScanSession.count === 0 || ScanSession.busy !== "") return
        if (ScanApp.saveAs === "pictures") {
            scan.saving = true
            ScanSession.savePictures(ScanApp.folder, cleanName(), ScanApp.pictureType)
            return
        }
        const target = ScanApp.join(ScanApp.folder, cleanName() + ".pdf")
        if (ScanApp.exists(target)) {
            confirm.ask(qsTr("Replace “%1”?").arg(ScanApp.fileName(target)),
                        qsTr("A file with that name is already in %1. Saving replaces what's in it.").arg(ScanApp.folderLabel(ScanApp.folder)),
                        qsTr("Replace"), () => { scan.saving = true; ScanSession.make() })
            return
        }
        scan.saving = true
        ScanSession.make()
    }
    // Zirah Reader's PDF: the pages go back into it, as one change
    function putThemIn() {
        if (ScanSession.count === 0 || ScanSession.busy !== "" || !readerMode) return
        scan.saving = true
        ScanSession.make()
    }
    function pickFolder(item) {
        const p = item.mapToItem(frame, 0, item.height + 2)
        const places = ScanApp.places
        const list = places.map((pl) => ({ id: "folder:" + pl.path, label: pl.label, checked: pl.path === ScanApp.folder }))
        if (!places.some((pl) => pl.path === ScanApp.folder)) list.unshift({ id: "folder:" + ScanApp.folder, label: ScanApp.folderLabel(ScanApp.folder), checked: true })
        list.push({ separator: true })
        list.push({ id: "otherFolder", label: qsTr("Another Folder…") })
        menu.menuWidth = 220
        menu.openAt(p.x, p.y, list)
    }
    function run(id) {
        if (id.startsWith("folder:")) { ScanApp.folder = id.slice(7); return }
        if (id === "otherFolder") {
            chooser.openIn("open", ScanApp.folder, { title: qsTr("Save Scans In"), action: qsTr("Choose"), filter: "folders", multiple: false },
                           (paths) => { if (paths.length) ScanApp.folder = paths[0] })
        }
    }
    Connections {
        target: ScanSession
        function onMade(path, error) {
            if (!root.scan.saving) return
            root.scan.saving = false
            if (path === "") { if (error !== "") root.toast(error); return }
            if (root.readerMode) {
                const r = root.forReader
                const why = ScanApp.handBack(path, root.scan.where, root.scan.wherePage)
                if (why !== "") { root.toast(why); return }
                root.scan.saved = { kind: "reader", title: r.title, pages: ScanSession.count, where: root.scan.where, page: root.scan.wherePage, at: new Date() }
                ScanApp.forgetReader()
            } else {
                const target = ScanApp.join(ScanApp.folder, root.cleanName() + ".pdf")
                const err = ScanSession.saveCopy(path, target)
                if (err !== "") { root.toast(err); return }
                root.scan.saved = { kind: "pdf", path: target, folder: ScanApp.folder, pages: ScanSession.count,
                                    searchable: ScanSession.searchable && ScanSession.canRead, bytes: ScanSession.fileSize(target), at: new Date() }
            }
            phoneLink.stop()
            root.scan.picked = -1
            root.scan.rescanRow = -1
            root.scan.stage = "saved"
        }
        function onPicturesSaved(folder, files, error) {
            if (!root.scan.saving) return
            root.scan.saving = false
            if (error !== "") { root.toast(error); return }
            root.scan.saved = { kind: "pictures", path: folder, folder: ScanApp.folder, files: files, pages: files.length,
                                type: ScanApp.pictureType, at: new Date() }
            phoneLink.stop()
            root.scan.picked = -1
            root.scan.stage = "saved"
        }
        // New pages after a save: a new scan, saved again from the start
        function onCountChanged() { if (root.scan.saved && root.scan.stage !== "saved") root.scan.saved = null }
    }
    Connections {
        target: Scanner
        function onOpened() { root.lookAtGlass() }
        function onScanned(pages) {
            if (root.scan.rescanRow >= 0) { root.scan.rescanRow = -1; root.scan.stage = "table"; return }
            if (pages === 0 && Scanner.error === "") root.toast(qsTr("Nothing came in."))
            // Ready for the next page: look at the glass again
            if (root.scan.stage === "glass") { root.scan.lookedAt = false; root.lookAtGlass() }
        }
        function onChanged() { if (Scanner.listed && ScanApp.deviceHint !== "" && Scanner.device === "") Scanner.pick(ScanApp.deviceHint) }
    }
    Connections {
        target: ScanApp
        function onDeviceHintChanged() { if (ScanApp.deviceHint !== "") { Scanner.pick(ScanApp.deviceHint); root.scan.lookedAt = false } }
        function onForReaderChanged() {
            if (!root.readerMode) return
            root.scan.wherePage = Math.max(1, Math.min(root.forReader.pages, root.forReader.page))
            root.scan.where = "after"
            if (root.scan.stage === "saved") root.newScan()
        }
        function onRaiseRequested() { root.raise(); root.requestActivate() }
    }

    // ---- closing with pages not saved ------------------------------------------------------------
    property bool closing: false
    onClosing: (close) => {
        if (closing || ScanSession.count === 0 || scan.saved !== null) return
        close.accepted = false
        confirm.ask(ScanSession.count === 1 ? qsTr("Close without saving the scanned page?") : qsTr("Close without saving the %1 scanned pages?").arg(ScanSession.count),
                    qsTr("They're kept only until Zirah Scan closes."),
                    qsTr("Close"), () => { root.closing = true; root.close() })
    }

    // ---- messages ---------------------------------------------------------------------------------
    property string message: ""
    function toast(text) { message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: root.message = "" }
    property string noteText: ""
    function note(text) { noteText = text; noteTimer.restart() }
    Timer { id: noteTimer; interval: 3000; onTriggered: root.noteText = "" }

    Component.onCompleted: {
        scan.name = ScanApp.suggestedName(ScanApp.folder)
        if (readerMode) scan.wherePage = Math.max(1, Math.min(forReader.pages, forReader.page))
        if (!Scanner.listed && Scanner.state === "") Scanner.list()
        if (ScanApp.deviceHint !== "") Scanner.pick(ScanApp.deviceHint)
    }

    // Test switches (--view): sample pages, so each stage shows something
    Timer {
        interval: 600
        running: ScanApp.testOptions.view !== undefined
        onTriggered: {
            Scanner.addDemo(ScanApp.testOptions.view === "items")
            switch (ScanApp.testOptions.view) {
            case "items": root.scan.separate = true; ScanSession.addDemoPages(1); break
            case "feeder": root.pickSource("both"); ScanSession.addDemoPages(4); break
            case "table": ScanSession.addDemoPages(8); root.scan.stage = "table"; root.scan.picked = 2; break
            case "phone": root.pickSource("phone"); break
            case "pictures": ScanApp.saveAs = "pictures"; ScanSession.addDemoPages(2); break
            case "saved": ScanSession.addDemoPages(4); root.scan.saving = true; ScanSession.make(); break
            case "saved-pictures": ScanApp.saveAs = "pictures"; ScanSession.addDemoPages(3); root.save(); break
            case "reader":
                ScanApp.testReader()
                ScanSession.addDemoPages(3)
                break
            case "corners": ScanSession.addDemoPages(2); root.scan.corners = [{ x: 0.16, y: 0.12 }, { x: 0.74, y: 0.14 }, { x: 0.72, y: 0.62 }, { x: 0.18, y: 0.6 }]; break
            default: ScanSession.addDemoPages(2)
            }
        }
    }
    // --screenshot FILE (tests): a picture of the window once it has settled
    Timer {
        interval: 3400
        running: ScanApp.testOptions.screenshot !== undefined
        onTriggered: frame.grabToImage((r) => { r.saveToFile(ScanApp.testOptions.screenshot); Qt.quit() })
    }

    // ---- keys -------------------------------------------------------------------------------------
    readonly property bool modal: chooser.visible || confirm.visible || menu.visible
    readonly property bool typing: activeFocusItem !== null && activeFocusItem.cursorPosition !== undefined
    Shortcut { sequence: StandardKey.Save; enabled: !root.modal; onActivated: root.readerMode ? root.putThemIn() : root.save() }
    Shortcut { sequence: "Ctrl+W"; enabled: !root.modal; onActivated: root.close() }
    Shortcut { sequence: "Ctrl+Return"; enabled: !root.modal && Scanner.device !== "" && Scanner.state === ""; onActivated: root.startScan() }
    Shortcut { sequences: [StandardKey.Delete]; enabled: !root.modal && !root.typing && root.scan.picked >= 0; onActivated: { ScanSession.remove(root.scan.picked); root.scan.picked = -1 } }

    // ---- window ----------------------------------------------------------------------------------------
    Item {
        id: frame
        anchors.fill: parent
        focus: true
        readonly property real gap: root.t.panelGap
        WindowBackdrop { anchors.fill: parent; radius: root.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: root.readerMode ? qsTr("Zirah Scan — for “%1”").arg(root.forReader.title) : qsTr("Zirah Scan")
            clear: true
            active: root.active
            maximized: root.maximized
            radius: root.radius
            onCloseClicked: root.close()
            onMinimizeClicked: WindowControl.minimize(root)
            onMaximizeClicked: WindowControl.toggleMaximize(root)
            onDragStarted: WindowControl.startMove(root)
        }

        Item {
            id: panels
            x: frame.gap; y: titleBar.height + (root.t.titleClear ? 0 : frame.gap)
            width: parent.width - 2 * frame.gap; height: parent.height - y - frame.gap

            // The app, and this scan's pages
            Panel {
                id: left
                kind: "side"
                width: 172
                height: parent.height
                Column {
                    id: appHead
                    x: 12; y: 14
                    width: parent.width - 24
                    spacing: 12
                    Row {
                        width: parent.width
                        spacing: 9
                        FxIcon { size: 36; iconId: "scan"; anchors.top: parent.top }
                        Column {
                            width: parent.width - 45
                            spacing: 1
                            Text {
                                text: qsTr("Zirah Scan")
                                color: root.t.sideText; font.family: root.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                                Accessible.role: Accessible.Heading
                            }
                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: qsTr("Scanners, the feeder and your phone")
                                color: root.c.muted; font.family: root.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                    }
                    Rectangle { width: parent.width + 24; x: -12; height: 1; color: root.c.divider }
                }
                ScanColumn {
                    win: root
                    anchors.top: appHead.bottom
                    anchors.bottom: parent.bottom
                    width: parent.width
                }
            }

            // Where the pages come from, how they're scanned and saved
            Panel {
                id: right
                kind: "side"
                anchors.right: parent.right
                width: 272
                height: parent.height
                ScanSettings { win: root; anchors.fill: parent }
            }

            // The scanner and what it's doing
            Panel {
                x: left.width + frame.gap
                width: parent.width - left.width - right.width - 2 * frame.gap
                height: parent.height
                ScanStage { win: root; anchors.fill: parent }
            }
        }

        // Errors, and short notes
        Glass {
            kind: "menu"
            z: 90
            visible: root.message !== "" || root.noteText !== ""
            anchors.horizontalCenter: parent.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: frame.gap + 74
            width: Math.min(messageText.implicitWidth + 32, frame.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, frame.width - 72)
                wrapMode: Text.Wrap
                text: root.message !== "" ? root.message : root.noteText
                color: root.t.text; font.family: root.t.font; font.pixelSize: Theme.fs(13)
            }
            MouseArea { anchors.fill: parent; onClicked: { root.message = ""; root.noteText = "" } }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: messageText.text
        }

        // Outline for the rounded themes (the compositor draws the classic ones)
        Rectangle {
            anchors.fill: parent
            z: 120
            visible: root.t.appDrawsOutline && !root.maximized
            radius: root.radius
            color: "transparent"
            border.width: 1
            border.color: root.t.winOutline
        }

        ContextMenu {
            id: menu
            menuWidth: 240
            onChosen: (id) => root.run(id)
            onClosed: menuWidth = 240
        }
        FileChooser { id: chooser }
        ConfirmDialog { id: confirm }
    }
}
