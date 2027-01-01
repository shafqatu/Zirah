import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Printers & Scanners (the canvas board "Control Panel:
// hardware and system"): each printer as itself (a drawing of it, its state,
// its toner or ink, its queue and a test page); what's printing now, with a
// way to stop it; and printers and scanners found on this network or plugged
// in by USB, most needing no driver (IPP Everywhere, AirPrint, eSCL). Looking
// only listens; this computer never announces itself. Scanning is Zirah
// Scan's: Scan… opens it, with that scanner picked on a scanner's card.
// A printer that needs a driver one of Zirah's free drivers knows (the canvas
// board "Printer drivers") offers the Printer drivers add-on on its card, and
// is added with that driver once the add-on has joined the system.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var hue: Paint.hue("#78716C", t, c)   // the page's stone
    readonly property bool dark: Paint.isDark(c)
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    property string dialog: ""          // address | maker (a printer no driver here knows: its maker's, into the printer box)
    property var makerFor: ({})         // the found printer the maker sheet is about
    property string menuFor: ""         // the printer whose "…" menu is open
    // The Printer drivers add-on, and the found printer to add once it's here
    readonly property var drivers: Addons.get("printer-drivers")
    readonly property bool gettingDrivers: Addons.pending === "install:printer-drivers" || page.drivers.state === "installing"
    property string addAfterDrivers: ""
    function getDrivers(key) {
        page.addAfterDrivers = key || ""
        Addons.clearError()
        Addons.install("printer-drivers")
    }

    readonly property string printerPath: "M7 8V3h10v5 M5 8h14a2 2 0 0 1 2 2v6h-4 M3 16v-6a2 2 0 0 1 2-2 M7 14h10v7H7z"
    readonly property string scannerPath: "M4 14h16v5H4z M4 14l2-8h12l2 8 M8 17h3"

    // Refreshes and looks for printers only while the page is open
    Component.onCompleted: Printing.active = true
    Component.onDestruction: Printing.active = false

    // The drivers came: add the printer they were fetched for
    Connections {
        target: Printing
        function onChanged() {
            if (!Printing.driversHere || page.addAfterDrivers === "" || Printing.working !== "") return
            const key = page.addAfterDrivers
            page.addAfterDrivers = ""
            if (Printing.found.some((f) => f.key === key)) Printing.add(key)
        }
    }
    Connections {
        target: Addons
        function onChanged() {
            // Didn't come (refused, offline): don't add later out of the blue
            if (page.addAfterDrivers !== "" && Addons.error !== "" && Addons.pending === "") {
                page.addAfterDrivers = ""
                if (page.host) page.host.toast(Addons.error)
            }
        }
    }
    Connections {
        target: Printing
        function onDone(what, ok, message) {
            if (ok && what === "add") page.dialog = ""
            // A failure while adding by address shows in that dialog
            if (!page.host || !message || (!ok && page.dialog === "address")) return
            page.host.toast(message)
        }
    }

    function kindColor(kind) { return kind === "warn" ? c.warn : kind === "bad" ? c.bad : kind === "busy" ? c.accent : kind === "ok" ? c.ok : c.muted }
    // Text in a state's colour, readable on the page; and its pale wash
    function ink(col) { return c.mono ? c.text : dark ? Paint.mix(col, "#FFFFFF", 0.35) : Paint.mix(col, "#000000", 0.25) }
    function soft(col) { return c.mono ? c.bg : Paint.alpha(col, dark ? 0.2 : 0.13) }
    // For the cards: the queue, and Zirah Scan (with the card's scanner picked)
    function showQueue() { if (host && jobsCard.visible) host.scrollToItem(jobsCard) }
    function scan(hint) {
        const why = ControlPanel.openAppWith("org.zirah.Scan", hint ? ["--device", hint] : [], "zirah-scan")
        if (why && host) host.toast(why)
    }
    function printerNamed(name) {
        for (const p of Printing.printers) if (p.name === name) return p
        return null
    }
    // The printers that have something printing or waiting
    readonly property var jobPrinters: {
        const out = []
        for (const j of Printing.jobs) if (out.indexOf(j.printer) < 0) out.push(j.printer)
        return out
    }

    function openMenu(item, p) {
        const m = page.host ? page.host.menu : null
        if (!m) return
        const at = item.mapToItem(m, item.width, item.height + 2)
        m.menuWidth = 250
        page.menuFor = p.name
        const entries = [{ id: "pr:default", label: p.isDefault ? qsTr("Your default printer") : qsTr("Make default"), enabled: !p.isDefault }]
        if (Printing.admin) entries.push(p.paused ? { id: "pr:resume", label: qsTr("Resume printing") } : { id: "pr:pause", label: qsTr("Pause printing") })
        if (p.adminUrl) entries.push({ separator: true }, { id: "pr:page", label: qsTr("Show the printer’s page") })
        entries.push({ separator: true }, { id: "pr:remove", label: qsTr("Remove…"), danger: true })
        m.openAt(Math.max(4, at.x - m.menuWidth), at.y, entries, item.activeFocus)
    }
    function act(id, name) {
        const p = printerNamed(name)
        if (!p || !page.host) return
        if (id === "pr:default") {
            const why = Printing.setDefault(name)
            page.host.toast(why || qsTr("%1 is your default printer now. Apps print to it unless you pick another.").arg(p.title))
        } else if (id === "pr:pause" || id === "pr:resume") {
            Printing.pause(name, id === "pr:pause")
        } else if (id === "pr:page") {
            const why = Printing.openUrl(p.adminUrl)
            if (why) page.host.toast(why)
        } else if (id === "pr:remove") {
            page.host.confirm.ask(qsTr("Remove %1?").arg(p.title),
                                  qsTr("It goes from this computer’s printers, for everyone who uses it. Anything waiting to print on it is cancelled. You can add it again later."),
                                  qsTr("Remove"), () => Printing.remove(name))
        }
    }
    Connections {
        target: page.host ? page.host.menu : null
        enabled: page.menuFor !== ""
        function onChosen(id) {
            const name = page.menuFor
            page.menuFor = ""
            if (id.startsWith("pr:")) page.act(id, name)
        }
        // (the menu closes before it reports the choice)
        function onClosed() { Qt.callLater(() => page.menuFor = "") }
    }

    // ---- pieces ----
    component Line: Rectangle { width: parent ? parent.width : 0; height: 1; color: page.c.divider }
    component SectionTitle: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold; font.letterSpacing: 0.5 }
    component LinkText: Text {
        id: lt
        property bool plain: false      // just words, not a link
        signal clicked()
        color: plain ? page.c.muted : page.c.accent
        font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: plain ? Font.Normal : Font.Medium
        font.underline: !plain && (page.c.mono || ltMouse.containsMouse || activeFocus)
        activeFocusOnTab: !plain
        Accessible.role: plain ? Accessible.StaticText : Accessible.Link
        Accessible.name: text
        Keys.onReturnPressed: lt.clicked()
        Keys.onSpacePressed: lt.clicked()
        MouseArea { id: ltMouse; anchors.fill: parent; anchors.margins: -4; enabled: !lt.plain; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lt.clicked() }
    }
    component Pill: Rectangle {
        id: pill
        property string words
        property string kind: "ok"
        readonly property color hueC: page.kindColor(kind)
        width: pillRow.implicitWidth + 16; height: 22
        radius: page.c.square ? 0 : 11
        color: page.soft(hueC)
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        Accessible.role: Accessible.StaticText
        Accessible.name: words
        Row {
            id: pillRow
            anchors.centerIn: parent
            spacing: 6
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: page.c.square ? 0 : 3.5; color: page.c.mono ? page.c.text : pill.hueC }
            Text { text: pill.words; color: page.ink(pill.hueC); font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
        }
    }
    // The person's default printer: a star on amber
    component DefaultBadge: Rectangle {
        id: badge
        readonly property color amber: "#F59E0B"
        readonly property color inkC: page.c.mono ? page.c.bg : page.dark ? "#FCD34D" : "#B45309"
        width: badgeRow.implicitWidth + 12; height: 18
        radius: page.c.square ? 0 : 9
        color: page.c.mono ? page.c.text : page.dark ? Paint.alpha(amber, 0.2) : "#FEF3C7"
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("Your default printer")
        Row {
            id: badgeRow
            anchors.centerIn: parent
            spacing: 3
            Shape {
                anchors.verticalCenter: parent.verticalCenter
                width: 10; height: 10
                preferredRendererType: Shape.CurveRenderer
                ShapePath {
                    strokeColor: "transparent"
                    fillColor: badge.inkC
                    scale: Qt.size(10 / 24, 10 / 24)
                    PathSvg { path: "M12 2.5l2.9 6.1 6.6.8-4.9 4.6 1.3 6.6L12 17.3l-5.9 3.3 1.3-6.6-4.9-4.6 6.6-.8z" }
                }
            }
            Text { text: qsTr("Default"); color: badge.inkC; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
        }
    }
    // The printer itself, drawn: paper waiting in the tray, the body, the
    // page coming out, and its light in the colour of its state
    component PrinterArt: Rectangle {
        id: art
        property var p: ({})
        readonly property color line: page.c.mono ? page.c.text : page.classic ? "#2A2D38" : "#78716C"
        readonly property color body: page.c.mono ? page.c.bg : page.classic ? "#C3C7D2" : "#E7E5E4"
        // (not "top": every Item has a FINAL top, its anchor line, and the page failed to load)
        readonly property color lid: page.c.mono ? page.c.bg : page.classic ? "#D3D6DE" : "#F5F5F4"
        readonly property color slot: page.c.mono ? page.c.text : "#44403C"
        readonly property color base: page.c.mono ? page.c.text : "#A8A29E"
        readonly property color paper: page.c.mono ? page.c.bg : "#FFFFFF"
        readonly property color led: page.c.mono ? page.c.text : p.kind ? page.kindColor(p.kind) : Paint.alpha(page.c.text, 0.25)
        readonly property real r: page.c.square ? 0 : 6
        readonly property bool printing: p.state === "printing"
        width: 96; height: 84
        radius: page.c.square ? 0 : 10
        color: page.hue.wash
        Accessible.role: Accessible.Graphic
        Accessible.name: p.stateWords || ""
        Item {
            anchors.centerIn: parent
            width: 78; height: 70
            // Paper in the tray (none when it's run out)
            Rectangle { visible: art.p.paperIn !== false; x: 21.25; y: 2.25; width: 35.5; height: 23.5; color: art.paper; border.width: 1.5; border.color: art.line }
            Rectangle { x: 5.25; y: 17.25; width: 67.5; height: 35.5; radius: art.r; color: art.body; border.width: 1.5; border.color: art.line }
            Rectangle { x: 7; y: 19; width: 64; height: 11; radius: art.r; color: art.lid }
            Rectangle { x: 15; y: 40; width: 48; height: 4; radius: page.c.square ? 0 : 2; color: art.slot }
            // The page coming out, moving while it prints
            Item {
                id: sheet
                visible: art.p.paperOut === true
                x: 18.25; y: 41.25
                width: 41.5; height: 25.5
                Rectangle { anchors.fill: parent; color: art.paper; border.width: 1.5; border.color: art.line }
                Repeater {
                    model: [22, 28, 16]
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        x: 6.75; y: 7.75 + index * 5
                        width: modelData; height: 2
                        color: page.c.mono ? page.c.text : "#A8A29E"
                    }
                }
                SequentialAnimation on y {
                    running: art.printing && !Theme.reduceMotion && art.visible
                    loops: Animation.Infinite
                    onRunningChanged: if (!running) sheet.y = 41.25
                    NumberAnimation { from: 37.25; to: 41.25; duration: 1400; easing.type: Easing.InOutQuad }
                    PauseAnimation { duration: 300 }
                }
            }
            Rectangle {
                id: ledDot
                x: 58.8; y: 26.8; width: 6.4; height: 6.4; radius: 3.2
                color: art.led
                border.width: page.c.mono ? 1 : 0; border.color: art.line
                SequentialAnimation on opacity {
                    running: art.printing && !Theme.reduceMotion && art.visible
                    loops: Animation.Infinite
                    onRunningChanged: if (!running) ledDot.opacity = 1
                    NumberAnimation { to: 0.35; duration: Theme.durBreath }
                    NumberAnimation { to: 1; duration: Theme.durBreath }
                }
            }
            Rectangle { x: 10; y: 52; width: 58; height: 4; color: art.base }
        }
    }
    component MoreButton: Rectangle {
        id: more
        property string name
        signal clicked()
        width: 28; height: 28
        radius: page.c.square ? 0 : 6
        color: moreMouse.containsMouse || activeFocus ? page.c.hover : "transparent"
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: qsTr("More for %1").arg(name)
        Keys.onReturnPressed: more.clicked()
        Keys.onSpacePressed: more.clicked()
        Row {
            anchors.centerIn: parent
            spacing: 3.4
            Repeater {
                model: 3
                delegate: Rectangle { width: 3.6; height: 3.6; radius: page.c.square ? 0 : 1.8; color: page.c.muted }
            }
        }
        MouseArea { id: moreMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: more.clicked() }
        HoverTip { target: more; hovered: moreMouse.containsMouse; text: qsTr("More") }
    }

    // ================= One printer =================
    component PrinterCard: Rectangle {
        id: pc
        property var p: ({})
        readonly property var supplies: p.supplies || []
        implicitHeight: 14 + pcCol.implicitHeight + 16 + 28 + 14
        radius: page.c.radius
        color: page.c.card
        border.width: 1; border.color: page.c.cardBorder
        Accessible.role: Accessible.Grouping
        Accessible.name: p.title || ""
        Column {
            id: pcCol
            x: 14; y: 14
            width: parent.width - 28
            spacing: 11
            Row {
                width: parent.width
                spacing: 14
                PrinterArt { p: pc.p }
                Column {
                    width: parent.width - 96 - 14
                    spacing: 5
                    Row {
                        width: parent.width
                        spacing: 7
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, parent.width - (badge.visible ? badge.width + 7 : 0))
                            elide: Text.ElideRight
                            text: pc.p.title || ""
                            color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold
                        }
                        DefaultBadge { id: badge; visible: pc.p.isDefault === true; anchors.verticalCenter: parent.verticalCenter }
                    }
                    Pill { words: pc.p.stateWords || ""; kind: pc.p.kind || "ok" }
                    Row {
                        visible: (pc.p.line || "") !== ""
                        width: parent.width
                        spacing: 6
                        PathIcon {
                            y: 1
                            size: 13; lineWidth: 2
                            color: page.c.muted
                            path: pc.p.connection === "usb" ? "M12 3v14 M9 6l3-3 3 3 M7 9v3l5 3 M17 8v3l-5 3 M12 17a2 2 0 1 0 0 4a2 2 0 1 0 0-4z"
                                : pc.p.connection === "network" ? "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01"
                                : page.printerPath
                        }
                        Text { width: parent.width - 19; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight
                               text: pc.p.line || ""; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    // Printed with its maker's own driver, in the printer box (src/printbox)
                    Rectangle {
                        visible: pc.p.inBox === true
                        width: Math.min(parent.width, boxChip.implicitWidth + 30); height: 22
                        radius: page.c.square ? 0 : 11
                        color: page.c.mono ? "transparent" : Qt.rgba(0.06, 0.46, 0.43, page.dark ? 0.22 : 0.10)
                        border.width: 1; border.color: page.c.mono ? page.c.text : Qt.rgba(0.06, 0.46, 0.43, 0.45)
                        PathIcon { x: 8; anchors.verticalCenter: parent.verticalCenter; size: 11; lineWidth: 2.2; color: page.c.mono ? page.c.text : "#0F766E"
                                   path: "M3 8l9-5 9 5v8l-9 5-9-5z M3 8l9 5 9-5 M12 13v8" }
                        Text { id: boxChip; x: 23; anchors.verticalCenter: parent.verticalCenter; width: parent.width - 30; elide: Text.ElideRight
                               text: pc.p.boxWords || ""; color: page.c.mono ? page.c.text : page.dark ? "#5EEAD4" : "#0F766E"
                               font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Medium }
                    }
                }
            }
            // Toner or ink, one bar each
            Column {
                visible: pc.supplies.length > 0
                width: parent.width
                spacing: 5
                Item {
                    width: parent.width; height: supplyLabel.implicitHeight
                    Text { id: supplyLabel; text: pc.p.supplyLabel || ""; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    Text {
                        anchors.right: parent.right
                        width: Math.min(implicitWidth, parent.width - supplyLabel.width - 12)
                        elide: Text.ElideRight
                        text: pc.p.supplyNote || ""
                        readonly property bool alarm: pc.supplies.some((s) => s.low)
                        color: alarm ? page.ink(page.c.warn) : page.c.muted
                        font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: alarm ? Font.DemiBold : Font.Normal
                    }
                }
                Row {
                    id: supplyRow
                    width: parent.width
                    spacing: 8
                    Repeater {
                        id: supplyRepeater
                        model: pc.supplies
                        delegate: Column {
                            id: supply
                            required property var modelData
                            width: (supplyRow.width - supplyRow.spacing * (supplyRepeater.count - 1)) / Math.max(1, supplyRepeater.count)
                            spacing: 3
                            Accessible.role: Accessible.ProgressBar
                            Accessible.name: modelData.level >= 0 ? qsTr("%1: %2% left").arg(modelData.label).arg(modelData.level) : qsTr("%1: how much is left isn’t reported").arg(modelData.label)
                            Rectangle {
                                width: parent.width; height: 8
                                radius: page.c.square ? 0 : 2
                                clip: true
                                color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.1)
                                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                Rectangle {
                                    height: parent.height; radius: parent.radius
                                    width: parent.width * Math.max(0, supply.modelData.level) / 100
                                    color: page.c.mono ? page.c.text : supply.modelData.color
                                }
                            }
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: supply.modelData.level >= 0 ? supply.modelData.label + " " + supply.modelData.level + "%" : supply.modelData.label
                                color: supply.modelData.low ? page.ink(page.c.warn) : page.c.muted
                                font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: supply.modelData.low ? Font.DemiBold : Font.Normal
                            }
                        }
                    }
                }
            }
            // What to do about its state
            Rectangle {
                id: note
                visible: (pc.p.note || "") !== ""
                readonly property color hueC: page.kindColor(pc.p.kind === "bad" ? "bad" : "warn")
                width: parent.width; height: noteRow.implicitHeight + 14
                radius: page.c.square ? 0 : 7
                color: page.soft(hueC)
                border.width: 1; border.color: page.c.mono ? page.c.text : Paint.alpha(hueC, 0.4)
                Row {
                    id: noteRow
                    x: 10; y: 7
                    width: parent.width - 20
                    spacing: 8
                    PathIcon { size: 15; lineWidth: 2; color: page.ink(note.hueC); path: "M4 15h16v5H4z M6 15V9h12v6 M9 4h6v5H9z" }
                    Text { width: parent.width - 23; wrapMode: Text.Wrap; text: pc.p.note || ""; color: page.ink(note.hueC); font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
            }
        }
        Item {
            x: 14; width: parent.width - 28; height: 28
            anchors.bottom: parent.bottom; anchors.bottomMargin: 14
            PushButton {
                id: testButton
                anchors.verticalCenter: parent.verticalCenter
                height: 28; fontSize: 12.5; padding: 12
                text: Printing.working === "test:" + pc.p.name ? qsTr("Sending…") : qsTr("Print a test page")
                enabled: Printing.working === "" && pc.p.accepting !== false
                onClicked: Printing.printTestPage(pc.p.name)
            }
            LinkText {
                anchors.left: testButton.right; anchors.leftMargin: 10
                anchors.verticalCenter: parent.verticalCenter
                width: Math.min(implicitWidth, pcMore.x - x - 8)
                elide: Text.ElideRight
                plain: !(pc.p.waiting > 0)
                text: pc.p.queueWords || ""
                onClicked: page.showQueue()
            }
            MoreButton { id: pcMore; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; name: pc.p.title || ""; onClicked: page.openMenu(pcMore, pc.p) }
        }
    }

    // ================= A printer or scanner found =================
    component FoundCard: Rectangle {
        id: fc
        property var f: ({})
        readonly property bool adding: Printing.working === "add:" + f.key
        // A free driver knows it, but the Printer drivers aren't here yet: the
        // button that gets them goes under the words, which keep the width
        readonly property bool needsGet: f.canPrint === true && f.driver === "free" && !Printing.driversHere
        // No driver here knows it: its maker's own, into the printer box (the board's step 4), under the words too
        readonly property bool needsMaker: f.canPrint === true && f.driver === "none"
        implicitHeight: Math.max(64, fcText.implicitHeight + 24)
        height: implicitHeight
        radius: page.c.radius
        color: page.c.card
        border.width: 1; border.color: page.c.cardBorder
        Accessible.role: Accessible.Grouping
        Accessible.name: f.name || ""
        Rectangle {
            id: fcIcon
            x: 14; anchors.verticalCenter: parent.verticalCenter
            width: 40; height: 40
            radius: page.c.square ? 0 : 20
            color: page.hue.soft
            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
            PathIcon { anchors.centerIn: parent; size: 21; color: page.hue.ink; path: fc.f.canPrint ? page.printerPath : page.scannerPath }
        }
        Column {
            id: fcText
            x: 66; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 66 - fcButtons.width - 26
            spacing: 2
            Text { width: parent.width; elide: Text.ElideRight; text: fc.f.name || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
            Text { width: parent.width; elide: Text.ElideRight; text: fc.f.sub || ""; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
            Row {
                id: fcState
                width: parent.width
                spacing: 4
                // No driver needed; a free driver that's here (ok) or still to get (warn); none knows it (bad)
                readonly property string kind: fc.f.driverless !== false ? "ok"
                                             : fc.f.driver === "free" ? (Printing.driversHere ? "ok" : "warn")
                                             : fc.f.driver === "box" ? "ok"
                                             : fc.f.driver === "none" ? "bad" : "warn"
                readonly property color inkC: page.ink(kind === "ok" ? page.c.ok : kind === "bad" ? page.c.bad : page.c.warn)
                // Beside the first line: the words may take two
                PathIcon { id: fcStateIcon; y: Math.max(0, Math.round((fcStateText.font.pixelSize * 1.3 - size) / 2)); size: 11; lineWidth: 3; color: parent.inkC
                           path: fcState.kind === "ok" ? "M5 12.5l4.5 4.5L19 7.5" : "M12 7v6 M12 17h.01" }
                Text {
                    id: fcStateText
                    width: parent.width - fcStateIcon.width - 4
                    wrapMode: Text.Wrap; maximumLineCount: 2
                    elide: Text.ElideRight
                    text: fc.f.driverless !== false ? qsTr("No driver needed")
                        : fc.f.driver === "free" ? (Printing.driversHere ? qsTr("Driver: %1, from Printer drivers").arg(fc.f.driverName)
                                                                         : qsTr("Needs a driver: %1, in Printer drivers").arg(fc.f.driverName))
                        : fc.f.driver === "box" ? qsTr("Driver: %1’s own, in the printer box").arg(fc.f.maker || qsTr("its maker"))
                        : fc.f.driver === "none" ? qsTr("Needs its maker’s driver: no free driver knows it")
                        : qsTr("May need a driver")
                    color: parent.inkC; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                }
            }
            Item { visible: fc.needsGet || fc.needsMaker; width: 1; height: 4 }
            PushButton {
                readonly property bool waiting: page.addAfterDrivers === fc.f.key
                visible: fc.needsGet
                height: 28; fontSize: 12.5; padding: 14
                primary: true
                text: page.gettingDrivers ? (waiting && page.drivers.progress > 0 ? qsTr("Getting… %1%").arg(page.drivers.progress) : qsTr("Getting…"))
                    : page.drivers.downloadSize > 0 ? qsTr("Get Printer drivers · %1").arg(Addons.bytes(page.drivers.downloadSize))
                    : qsTr("Get Printer drivers")
                enabled: !page.gettingDrivers && Addons.pending === ""
                onClicked: page.getDrivers(fc.f.key)
            }
            PushButton {
                visible: fc.needsMaker
                height: 28; fontSize: 12.5; padding: 14
                text: fc.f.maker ? qsTr("Use %1’s driver…").arg(fc.f.maker) : qsTr("Use its maker’s driver…")
                onClicked: { page.makerFor = fc.f; page.dialog = "maker" }
            }
        }
        Row {
            id: fcButtons
            anchors.right: parent.right; anchors.rightMargin: 14
            anchors.verticalCenter: parent.verticalCenter
            spacing: 8
            PushButton {
                visible: fc.f.canScan === true
                height: 28; fontSize: 12.5; padding: 14
                text: qsTr("Scan…")
                onClicked: page.scan(fc.f.scanName || fc.f.name)
            }
            PushButton {
                visible: fc.f.canPrint === true && fc.f.driver !== "none" && (fc.f.driver !== "free" || Printing.driversHere)
                height: 28; fontSize: 12.5; padding: 14
                text: fc.adding ? qsTr("Adding…") : qsTr("Add")
                enabled: Printing.working === ""
                onClicked: Printing.add(fc.f.key)
            }
        }
    }

    // ================= The page =================
    Text {
        visible: !Printing.loaded
        width: parent.width; height: 40; verticalAlignment: Text.AlignVCenter
        text: qsTr("Asking the printing service…")
        color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
    }

    // ---- CUPS isn't answering ----
    Card {
        visible: Printing.loaded && !Printing.cups
        width: parent.width
        padding: 18
        Row {
            width: parent.width
            spacing: 16
            Rectangle {
                width: 44; height: 44; radius: page.c.square ? 0 : 10
                color: page.soft(page.c.bad)
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                PathIcon { anchors.centerIn: parent; size: 22; color: page.ink(page.c.bad); path: page.printerPath }
            }
            Column {
                width: parent.width - 60
                spacing: 4
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("The printing service isn’t answering")
                       color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap
                       text: qsTr("So printers can’t be shown or used just now. CUPS starts by itself when something prints or asks; if this stays, restarting the computer usually helps.")
                       color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                Item { width: 1; height: 6 }
                PushButton { fontSize: 12.5; text: qsTr("Try again"); onClicked: Printing.refresh() }
            }
        }
    }

    // ---- No printers yet ----
    Card {
        visible: Printing.loaded && Printing.cups && Printing.printers.length === 0
        width: parent.width
        padding: 16
        Row {
            width: parent.width
            spacing: 16
            PrinterArt { p: ({ paperIn: true, paperOut: false }) }
            Column {
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 96 - 16
                spacing: 4
                Text { text: qsTr("No printers yet"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(15); font.weight: Font.DemiBold }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: Printing.found.some((f) => f.canPrint)
                          ? qsTr("The ones found below are a click away: Add one, and it’s ready to print. Most need no driver.")
                          : qsTr("Turn a printer on, on the same network as this computer, and it shows up below by itself. One plugged in by USB shows up once it’s on. Most need no driver.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
            }
        }
    }

    // ---- The printers, two to a row, as tall as the taller of the two ----
    Column {
        visible: Printing.printers.length > 0
        width: parent.width
        spacing: 12
        Repeater {
            model: Math.ceil(Printing.printers.length / 2)
            delegate: Row {
                id: pair
                required property int index
                readonly property var first: Printing.printers[index * 2] || ({})
                readonly property var second: Printing.printers[index * 2 + 1] || null
                readonly property bool alone: Printing.printers.length === 1
                width: parent.width
                spacing: 12
                PrinterCard {
                    id: leftCard
                    p: pair.first
                    width: pair.alone ? pair.width : (pair.width - 12) / 2
                    height: Math.max(implicitHeight, rightCard.visible ? rightCard.implicitHeight : 0)
                }
                PrinterCard {
                    id: rightCard
                    visible: pair.second !== null
                    p: pair.second || ({})
                    width: (pair.width - 12) / 2
                    height: leftCard.height
                }
            }
        }
    }

    // ---- What's printing now ----
    Rectangle {
        id: jobsCard
        visible: Printing.jobs.length > 0
        width: parent.width
        height: jobsCol.implicitHeight + 8
        radius: page.c.radius
        color: page.c.card
        border.width: 1; border.color: page.c.cardBorder
        readonly property var only: page.jobPrinters.length === 1 ? page.printerNamed(page.jobPrinters[0]) : null
        Column {
            id: jobsCol
            x: 16; y: 4
            width: parent.width - 32
            Item {
                width: parent.width; height: 34
                Row {
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 10
                    // "Waiting to print" when nothing is printing (a printer not answering, out of paper…)
                    SectionTitle {
                        readonly property bool printing: Printing.jobs.some((j) => j.state === "printing")
                        text: printing ? qsTr("PRINTING NOW") : qsTr("WAITING TO PRINT")
                        Accessible.role: Accessible.Heading; Accessible.name: printing ? qsTr("Printing now") : qsTr("Waiting to print")
                    }
                    Text { visible: jobsCard.only !== null; text: jobsCard.only ? qsTr("on %1").arg(jobsCard.only.title) : ""
                           color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                LinkText {
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    visible: Printing.admin && jobsCard.only !== null && Printing.working === ""
                    font.pixelSize: Theme.fs(12)
                    text: jobsCard.only && jobsCard.only.paused ? qsTr("Resume the queue") : qsTr("Pause the queue")
                    onClicked: Printing.pause(jobsCard.only.name, !jobsCard.only.paused)
                }
            }
            Repeater {
                model: Printing.jobs
                delegate: Item {
                    id: job
                    required property var modelData
                    readonly property bool cancelling: Printing.working === "cancel:" + modelData.id
                    width: jobsCol.width; height: 52
                    Accessible.role: Accessible.ListItem
                    Accessible.name: modelData.title + ", " + modelData.sub
                    Line {}
                    // A page, as a thumbnail
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 26; height: 34
                        color: "#FFFFFF"
                        border.width: 1; border.color: page.c.mono ? page.c.text : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.15)
                        Column {
                            x: 4; y: 5
                            width: parent.width - 8
                            spacing: 3
                            Rectangle { width: parent.width * 0.7; height: 3; color: page.c.mono ? "#000000" : "#475569" }
                            Repeater {
                                model: [1, 0.9, 1, 0.6]
                                delegate: Rectangle { required property var modelData; width: parent.width * modelData; height: 2; color: page.c.mono ? "#000000" : "#CBD5E1" }
                            }
                        }
                    }
                    Column {
                        x: 38; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 38 - 190 - 12 - 26 - 12
                        spacing: 1
                        Text { width: parent.width; elide: Text.ElideRight; text: job.modelData.title
                               color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: job.modelData.sub
                               color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    Row {
                        anchors.right: cancelButton.left; anchors.rightMargin: 12
                        anchors.verticalCenter: parent.verticalCenter
                        width: 190
                        spacing: 8
                        Rectangle {
                            id: track
                            anchors.verticalCenter: parent.verticalCenter
                            width: 190 - 8 - 54; height: 6
                            radius: page.c.square ? 0 : 3
                            clip: true
                            color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.1)
                            border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                            Accessible.role: Accessible.ProgressBar
                            Accessible.name: job.modelData.stateWords
                            Rectangle {
                                visible: job.modelData.percent >= 0
                                height: parent.height; radius: parent.radius
                                width: parent.width * Math.max(0, job.modelData.percent) / 100
                                color: page.c.mono ? page.c.text : page.c.accent
                            }
                            // Printing, how far not known: a moving stretch
                            Rectangle {
                                id: sweep
                                visible: job.modelData.percent < 0
                                height: parent.height; radius: parent.radius
                                width: parent.width * 0.3
                                color: page.c.mono ? page.c.text : page.c.accent
                                NumberAnimation on x {
                                    running: sweep.visible && !Theme.reduceMotion
                                    loops: Animation.Infinite
                                    from: -track.width * 0.3; to: track.width; duration: Theme.durRun
                                }
                            }
                        }
                        Text { width: 54; horizontalAlignment: Text.AlignRight; anchors.verticalCenter: parent.verticalCenter
                               text: job.cancelling ? qsTr("Cancelling") : job.modelData.stateWords
                               color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    Rectangle {
                        id: cancelButton
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: 26; height: 26
                        radius: page.c.square ? 0 : 13
                        visible: job.modelData.canCancel
                        opacity: Printing.working === "" ? 1 : 0.45
                        color: cancelMouse.containsMouse || activeFocus ? page.soft(page.c.bad) : "transparent"
                        border.width: 1; border.color: page.c.mono ? page.c.text : Paint.alpha(page.c.text, 0.15)
                        activeFocusOnTab: true
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Cancel printing %1").arg(job.modelData.title)
                        Keys.onReturnPressed: if (Printing.working === "") Printing.cancelJob(job.modelData.id, job.modelData.printer)
                        Keys.onSpacePressed: if (Printing.working === "") Printing.cancelJob(job.modelData.id, job.modelData.printer)
                        PathIcon { anchors.centerIn: parent; size: 11; lineWidth: 3; color: page.c.mono ? page.c.text : page.c.bad; path: "M6 6l12 12 M18 6L6 18" }
                        MouseArea { id: cancelMouse; anchors.fill: parent; hoverEnabled: true; enabled: Printing.working === ""; cursorShape: Qt.PointingHandCursor
                                    onClicked: Printing.cancelJob(job.modelData.id, job.modelData.printer) }
                        HoverTip { target: cancelButton; hovered: cancelMouse.containsMouse; text: qsTr("Cancel printing %1").arg(job.modelData.title) }
                    }
                }
            }
        }
    }

    // ---- Found on this network, or plugged in ----
    Column {
        id: foundSection
        visible: Printing.loaded
        width: parent.width
        spacing: 8
        readonly property bool anyUsb: Printing.found.some((f) => f.usb)
        Item {
            width: parent.width; height: 22
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                PathIcon { id: foundIcon; anchors.verticalCenter: parent.verticalCenter; size: 18; lineWidth: 2; color: page.hue.ink
                           path: "M12 13.5h.01 M8.5 10a5 5 0 0 1 7 0 M5.5 7a9.5 9.5 0 0 1 13 0 M2.5 4a14 14 0 0 1 19 0" }
                SectionTitle { id: foundTitle; anchors.verticalCenter: parent.verticalCenter; text: foundSection.anyUsb ? qsTr("FOUND NEARBY") : qsTr("FOUND ON THIS NETWORK")
                               Accessible.role: Accessible.Heading; Accessible.name: foundSection.anyUsb ? qsTr("Found nearby") : qsTr("Found on this network") }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    // (cut short before the links, not under them)
                    width: Math.max(0, Math.min(implicitWidth, foundSection.width - foundLinks.width - 16 - foundIcon.width - foundTitle.width - 16)); elide: Text.ElideRight
                    text: Printing.looking ? qsTr("· still looking") : Printing.canLook ? qsTr("· starting to look…") : qsTr("· can’t look right now")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                }
            }
            Row {
                id: foundLinks
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 16
                LinkText { font.pixelSize: Theme.fs(12); text: qsTr("Scan…"); onClicked: page.scan("") }
                LinkText { font.pixelSize: Theme.fs(12); text: qsTr("Add one by its address…"); onClicked: page.dialog = "address" }
            }
        }
        Text {
            visible: Printing.found.length === 0
            width: parent.width; wrapMode: Text.Wrap
            topPadding: 2; bottomPadding: 2
            text: !Printing.canLook ? qsTr("Looking for printers on the network isn’t working just now (Avahi didn’t start). You can still add one by its address.")
                                    : qsTr("Nothing found yet. Printers and scanners that are on, and on this network, show up here by themselves.")
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Column {
            visible: Printing.found.length > 0
            width: parent.width
            spacing: 12
            Repeater {
                model: Math.ceil(Printing.found.length / 2)
                delegate: Row {
                    id: foundPair
                    required property int index
                    readonly property var second: Printing.found[index * 2 + 1] || null
                    width: parent.width
                    spacing: 12
                    // Both of a row as tall as the taller one
                    FoundCard { id: foundA; f: Printing.found[foundPair.index * 2] || ({}); width: (foundPair.width - 12) / 2
                                height: Math.max(implicitHeight, foundB.visible ? foundB.implicitHeight : 0) }
                    FoundCard { id: foundB; visible: foundPair.second !== null; f: foundPair.second || ({}); width: (foundPair.width - 12) / 2
                                height: Math.max(implicitHeight, foundA.implicitHeight) }
                }
            }
        }
        // The Printer drivers are here: what they are, and where they're kept
        Rectangle {
            visible: Printing.driversHere
            width: parent.width
            height: driversRow.implicitHeight + 20
            radius: page.c.radius
            color: page.c.card
            border.width: 1; border.color: page.c.cardBorder
            Row {
                id: driversRow
                x: 14; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 28
                spacing: 12
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 30; height: 30; radius: page.c.square ? 0 : 15
                    color: page.soft(page.c.ok)
                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                    PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2; color: page.ink(page.c.ok); path: "M12 3l7 3v5c0 4.5-3 8-7 10-4-2-7-5.5-7-10V6z M9 12l2 2 4-4" }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 30 - 12 - softwareLink.width - 12
                    spacing: 2
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Printer drivers are on this computer")
                           color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap
                           text: qsTr("Free drivers from Debian, checked and signed by Zirah, which come again with every update. Software lists them; removing them there takes them away at the next restart.")
                           color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                LinkText {
                    id: softwareLink
                    anchors.verticalCenter: parent.verticalCenter
                    font.pixelSize: Theme.fs(12)
                    text: qsTr("Open Software")
                    onClicked: if (page.host) page.host.open("software")
                }
            }
        }
        // The printer box: makers' own drivers, in one walled box of the computer's (src/printbox)
        Rectangle {
            id: printBoxCard
            visible: Printing.printBox.here === true
            width: parent.width
            height: printBoxRow.implicitHeight + 20
            radius: page.c.radius
            color: page.c.card
            border.width: 1; border.color: page.c.cardBorder
            readonly property var drivers: Printing.printBox.drivers || []
            property bool confirming: false
            Row {
                id: printBoxRow
                x: 14; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - 28
                spacing: 12
                Rectangle {
                    anchors.verticalCenter: parent.verticalCenter
                    width: 30; height: 30; radius: page.c.square ? 0 : 7
                    color: page.c.mono ? "transparent" : "#0F766E"
                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                    Text { anchors.centerIn: parent; text: "P"; color: page.c.mono ? page.c.text : "#FFFFFF"; font.family: page.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.Bold }
                }
                Column {
                    anchors.verticalCenter: parent.verticalCenter
                    width: parent.width - 30 - 12 - boxButtons.width - 12
                    spacing: 2
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("The printer box")
                           color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap
                           text: [Printing.printBox.os || "", printBoxCard.drivers.map((d) => d.name).join(", "), Printing.printBox.sizeText || "",
                                  Printing.printBox.updatedText ? qsTr("updated %1").arg(Printing.printBox.updatedText) : ""].filter((x) => x !== "").join(" · ")
                           color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    Text { width: parent.width; wrapMode: Text.Wrap
                           text: printBoxCard.confirming ? qsTr("Remove the printer box? Its drivers and its printers go with it. Their makers’ files stay where you downloaded them.")
                                                         : qsTr("Makers’ own drivers, walled in a box of their own: it reaches only its printers, never the internet or anyone’s files, and Zirah updates it every day.")
                           color: printBoxCard.confirming ? page.c.bad : page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                Row {
                    id: boxButtons
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 8
                    PushButton {
                        visible: printBoxCard.confirming
                        height: 28; fontSize: 12.5; padding: 14
                        text: qsTr("Keep it")
                        onClicked: printBoxCard.confirming = false
                    }
                    PushButton {
                        height: 28; fontSize: 12.5; padding: 14
                        text: Printing.working === "removebox" ? qsTr("Removing…") : printBoxCard.confirming ? qsTr("Remove it") : qsTr("Remove…")
                        enabled: Printing.working === ""
                        onClicked: {
                            if (!printBoxCard.confirming) { printBoxCard.confirming = true; return }
                            printBoxCard.confirming = false
                            Printing.removePrintBox()
                        }
                    }
                }
            }
        }
        Text {
            width: parent.width; wrapMode: Text.Wrap
            text: qsTr("Looking only listens for printers’ announcements; this computer never announces itself.")
            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
        }
    }

    // ================= Add one by its address =================
    Item {
        id: addressDialog
        // Over the whole window, under its menus
        parent: page.host ? page.host.menu.parent : null
        x: 0; y: 0
        width: parent ? parent.width : 0
        height: parent ? parent.height : 0
        z: 90
        visible: page.dialog === "address"
        readonly property bool adding: Printing.working === "add:address"
        readonly property string why: addressField.text.trim() === "" ? "" : Printing.checkAddress(addressField.text)
        function go() { if (addressField.text.trim() !== "" && why === "" && !adding) Printing.addAddress(addressField.text) }
        onVisibleChanged: if (visible) { addressField.text = ""; Printing.clearError(); Qt.callLater(() => addressField.input.forceActiveFocus()) }

        Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal
        Glass {
            id: addressCard
            kind: "menu"
            anchors.centerIn: parent
            width: Math.min(480, addressDialog.width - 40)
            height: addressCol.implicitHeight + 44
            // Escape closes this, not the page (the window's shortcut)
            Keys.onShortcutOverride: (event) => event.accepted = event.key === Qt.Key_Escape
            Keys.onEscapePressed: if (!addressDialog.adding) page.dialog = ""
            Accessible.role: Accessible.Dialog
            Accessible.name: qsTr("Add a printer by its address")
            Column {
                id: addressCol
                x: 24; y: 22
                width: parent.width - 48
                spacing: 12
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Add a printer by its address")
                       color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap
                       text: qsTr("The printer shows its address on its own screen, or on a network page it prints. Most print without a driver; for one that needs a driver, Zirah offers its free Printer drivers.")
                       color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                Field {
                    id: addressField
                    width: parent.width
                    mono: true
                    name: qsTr("The printer’s address")
                    placeholder: qsTr("192.168.1.20, or ipp://printer.local/ipp/print")
                    warn: addressDialog.why !== ""
                    onEdited: Printing.clearError()
                    onAccepted: addressDialog.go()
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: addressDialog.why !== "" ? addressDialog.why
                        : Printing.error !== "" ? Printing.error
                        : addressDialog.adding ? qsTr("Asking the printer, then adding it. This can take a little while.")
                        : qsTr("A name, a number, or an ipp:// address.")
                    color: addressDialog.why !== "" || Printing.error !== "" ? page.c.bad : page.t.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    // The printer there needs one of the free drivers, which aren't here yet
                    PushButton {
                        visible: Printing.addressNeeds !== "" && !Printing.driversHere
                        primary: true
                        text: page.gettingDrivers ? qsTr("Getting…")
                            : page.drivers.downloadSize > 0 ? qsTr("Get Printer drivers · %1").arg(Addons.bytes(page.drivers.downloadSize))
                            : qsTr("Get Printer drivers")
                        enabled: !page.gettingDrivers && Addons.pending === ""
                        onClicked: page.getDrivers("")
                    }
                    PushButton { text: qsTr("Cancel"); enabled: !addressDialog.adding; onClicked: page.dialog = "" }
                    PushButton {
                        primary: Printing.addressNeeds === "" || Printing.driversHere
                        text: addressDialog.adding ? qsTr("Adding…") : qsTr("Add")
                        enabled: !addressDialog.adding && addressField.text.trim() !== "" && addressDialog.why === "" && Printing.working === ""
                        onClicked: addressDialog.go()
                    }
                }
            }
        }
    }

    // ================= Its maker's driver, into the printer box (the board's step 4) =================
    Item {
        id: makerDialog
        parent: page.host ? page.host.menu.parent : null
        x: 0; y: 0
        width: parent ? parent.width : 0
        height: parent ? parent.height : 0
        z: 90
        visible: page.dialog === "maker"
        readonly property var f: page.makerFor || ({})
        readonly property string maker: f.maker || ""
                onVisibleChanged: if (visible) { Printing.clearError(); Qt.callLater(() => makerCard.forceActiveFocus()) }

        Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
        MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal
        Glass {
            id: makerCard
            kind: "menu"
            anchors.centerIn: parent
            width: Math.min(540, makerDialog.width - 40)
            height: makerCol.implicitHeight + 44
            focus: true
            Keys.onShortcutOverride: (event) => event.accepted = event.key === Qt.Key_Escape
            Keys.onEscapePressed: page.dialog = ""
            Accessible.role: Accessible.Dialog
            Accessible.name: makerTitle.text
            Column {
                id: makerCol
                x: 24; y: 22
                width: parent.width - 48
                spacing: 12
                Text { id: makerTitle; width: parent.width; wrapMode: Text.Wrap; text: qsTr("No free driver knows the %1").arg(makerDialog.f.name || qsTr("printer"))
                       color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap
                       text: makerDialog.maker ? qsTr("%1’s own Linux driver can print to it. Zirah’s system is sealed, so the driver goes into the printer box: one walled box for the whole computer, with its own printing service.").arg(makerDialog.maker)
                                               : qsTr("Its maker’s own Linux driver can print to it. Zirah’s system is sealed, so the driver goes into the printer box: one walled box for the whole computer, with its own printing service.")
                       color: page.t.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                // What the box may reach
                Grid {
                    id: makerWalls
                    width: parent.width
                    columns: 2
                    rowSpacing: 6; columnSpacing: 12
                    Repeater {
                        model: [{ ok: true, text: qsTr("Only this printer") }, { ok: true, text: qsTr("Printers on this network") },
                                { ok: false, text: qsTr("Anyone’s files") }, { ok: false, text: qsTr("The internet") }]
                        delegate: Row {
                            required property var modelData
                            width: (makerWalls.width - makerWalls.columnSpacing) / 2
                            spacing: 7
                            readonly property color inkC: page.ink(modelData.ok ? page.c.ok : page.c.bad)
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.6; color: parent.inkC
                                       path: modelData.ok ? "M5 12.5l4.5 4.5L19 7.5" : "M6 6l12 12 M18 6L6 18" }
                            Text { width: parent.width - 19; elide: Text.ElideRight; text: modelData.text; color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        }
                    }
                }
                // The three steps
                Column {
                    width: parent.width
                    spacing: 8
                    Repeater {
                        model: [makerDialog.maker ? qsTr("Download %1’s Linux driver for it: the .deb file (for Debian or Ubuntu).").arg(makerDialog.maker)
                                                  : qsTr("Download its maker’s Linux driver for it: the .deb file (for Debian or Ubuntu)."),
                                qsTr("Open the file: the Installer puts it in the printer box, with an administrator’s password."),
                                qsTr("Come back here: the printer is offered with its driver. A USB printer plugged in is added at once.")]
                        delegate: Row {
                            required property string modelData
                            required property int index
                            width: makerCol.width
                            spacing: 10
                            Rectangle {
                                width: 22; height: 22; radius: page.c.square ? 0 : 11
                                color: page.c.mono ? "transparent" : page.soft(page.c.accent)
                                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                Text { anchors.centerIn: parent; text: index + 1; color: page.c.mono ? page.c.text : page.c.accent; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold }
                            }
                            Text { width: parent.width - 32; anchors.verticalCenter: parent.verticalCenter; wrapMode: Text.Wrap; text: modelData
                                   color: page.t.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                        }
                    }
                }
                // What it takes, and on ARM what to look for
                Rectangle {
                    width: parent.width
                    height: amberText.implicitHeight + 16
                    radius: page.c.square ? 0 : 8
                    color: page.c.mono ? "transparent" : page.soft(page.c.warn)
                    border.width: 1; border.color: page.c.mono ? page.c.text : Qt.rgba(0.85, 0.47, 0.02, 0.35)
                    Text {
                        id: amberText
                        x: 12; y: 8; width: parent.width - 24; wrapMode: Text.Wrap
                        text: (Printing.printBox.here ? qsTr("The printer box is here already: only the driver is downloaded.")
                                                      : qsTr("The first time, the box takes about %1 (Debian 13 and its printing service).").arg(Printing.arm ? "125 MB" : "130 MB"))
                              + (Printing.arm ? " " + qsTr("This computer is ARM: many makers’ drivers are made only for Intel and AMD PCs. Look for one marked arm64 or aarch64; the Installer says so if it can’t work here.") : "")
                        color: page.ink(page.c.warn); font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Text {
                    visible: Printing.error !== ""
                    width: parent.width; wrapMode: Text.Wrap
                    text: Printing.error
                    color: page.c.bad; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { text: qsTr("Close"); onClicked: page.dialog = "" }
                    PushButton {
                        primary: true
                        text: makerDialog.maker ? qsTr("Open %1’s page").arg(makerDialog.maker) : qsTr("How to find it")
                        onClicked: {
                            const why = Printing.openMakerPage(makerDialog.maker)
                            if (why !== "" && page.host) page.host.toast(why)
                        }
                    }
                }
            }
        }
    }
}
