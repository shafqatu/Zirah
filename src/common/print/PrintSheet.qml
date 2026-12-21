import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.Print

// Zirah's print sheet, the same in every app (canvas board PrintEmail): the
// pages as they'll come out on the left (the real pages, drawn by Zirah's
// safe PDF reader, or the sheets of paper when two sides or several pages to
// a sheet are chosen); the printer, pages, copies, both sides, pages on a
// sheet, ink, paper and its turn on the right, as small drawings rather than
// lists. The two float as panels on whatever holds them: an app's window
// (PrintOverlay.qml) or the print portal's own window.
//
// The app hands over a PDF (`document`), or, when it lays its pages out for
// the paper (Notes, Pictures), makes one whenever the paper or its turn
// changes (`remakes`: wantDocument(options, forPrint), answered with
// deliver(path, forPrint)). A store app that makes its pages only after Print
// (the print portal's PreparePrint) gets mode "settings": the paper and the
// layout, and the words saying so.
//
// No printer yet: Zirah has no printer drivers and uses the printers that
// need none, so the sheet says which those are, offers Save as PDF, and
// "Add a printer…" opens Control Panel › Printers & Scanners.
Item {
    id: sheet

    // ---- what the app hands over ----
    property string title: ""
    property string appName: ""
    property string appIcon: ""            // a picture of the app (settings mode's paper)
    property string mode: "document"       // document | settings
    property string document: ""           // the PDF shown and printed
    property bool remakes: false           // the app lays its pages out again for the paper and its turn
    property bool finalDiffers: false      // …and makes a fuller one to print (Pictures: whole pictures)
    property bool making: false            // the app is making its pages now
    property bool showLayout: true         // pages on a sheet (Pictures has its own layouts in `extra`)
    property bool canSavePdf: true
    property var papers: ["A4", "Letter", "A5"]
    property int currentPage: 0
    property Component extra: null         // the app's own choices, under the ink
    property string acceptLabel: ""        // the print portal: the app's own word for Print
    signal wantDocument(var options, bool forPrint)
    signal finished(var result)            // {printed: true, job, printer} | {saved: path} | {cancelled: true}
                                           // | {settings: true, options} (settings mode: the choices)

    // ---- the person's choices ----
    property string printer: ""            // a CUPS printer's name, or "pdf" (Save as PDF)
    property int copies: 1
    property string pages: "all"           // all | current | some
    property string ranges: ""
    property string sides: "one"           // one | book | notepad
    property int numberUp: 1
    property bool colour: true
    property string paper: "A4"
    property bool landscape: false
    property var caps: ({})                // what the chosen printer can do (PrintService.describe)

    // ---- where it is ----
    property string error: ""
    property bool sending: false
    property bool saving: false            // the Save as PDF step: a name and a folder
    property string saveFolder: ""
    property int token: -1
    property bool waitingFinal: false

    function start() {
        error = ""; sending = false; saving = false; waitingFinal = false; savingFinal = false; token = -1
        pages = "all"; ranges = ""; copies = 1
        if (sheet.papers.indexOf(paper) < 0) paper = sheet.papers[0]
        PrintService.refresh()
        pickPrinter()
        if (remakes) askDocument()
        forceActiveFocus()
    }
    function options() {
        return { printer: printer, copies: copies, pages: mode === "settings" ? "all" : pages, current: currentPage, ranges: ranges,
                 sides: sides, numberUp: numberUp, colour: colour, paper: paper, landscape: landscape,
                 rotate: !remakes && mode === "document", pageCount: pv.count, expected: totalImpressions,
                 app: appName !== "" ? appName : Qt.application.displayName, printerLabel: printerEntry ? printerEntry.label : "" }
    }
    property bool savingFinal: false
    function deliver(path, forPrint) {
        if (forPrint) {
            if (!waitingFinal) return
            waitingFinal = false
            if (savingFinal) {
                savingFinal = false
                token = PrintService.savePdf(path, options(), saveFolder, nameField.text)
            } else {
                submit(path)
            }
        } else {
            document = path
        }
    }
    function cancel() { finished({ cancelled: true }) }
    function askDocument() { remakeTimer.restart() }
    Timer { id: remakeTimer; interval: 120; onTriggered: sheet.wantDocument(sheet.options(), false) }
    onPaperChanged: if (remakes) askDocument()
    onLandscapeChanged: if (remakes) askDocument()
    onDocumentChanged: pv.document = document

    // The printer: the one chosen before, the person's default, a ready one, or Save as PDF
    function pickPrinter() {
        if (!PrintService.loaded) return       // keep what the app asked for until CUPS answers
        if (printer === "pdf" && (PrintService.printers.length === 0 || canSavePdf)) return
        if (printer !== "" && printer !== "pdf" && PrintService.printers.some((p) => p.name === printer)) return
        const list = PrintService.printers
        const def = list.find((p) => p.name === PrintService.defaultPrinter) || list.find((p) => p.ready) || list[0]
        printer = def ? def.name : (PrintService.loaded && canSavePdf ? "pdf" : "")
    }
    Connections {
        target: PrintService
        function onPrintersChanged() { sheet.pickPrinter() }
        function onDescribed(name, c) {
            if (name !== sheet.printer) return
            sheet.caps = c
            if (c.media && c.media.length && sheet.mode === "document" && !sheet.remakes) {
                // A finished document: start from the printer's own paper
                if (c.defaultMedia && sheet.papers.indexOf(c.defaultMedia) >= 0) sheet.paper = c.defaultMedia
            }
            if (!sheet.canDuplex) sheet.sides = "one"
            if (!sheet.canColour) sheet.colour = false
        }
        function onSubmitted(t, r) {
            if (t !== sheet.token) return
            sheet.sending = false
            if (r.ok) sheet.finished({ printed: true, job: r.job, printer: r.printer, printerLabel: sheet.printerEntry ? sheet.printerEntry.label : r.printer })
            else sheet.error = r.error
        }
        function onSaved(t, r) {
            if (t !== sheet.token) return
            sheet.sending = false
            if (r.ok) sheet.finished({ saved: r.path })
            else sheet.error = r.error
        }
    }
    onPrinterChanged: { caps = ({}); error = ""; if (printer !== "" && printer !== "pdf") PrintService.describe(printer) }

    readonly property var printerEntry: PrintService.printers.find((p) => p.name === printer) || null
    readonly property bool toPdf: printer === "pdf"
    readonly property bool noPrinters: PrintService.loaded && PrintService.printers.length === 0
    readonly property bool canDuplex: !caps.sides || caps.sides.some((s) => s.startsWith("two-sided"))
    readonly property bool canColour: caps.colour !== false
    readonly property var upChoices: caps.numberUp && caps.numberUp.length ? caps.numberUp : [1, 2, 4]

    // ---- counting ----
    PrintPages { id: pv }
    readonly property int pageCount: pv.count
    readonly property var chosen: {
        const n = pageCount
        if (pages === "current") return n > 0 ? [Math.min(currentPage, n - 1)] : []
        if (pages === "some") return PrintService.parseRanges(ranges, n)
        const all = []
        for (let i = 0; i < n; ++i) all.push(i)
        return all
    }
    readonly property bool rangesBad: pages === "some" && ranges.trim() !== "" && chosen.length === 0
    readonly property int up: toPdf ? 1 : numberUp
    readonly property bool twoSided: !toPdf && sides !== "one"
    readonly property int impressions: Math.ceil(chosen.length / up)
    readonly property int sheetsPerCopy: twoSided ? Math.ceil(impressions / 2) : impressions
    readonly property int totalImpressions: impressions * copies
    readonly property int totalSheets: sheetsPerCopy * copies
    readonly property bool layoutView: mode === "document" && !toPdf && (up > 1 || twoSided)
    // The page shown: the current one if it prints, else the first that does
    readonly property int shownIndex: chosen.length === 0 ? -1 : (chosen.indexOf(currentPage) >= 0 ? chosen.indexOf(currentPage) : 0)
    readonly property int shownImpression: shownIndex < 0 ? -1 : Math.floor(shownIndex / up)
    readonly property int shownSheet: shownImpression < 0 ? -1 : (twoSided ? Math.floor(shownImpression / 2) : shownImpression)
    function pagesOn(impression) {
        const out = []
        for (let i = impression * up; i < Math.min(chosen.length, (impression + 1) * up); ++i) out.push(chosen[i])
        return out
    }
    function minutes(n) { return Math.max(1, Math.round(n / 10)) }
    function plural(n, one, many) { return (n === 1 ? one : many).arg(n) }
    function paperWords(p) { return ({ "A4": "A4", "Letter": qsTr("Letter"), "A5": "A5", "Legal": qsTr("Legal"), "Photo10x15": qsTr("10 × 15 cm"), "Photo13x18": qsTr("13 × 18 cm") })[p] || p }
    readonly property real paperAspect: {
        const s = ({ "A4": [210, 297], "Letter": [215.9, 279.4], "A5": [148, 210], "Legal": [215.9, 355.6], "Photo10x15": [101.6, 152.4], "Photo13x18": [127, 177.8] })[paper] || [210, 297]
        return landscape ? s[1] / s[0] : s[0] / s[1]
    }
    // A page's shape: the document's own, or the paper's while it's being made
    readonly property real pageAspect: mode === "document" && pv.status === "ok" ? pv.aspect : paperAspect

    // ---- the look (the board's k tokens) ----
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool mono: t.style === "mono"
    readonly property bool dark: Theme.dark
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    readonly property color acc: mono ? t.cText : t.accent
    readonly property color accSoft: mono ? (dark ? "#000000" : "#FFFFFF") : rgba(acc, dark ? 0.16 : 0.10)
    readonly property color line: dark ? (mono ? t.cText : Qt.rgba(1, 1, 1, 0.12)) : mono ? "#000000" : t.style === "unix" ? "#8A8F9E" : t.style === "gray" ? "#AAAAAA" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.10)
    readonly property color track: dark ? (mono ? "#000000" : Qt.rgba(1, 1, 1, 0.12)) : mono ? "#FFFFFF" : t.style === "unix" ? "#9EA3B2" : t.style === "gray" ? "#CCCCCC" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.08)
    readonly property color stageBg: mono ? (dark ? "#000000" : "#FFFFFF") : dark ? Qt.rgba(0, 0, 0, 0.25) : t.style === "unix" ? "#B4B8C5" : t.style === "gray" ? "#DDDDDD" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.04)
    readonly property color paperBorder: mono ? "#000000" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.14)
    function rgba(col, a) { const q = Qt.color(col); return Qt.rgba(q.r, q.g, q.b, a) }
    readonly property real gap: t.panelGap

    Keys.onEscapePressed: if (sheet.saving) sheet.saving = false; else sheet.cancel()
    Keys.onReturnPressed: mainButton.clicked()
    Keys.onEnterPressed: mainButton.clicked()

    // ================= the pages =================
    Panel {
        id: previewPanel
        x: 0; y: 0
        width: parent.width - settingsPanel.width - sheet.gap
        height: parent.height

        Column {
            id: previewHead
            x: 18; y: 16
            width: parent.width - 36
            spacing: 2
            Text {
                text: sheet.mode === "settings" ? qsTr("Paper and layout") : sheet.layoutView ? qsTr("Sheets as they come out") : qsTr("Preview")
                color: sheet.c.text
                font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                Accessible.role: Accessible.Heading
            }
            Text {
                width: parent.width
                elide: Text.ElideRight
                color: sheet.c.muted
                font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
                text: {
                    if (sheet.mode === "settings") return qsTr("%1 makes its pages after you press Print").arg(sheet.appName || qsTr("The app"))
                    if (sheet.making && sheet.pageCount === 0) return qsTr("Making the pages…")
                    if (pv.status === "error" || pv.status === "password") return pv.problem
                    if (pv.status !== "ok") return qsTr("Getting the pages ready…")
                    if (sheet.layoutView) {
                        const bits = [qsTr("%1 on %2").arg(sheet.plural(sheet.chosen.length, qsTr("%1 page"), qsTr("%1 pages"))).arg(sheet.plural(sheet.sheetsPerCopy, qsTr("%1 sheet"), qsTr("%1 sheets")))]
                        if (sheet.twoSided) bits.push(qsTr("both sides"))
                        if (sheet.up > 1) bits.push(qsTr("%1 to a side").arg(sheet.up))
                        if (!sheet.colour) bits.push(qsTr("grey"))
                        return bits.join(", ")
                    }
                    const p = sheet.shownIndex >= 0 ? sheet.chosen[sheet.shownIndex] : 0
                    return qsTr("Page %1 of %2").arg(p + 1).arg(sheet.pageCount) + (sheet.title !== "" ? " · “" + sheet.title + "”" : "")
                }
            }
        }

        // The stage: the paper as it will come out
        Rectangle {
            id: stage
            x: 16; y: previewHead.y + previewHead.height + 10
            width: parent.width - 32
            height: parent.height - y - (thumbs.visible ? thumbs.height + 14 : 0) - previewFoot.height - 26
            radius: sheet.c.square ? 0 : 10
            color: sheet.stageBg
            border.width: sheet.mono ? 1 : 0
            border.color: sheet.t.cText
            clip: true

            // ---- the real pages, one to a sheet: this page, the next behind it ----
            Item {
                id: simple
                anchors.fill: parent
                visible: sheet.mode === "document" && !sheet.layoutView && sheet.shownIndex >= 0
                readonly property real h: Math.min(height - 56, (width - 90) / sheet.pageAspect)
                readonly property real w: h * sheet.pageAspect
                PrintPaper {
                    visible: sheet.shownIndex + 1 < sheet.chosen.length
                    opacity: 0.6
                    x: (simple.width - simple.w) / 2 + 26; y: 28 + 14
                    width: simple.w; height: simple.h
                    pages: pv; grey: !sheet.colour && !sheet.toPdf
                    pageShape: sheet.pageAspect
                    pagesHere: visible ? [sheet.chosen[sheet.shownIndex + 1]] : []
                }
                PrintPaper {
                    x: (simple.width - simple.w) / 2; y: 28
                    width: simple.w; height: simple.h
                    pages: pv; grey: !sheet.colour && !sheet.toPdf
                    pageShape: sheet.pageAspect
                    pagesHere: sheet.shownIndex >= 0 ? [sheet.chosen[sheet.shownIndex]] : []
                }
            }

            // ---- sheets as they come out: pages to a side, both sides ----
            Item {
                id: layout
                anchors.fill: parent
                visible: sheet.layoutView && sheet.shownSheet >= 0
                // Two to a side turn the sheet across the pages
                readonly property real sheetAspect: sheet.up === 2 ? 1 / sheet.pageAspect : sheet.pageAspect
                readonly property real h: Math.min(height - 110, (width - 150) / sheetAspect)
                readonly property real w: h * sheetAspect
                readonly property real fx: (width - w) / 2 - 22
                readonly property real fy: 66
                readonly property int frontImp: sheet.twoSided ? sheet.shownSheet * 2 : sheet.shownImpression
                readonly property int backImp: sheet.twoSided ? frontImp + 1 : frontImp + 1
                readonly property bool hasBack: backImp < sheet.impressions
                function pageList(imp) {
                    const list = sheet.pagesOn(imp)
                    return list.map((i) => i + 1).join(sheet.up > 2 ? ", " : qsTr(" and "))
                }
                PrintPaper {
                    visible: layout.hasBack
                    opacity: 0.55
                    x: layout.fx + 44; y: layout.fy - 50
                    width: layout.w; height: layout.h
                    perSheet: sheet.up; pageShape: sheet.pageAspect
                    pages: pv; grey: !sheet.colour
                    pagesHere: visible ? sheet.pagesOn(layout.backImp) : []
                    tag: !visible ? "" : sheet.twoSided ? qsTr("Back: %1").arg(layout.pageList(layout.backImp)) : qsTr("Next sheet")
                }
                PrintPaper {
                    x: layout.fx; y: layout.fy
                    width: layout.w; height: layout.h
                    perSheet: sheet.up; pageShape: sheet.pageAspect
                    pages: pv; grey: !sheet.colour
                    pagesHere: sheet.pagesOn(layout.frontImp)
                    tag: qsTr("Sheet %1 of %2").arg(sheet.shownSheet + 1).arg(sheet.sheetsPerCopy) + (sheet.twoSided ? " · " + qsTr("front") : "")
                }
                // How it turns over
                Shape {
                    id: flip
                    visible: sheet.twoSided
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    readonly property real sx: layout.fx + layout.w + 8
                    readonly property real sy: layout.fy + layout.h * 0.22
                    readonly property real ey: layout.fy + layout.h * 0.86
                    ShapePath {
                        strokeColor: sheet.acc; strokeWidth: 2.5; fillColor: "transparent"
                        strokeStyle: ShapePath.DashLine; dashPattern: [2, 2]
                        capStyle: ShapePath.RoundCap
                        startX: flip.sx; startY: flip.sy
                        PathCubic { x: flip.sx - 8; y: flip.ey; control1X: flip.sx + 40; control1Y: flip.sy + 30; control2X: flip.sx + 40; control2Y: flip.ey - 34 }
                    }
                    ShapePath {
                        strokeColor: sheet.acc; strokeWidth: 2.5; fillColor: "transparent"
                        capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                        startX: flip.sx - 24; startY: flip.ey - 10
                        PathLine { x: flip.sx - 9; y: flip.ey + 1 }
                        PathLine { x: flip.sx + 2; y: flip.ey - 13 }
                    }
                }
                Text {
                    visible: sheet.twoSided
                    x: Math.min(layout.width - implicitWidth - 8, layout.fx + layout.w - 30)
                    y: layout.fy + layout.h + 14
                    text: sheet.sides === "book" ? qsTr("flips on the long edge") : qsTr("flips on the short edge")
                    color: sheet.acc
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold
                }
            }

            // ---- the app makes its pages later: the paper, and what it'll be ----
            Item {
                id: blankPaper
                anchors.fill: parent
                visible: sheet.mode === "settings"
                readonly property real sheetAspect: sheet.numberUp === 2 ? 1 / sheet.paperAspect : sheet.paperAspect
                readonly property real h: Math.min(height - 40, (width - 80) / sheetAspect)
                readonly property real w: h * sheetAspect
                PrintPaper {
                    id: blankSheet
                    x: (blankPaper.width - blankPaper.w) / 2; y: (blankPaper.height - blankPaper.h) / 2
                    width: blankPaper.w; height: blankPaper.h
                    Item {
                        anchors.fill: parent; anchors.margins: Math.round(parent.width * 0.075)
                        // The margins, dashed
                        Shape {
                            anchors.fill: parent
                            ShapePath {
                                strokeColor: sheet.mono ? "#000000" : "#94A3B8"
                                strokeWidth: sheet.mono ? 1 : 1.5
                                strokeStyle: ShapePath.DashLine; dashPattern: [3, 3]
                                fillColor: "transparent"
                                startX: 0; startY: 0
                                PathLine { x: blankSheet.width - 2 * Math.round(blankSheet.width * 0.075); y: 0 }
                                PathLine { x: blankSheet.width - 2 * Math.round(blankSheet.width * 0.075); y: blankSheet.height - 2 * Math.round(blankSheet.width * 0.075) }
                                PathLine { x: 0; y: blankSheet.height - 2 * Math.round(blankSheet.width * 0.075) }
                                PathLine { x: 0; y: 0 }
                            }
                        }
                        Column {
                            anchors.centerIn: parent
                            width: parent.width - 36
                            spacing: 10
                            Image {
                                anchors.horizontalCenter: parent.horizontalCenter
                                visible: sheet.appIcon !== "" && status === Image.Ready
                                source: sheet.appIcon
                                width: 44; height: 44
                                sourceSize: Qt.size(88, 88)
                                fillMode: Image.PreserveAspectFit
                            }
                            Text {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.Wrap
                                text: qsTr("%1, %2, %3").arg(sheet.paperWords(sheet.paper)).arg(sheet.landscape ? qsTr("sideways") : qsTr("upright"))
                                      .arg(sheet.numberUp === 1 ? qsTr("one per sheet") : sheet.numberUp === 2 ? qsTr("two per sheet") : qsTr("four per sheet"))
                                      + (sheet.sides !== "one" ? ", " + qsTr("both sides") : "")
                                color: "#1F2937"
                                font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            }
                            Text {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                wrapMode: Text.Wrap
                                lineHeight: 1.3
                                text: qsTr("%1 makes its pages after you press Print, with exactly these settings.").arg(sheet.appName || qsTr("The app"))
                                color: sheet.mono ? "#000000" : "#64748B"
                                font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            Text {
                                width: parent.width
                                horizontalAlignment: Text.AlignHCenter
                                text: qsTr("Margins as the printer allows")
                                color: sheet.mono ? "#000000" : "#64748B"
                                font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                    }
                }
            }

            // Nothing to show (yet)
            Text {
                anchors.centerIn: parent
                width: parent.width - 60
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                visible: sheet.mode === "document" && (pv.status !== "ok" || sheet.chosen.length === 0)
                text: pv.status === "error" || pv.status === "password" ? pv.problem
                    : pv.status === "ok" && sheet.rangesBad ? qsTr("Type pages like 1-3, 5")
                    : pv.status === "ok" ? qsTr("No pages chosen")
                    : qsTr("Getting the pages ready…")
                color: sheet.c.muted
                font.family: sheet.t.font; font.pixelSize: Theme.fs(13)
            }
        }

        // Every page, small; the ones that print ringed by the sheet shown
        ListView {
            id: thumbs
            x: 16; y: stage.y + stage.height + 12
            width: parent.width - 32; height: 62 + 22
            visible: sheet.mode === "document" && pv.status === "ok" && sheet.pageCount > 1
            orientation: ListView.Horizontal
            spacing: 10
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            model: sheet.pageCount
            readonly property var onShown: {
                const set = {}
                if (sheet.layoutView) {
                    const imp = sheet.twoSided ? sheet.shownSheet * 2 : sheet.shownImpression
                    for (const p of sheet.pagesOn(imp)) set[p] = true
                    if (sheet.twoSided) for (const p of sheet.pagesOn(imp + 1)) set[p] = true
                } else if (sheet.shownIndex >= 0) {
                    set[sheet.chosen[sheet.shownIndex]] = true
                }
                return set
            }
            readonly property var printing: {
                const set = {}
                for (const p of sheet.chosen) set[p] = true
                return set
            }
            delegate: Item {
                id: thumb
                required property int index
                readonly property bool on: !!thumbs.onShown[index]
                readonly property bool prints: !!thumbs.printing[index]
                width: Math.round(62 * sheet.pageAspect); height: thumbs.height
                Rectangle {
                    x: -3; y: -3; width: parent.width + 6; height: 62 + 6
                    visible: thumb.on
                    color: "transparent"
                    radius: sheet.c.square ? 0 : 3
                    border.width: 2; border.color: sheet.acc
                }
                Rectangle {
                    width: parent.width; height: 62
                    color: "#FFFFFF"
                    border.width: 1; border.color: sheet.paperBorder
                    opacity: thumb.prints ? 1 : 0.35
                    PrintPage { anchors.fill: parent; anchors.margins: 1; pages: pv; index: thumb.index; grey: !sheet.colour && !sheet.toPdf }
                }
                Text {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 62 + 6
                    text: thumb.index + 1
                    color: thumb.on ? sheet.c.text : sheet.c.muted
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5); font.weight: thumb.on ? Font.Bold : Font.Normal
                }
                MouseArea {
                    anchors.fill: parent
                    cursorShape: Qt.PointingHandCursor
                    Accessible.role: Accessible.Button
                    Accessible.name: qsTr("Page %1").arg(thumb.index + 1)
                    onClicked: sheet.currentPage = thumb.index
                }
            }
            onCountChanged: positionViewAtIndex(Math.max(0, sheet.currentPage), ListView.Contain)
            Connections { target: sheet; function onCurrentPageChanged() { thumbs.positionViewAtIndex(sheet.currentPage, ListView.Contain) } }
        }

        Text {
            id: previewFoot
            x: 18; y: parent.height - height - 14
            width: parent.width - 36
            elide: Text.ElideRight
            color: sheet.c.muted
            font.family: sheet.t.font; font.pixelSize: Theme.fs(12)
            text: {
                if (sheet.mode === "settings") return qsTr("Pages: all the app sends")
                if (pv.status !== "ok" || sheet.chosen.length === 0) return ""
                if (sheet.toPdf) return sheet.plural(sheet.chosen.length, qsTr("%1 page in the PDF"), qsTr("%1 pages in the PDF"))
                const time = sheet.plural(sheet.minutes(sheet.totalImpressions), qsTr("about %1 minute"), qsTr("about %1 minutes"))
                if (sheet.layoutView) return sheet.plural(sheet.totalSheets, qsTr("%1 sheet of paper"), qsTr("%1 sheets of paper")) + " · " + time
                return sheet.plural(sheet.chosen.length * sheet.copies, qsTr("%1 page"), qsTr("%1 pages")) + " · "
                       + sheet.plural(sheet.totalSheets, qsTr("%1 sheet"), qsTr("%1 sheets")) + " · " + time
            }
        }
    }

    // ================= the choices =================
    Panel {
        id: settingsPanel
        x: parent.width - width; y: 0
        width: Math.min(420, Math.max(340, parent.width * 0.42))
        height: parent.height

        Flickable {
            id: flick
            x: 0; y: 0
            width: parent.width; height: footRow.y - 8
            contentHeight: (sheet.saving ? saveStep.implicitHeight : choices.implicitHeight) + 32
            clip: true
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentHeight > height

            Column {
                id: choices
                x: 16; y: 16
                width: flick.width - 32
                spacing: 12
                visible: !sheet.saving

                Text {
                    width: parent.width
                    elide: Text.ElideMiddle
                    text: sheet.title !== "" ? qsTr("Print “%1”").arg(sheet.title) : qsTr("Print")
                    color: sheet.c.text
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }

                // ---- the printer ----
                Rectangle {
                    id: printerCard
                    visible: !sheet.noPrinters || !sheet.canSavePdf
                    width: parent.width
                    height: Math.max(64, printerInfo.implicitHeight + 20)
                    radius: sheet.c.radius
                    color: sheet.c.card
                    border.width: 1; border.color: sheet.c.cardBorder
                    FxIcon {
                        id: printerIcon
                        x: 12; anchors.verticalCenter: parent.verticalCenter
                        size: 42
                        iconId: sheet.toPdf ? "pdf" : "printers"
                    }
                    Column {
                        id: printerInfo
                        x: printerIcon.x + printerIcon.width + 12
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - changeButton.width - 22
                        spacing: 3
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: sheet.toPdf ? qsTr("Save as PDF") : sheet.printerEntry ? sheet.printerEntry.label : PrintService.loaded ? qsTr("No printer chosen") : qsTr("Looking for printers…")
                            color: sheet.c.text
                            font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                        }
                        Text {
                            width: parent.width
                            elide: Text.ElideRight
                            text: sheet.toPdf ? qsTr("Into a folder you pick") : sheet.printerEntry ? sheet.printerEntry.where : ""
                            visible: text !== ""
                            color: sheet.c.muted
                            font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                        Repeater {
                            model: sheet.toPdf || !sheet.printerEntry ? [] : sheet.printerEntry.supplies.filter((s) => s.level >= 0).slice(0, 2)
                            delegate: Row {
                                required property var modelData
                                spacing: 6
                                Rectangle {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: 90; height: 5
                                    radius: sheet.c.square ? 0 : 3
                                    color: sheet.track
                                    border.width: sheet.mono ? 1 : 0; border.color: "#000000"
                                    clip: true
                                    Rectangle { width: parent.width * modelData.level / 100; height: parent.height; color: sheet.mono ? "#000000" : modelData.color }
                                }
                                Text {
                                    text: qsTr("%1 %2%").arg(modelData.label).arg(modelData.level)
                                    color: sheet.c.muted
                                    font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5)
                                }
                            }
                        }
                    }
                    PushButton {
                        id: changeButton
                        anchors.right: parent.right; anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        text: qsTr("Change")
                        fontSize: 12; padding: 10
                        implicitHeight: 26
                        onClicked: sheet.openPrinterMenu(changeButton)
                    }
                }

                // ---- no printer yet ----
                Rectangle {
                    visible: sheet.noPrinters && sheet.canSavePdf
                    width: parent.width
                    height: radarRow.implicitHeight + 24
                    radius: sheet.c.radius
                    color: sheet.mono ? (sheet.dark ? "#000000" : "#FFFFFF") : sheet.rgba("#0E7490", sheet.dark ? 0.16 : 0.08)
                    border.width: 1; border.color: sheet.c.cardBorder
                    Row {
                        id: radarRow
                        x: 12; y: 12
                        width: parent.width - 24
                        spacing: 14
                        Shape {
                            id: radar
                            width: 132; height: 84
                            preferredRendererType: Shape.CurveRenderer
                            readonly property color ink: sheet.mono ? sheet.t.cText : sheet.dark ? "#67E8F9" : "#0E7490"
                            readonly property color ring: sheet.mono ? sheet.t.cText : sheet.dark ? sheet.rgba("#67E8F9", 0.45) : sheet.rgba("#0E7490", 0.4)
                            ShapePath {
                                strokeColor: radar.ring; strokeWidth: 2; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                                scale: Qt.size(132 / 172, 1)
                                PathSvg { path: "M60 66a26 26 0 0 1 52 0 M48 66a38 38 0 0 1 76 0 M36 66a50 50 0 0 1 100 0" }
                            }
                            ShapePath {
                                strokeColor: radar.ink; strokeWidth: 2.4; fillColor: "transparent"; joinStyle: ShapePath.RoundJoin
                                scale: Qt.size(132 / 172, 1)
                                PathSvg { path: "M70 62h32v14H70z M76 62v-10h20v10 M76 76v6h20v-6" }
                            }
                        }
                        Column {
                            width: parent.width - 146
                            spacing: 4
                            Text { text: qsTr("No printer yet"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text {
                                width: parent.width
                                wrapMode: Text.Wrap
                                text: qsTr("Looking on this network and USB for printers that need no driver…")
                                color: sheet.c.muted
                                font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                            }
                            Text {
                                text: qsTr("Add a printer…")
                                color: sheet.acc
                                font.family: sheet.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                                font.underline: sheet.mono
                                MouseArea {
                                    anchors.fill: parent; anchors.margins: -4
                                    cursorShape: Qt.PointingHandCursor
                                    Accessible.role: Accessible.Link
                                    Accessible.name: parent.text
                                    onClicked: sheet.addPrinter()
                                }
                            }
                        }
                    }
                }
                Column {
                    visible: sheet.noPrinters && sheet.canSavePdf
                    width: parent.width
                    spacing: 6
                    PrintCaption { text: qsTr("Printers Zirah uses, with no driver") }
                    Row {
                        width: parent.width
                        spacing: 6
                        Repeater {
                            model: [{ t: qsTr("IPP Everywhere"), s: qsTr("on the network") }, { t: qsTr("AirPrint, Mopria"), s: qsTr("the same, by other names") },
                                    { t: qsTr("IPP over USB"), s: qsTr("plugged in") }]
                            delegate: Rectangle {
                                required property var modelData
                                width: (parent.width - 12) / 3
                                height: kindCol.implicitHeight + 16
                                radius: sheet.c.square ? 0 : 8
                                color: sheet.dark ? (sheet.mono ? "#000000" : Qt.rgba(1, 1, 1, 0.06)) : sheet.t.style === "unix" ? "#D3D6DE" : "#FFFFFF"
                                border.width: 1; border.color: sheet.line
                                Column {
                                    id: kindCol
                                    x: 8; y: 8
                                    width: parent.width - 16
                                    spacing: 2
                                    Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.t; color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                                    Text { width: parent.width; wrapMode: Text.Wrap; text: modelData.s; color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(10.5) }
                                }
                            }
                        }
                    }
                }
                Rectangle {
                    visible: sheet.noPrinters && sheet.canSavePdf
                    width: parent.width
                    height: 58
                    radius: sheet.c.radius
                    color: sheet.accSoft
                    border.width: sheet.toPdf ? 2 : 1
                    border.color: sheet.toPdf ? sheet.acc : sheet.c.cardBorder
                    FxIcon { id: pdfIcon; x: 12; anchors.verticalCenter: parent.verticalCenter; size: 38; iconId: "pdf" }
                    Column {
                        x: pdfIcon.x + pdfIcon.width + 12
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Text { text: qsTr("Save as PDF"); color: sheet.c.text; font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text { text: qsTr("Into a folder you pick, with these settings"); color: sheet.c.muted; font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    MouseArea { anchors.fill: parent; onClicked: sheet.printer = "pdf" }
                }

                // ---- pages and copies (copies under the pages in a narrow window) ----
                Flow {
                    width: parent.width
                    spacing: 12
                    Column {
                        width: Math.max(pagesSeg.implicitWidth, Math.min(parent.width - copiesBox.width - 12, parent.width))
                        spacing: 6
                        opacity: sheet.mode === "settings" ? 0.45 : 1
                        PrintCaption { text: qsTr("Pages") }
                        Segmented {
                            id: pagesSeg
                            enabled: sheet.mode === "document"
                            itemHeight: 24
                            fontSize: 11.5
                            options: [{ value: "all", label: sheet.mode === "settings" || sheet.pageCount === 0 ? qsTr("All") : qsTr("All %1").arg(sheet.pageCount) },
                                      { value: "current", label: qsTr("This page") }, { value: "some", label: qsTr("Some…") }]
                            current: sheet.pages
                            onPicked: (v) => { sheet.pages = v; if (v === "some") Qt.callLater(() => rangeField.input.forceActiveFocus()) }
                        }
                        Field {
                            id: rangeField
                            visible: sheet.pages === "some"
                            width: pagesSeg.width; height: 26
                            placeholder: qsTr("For example 1-3, 5")
                            warn: sheet.rangesBad
                            name: qsTr("Pages to print")
                            onEdited: sheet.ranges = text
                            Connections { target: sheet; function onRangesChanged() { if (rangeField.text !== sheet.ranges) rangeField.text = sheet.ranges } }
                        }
                        Text {
                            visible: sheet.mode === "settings"
                            text: qsTr("The app chooses its pages")
                            color: sheet.c.muted
                            font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    Column {
                        id: copiesBox
                        width: 104
                        spacing: 6
                        PrintCaption { text: qsTr("Copies") }
                        Rectangle {
                            width: parent.width; height: 28
                            radius: sheet.c.fieldRadius
                            color: sheet.c.fieldBg
                            border.width: 1; border.color: sheet.c.fieldBorder
                            Accessible.role: Accessible.SpinBox
                            Accessible.name: qsTr("Copies: %1").arg(sheet.copies)
                            Text {
                                width: 30; height: parent.height
                                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                                text: "−"; color: sheet.copies > 1 ? sheet.c.fieldText : sheet.c.muted
                                font.family: sheet.t.font; font.pixelSize: Theme.fs(15)
                                MouseArea { anchors.fill: parent; onClicked: sheet.copies = Math.max(1, sheet.copies - 1); Accessible.role: Accessible.Button; Accessible.name: qsTr("Fewer copies") }
                            }
                            Text {
                                anchors.centerIn: parent
                                text: sheet.copies
                                color: sheet.c.fieldText
                                font.family: sheet.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                            }
                            Text {
                                anchors.right: parent.right
                                width: 30; height: parent.height
                                horizontalAlignment: Text.AlignHCenter; verticalAlignment: Text.AlignVCenter
                                text: "+"; color: sheet.copies < 99 ? sheet.c.fieldText : sheet.c.muted
                                font.family: sheet.t.font; font.pixelSize: Theme.fs(15)
                                MouseArea { anchors.fill: parent; onClicked: sheet.copies = Math.min(99, sheet.copies + 1); Accessible.role: Accessible.Button; Accessible.name: qsTr("More copies") }
                            }
                            WheelHandler {
                                // Qt on Wayland reports every wheel as a touchpad's. One step per notch
                                // (120 of angleDelta, as Qt's spin boxes count): a touchpad sends many small events
                                acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
                                property real notches: 0
                                onWheel: (ev) => {
                                    notches += ev.angleDelta.y !== 0 ? ev.angleDelta.y : ev.pixelDelta.y * 2.4
                                    while (Math.abs(notches) >= 120) {
                                        const s = notches > 0 ? 1 : -1
                                        notches -= s * 120
                                        sheet.copies = Math.max(1, Math.min(99, sheet.copies + s))
                                    }
                                }
                            }
                        }
                    }
                }

                // ---- both sides; pages on a sheet; ink ----
                Column {
                    visible: !sheet.toPdf && !(sheet.noPrinters && sheet.canSavePdf)
                    width: parent.width
                    spacing: 6
                    PrintCaption { text: qsTr("Both sides of the paper") }
                    Row {
                        width: parent.width
                        spacing: 6
                        Repeater {
                            model: [{ id: "one", t: qsTr("One side"), d: "M20 6h16v28H20z M23 12h10 M23 16h10 M23 20h7" },
                                    { id: "book", t: qsTr("Book"), d: "M8 8h17v25H8z M31 8h17v25H31z M16.5 6c2-4 21-4 23 0 M37 3.5l2.5 2.5-3 1.5" },
                                    { id: "notepad", t: qsTr("Notepad"), d: "M18 2h20v17H18z M18 21h20v17H18z M42 8c5 3 5 21 0 24 M40 29l2 3 3-1.5" }]
                            delegate: PrintTile {
                                required property var modelData
                                width: (parent.width - 12) / 3; height: 70
                                label: modelData.t; d: modelData.d
                                on: sheet.sides === modelData.id
                                enabled: modelData.id === "one" || sheet.canDuplex
                                onClicked: sheet.sides = modelData.id
                            }
                        }
                    }
                    Text {
                        visible: !sheet.canDuplex
                        text: qsTr("This printer prints on one side only")
                        color: sheet.c.muted
                        font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
                    }
                }
                Row {
                    visible: !sheet.toPdf && !(sheet.noPrinters && sheet.canSavePdf)
                    width: parent.width
                    spacing: 12
                    Column {
                        visible: sheet.showLayout
                        width: (parent.width - 12) * 0.6
                        spacing: 6
                        PrintCaption { text: qsTr("Pages on a sheet") }
                        Row {
                            width: parent.width
                            spacing: 6
                            Repeater {
                                model: [{ n: 1, d: "M19 4h18v32H19z" }, { n: 2, d: "M6 9h44v22H6z M28 9v22" }, { n: 4, d: "M15 3h26v34H15z M28 3v34 M15 20h26" }]
                                delegate: PrintTile {
                                    required property var modelData
                                    width: (parent.width - 12) / 3; height: 64
                                    label: qsTr("%1 per sheet").arg(modelData.n)
                                    d: modelData.d; drawn: Qt.size(44, 32); lineWidth: 2; fontSize: 10
                                    on: sheet.numberUp === modelData.n
                                    enabled: sheet.upChoices.indexOf(modelData.n) >= 0
                                    onClicked: sheet.numberUp = modelData.n
                                }
                            }
                        }
                    }
                    Column {
                        width: sheet.showLayout ? (parent.width - 12) * 0.4 : parent.width
                        spacing: 6
                        PrintCaption { text: qsTr("Ink") }
                        Row {
                            width: parent.width
                            spacing: 6
                            PrintTile {
                                width: (parent.width - 6) / 2; height: 64
                                label: qsTr("Colour"); fontSize: 10.5
                                swatchGradient: sheet.mono ? null : ["#EF4444", "#F59E0B", "#22C55E", "#06B6D4", "#6366F1", "#EC4899"]
                                swatch: "#000000"
                                on: sheet.colour
                                enabled: sheet.canColour
                                onClicked: sheet.colour = true
                            }
                            PrintTile {
                                width: (parent.width - 6) / 2; height: 64
                                label: qsTr("Grey"); fontSize: 10.5
                                swatch: sheet.mono ? "#FFFFFF" : "#9CA3AF"
                                on: !sheet.colour
                                onClicked: sheet.colour = false
                            }
                        }
                    }
                }

                // ---- the app's own (Pictures: how pictures sit on the page) ----
                Loader {
                    width: parent.width
                    active: sheet.extra !== null
                    visible: active
                    sourceComponent: sheet.extra
                }

                // ---- paper and its turn (the turn under the paper when the papers are many) ----
                Flow {
                    width: parent.width
                    spacing: 8
                    Column {
                        width: Math.max(paperSeg.implicitWidth, parent.width - 2 * (40 + 8))
                        spacing: 6
                        PrintCaption { text: qsTr("Paper") }
                        Segmented {
                            id: paperSeg
                            itemHeight: 24
                            fontSize: 11.5
                            options: {
                                let list = sheet.papers
                                if (sheet.caps.media && sheet.caps.media.length && !sheet.toPdf) list = list.filter((p) => sheet.caps.media.indexOf(p) >= 0 || p === sheet.paper)
                                return list.map((p) => ({ value: p, label: sheet.paperWords(p) }))
                            }
                            current: sheet.paper
                            onPicked: (v) => sheet.paper = v
                        }
                    }
                    PrintTile {
                        y: 0
                        width: 40; height: 32
                        label: ""; showLabel: false
                        Accessible.name: qsTr("Upright")
                        d: "M8 3h8v18H8z"; box: Qt.size(24, 24); drawn: Qt.size(20, 20); lineWidth: 2
                        on: !sheet.landscape
                        onClicked: sheet.landscape = false
                    }
                    PrintTile {
                        width: 40; height: 32
                        label: ""; showLabel: false
                        Accessible.name: qsTr("Sideways")
                        d: "M3 8h18v8H3z"; box: Qt.size(24, 24); drawn: Qt.size(20, 20); lineWidth: 2
                        on: sheet.landscape
                        onClicked: sheet.landscape = true
                    }
                }
            }

            // ---- Save as PDF: a name and a folder ----
            Column {
                id: saveStep
                x: 16; y: 16
                width: flick.width - 32
                spacing: 12
                visible: sheet.saving
                Text {
                    text: qsTr("Save as PDF")
                    color: sheet.c.text
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold
                }
                PrintCaption { text: qsTr("Name") }
                Field {
                    id: nameField
                    width: parent.width; height: 30
                    name: qsTr("File name")
                    onAccepted: mainButton.clicked()
                }
                PrintCaption { text: qsTr("Folder") }
                Grid {
                    columns: 2
                    spacing: 6
                    Repeater {
                        model: PrintService.saveFolders()
                        delegate: PrintTile {
                            required property var modelData
                            width: (saveStep.width - 6) / 2; height: 52
                            label: modelData.label
                            d: "M4 12h16l4 4h28v20H4z"; drawn: Qt.size(34, 24)
                            on: sheet.saveFolder === modelData.path
                            onClicked: sheet.saveFolder = modelData.path
                        }
                    }
                }
                Text {
                    width: parent.width
                    wrapMode: Text.Wrap
                    visible: sheet.pages !== "all" && sheet.chosen.length > 0
                    text: qsTr("Only the pages you chose: %1").arg(sheet.chosen.length > 6 ? sheet.plural(sheet.chosen.length, qsTr("%1 page"), qsTr("%1 pages"))
                                                                                         : sheet.chosen.map((p) => p + 1).join(", "))
                    color: sheet.c.muted
                    font.family: sheet.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
        }
        ScrollBar { flickable: flick; anchors.right: flick.right; anchors.top: flick.top; anchors.bottom: flick.bottom }

        // ---- what happens, and the buttons ----
        Row {
            id: footRow
            x: 16; y: parent.height - height - 14
            width: parent.width - 32
            spacing: 8
            Text {
                width: parent.width - buttons.width - 8
                anchors.verticalCenter: parent.verticalCenter
                wrapMode: Text.Wrap
                maximumLineCount: 4
                elide: Text.ElideRight
                lineHeight: 1.15
                text: sheet.error !== "" ? sheet.error
                    : sheet.sending ? (sheet.toPdf ? qsTr("Saving…") : qsTr("Sending the pages to %1…").arg(sheet.printerEntry ? sheet.printerEntry.label : qsTr("the printer")))
                    : sheet.making ? qsTr("Making the pages…")
                    : sheet.saving ? qsTr("Saved on this computer; nothing leaves it")
                    : sheet.mode === "settings" ? qsTr("%1 sends its pages after this").arg(sheet.appName || qsTr("The app"))
                    : sheet.noPrinters ? qsTr("Save as PDF, or add a printer first")
                    : sheet.toPdf ? qsTr("A PDF of these pages, on this computer")
                    : qsTr("Printed on this computer’s own printing (CUPS): the pages go to the printer and nowhere else")
                color: sheet.error !== "" ? sheet.c.bad : sheet.c.muted
                font.family: sheet.t.font; font.pixelSize: Theme.fs(11)
            }
            Row {
                id: buttons
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                PushButton {
                    text: sheet.saving ? qsTr("Back") : qsTr("Cancel")
                    fontSize: 12.5
                    onClicked: sheet.saving ? (sheet.saving = false) : sheet.cancel()
                }
                PushButton {
                    id: mainButton
                    primary: true
                    fontSize: 12.5
                    text: sheet.saving ? qsTr("Save") : sheet.toPdf ? qsTr("Save as PDF…") : (sheet.acceptLabel !== "" ? sheet.acceptLabel : qsTr("Print"))
                    enabled: !sheet.sending && !sheet.waitingFinal && sheet.printer !== ""
                             && (sheet.mode === "settings" || (sheet.document !== "" && !sheet.making && pv.status === "ok" && sheet.chosen.length > 0))
                             && (!sheet.saving || (sheet.saveFolder !== "" && nameField.text.trim() !== ""))
                    onClicked: if (enabled) sheet.go()
                }
            }
        }
    }

    // ---- doing it ----
    function go() {
        error = ""
        if (toPdf && !saving) {
            saving = true
            const folders = PrintService.saveFolders()
            if (saveFolder === "" && folders.length) saveFolder = folders[0].path
            nameField.text = PrintService.safeName(title !== "" ? title.replace(/\.[A-Za-z0-9]{1,5}$/, "") : qsTr("Printed"))
            Qt.callLater(() => { nameField.input.forceActiveFocus(); nameField.input.selectAll() })
            return
        }
        if (mode === "settings") {
            // The app makes its pages after this: hand back the choices (the print portal keeps them)
            finished({ settings: true, options: options(), printerLabel: printerEntry ? printerEntry.label : printer,
                       margins: caps.margins || ({}), save: toPdf ? { folder: saveFolder, name: nameField.text } : null })
            return
        }
        if (saving) {
            sending = true
            // An app that makes a fuller document to print (Pictures: whole pictures) saves that one
            if (finalDiffers) {
                waitingFinal = true
                savingFinal = true
                wantDocument(options(), true)
                return
            }
            token = PrintService.savePdf(document, options(), saveFolder, nameField.text)
            return
        }
        if (finalDiffers) {
            waitingFinal = true
            sending = true
            wantDocument(options(), true)
            return
        }
        submit(document)
    }
    function submit(path) {
        sending = true
        token = PrintService.submit(path, options(), title)
    }
    function addPrinter() {
        const why = PrintService.openPrinterSettings()
        if (why !== "") error = why
    }
    function openPrinterMenu(anchor) {
        const p = anchor.mapToItem(menu, 0, anchor.height + 4)
        const list = PrintService.printers.map((pr, i) => ({ id: "p:" + i, label: pr.label + (pr.ready ? "" : " · " + pr.stateWords), checked: pr.name === sheet.printer }))
        if (canSavePdf) {
            if (list.length) list.push({ separator: true })
            list.push({ id: "pdf", label: qsTr("Save as PDF"), checked: sheet.toPdf })
        }
        list.push({ separator: true })
        list.push({ id: "add", label: qsTr("Add a printer…") })
        menu.menuWidth = 260
        menu.openAt(Math.max(0, p.x + anchor.width - 260), p.y, list, false)
    }
    ContextMenu {
        id: menu
        onChosen: (id) => {
            if (id === "pdf") sheet.printer = "pdf"
            else if (id === "add") sheet.addPrinter()
            else if (id.startsWith("p:")) {
                const p = PrintService.printers[parseInt(id.slice(2))]
                if (p) sheet.printer = p.name
            }
        }
    }
}
