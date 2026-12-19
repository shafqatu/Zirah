import QtQuick
import Ferrix.Ui
import Ferrix.Reader
import "Icons.js" as Icons

// The middle of the scan view (the board "Ferrix Reader: scanning"):
//   glass  — the scanner's quick look at the glass, with the page or the
//            separate items it found outlined, and Scan;
//   feeder — pages coming through the feeder, one side or both;
//   table  — every page so far, big: drag to change the order, turn, scan
//            again or delete;
//   into   — where the pages go in the PDF that's open.
Item {
    id: stage
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var scan: win.scan
    readonly property bool busy: Scanner.state !== "" || ScanSession.busy !== ""
    readonly property bool fixingPhone: { ScanSession.count; return scan.picked >= 0 && ScanSession.phoneInfo(scan.picked).photo !== undefined }
    readonly property color desk: c.mono ? "#FFFFFF" : Qt.rgba(0.06, 0.09, 0.16, t.style === "glass" ? 0.25 : 0.035)

    // ---- the scanner, and what it's doing --------------------------------------------------
    Rectangle {
        id: head
        width: parent.width
        height: 42
        color: "transparent"
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: stage.c.divider }
        Dropdown {
            id: scannerPick
            x: 12
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(320, parent.width - statusText.width - 40)
            options: Scanner.scanners.map((s) => ({ value: s.device, label: s.label }))
            current: Scanner.device
            text: Scanner.device === "" ? (Scanner.state === "listing" ? qsTr("Looking for scanners…") : (stage.scan.source === "phone" ? qsTr("Phone") : qsTr("No scanner found")))
                                        : Scanner.deviceName + " · " + stage.stateWord()
            menu: stage.win.menuControl
            enabled: !stage.busy && Scanner.scanners.length > 0
            onPicked: (v) => { Scanner.choose(v); stage.scan.lookedAt = false }
        }
        Text {
            id: statusText
            anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            text: stage.rightWord()
            color: stage.c.muted; font.family: stage.t.font; font.pixelSize: Theme.fs(12)
        }
    }
    function stateWord() {
        if (Scanner.trouble) return qsTr("not answering")
        switch (Scanner.state) {
        case "opening": return qsTr("getting ready")
        case "previewing": return qsTr("taking a quick look")
        case "scanning": return qsTr("scanning")
        case "finishing": return qsTr("straightening")
        default: return qsTr("ready")
        }
    }
    function rightWord() {
        if (ScanSession.busy !== "") return ScanSession.progressText
        if (scan.stage === "table") return (ScanSession.count === 1 ? qsTr("1 page so far") : qsTr("%1 pages so far").arg(ScanSession.count))
        if (scan.stage === "into" && win.pane && win.pane.isPdf) return qsTr("“%1” is open").arg(win.pane.title)
        if (Scanner.state === "scanning") return Scanner.page > 0 ? qsTr("Page %1").arg(Scanner.page) : ""
        if (Scanner.items.length > 1 && scan.separate) return qsTr("Quick look: %1 things found").arg(Scanner.items.length)
        return Scanner.preview !== "" ? qsTr("Quick look done") : ""
    }

    // ---- glass ---------------------------------------------------------------------------------
    Rectangle {
        id: glassView
        visible: stage.scan.stage === "glass"
        anchors.top: head.bottom; anchors.bottom: foot.top
        width: parent.width
        color: stage.desk
        readonly property real ratio: Scanner.options.width && Scanner.options.height ? Scanner.options.width / Scanner.options.height : 0.727
        Rectangle {
            id: glass
            readonly property real maxW: parent.width - side.width - 56
            readonly property real maxH: parent.height - 32
            width: Math.min(maxW, maxH * glassView.ratio)
            height: width / glassView.ratio
            x: Math.max(16, (parent.width - side.width - 16 - width) / 2)
            anchors.verticalCenter: parent.verticalCenter
            radius: stage.c.mono ? 0 : 8
            gradient: Gradient {
                GradientStop { position: 0; color: stage.c.mono ? "#000000" : "#2B3443" }
                GradientStop { position: 1; color: stage.c.mono ? "#000000" : "#141A22" }
            }
            border.width: 1
            border.color: stage.c.mono ? "#000000" : Qt.rgba(0, 0, 0, 0.55)
            clip: true
            Image {
                id: look
                anchors.fill: parent
                source: Scanner.preview
                fillMode: Image.Stretch
                asynchronous: true
                cache: false
            }
            // What the quick look found: the page, or each separate item
            Repeater {
                model: stage.scan.separate ? Scanner.items : (Scanner.paper.corners && stage.scan.paper === "find" ? [Scanner.paper] : [])
                Item {
                    required property var modelData
                    required property int index
                    anchors.fill: parent
                    Canvas {
                        anchors.fill: parent
                        onPaint: {
                            const g = getContext("2d")
                            g.reset()
                            const k = modelData.corners
                            if (!k || k.length < 4) return
                            g.strokeStyle = stage.c.mono ? "#FFFFFF" : "#60A5FA"
                            g.lineWidth = 2
                            if (stage.c.mono) g.setLineDash([6, 4])
                            g.beginPath()
                            g.moveTo(k[0].x * width, k[0].y * height)
                            for (let i = 1; i < 4; ++i) g.lineTo(k[i].x * width, k[i].y * height)
                            g.closePath()
                            g.stroke()
                        }
                        Component.onCompleted: requestPaint()
                        onWidthChanged: requestPaint()
                    }
                    Rectangle {
                        visible: stage.scan.separate
                        x: modelData.corners[0].x * parent.width - 11; y: modelData.corners[0].y * parent.height - 11
                        width: 22; height: 22; radius: 11
                        color: stage.c.mono ? "#FFFFFF" : stage.c.accent
                        border.width: 2; border.color: stage.c.mono ? "#000000" : "#FFFFFF"
                        Text { anchors.centerIn: parent; text: index + 1; color: stage.c.mono ? "#000000" : "#FFFFFF"; font.pixelSize: 12; font.weight: Font.Bold }
                    }
                }
            }
            Text {
                visible: Scanner.preview === ""
                anchors.centerIn: parent
                width: parent.width - 40
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                text: Scanner.state === "previewing" ? qsTr("Taking a quick look at the glass…")
                    : Scanner.device === "" ? qsTr("No scanner yet. Turn it on, or pick Phone to scan with a phone.")
                    : qsTr("Put a page face down on the glass, against the corner.")
                color: "#E2E8F0"; font.family: stage.t.font; font.pixelSize: Theme.fs(13)
            }
        }
        Column {
            id: side
            anchors.right: parent.right; anchors.rightMargin: 16
            anchors.verticalCenter: parent.verticalCenter
            width: 160
            spacing: 10
            Card {
                width: parent.width
                padding: 12
                visible: Scanner.preview !== ""
                Column {
                    id: foundCol
                    width: parent.width
                    spacing: 6
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: stage.scan.separate ? (Scanner.items.length > 0 ? (Scanner.items.length === 1 ? qsTr("Found 1 thing") : qsTr("Found %1 things").arg(Scanner.items.length)) : qsTr("Nothing separate found"))
                            : (Scanner.paper.corners ? qsTr("Found the page") : qsTr("The whole glass"))
                        color: stage.c.ok; font.family: stage.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    Text {
                        width: parent.width
                        wrapMode: Text.Wrap
                        text: stage.scan.separate ? qsTr("Each one is cropped and turned straight by itself.")
                            : (Scanner.paper.corners ? qsTr("%1 × %2 mm, turned %3° straight. The scan crops to it.")
                                                         .arg(Math.round(Scanner.paper.w)).arg(Math.round(Scanner.paper.h)).arg(Math.abs(Scanner.paper.degrees).toFixed(1))
                                                     : qsTr("The page can’t be told apart from the lid, so the whole glass is scanned and straightened."))
                        color: stage.c.muted; font.family: stage.t.font; font.pixelSize: Theme.fs(12)
                    }
                }
            }
            PushButton { width: parent.width; text: qsTr("Look again"); enabled: !stage.busy && Scanner.device !== ""; onClicked: Scanner.runPreview() }
            PushButton {
                width: parent.width
                text: stage.scan.paper === "glass" ? qsTr("Find the page") : qsTr("The whole glass")
                enabled: !stage.scan.separate
                onClicked: stage.scan.paper = stage.scan.paper === "glass" ? "find" : "glass"
            }
        }
    }

    // ---- feeder --------------------------------------------------------------------------------
    Rectangle {
        visible: stage.scan.stage === "feeder"
        anchors.top: head.bottom; anchors.bottom: foot.top
        width: parent.width
        color: stage.desk
        Rectangle {
            id: feedHero
            x: 22; y: 22
            width: parent.width - 44
            height: 74
            radius: stage.c.radius
            color: stage.c.card
            border.width: 1
            border.color: stage.c.cardBorder
            Text {
                x: 16; y: 14
                text: Scanner.state === "scanning" ? (stage.scan.source === "both" ? qsTr("Scanning both sides") : qsTr("Scanning from the feeder"))
                                                   : qsTr("Put the pages in the feeder, face up")
                color: stage.c.text; font.family: stage.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
            }
            Text {
                anchors.right: parent.right; anchors.rightMargin: 16; y: 18
                text: Scanner.state === "scanning" && Scanner.page > 0 ? qsTr("Page %1").arg(Scanner.page)
                    : Scanner.blanksLeftOut > 0 ? (Scanner.blanksLeftOut === 1 ? qsTr("1 blank back left out") : qsTr("%1 blank backs left out").arg(Scanner.blanksLeftOut)) : ""
                color: stage.c.muted; font.family: stage.t.font; font.pixelSize: Theme.fs(12)
            }
            Rectangle {
                x: 16; y: 48
                width: parent.width - 32; height: 8; radius: 4
                color: stage.c.tOff
                Rectangle {
                    width: parent.width * (Scanner.state === "scanning" ? Math.max(0.03, Scanner.progress) : 0)
                    height: parent.height; radius: 4
                    color: stage.c.accent
                }
            }
        }
        GridView {
            anchors.top: feedHero.bottom; anchors.topMargin: 18
            anchors.bottom: parent.bottom
            x: 22; width: parent.width - 44
            cellWidth: 100; cellHeight: 150
            clip: true
            model: ScanSession
            delegate: Item {
                required property string url
                required property int number
                width: 100; height: 150
                Image {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 84; height: 118
                    source: url
                    fillMode: Image.PreserveAspectFit
                    asynchronous: true
                }
                Text {
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 8
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Page %1").arg(number)
                    color: stage.c.muted; font.family: stage.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
    }

    // ---- every page, to put in order ------------------------------------------------------------
    Rectangle {
        visible: stage.scan.stage === "table"
        anchors.top: head.bottom; anchors.bottom: foot.top
        width: parent.width
        color: stage.desk
        Text {
            id: tableHint
            x: 22; y: 14
            text: ScanSession.count === 0 ? qsTr("No pages yet: scan some first.") : qsTr("Drag a page to change the order. Point at a page for its buttons.")
            color: stage.c.muted; font.family: stage.t.font; font.pixelSize: Theme.fs(12)
        }
        GridView {
            id: table
            anchors.top: tableHint.bottom; anchors.topMargin: 12
            anchors.bottom: parent.bottom
            x: 16; width: parent.width - 32
            cellWidth: Math.floor(width / Math.max(1, Math.floor(width / 136)))
            cellHeight: 196
            clip: true
            model: ScanSession
            property int dragFrom: -1
            property int dropAt: -1
            delegate: Item {
                id: tcell
                required property int index
                required property string url
                required property string source
                required property int number
                width: table.cellWidth; height: table.cellHeight
                opacity: table.dragFrom === index ? 0.35 : 1
                Rectangle {
                    id: tpage
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 6
                    width: 112; height: 154
                    color: "#FFFFFF"
                    border.width: stage.scan.picked === tcell.index ? 2 : 1
                    border.color: stage.scan.picked === tcell.index ? stage.c.accent : (stage.c.mono ? "#000000" : Qt.rgba(0.06, 0.09, 0.16, 0.12))
                    Image { anchors.fill: parent; anchors.margins: 2; source: tcell.url; fillMode: Image.PreserveAspectFit; asynchronous: true }
                    Rectangle {
                        visible: hover.containsMouse && table.dragFrom < 0
                        anchors.bottom: parent.bottom; anchors.bottomMargin: 6
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: tools.width + 10; height: 30; radius: 6
                        color: stage.c.mono ? "#FFFFFF" : Qt.rgba(0.06, 0.09, 0.16, 0.85)
                        border.width: stage.c.mono ? 1 : 0
                        Row {
                            id: tools
                            property bool upright: true      // (left is left, in every language)
                            anchors.centerIn: parent
                            spacing: 4
                            Repeater {
                                model: [{ d: Icons.rotateLeft, tip: qsTr("Turn left"), go: () => ScanSession.turn(tcell.index, -90) },
                                        { d: Icons.rotate, tip: qsTr("Turn right"), go: () => ScanSession.turn(tcell.index, 90) },
                                        { d: Icons.refresh, tip: qsTr("Scan again"), go: () => stage.win.scanAgain(tcell.index) },
                                        { d: Icons.trash, tip: qsTr("Delete"), go: () => ScanSession.remove(tcell.index) }]
                                Item {
                                    required property var modelData
                                    width: 24; height: 24
                                    PathIcon { anchors.centerIn: parent; size: 15; lineWidth: 2; path: modelData.d; color: stage.c.mono ? "#000000" : "#FFFFFF" }
                                    MouseArea { anchors.fill: parent; onClicked: modelData.go(); Accessible.role: Accessible.Button; Accessible.name: modelData.tip }
                                }
                            }
                        }
                    }
                }
                Text {
                    anchors.top: tpage.bottom; anchors.topMargin: 6
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: tcell.number
                    color: stage.c.text; font.family: stage.t.font; font.pixelSize: Theme.fs(12)
                }
                MouseArea {
                    id: hover
                    anchors.fill: tpage
                    hoverEnabled: true
                    z: -1
                    property point down
                    onPressed: (m) => { down = Qt.point(m.x, m.y); stage.scan.picked = tcell.index }
                    onPositionChanged: (m) => {
                        if (!pressed) return
                        if (table.dragFrom < 0 && Math.hypot(m.x - down.x, m.y - down.y) > 8) table.dragFrom = tcell.index
                        if (table.dragFrom >= 0) {
                            const p = mapToItem(table.contentItem, m.x, m.y)
                            const at = table.indexAt(p.x, p.y)
                            table.dropAt = at < 0 ? ScanSession.count : (p.x - Math.floor(p.x / table.cellWidth) * table.cellWidth > table.cellWidth / 2 ? at + 1 : at)
                        }
                    }
                    onReleased: {
                        if (table.dragFrom >= 0 && table.dropAt >= 0) ScanSession.move(table.dragFrom, table.dropAt)
                        table.dragFrom = -1; table.dropAt = -1
                    }
                }
            }
            // Where a dragged page goes
            Rectangle {
                visible: table.dragFrom >= 0 && table.dropAt >= 0
                readonly property int cols: Math.max(1, Math.floor(table.width / table.cellWidth))
                x: (table.dropAt % cols) * table.cellWidth + (table.dropAt % cols === 0 ? 2 : -2)
                y: Math.floor(table.dropAt / cols) * table.cellHeight + 6 - table.contentY
                width: 4; height: 154; radius: 2
                color: stage.c.accent
            }
        }
    }

    // ---- into the open PDF ---------------------------------------------------------------------
    Rectangle {
        visible: stage.scan.stage === "into"
        anchors.top: head.bottom; anchors.bottom: foot.top
        width: parent.width
        color: stage.desk
        readonly property var doc: stage.win.pane && stage.win.pane.isPdf ? stage.win.pane.doc : null
        Text {
            id: intoHead
            x: 22; y: 16
            text: parent.doc ? qsTr("%1 · %2, and %3 from the scanner").arg(stage.win.pane.title).arg(stage.win.pagesText(parent.doc.pageCount)).arg(ScanSession.count) : ""
            color: stage.c.text; font.family: stage.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        GridView {
            id: intoGrid
            anchors.top: intoHead.bottom; anchors.topMargin: 14
            anchors.bottom: parent.bottom
            x: 16; width: parent.width - 32
            cellWidth: 112; cellHeight: 168
            clip: true
            readonly property var docRef: parent.doc
            // The document's pages with the scanned ones where they will go
            model: {
                if (!docRef) return []
                const n = docRef.pageCount, k = ScanSession.count, out = []
                const at = stage.scan.insertAt()
                const instead = stage.scan.where === "instead"
                for (let i = 0; i < n; ++i) {
                    if (i === at) for (let j = 0; j < k; ++j) out.push({ fresh: true, page: j })
                    if (instead && i >= at && i < at + 1) continue
                    out.push({ fresh: false, page: i })
                }
                if (at >= n) for (let j = 0; j < k; ++j) out.push({ fresh: true, page: j })
                return out
            }
            delegate: Item {
                required property var modelData
                required property int index
                width: 112; height: 168
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 4
                    width: 92; height: 126
                    color: "#FFFFFF"
                    border.width: modelData.fresh ? 2 : 1
                    border.color: modelData.fresh ? stage.c.accent : (stage.c.mono ? "#000000" : Qt.rgba(0.06, 0.09, 0.16, 0.12))
                    Image {
                        anchors.fill: parent; anchors.margins: 2
                        fillMode: Image.PreserveAspectFit
                        asynchronous: true
                        source: modelData.fresh ? ScanSession.thumbUrl(modelData.page)
                                                : "image://page/" + intoGrid.docRef.docId + "/" + modelData.page + "/" + intoGrid.docRef.pageRevision(modelData.page) + "/160"
                    }
                    Rectangle {
                        visible: modelData.fresh
                        anchors.right: parent.right; anchors.top: parent.top; anchors.margins: 4
                        width: newText.implicitWidth + 10; height: 16; radius: 8
                        color: stage.c.accent
                        Text { id: newText; anchors.centerIn: parent; text: qsTr("New"); color: "#FFFFFF"; font.pixelSize: 11; font.weight: Font.Bold }
                    }
                }
                Text {
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 14
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: index + 1
                    color: modelData.fresh ? stage.c.accent : stage.c.text
                    font.family: stage.t.font; font.pixelSize: Theme.fs(11); font.weight: modelData.fresh ? Font.Bold : Font.Normal
                }
            }
        }
    }

    // ---- a phone ------------------------------------------------------------------------------
    Rectangle {
        visible: stage.scan.stage === "phone"
        anchors.top: head.bottom; anchors.bottom: foot.top
        width: parent.width
        color: stage.desk
        Loader {
            anchors.fill: parent
            active: stage.scan.stage === "phone"
            sourceComponent: ScanPhone { win: stage.win }
        }
    }

    // ---- what happens next -------------------------------------------------------------------
    Rectangle {
        id: foot
        anchors.bottom: parent.bottom
        width: parent.width
        height: 56
        color: "transparent"
        Rectangle { width: parent.width; height: 1; color: stage.c.divider }
        Text {
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - buttons.width - 40
            elide: Text.ElideRight
            text: stage.footWord()
            color: stage.c.muted; font.family: stage.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            id: buttons
            anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton {
                visible: stage.scan.stage === "glass" || stage.scan.stage === "feeder"
                text: Scanner.state === "scanning" ? qsTr("Stop") : qsTr("Done, %1").arg(stage.win.pagesText(ScanSession.count))
                enabled: Scanner.state === "scanning" || ScanSession.count > 0
                onClicked: Scanner.state === "scanning" ? Scanner.cancel() : (stage.scan.stage = "table")
            }
            PushButton {
                visible: stage.scan.stage === "glass" || stage.scan.stage === "feeder"
                primary: true
                text: Scanner.state === "scanning" ? qsTr("Scanning…")
                    : stage.scan.rescanRow >= 0 ? qsTr("Scan page %1 again").arg(stage.scan.rescanRow + 1)
                    : stage.scan.separate && Scanner.items.length > 1 ? qsTr("Scan the %1 things").arg(Scanner.items.length) : qsTr("Scan")
                enabled: !stage.busy && Scanner.device !== ""
                onClicked: stage.win.startScan()
            }
            PushButton {
                visible: stage.scan.stage === "phone" && stage.fixingPhone
                text: qsTr("Ask the phone again")
                enabled: stage.win.phone.state === "open"
                onClicked: {
                    const info = ScanSession.phoneInfo(stage.scan.picked)
                    stage.win.phone.askAgain(info.n, qsTr("Page %1").arg(stage.scan.picked + 1))
                    stage.win.note(qsTr("Asked the phone to take page %1 again").arg(stage.scan.picked + 1))
                }
            }
            PushButton {
                visible: stage.scan.stage === "phone"
                primary: stage.fixingPhone
                text: stage.fixingPhone ? qsTr("Keep") : qsTr("Done, %1").arg(stage.win.pagesText(ScanSession.count))
                enabled: stage.fixingPhone || ScanSession.count > 0
                onClicked: stage.fixingPhone ? (stage.scan.picked = -1) : (stage.scan.stage = "table")
            }
            PushButton {
                visible: stage.scan.stage === "table"
                text: qsTr("Scan more")
                enabled: !stage.busy
                onClicked: stage.scan.stage = stage.scan.source === "glass" ? "glass" : "feeder"
            }
            PushButton {
                visible: stage.scan.stage === "table" || stage.scan.stage === "into"
                text: stage.scan.stage === "into" ? qsTr("Back to the pages") : qsTr("Cancel")
                onClicked: stage.scan.stage === "into" ? (stage.scan.stage = "table") : stage.win.leaveScan()
            }
            PushButton {
                visible: stage.scan.stage === "table" || stage.scan.stage === "into"
                primary: true
                text: ScanSession.busy !== "" ? qsTr("Making the PDF…")
                    : stage.scan.dest === "into" ? (stage.scan.stage === "into" ? qsTr("Put them in") : qsTr("Next")) : qsTr("Save %1").arg(stage.win.pagesText(ScanSession.count))
                enabled: ScanSession.count > 0 && ScanSession.busy === ""
                onClicked: {
                    if (stage.scan.dest === "into" && stage.scan.stage !== "into") { stage.scan.stage = "into"; return }
                    stage.win.finishScan()
                }
            }
        }
    }
    function footWord() {
        if (ScanSession.busy !== "") return ScanSession.progressText
        if (Scanner.error !== "") return Scanner.error
        if (scan.stage === "feeder" && Scanner.state === "scanning") return qsTr("Every page that came through is kept, even if you stop.")
        if (scan.stage === "into") return qsTr("Until you save, one Undo takes them all out again.")
        if (scan.stage === "phone") return ScanSession.working > 0 ? qsTr("Finding the page’s edges, turning it straight, cleaning it up…") : fixingPhone ? qsTr("Page %1 · from the phone").arg(scan.picked + 1) : qsTr("Pages keep coming in until you press Done")
        if (scan.stage === "table") return ScanSession.count > 0 ? stage.win.pagesText(ScanSession.count) : ""
        const kinds = { colour: qsTr("Colour"), grey: qsTr("Grey"), bw: qsTr("Black & white") }
        return qsTr("Page %1 · %2 · %3 dpi").arg(ScanSession.count + 1).arg(kinds[scan.colours]).arg(scan.dpi)
    }
}
