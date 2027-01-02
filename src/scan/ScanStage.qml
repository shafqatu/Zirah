import QtQuick
import Zirah.Ui
import Zirah.Scan
import "Icons.js" as Icons

// The middle of Zirah Scan (the board "Zirah Scan"):
//   glass  — the scanner's quick look at the glass, with the page it found
//            and corners to drag (ScanGlass);
//   feeder — pages coming through the feeder, one side or both;
//   table  — every page so far, big: drag to change the order, turn, scan
//            again or delete;
//   phone  — the code a phone opens, and its pages as they come;
//   saved  — what was saved, and where (ScanSaved).
// Above them the scanner and what it's doing; for Zirah Reader, which PDF the
// pages go back into.
Item {
    id: stage
    required property var win
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var scan: win.scan
    readonly property bool busy: Scanner.state !== "" || ScanSession.busy !== ""
    // (a value read with the count's own change, so the line is compiled to follow it)
    readonly property bool fixingPhone: ScanSession.working >= 0 && ScanSession.count > scan.picked && scan.picked >= 0 && ScanSession.phoneInfo(scan.picked).photo !== undefined
    readonly property color desk: c.mono ? "#FFFFFF" : Qt.rgba(0.06, 0.09, 0.16, t.style === "glass" && t.dark ? 0.25 : 0.035)

    // ---- for Zirah Reader ------------------------------------------------------------------------
    Rectangle {
        id: forBar
        visible: stage.win.readerMode
        width: parent.width
        height: visible ? 38 : 0
        color: stage.c.mono ? "#FFFFFF" : Qt.rgba(stage.c.accent.r, stage.c.accent.g, stage.c.accent.b, 0.09)
        radius: stage.t.panelRadius
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: parent.radius; color: parent.color }
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: stage.c.divider }
        Row {
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            FxIcon { size: 18; iconId: "reader"; anchors.verticalCenter: parent.verticalCenter }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("For “%1” in Zirah Reader").arg(stage.win.forReader.title || "")
                color: stage.c.text; font.family: stage.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                elide: Text.ElideMiddle
                width: Math.min(implicitWidth, forBar.width - forNote.implicitWidth - 70)
            }
            Text {
                id: forNote
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("· the pages go back into it")
                color: stage.c.muted; font.family: stage.t.font; font.pixelSize: Theme.fs(12)
            }
        }
    }

    // ---- the scanner, and what it's doing --------------------------------------------------
    Rectangle {
        id: head
        anchors.top: forBar.bottom
        width: parent.width
        height: 50
        color: "transparent"
        Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: stage.c.divider }
        Dropdown {
            id: scannerPick
            x: 14
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(300, parent.width - statusText.implicitWidth - 50)
            options: Scanner.scanners.map((s) => ({ value: s.device, label: s.label }))
            current: Scanner.device
            text: Scanner.device === "" ? (Scanner.state === "listing" ? qsTr("Looking for scanners…") : (stage.scan.source === "phone" ? qsTr("Phone") : qsTr("No scanner found")))
                                        : Scanner.deviceName + "  ●  " + stage.stateWord()
            menu: stage.win.menuControl
            enabled: !stage.busy && Scanner.scanners.length > 0
            onPicked: (v) => stage.win.run("device:" + v)
        }
        Text {
            id: statusText
            anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, parent.width - scannerPick.width - 44)
            elide: Text.ElideRight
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
    function settingsWord() {
        const src = scan.source === "both" ? qsTr("Both sides") + " · " : scan.source === "feeder" ? qsTr("Feeder") + " · " : ""
        return src + qsTr("%1 · %2 dpi").arg(win.coloursName(scan.colours)).arg(scan.dpi)
    }
    function rightWord() {
        if (ScanSession.busy !== "") return ScanSession.progressText
        if (scan.stage === "saved" && scan.saved) return qsTr("Saved at %1").arg(Qt.formatTime(scan.saved.at, Locale.ShortFormat))
        if (scan.stage === "table" || scan.stage === "feeder") return settingsWord()
        if (scan.stage === "phone") return qsTr("Glass and feeder wait while the phone sends")
        if (Scanner.state === "scanning") return Scanner.page > 0 ? qsTr("Page %1").arg(Scanner.page) : ""
        if (Scanner.items.length > 1 && scan.separate) return qsTr("Quick look: %1 things found").arg(Scanner.items.length)
        return Scanner.preview !== "" ? qsTr("Quick look done") : ""
    }

    // ---- glass ---------------------------------------------------------------------------------
    ScanGlass {
        win: stage.win
        visible: stage.scan.stage === "glass"
        anchors.top: head.bottom; anchors.bottom: foot.top
        width: parent.width
        color: stage.desk
    }

    // ---- feeder --------------------------------------------------------------------------------
    Rectangle {
        visible: stage.scan.stage === "feeder"
        anchors.top: head.bottom; anchors.bottom: foot.top
        width: parent.width
        color: stage.desk
        clip: true
        Rectangle {
            id: feedHero
            x: 22; y: 20
            width: parent.width - 44
            height: 70
            radius: stage.c.radius
            // Mono: the card's paper and a line in its ink (black on white, white on black in the dark look)
            color: stage.c.mono ? stage.c.card : Qt.rgba(stage.c.accent.r, stage.c.accent.g, stage.c.accent.b, 0.08)
            border.width: 1
            border.color: stage.c.mono ? stage.c.text : Qt.rgba(stage.c.accent.r, stage.c.accent.g, stage.c.accent.b, 0.3)
            IconTile { x: 15; anchors.verticalCenter: parent.verticalCenter; size: 40; path: stage.scan.source === "both" ? Icons.both : Icons.feeder; fg: "#7C3AED"; bg: "#EDE9FE" }
            // What it's doing, and the page or the blanks left out: cut short inside the card
            TextMetrics { id: feedWords; text: feedTitle.text; font: feedTitle.font }
            TextMetrics { id: feedCountWords; text: feedCount.text; font: feedCount.font }
            Row {
                x: 68; y: 14
                spacing: 10
                readonly property real room: feedHero.width - x - 16
                Text {
                    id: feedTitle
                    width: Math.max(0, Math.min(Math.ceil(feedWords.advanceWidth) + 1, parent.room - (feedCount.text !== "" ? Math.min(Math.ceil(feedCountWords.advanceWidth) + 11, parent.room * 0.35) : 0)))
                    elide: Text.ElideRight
                    text: Scanner.state === "scanning" ? (stage.scan.source === "both" ? qsTr("Scanning both sides") : qsTr("Scanning from the feeder"))
                        : ScanSession.count > 0 ? qsTr("The feeder is empty") : qsTr("Put the pages in the feeder, face up")
                    color: stage.c.text; font.family: stage.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                }
                Text {
                    id: feedCount
                    width: Math.max(0, Math.min(Math.ceil(feedCountWords.advanceWidth) + 1, parent.room - feedTitle.width - 10))
                    elide: Text.ElideRight
                    anchors.baseline: feedTitle.baseline
                    text: Scanner.state === "scanning" && Scanner.page > 0 ? qsTr("Page %1").arg(Scanner.page)
                        : Scanner.blanksLeftOut > 0 ? (Scanner.blanksLeftOut === 1 ? qsTr("1 blank back left out") : qsTr("%1 blank backs left out").arg(Scanner.blanksLeftOut)) : ""
                    color: stage.c.muted; font.family: stage.t.font; font.pixelSize: Theme.fs(12)
                }
            }
            Rectangle {
                x: 68; y: 46
                width: parent.width - 86; height: 7; radius: 4
                color: stage.c.tOff
                Rectangle {
                    width: parent.width * (Scanner.state === "scanning" ? Math.max(0.03, Scanner.progress) : ScanSession.count > 0 ? 1 : 0)
                    height: parent.height; radius: 4
                    color: stage.c.accent
                }
            }
        }
        GridView {
            id: feedGrid
            anchors.top: feedHero.bottom; anchors.topMargin: 18
            anchors.bottom: feedNote.top; anchors.bottomMargin: 10
            x: 22; width: parent.width - 44
            cellWidth: 100; cellHeight: 150
            clip: true
            model: ScanSession
            delegate: Item {
                required property string url
                required property int number
                width: 100; height: 150
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: 80; height: 112
                    color: "#FFFFFF"
                    border.width: 1; border.color: stage.c.mono ? "#000000" : Qt.rgba(0.06, 0.09, 0.16, 0.12)
                    Image { anchors.fill: parent; anchors.margins: 1; source: url; fillMode: Image.PreserveAspectFit; asynchronous: true }
                }
                Text {
                    anchors.bottom: parent.bottom; anchors.bottomMargin: 12
                    anchors.horizontalCenter: parent.horizontalCenter
                    text: qsTr("Page %1").arg(number)
                    color: stage.c.muted; font.family: stage.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
        Rectangle {
            id: feedNote
            anchors.bottom: parent.bottom; anchors.bottomMargin: 16
            x: 22; width: parent.width - 44
            height: noteRow.implicitHeight + 22
            radius: stage.c.radius
            color: "transparent"
            border.width: 1; border.color: stage.c.divider
            Row {
                id: noteRow
                x: 14; anchors.verticalCenter: parent.verticalCenter
                spacing: 10
                PathIcon { size: 15; lineWidth: Icons.stroke(size); path: Icons.pause; color: stage.c.muted; anchors.verticalCenter: parent.verticalCenter }
                Text {
                    width: feedNote.width - 54
                    wrapMode: Text.Wrap
                    text: qsTr("When the feeder runs empty, put more sheets in and press Go on, or save what came through.")
                    color: stage.c.muted; font.family: stage.t.font; font.pixelSize: Theme.fs(12)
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
            x: 22; y: 16
            text: ScanSession.count === 0 ? qsTr("No pages yet: scan some first.") : qsTr("Drag a page to change the order. Point at a page for its buttons.")
            color: stage.c.muted; font.family: stage.t.font; font.pixelSize: Theme.fs(12)
        }
        IconTile {
            visible: ScanSession.count === 0
            anchors.centerIn: parent
            size: 64; path: Icons.scan; fg: "#2563EB"; bg: "#DBEAFE"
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
                        visible: (hover.containsMouse || stage.scan.picked === tcell.index) && table.dragFrom < 0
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
                                        { d: Icons.scanAgain, tip: qsTr("Scan again"), go: () => stage.win.scanAgain(tcell.index) },
                                        { d: Icons.trash, tip: qsTr("Delete"), go: () => { ScanSession.remove(tcell.index); stage.scan.picked = -1 } }]
                                Item {
                                    id: tool
                                    required property var modelData
                                    width: 24; height: 24
                                    PathIcon { anchors.centerIn: parent; size: 15; lineWidth: Icons.stroke(size); path: modelData.d; color: stage.c.mono ? "#000000" : "#FFFFFF" }
                                    MouseArea { anchors.fill: parent; onClicked: modelData.go(); Accessible.role: Accessible.Button; Accessible.name: modelData.tip }
                                    // (a passive hover: the page's own keeps these tools shown)
                                    HoverHandler { id: toolHover }
                                    HoverTip { target: tool; hovered: toolHover.hovered; text: tool.modelData.tip }
                                }
                            }
                        }
                    }
                }
                Row {
                    anchors.top: tpage.bottom; anchors.topMargin: 6
                    anchors.horizontalCenter: parent.horizontalCenter
                    spacing: 5
                    Rectangle {
                        width: tnum.implicitWidth + 12; height: 16; radius: 8
                        color: stage.scan.picked === tcell.index ? stage.c.accent : "transparent"
                        Text {
                            id: tnum
                            anchors.centerIn: parent
                            text: tcell.number
                            color: stage.scan.picked === tcell.index ? "#FFFFFF" : stage.c.text
                            font.family: stage.t.font; font.pixelSize: Theme.fs(12)
                        }
                    }
                    PathIcon {
                        id: sourceMark
                        anchors.verticalCenter: parent.verticalCenter
                        size: 13; lineWidth: Icons.stroke(size)
                        path: tcell.source === "phone" ? Icons.phone : tcell.source === "glass" ? Icons.glass : Icons.feeder
                        color: stage.c.muted
                        Accessible.name: tcell.source === "phone" ? qsTr("From the phone") : tcell.source === "glass" ? qsTr("From the glass") : qsTr("From the feeder")
                        HoverHandler { id: sourceHover }
                        HoverTip { target: sourceMark; hovered: sourceHover.hovered; text: sourceMark.Accessible.name }
                    }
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

    // ---- saved ------------------------------------------------------------------------------
    Loader {
        anchors.top: head.bottom; anchors.bottom: parent.bottom
        width: parent.width
        active: stage.scan.stage === "saved" && stage.scan.saved !== null
        sourceComponent: ScanSaved { win: stage.win; color: stage.desk }
    }

    // ---- what happens next -------------------------------------------------------------------
    Rectangle {
        id: foot
        visible: stage.scan.stage !== "saved"
        anchors.bottom: parent.bottom
        width: parent.width
        height: visible ? 64 : 0
        color: "transparent"
        Rectangle { width: parent.width; height: 1; color: stage.c.divider }
        Text {
            x: 16
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width - buttons.width - 44
            wrapMode: Text.Wrap
            maximumLineCount: 2
            elide: Text.ElideRight
            text: stage.footWord()
            color: Scanner.error !== "" && ScanSession.busy === "" ? stage.t.danger : stage.c.muted
            font.family: stage.t.font; font.pixelSize: Theme.fs(12)
        }
        Row {
            id: buttons
            anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton {
                visible: (stage.scan.stage === "glass" || stage.scan.stage === "feeder") && Scanner.state === "scanning"
                icon: Icons.pause
                text: qsTr("Stop")
                property string command: "stop"
                onClicked: stage.win.run(command)
            }
            PushButton {
                visible: (stage.scan.stage === "glass" || stage.scan.stage === "feeder") && ScanSession.count > 0 && Scanner.state !== "scanning"
                text: qsTr("All the pages")
                property string command: "allPages"
                onClicked: stage.win.run(command)
            }
            PushButton {
                id: scanButton
                visible: stage.scan.stage === "glass" || stage.scan.stage === "feeder"
                primary: true
                icon: Icons.scan
                fontSize: 15
                padding: 22
                text: Scanner.state === "scanning" ? qsTr("Scanning…")
                    : stage.scan.rescanRow >= 0 ? qsTr("Scan page %1 again").arg(stage.scan.rescanRow + 1)
                    : stage.scan.separate && Scanner.items.length > 1 ? qsTr("Scan the %1 things").arg(Scanner.items.length)
                    : stage.scan.stage === "feeder" && ScanSession.count > 0 ? qsTr("Go on") : qsTr("Scan")
                enabled: !stage.busy && Scanner.device !== ""
                property string command: "scan"
                onClicked: stage.win.run(command)
                // (its key: Ctrl+Return)
                HoverHandler { id: scanHover }
                HoverTip { target: scanButton; hovered: scanHover.hovered; command: scanButton.command; text: scanButton.text }
            }
            PushButton {
                visible: stage.scan.stage === "phone" && stage.fixingPhone
                text: qsTr("Ask the phone again")
                enabled: stage.win.phone.state === "open"
                property string command: "askPhoneAgain"
                onClicked: stage.win.run(command)
            }
            PushButton {
                visible: stage.scan.stage === "phone" && stage.fixingPhone
                primary: true
                text: qsTr("Keep")
                property string command: "keepPhoto"
                onClicked: stage.win.run(command)
            }
            PushButton {
                visible: stage.scan.stage === "phone" && !stage.fixingPhone && ScanSession.count > 0
                text: qsTr("All the pages")
                property string command: "allPages"
                onClicked: stage.win.run(command)
            }
            PushButton {
                visible: stage.scan.stage === "table"
                icon: Icons.plus
                text: qsTr("Scan more")
                enabled: !stage.busy
                property string command: "allPages"     // (All the Pages, switched off)
                onClicked: stage.win.run(command)
            }
        }
    }
    function footWord() {
        if (ScanSession.busy !== "") return ScanSession.progressText
        if (Scanner.error !== "") return Scanner.error
        if (scan.stage === "feeder" && Scanner.state === "scanning") return qsTr("Every page that came through is kept, even if you stop")
        if (scan.stage === "phone") return ScanSession.working > 0 ? qsTr("Finding the page’s edges, turning it straight, cleaning it up…") : fixingPhone ? qsTr("Page %1 · from the phone").arg(scan.picked + 1) : qsTr("Pages keep coming in until you stop the phone")
        if (scan.stage === "table") return ScanSession.count > 0 ? win.pagesText(ScanSession.count) : ""
        return qsTr("Page %1 · %2 · %3 dpi").arg(ScanSession.count + 1).arg(win.coloursName(scan.colours)).arg(scan.dpi)
    }
}
