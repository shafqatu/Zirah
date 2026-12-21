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
    // ---- commands: the menus, the buttons and the keys ----------------------------------------------
    readonly property bool busy: Scanner.state !== "" || ScanSession.busy !== ""
    // The page a command acts on: the one picked in the column, else the last
    readonly property int pageRow: scan.picked >= 0 && scan.picked < ScanSession.count ? scan.picked : ScanSession.count - 1
    // A phone photo picked to be fixed (its corners and look): it can be asked for again
    function phonePhotoPicked() {
        return scan.stage === "phone" && scan.picked >= 0 && scan.picked < ScanSession.count && ScanSession.phoneInfo(scan.picked).photo !== undefined
    }
    function run(id) {
        if (id.startsWith("folder:")) { ScanApp.folder = id.slice(7); return }
        if (id.startsWith("device:")) { Scanner.choose(id.slice(7)); scan.lookedAt = false; scan.corners = null; return }
        if (id.startsWith("source:")) { pickSource(id.slice(7)); return }
        if (id.startsWith("colours:")) { scan.colours = id.slice(8); return }
        if (id.startsWith("dpi:")) { scan.dpi = parseInt(id.slice(4)); return }
        if (id.startsWith("paper:")) { scan.paper = id.slice(6); scan.corners = null; return }
        if (id.startsWith("saveAs:")) { ScanApp.saveAs = id.slice(7); return }
        if (id.startsWith("pictureType:")) { ScanApp.pictureType = id.slice(12); return }
        switch (id) {
        case "otherFolder":
            chooser.openIn("open", ScanApp.folder, { title: qsTr("Save Scans In"), action: qsTr("Choose"), filter: "folders", multiple: false },
                           (paths) => { if (paths.length) ScanApp.folder = paths[0] })
            break
        case "newScan": newScan(); break
        case "save": if (readerMode) putThemIn(); else save(); break
        case "saveNew": ScanApp.forgetReader(); break
        case "searchable": if (ScanSession.canRead) ScanSession.searchable = !ScanSession.searchable; break
        case "openInReader": if (scan.saved && scan.saved.kind === "pdf") { const why = ScanApp.openInReader(scan.saved.path); if (why !== "") toast(why) } break
        case "showInFiles": if (scan.saved && scan.saved.kind !== "reader") ScanApp.showInFiles(scan.saved.path); break
        case "scan": startScan(); break
        case "stop": Scanner.cancel(); break
        case "lookAgain": scan.corners = null; Scanner.runPreview(); break
        case "wholeGlass": scan.corners = null; scan.paper = "glass"; break
        case "separate": if (scan.source === "glass") { scan.separate = !scan.separate; scan.corners = null } break
        case "skipBlank": scan.skipBlank = !scan.skipBlank; break
        case "newPhoneCode": phoneLink.stop(); phoneLink.start(); break
        case "stopPhone": pickSource("glass"); break
        case "allSettings": scan.allSettings = !scan.allSettings; break
        case "allPages": if (scan.stage === "table") backToScanning(); else scan.stage = "table"; break
        case "turnLeft": case "turnRight": if (pageRow >= 0) ScanSession.turn(pageRow, id === "turnRight" ? 90 : -90); break
        case "scanAgain": if (scan.picked >= 0) scanAgain(scan.picked); break
        case "askPhoneAgain":
            if (!phonePhotoPicked() || phoneLink.state !== "open") break
            phoneLink.askAgain(ScanSession.phoneInfo(scan.picked).n, qsTr("Page %1").arg(scan.picked + 1))
            note(qsTr("Asked the phone to take page %1 again").arg(scan.picked + 1))
            break
        case "keepPhoto": scan.picked = -1; break
        case "delete": if (scan.picked >= 0) { ScanSession.remove(scan.picked); scan.picked = -1 } break
        }
    }
    CommandList {
        id: commands
        window: root
        appName: qsTr("Zirah Scan")
        helpAbout: "app:org.zirah.Scan"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"),
                { id: "scanner", title: qsTr("Scanner"), icon: Icons.scan }, { id: "page", title: qsTr("Page"), icon: Icons.doc }]
        entries: () => root.commandEntries()
        onTriggered: (id) => root.run(id)
    }
    function tipOf(id) { return commands.tipOf(id) }
    function commandEntries() {
        const saved = scan.stage === "saved" && scan.saved !== null
        const scanning = Scanner.state === "scanning"
        const noPages = qsTr("Scan a page first")
        const canSave = ScanSession.count > 0 && ScanSession.busy === "" && !scan.saving && !scanning
        const saveWhy = ScanSession.count === 0 ? noPages : scan.saving ? qsTr("Saving now") : qsTr("Wait until the scan is done")
        const glass = scan.source === "glass"
        const feeder = scan.source === "feeder" || scan.source === "both"
        const phone = scan.source === "phone"
        const scanStage = scan.stage === "glass" || scan.stage === "feeder"
        const noScanner = qsTr("Choose a scanner first")
        const radio = (prefix, list, current) => list.map((o) => ({ id: prefix + o.value, label: o.label, checked: o.value === current,
                                                                   enabled: o.enabled !== false, reason: o.reason || "" }))
        const pages = ScanSession.count
        const dpis = Scanner.options.dpis || [150, 300, 600]
        const dpiNames = [qsTr("Text"), qsTr("Documents"), qsTr("Photos")]
        const places = ScanApp.places.map((pl) => ({ id: "folder:" + pl.path, label: pl.label, checked: pl.path === ScanApp.folder }))
        if (!ScanApp.places.some((pl) => pl.path === ScanApp.folder))
            places.unshift({ id: "folder:" + ScanApp.folder, label: ScanApp.folderLabel(ScanApp.folder), checked: true })
        const scanLabel = scan.rescanRow >= 0 ? qsTr("Scan Page %1 Again").arg(scan.rescanRow + 1)
                        : scan.separate && glass && Scanner.items.length > 1 ? qsTr("Scan the %1 Things").arg(Scanner.items.length)
                        : scan.stage === "feeder" && pages > 0 ? qsTr("Go On Scanning") : qsTr("Scan")
        const list = [
            // ---- File
            { id: "newScan", menu: "file", label: qsTr("New Scan"), enabled: saved, reason: qsTr("Save these pages first"),
              words: qsTr("start again fresh") },
            { menu: "file", separator: true },
            commands.std("save", { label: readerMode ? qsTr("Put Them In") : qsTr("Save"), enabled: canSave && !saved,
                                   reason: saved ? qsTr("Saved already") : saveWhy, words: qsTr("keep store pdf reader") })
        ]
        if (readerMode)
            list.push({ id: "saveNew", menu: "file", label: qsTr("Save a New PDF Instead"), enabled: !scan.saving, reason: qsTr("Saving now"),
                        words: qsTr("reader own file") })
        else
            list.push({ id: "fileType", menu: "file", label: qsTr("File Type"), words: qsTr("pdf pictures png jpeg type"),
                        submenu: radio("saveAs:", [{ value: "pdf", label: qsTr("One PDF") }, { value: "pictures", label: qsTr("Pictures, One per Page") }], ScanApp.saveAs) },
                      { id: "pictureType", menu: "file", label: qsTr("Picture Type"), enabled: ScanApp.saveAs === "pictures", reason: qsTr("Save as pictures first"),
                        words: qsTr("png jpeg jpg"), submenu: radio("pictureType:", [{ value: "png", label: "PNG" }, { value: "jpeg", label: "JPEG" }], ScanApp.pictureType) },
                      { id: "searchable", menu: "file", label: qsTr("Searchable Text"), checked: ScanSession.searchable && ScanSession.canRead,
                        enabled: ScanSession.canRead && ScanApp.saveAs === "pdf",
                        reason: !ScanSession.canRead ? qsTr("Tesseract’s English isn’t installed") : qsTr("Only a PDF has it"), words: qsTr("ocr read text find") },
                      { id: "saveIn", menu: "file", label: qsTr("Save In"), words: qsTr("folder place where"),
                        submenu: places.concat([{ separator: true }, { id: "otherFolder", label: qsTr("Another Folder…") }]) })
        list.push({ menu: "file", separator: true },
                  { id: "openInReader", menu: "file", label: qsTr("Open in Zirah Reader"), enabled: saved && scan.saved.kind === "pdf",
                    reason: qsTr("Save a PDF first"), words: qsTr("pdf look read") },
                  { id: "showInFiles", menu: "file", label: qsTr("Show in Files"), enabled: saved && scan.saved.kind !== "reader",
                    reason: saved ? qsTr("They went into Zirah Reader’s PDF") : qsTr("Save the pages first"), words: qsTr("folder where") })
        // ---- Edit
        list.push(commands.std("delete", { label: qsTr("Delete Page"), enabled: scan.picked >= 0 && !saved,
                                           reason: saved ? qsTr("Saved already") : qsTr("Pick a page first"), words: qsTr("remove page") }))
        // ---- View
        list.push({ id: "allPages", menu: "view", label: qsTr("All the Pages"), checked: scan.stage === "table",
                    enabled: scan.stage === "table" || (pages > 0 && !saved && !scanning),
                    reason: saved ? qsTr("Start a new scan first") : pages === 0 ? noPages : qsTr("Wait until the scan is done"),
                    words: qsTr("table order every page") })
        if (readerMode)
            list.push({ id: "allSettings", menu: "view", label: qsTr("All the Settings"), checked: scan.allSettings, enabled: !phone,
                        reason: qsTr("A phone has none"), words: qsTr("colours detail paper") })
        // ---- Scanner
        list.push({ id: "scan", menu: "scanner", label: scanLabel, shortcut: "Ctrl+Return",
                    enabled: scanStage && !busy && Scanner.device !== "",
                    reason: Scanner.device === "" ? noScanner : !scanStage ? qsTr("Go back to scanning first") : qsTr("Wait until the scanner is done"),
                    words: qsTr("start page go") },
                  { id: "stop", menu: "scanner", label: qsTr("Stop Scanning"), enabled: scanning, reason: qsTr("Not scanning now"),
                    words: qsTr("cancel pause") },
                  { id: "lookAgain", menu: "scanner", label: qsTr("Look Again"), enabled: scan.stage === "glass" && glass && !busy && Scanner.device !== "",
                    reason: Scanner.device === "" ? noScanner : scan.stage !== "glass" || !glass ? qsTr("Only for the glass") : qsTr("Wait until the scanner is done"),
                    words: qsTr("preview quick look") },
                  { id: "wholeGlass", menu: "scanner", label: qsTr("Whole Glass"), enabled: glass && !busy && (scan.corners !== null || scan.paper !== "glass"),
                    reason: !glass ? qsTr("Only for the glass") : busy ? qsTr("Wait until the scanner is done") : qsTr("The whole glass is scanned already"),
                    words: qsTr("corners all") },
                  { menu: "scanner", separator: true },
                  { id: "device", menu: "scanner", label: qsTr("Choose a Scanner"), enabled: !busy && Scanner.scanners.length > 0,
                    reason: Scanner.scanners.length === 0 ? qsTr("No scanner found") : qsTr("Wait until the scanner is done"), words: qsTr("device choose"),
                    submenu: radio("device:", Scanner.scanners.map((d) => ({ value: d.device, label: d.label })), Scanner.device) },
                  { id: "source", menu: "scanner", label: qsTr("Pages From"), enabled: !saved, reason: qsTr("Start a new scan first"),
                    words: qsTr("glass feeder both sides phone source"),
                    submenu: radio("source:", [{ value: "glass", label: qsTr("Glass") },
                                               { value: "feeder", label: qsTr("Feeder"), enabled: Scanner.options.feeder === true, reason: qsTr("This scanner has none") },
                                               { value: "both", label: qsTr("Both Sides"), enabled: Scanner.options.duplex === true, reason: qsTr("This scanner has none") },
                                               { value: "phone", label: qsTr("Phone") }], scan.source) },
                  { id: "colours", menu: "scanner", label: qsTr("Colours"), enabled: !phone, reason: qsTr("Not for a phone"), words: qsTr("grey black white"),
                    submenu: radio("colours:", [{ value: "colour", label: qsTr("Colour") }, { value: "grey", label: qsTr("Grey") }, { value: "bw", label: qsTr("Black & White") }], scan.colours) },
                  { id: "dpi", menu: "scanner", label: qsTr("Detail"), enabled: !phone, reason: qsTr("Not for a phone"), words: qsTr("dpi resolution"),
                    submenu: dpis.map((v, i) => ({ id: "dpi:" + v, label: qsTr("%1 (%2 dpi)").arg(dpiNames[Math.min(i, 2)]).arg(v), checked: scan.dpi === v })) },
                  { id: "paper", menu: "scanner", label: qsTr("Paper"), enabled: glass && !scan.separate,
                    reason: !glass ? qsTr("Only for the glass") : qsTr("Separate items finds each one"), words: qsTr("a4 letter size find"),
                    submenu: radio("paper:", [{ value: "find", label: qsTr("Find It") }, { value: "a4", label: "A4" }, { value: "letter", label: qsTr("Letter") },
                                              { value: "glass", label: qsTr("All") }], scan.paper) },
                  { id: "separate", menu: "scanner", label: qsTr("Separate Items"), checked: scan.separate && glass, enabled: glass,
                    reason: qsTr("Only for the glass"), words: qsTr("photos receipts cards") },
                  { id: "skipBlank", menu: "scanner", label: qsTr("Leave Out Blank Backs"), checked: scan.skipBlank && feeder, enabled: feeder,
                    reason: qsTr("Only for the feeder"), words: qsTr("empty skip") },
                  { menu: "scanner", separator: true },
                  { id: "newPhoneCode", menu: "scanner", label: qsTr("New Phone Code"), enabled: phone && phoneLink.state !== "untrusted",
                    reason: phone ? qsTr("Not a network you trust") : qsTr("Pick Phone first"), words: qsTr("qr phone camera") },
                  { id: "stopPhone", menu: "scanner", label: qsTr("Stop Using the Phone"), enabled: phone && phoneLink.state !== "untrusted",
                    reason: phone ? qsTr("Not a network you trust") : qsTr("Pick Phone first"), words: qsTr("phone close") })
        // ---- Page
        const editable = pages > 0 && ScanSession.busy === "" && !saved
        const pageWhy = pages === 0 ? noPages : saved ? qsTr("Saved already") : qsTr("Wait until the pages are ready")
        list.push({ id: "turnLeft", menu: "page", label: qsTr("Turn Left"), enabled: editable, reason: pageWhy, words: qsTr("rotate") },
                  { id: "turnRight", menu: "page", label: qsTr("Turn Right"), enabled: editable, reason: pageWhy, words: qsTr("rotate") },
                  { id: "scanAgain", menu: "page", label: qsTr("Scan Again"), enabled: scan.picked >= 0 && !phone && !saved && !busy,
                    reason: phone ? qsTr("Ask the phone again instead") : scan.picked < 0 ? qsTr("Pick a page first") : pageWhy, words: qsTr("rescan replace") },
                  { id: "askPhoneAgain", menu: "page", label: qsTr("Ask the Phone Again"), enabled: phonePhotoPicked() && phoneLink.state === "open",
                    reason: phonePhotoPicked() ? qsTr("The phone isn’t joined") : qsTr("Pick a page from the phone first"), words: qsTr("retake photo") },
                  { id: "keepPhoto", menu: "page", label: qsTr("Keep This Photo"), enabled: phonePhotoPicked(),
                    reason: qsTr("Pick a page from the phone first"), words: qsTr("done fine") })
        return list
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
    Shortcut { sequence: StandardKey.Save; enabled: !root.modal; onActivated: root.run("save") }
    Shortcut { sequence: "Ctrl+W"; enabled: !root.modal; onActivated: root.close() }   // (Window › Close Window: closeKey)
    Shortcut { sequence: "Ctrl+Return"; enabled: !root.modal && Scanner.device !== "" && Scanner.state === ""; onActivated: root.run("scan") }
    Shortcut { sequences: [StandardKey.Delete]; enabled: !root.modal && !root.typing && root.scan.picked >= 0; onActivated: root.run("delete") }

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
            commands: commands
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
