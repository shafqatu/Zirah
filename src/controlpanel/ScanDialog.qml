import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Printers & Scanners › Scan (the canvas board "Control
// Panel: hardware and system", step "Scan"): the preview lies on the
// scanner's dark glass, with corners to drag to scan part of the page; where
// the pages are (the glass or the feeder) and the colours are picked by
// picture; the scan goes into Documents as a PDF (every page from the feeder
// in one), PNG or JPEG. The page opens it with openFor(); it sits over the
// whole window, under the window's menus so its drop-downs open above it.
Item {
    id: dlg
    property var host
    property bool open: false
    property string source: "glass"       // glass | feeder
    property string colours: "colour"     // colour | grey | bw
    property int dpi: 300
    property string format: "pdf"         // pdf | png | jpeg
    // The part of the glass to scan, as parts of its width and height
    property real cropX: 0
    property real cropY: 0
    property real cropW: 1
    property real cropH: 1
    property string savedPath: ""
    property int savedPages: 0
    property int clock: 0                 // the file name follows the time
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var opts: Scanning.options
    readonly property bool ready: Scanning.state === "" && Scanning.device !== "" && opts.glass !== undefined
    readonly property bool running: Scanning.state === "previewing" || Scanning.state === "scanning"
    readonly property bool cropped: cropX > 0.001 || cropY > 0.001 || cropW < 0.999 || cropH < 0.999
    readonly property string fileName: dlg.clock >= 0 ? Scanning.fileName(dlg.format) : ""

    // The dialog's own colours: on the theme's pop-up surface (dark in Glass)
    readonly property bool glassTheme: t.style === "glass"
    readonly property bool classic: t.style === "unix" || t.style === "gray"
    readonly property bool darkPop: Paint.isDark({ bg: t.popSolid })
    readonly property color tileBg: c.mono ? t.popSolid : darkPop ? Qt.rgba(1, 1, 1, 0.1) : classic ? t.cardBg : "#FFFFFF"
    readonly property color ringOff: c.mono ? t.text : darkPop ? Qt.rgba(1, 1, 1, 0.25) : classic ? (t.style === "unix" ? "#5E6373" : "#888888") : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.14)
    readonly property color ring: c.mono ? t.text : glassTheme ? "#FFFFFF" : t.accent
    readonly property color selBg: c.mono ? t.popSolid : glassTheme ? Qt.rgba(1, 1, 1, 0.18) : Paint.alpha(t.accent, darkPop ? 0.22 : 0.1)
    readonly property color link: c.mono ? t.text : glassTheme ? "#93C5FD" : t.accent
    readonly property color cropInk: c.mono ? "#000000" : glassTheme ? "#93C5FD" : "#60A5FA"
    // The same little landscape in each of the three colours (Mono: only black and white)
    readonly property var palettes: ({
        colour: { sky: "#7DD3FC", sun: "#FDE047", hillA: "#22C55E", hillB: "#15803D", ground: "#A3E635" },
        grey: { sky: "#D1D5DB", sun: "#F3F4F6", hillA: "#6B7280", hillB: "#4B5563", ground: "#9CA3AF" },
        bw: { sky: "#FFFFFF", sun: "#FFFFFF", hillA: "#000000", hillB: "#000000", ground: "#000000" }
    })
    function paletteFor(k) { return c.mono ? palettes.bw : palettes[k] }

    parent: host ? host.menu.parent : null
    x: 0; y: 0
    width: parent ? parent.width : 0
    height: parent ? parent.height : 0
    z: 90
    visible: open

    function openFor(hint) {
        savedPath = ""
        Scanning.clearError()
        open = true
        if (!Scanning.listed && Scanning.state === "") Scanning.list()
        if (hint) Scanning.pick(hint)
        Qt.callLater(() => { dlg.previewIfIdle(); card.forceActiveFocus() })
    }
    function close() {
        // A preview isn't wanted any more; a scan goes on and is saved
        if (Scanning.state === "previewing") Scanning.cancel()
        open = false
    }
    function previewIfIdle() {
        if (open && Scanning.state === "" && Scanning.device !== "" && Scanning.preview === "" && source === "glass" && opts.glass === true)
            Scanning.runPreview(colours)
    }
    // The scanner's choices are known: keep what was picked where it can
    function fitChoices() {
        if (opts.glass !== true && opts.feeder === true) source = "feeder"
        else if (opts.feeder !== true) source = "glass"
        const dpis = opts.dpis || []
        if (dpis.length > 0 && dpis.indexOf(dpi) < 0) {
            let best = dpis[0]
            for (const d of dpis) if (Math.abs(d - 300) < Math.abs(best - 300)) best = d
            dpi = best
        }
    }
    function startScan() {
        savedPath = ""
        Scanning.clearError()
        Scanning.scan({ source: source, colours: colours, dpi: dpi, format: format,
                        crop: source === "glass" && Scanning.preview !== "" && opts.crop === true && cropped ? { x: cropX, y: cropY, w: cropW, h: cropH } : {} })
    }
    function dpiLabel(d) {
        return d <= 200 ? qsTr("%1 dpi · quick, small files").arg(d) : d <= 400 ? qsTr("%1 dpi · documents").arg(d) : qsTr("%1 dpi · photos and fine detail").arg(d)
    }
    // A corner dragged to (fx, fy), as parts of the glass; never smaller than a twentieth
    function dragCorner(right, bottom, fx, fy) {
        const least = 0.05
        fx = Math.max(0, Math.min(1, fx)); fy = Math.max(0, Math.min(1, fy))
        let l = cropX, tp = cropY, r = cropX + cropW, b = cropY + cropH
        if (right) r = Math.max(l + least, fx); else l = Math.min(r - least, fx)
        if (bottom) b = Math.max(tp + least, fy); else tp = Math.min(b - least, fy)
        cropX = l; cropY = tp; cropW = r - l; cropH = b - tp
    }
    function wholePage() { cropX = 0; cropY = 0; cropW = 1; cropH = 1 }

    readonly property string device: Scanning.device
    onDeviceChanged: wholePage()
    Connections {
        target: Scanning
        function onOpened() { dlg.fitChoices(); dlg.previewIfIdle() }
        function onSaved(path, pages) {
            dlg.savedPath = path
            dlg.savedPages = pages
            dlg.clock++
            const name = path.substring(path.lastIndexOf("/") + 1)
            if (!dlg.open && dlg.host)
                dlg.host.toast(pages > 1 ? qsTr("%1 pages scanned, in Documents as %2.").arg(pages).arg(name) : qsTr("Scanned, in Documents as %1.").arg(name))
        }
    }
    Timer { interval: 20000; repeat: true; running: dlg.open; onTriggered: dlg.clock++ }

    // ---- pieces ----
    component FieldLabel: Text { color: dlg.t.text; font.family: dlg.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
    component LinkText: Text {
        id: lt
        signal clicked()
        color: dlg.link
        font.family: dlg.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Medium
        font.underline: dlg.c.mono || ltMouse.containsMouse || activeFocus
        activeFocusOnTab: true
        Accessible.role: Accessible.Link
        Accessible.name: text
        Keys.onReturnPressed: lt.clicked()
        Keys.onSpacePressed: lt.clicked()
        MouseArea { id: ltMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: lt.clicked() }
    }
    // A choice shown as a picture: picked, it gets the ring
    component PickTile: Rectangle {
        id: tile
        property bool on: false
        property bool usable: true
        property string name
        signal picked()
        radius: dlg.c.square ? 0 : 10
        color: on ? dlg.selBg : dlg.tileBg
        border.width: on ? 2 : 1
        border.color: on ? dlg.ring : dlg.ringOff
        opacity: usable ? 1 : 0.45
        activeFocusOnTab: usable
        Accessible.role: Accessible.RadioButton
        Accessible.name: name
        Accessible.checked: on
        Keys.onSpacePressed: if (usable) tile.picked()
        Keys.onReturnPressed: if (usable) tile.picked()
        Rectangle {   // keyboard focus
            visible: tile.activeFocus
            anchors.fill: parent; anchors.margins: -3
            radius: dlg.c.square ? 0 : tile.radius + 3
            color: "transparent"; border.width: 2; border.color: dlg.ring
        }
        MouseArea { anchors.fill: parent; enabled: tile.usable && !tile.on; cursorShape: Qt.PointingHandCursor; onClicked: tile.picked() }
    }
    // A line drawing in its own box (the design's 30 × 26 glass and feeder)
    component Drawing: Shape {
        id: drawing
        property string path
        property color ink: dlg.t.text
        property real box: 30
        property real lineWidth: 1.6
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: drawing.ink
            strokeWidth: drawing.lineWidth * drawing.width / drawing.box
            fillColor: "transparent"
            joinStyle: ShapePath.RoundJoin
            capStyle: ShapePath.RoundCap
            scale: Qt.size(drawing.width / drawing.box, drawing.width / drawing.box)
            PathSvg { path: drawing.path }
        }
    }
    // The little landscape: sky, sun, two hills and the ground
    component Landscape: Item {
        id: land
        property var pal
        clip: true
        Item {
            width: 236; height: 112
            scale: land.width / 236
            transformOrigin: Item.TopLeft
            Rectangle { anchors.fill: parent; color: land.pal.sky }
            Rectangle { x: 169; y: 15; width: 30; height: 30; radius: 15; color: land.pal.sun }
            Shape {
                anchors.fill: parent
                preferredRendererType: Shape.CurveRenderer
                ShapePath { strokeColor: "transparent"; fillColor: land.pal.hillA; PathSvg { path: "M0 112L58 46l34 34 30-42 52 74z" } }
                ShapePath { strokeColor: "transparent"; fillColor: land.pal.hillB; PathSvg { path: "M96 112l52-52 38 30 50-34v56z" } }
            }
            Rectangle { y: 98; width: 236; height: 14; color: land.pal.ground }
        }
    }
    // Outside the part to scan: dimmed (Mono: a checked half-tone, black and white only)
    component Dim: Item {
        id: dim
        Rectangle { anchors.fill: parent; visible: !dlg.c.mono; color: Qt.rgba(10 / 255, 15 / 255, 25 / 255, 0.42) }
        Canvas {
            anchors.fill: parent
            visible: dlg.c.mono && width > 0 && height > 0
            onWidthChanged: requestPaint()
            onHeightChanged: requestPaint()
            onVisibleChanged: requestPaint()
            onPaint: {
                const ctx = getContext("2d")
                ctx.reset()
                ctx.fillStyle = ctx.createPattern(dlg.t.text, Qt.Dense4Pattern)
                ctx.fillRect(0, 0, width, height)
            }
        }
    }
    // Segmented, in the pop-up's own colours
    component Choices: Rectangle {
        id: choices
        property var options: []
        property string current
        property string name
        signal picked(string value)
        height: 30
        radius: dlg.c.square ? 0 : 7
        color: dlg.t.segBg
        border.width: dlg.t.segBorder === "transparent" ? 0 : 1; border.color: dlg.t.segBorder
        Accessible.role: Accessible.Grouping
        Accessible.name: name
        Row {
            x: 2; y: 2
            width: parent.width - 4; height: parent.height - 4
            Repeater {
                model: choices.options
                delegate: Rectangle {
                    id: choice
                    required property var modelData
                    readonly property bool on: modelData.value === choices.current
                    width: parent.width / Math.max(1, choices.options.length); height: parent.height
                    radius: dlg.c.square ? 0 : 6
                    color: on ? dlg.t.segSelBg : (choiceMouse.containsMouse || activeFocus ? dlg.t.hover : "transparent")
                    border.width: on && dlg.t.bevel ? 1 : 0; border.color: dlg.t.segBorder
                    activeFocusOnTab: true
                    Accessible.role: Accessible.RadioButton
                    Accessible.name: modelData.label
                    Accessible.checked: on
                    Keys.onSpacePressed: choices.picked(modelData.value)
                    Text { anchors.centerIn: parent; text: choice.modelData.label; color: choice.on ? dlg.t.segSelText : dlg.t.segText
                           font.family: dlg.t.font; font.pixelSize: Theme.fs(12); font.weight: choice.on ? Font.DemiBold : Font.Normal }
                    MouseArea { id: choiceMouse; anchors.fill: parent; hoverEnabled: true; onClicked: choices.picked(choice.modelData.value) }
                }
            }
        }
    }

    // ================= The dialog =================
    Rectangle { anchors.fill: parent; color: Qt.rgba(0, 0, 0, 0.25) }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons }   // modal

    readonly property real bedH: Math.max(260, Math.min(486, height - 40 - 36 - 28))
    readonly property real bedW: Math.min(Math.round(bedH * 380 / 486), (card.width - 60) * 0.47)

    Glass {
        id: card
        kind: "menu"
        anchors.centerIn: parent
        width: Math.min(848, dlg.width - 32)
        height: Math.min(dlg.height - 24, Math.max(glassSide.implicitHeight, choicesTop.implicitHeight + 18 + choicesBottom.implicitHeight) + 36)
        focus: true
        // Escape closes this, not the page under it (the window's shortcut)
        Keys.onShortcutOverride: (event) => event.accepted = event.key === Qt.Key_Escape
        Keys.onEscapePressed: dlg.close()
        Accessible.role: Accessible.Dialog
        Accessible.name: qsTr("Scan")

        // ---- Left: the scanner's glass ----
        Column {
            id: glassSide
            x: 20; y: 18
            width: dlg.bedW
            spacing: 8
            Rectangle {
                id: bed
                width: parent.width; height: dlg.bedH
                radius: dlg.c.square ? 0 : 7
                clip: true
                color: dlg.c.mono ? dlg.t.popSolid : dlg.glassTheme ? Qt.rgba(0, 0, 0, 0.28) : dlg.classic ? "#5E6373" : "#2B3546"
                border.width: dlg.c.mono ? 1 : 0; border.color: dlg.t.text
                Accessible.role: Accessible.Graphic
                Accessible.name: Scanning.preview !== "" ? qsTr("The preview of what’s on the glass") : qsTr("The scanner’s glass")
                // Dark glass, lit from above
                Rectangle {
                    visible: !dlg.c.mono && !dlg.glassTheme && !dlg.classic
                    anchors.fill: parent; radius: parent.radius
                    gradient: Gradient {
                        GradientStop { position: 0; color: "#445167" }
                        GradientStop { position: 1; color: "#1E2633" }
                    }
                }
                Rectangle {   // a glare across it
                    visible: !dlg.c.mono
                    x: -parent.width * 0.4; y: -parent.height * 0.25
                    width: parent.width * 0.7; height: parent.height * 1.5
                    rotation: 18
                    gradient: Gradient {
                        orientation: Gradient.Horizontal
                        GradientStop { position: 0; color: Qt.rgba(1, 1, 1, 0) }
                        GradientStop { position: 0.5; color: Qt.rgba(1, 1, 1, 0.08) }
                        GradientStop { position: 1; color: Qt.rgba(1, 1, 1, 0) }
                    }
                }

                // The glass's scanning area, in its own proportions
                Item {
                    id: area
                    visible: dlg.source === "glass"
                    readonly property real aspect: dlg.opts.width > 0 && dlg.opts.height > 0 ? dlg.opts.width / dlg.opts.height : 215.9 / 297
                    width: Math.min(bed.width - 72, (bed.height - 60) * aspect)
                    height: width / aspect
                    anchors.centerIn: parent
                    Rectangle {   // the page's shadow on the glass
                        visible: preview.visible
                        x: dlg.c.mono ? 2 : 0; y: dlg.c.mono ? 2 : 6
                        width: parent.width; height: parent.height
                        color: dlg.c.mono ? "#000000" : Qt.rgba(0, 0, 0, 0.35)
                    }
                    Rectangle {
                        visible: !preview.visible
                        anchors.fill: parent
                        color: "transparent"
                        border.width: 1; border.color: dlg.c.mono ? dlg.t.text : Qt.rgba(1, 1, 1, 0.22)
                    }
                    Image {
                        id: preview
                        anchors.fill: parent
                        source: Scanning.preview
                        visible: Scanning.preview !== "" && status === Image.Ready
                        fillMode: Image.Stretch
                        cache: false
                        smooth: true
                        asynchronous: true
                    }
                    Text {
                        visible: !preview.visible
                        anchors.centerIn: parent
                        width: parent.width - 40
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: Scanning.state === "listing" ? qsTr("Looking for scanners…")
                            : Scanning.state === "opening" ? qsTr("Getting the scanner ready…")
                            : Scanning.state === "previewing" ? qsTr("Previewing…")
                            : Scanning.device === "" ? qsTr("No scanner chosen")
                            : qsTr("Put the page face down on the glass, then Preview.")
                        color: dlg.c.mono ? dlg.t.text : Qt.rgba(1, 1, 1, 0.75)
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    // The scanner's light passing under the page
                    Rectangle {
                        visible: Scanning.state === "previewing" && Scanning.progress >= 0
                        width: parent.width; height: 3
                        y: Math.max(0, Math.min(1, Scanning.progress)) * (parent.height - height)
                        color: dlg.cropInk
                        opacity: 0.9
                    }

                    // ---- The part to scan ----
                    Item {
                        id: crop
                        anchors.fill: parent
                        visible: preview.visible && dlg.opts.crop === true
                        readonly property real l: dlg.cropX * width
                        readonly property real tp: dlg.cropY * height
                        readonly property real r: (dlg.cropX + dlg.cropW) * width
                        readonly property real b: (dlg.cropY + dlg.cropH) * height
                        Dim { x: 0; y: 0; width: crop.width; height: crop.tp }
                        Dim { x: 0; y: crop.b; width: crop.width; height: crop.height - crop.b }
                        Dim { x: 0; y: crop.tp; width: crop.l; height: crop.b - crop.tp }
                        Dim { x: crop.r; y: crop.tp; width: crop.width - crop.r; height: crop.b - crop.tp }
                        Rectangle {
                            x: crop.l; y: crop.tp
                            width: crop.r - crop.l; height: crop.b - crop.tp
                            color: "transparent"
                            border.width: 2; border.color: dlg.cropInk
                            Accessible.role: Accessible.Graphic
                            Accessible.name: dlg.cropped ? qsTr("Part of the page to scan") : qsTr("The whole page is scanned")
                            // Drag inside to move it
                            MouseArea {
                                anchors.fill: parent; anchors.margins: 10
                                enabled: !dlg.running
                                cursorShape: Qt.SizeAllCursor
                                property point start
                                property real fromX
                                property real fromY
                                onPressed: (e) => { start = mapToItem(crop, e.x, e.y); fromX = dlg.cropX; fromY = dlg.cropY }
                                onPositionChanged: (e) => {
                                    const p = mapToItem(crop, e.x, e.y)
                                    dlg.cropX = Math.max(0, Math.min(1 - dlg.cropW, fromX + (p.x - start.x) / crop.width))
                                    dlg.cropY = Math.max(0, Math.min(1 - dlg.cropH, fromY + (p.y - start.y) / crop.height))
                                }
                            }
                        }
                        Repeater {
                            model: [{ right: false, bottom: false }, { right: true, bottom: false }, { right: false, bottom: true }, { right: true, bottom: true }]
                            delegate: Rectangle {
                                id: handle
                                required property var modelData
                                width: 12; height: 12
                                radius: dlg.c.square ? 0 : 6
                                x: (modelData.right ? crop.r : crop.l) - 6
                                y: (modelData.bottom ? crop.b : crop.tp) - 6
                                color: "#FFFFFF"
                                border.width: 2; border.color: dlg.cropInk
                                MouseArea {
                                    anchors.fill: parent; anchors.margins: -8
                                    enabled: !dlg.running
                                    cursorShape: handle.modelData.right === handle.modelData.bottom ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
                                    onPositionChanged: (e) => {
                                        const p = mapToItem(crop, e.x, e.y)
                                        dlg.dragCorner(handle.modelData.right, handle.modelData.bottom, p.x / crop.width, p.y / crop.height)
                                    }
                                }
                            }
                        }
                    }
                }

                // The feeder: no preview from it
                Column {
                    visible: dlg.source === "feeder"
                    anchors.centerIn: parent
                    width: parent.width - 60
                    spacing: 16
                    Drawing {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: 96; height: 84
                        lineWidth: 1.2
                        ink: dlg.c.mono ? dlg.t.text : Qt.rgba(1, 1, 1, 0.75)
                        path: "M7 2h16v8H7z M2 12h26v11H2z M7 17h7"
                    }
                    Text {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        text: dlg.format === "pdf" ? qsTr("Put the pages in the feeder. Every page in it is scanned, into one PDF. There’s no preview from the feeder.")
                                                   : qsTr("Put the pages in the feeder. Every page in it is scanned, each to its own picture. There’s no preview from the feeder.")
                        color: dlg.c.mono ? dlg.t.text : Qt.rgba(1, 1, 1, 0.8)
                        font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                }
            }
            Item {
                width: parent.width; height: 18
                Row {
                    visible: dlg.source === "glass" && dlg.opts.crop === true
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 13; lineWidth: 2; color: dlg.t.muted; path: "M6 2v14a2 2 0 0 0 2 2h14 M2 6h14a2 2 0 0 1 2 2v14" }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Drag the corners to scan part of the page.")
                           color: dlg.t.muted; font.family: dlg.t.font; font.pixelSize: Theme.fs(11.5) }
                }
                LinkText {
                    visible: dlg.source === "glass" && dlg.cropped
                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                    text: qsTr("Whole page")
                    onClicked: dlg.wholePage()
                }
            }
        }

        // ---- Right: the choices ----
        Item {
            id: choicesSide
            x: glassSide.x + glassSide.width + 20; y: 18
            width: card.width - x - 20
            height: card.height - 36

            Column {
                id: choicesTop
                width: parent.width
                spacing: 13
                Item {
                    width: parent.width; height: 24
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Scan"); color: dlg.t.text; font.family: dlg.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.DemiBold
                           Accessible.role: Accessible.Heading; Accessible.name: text }
                    // How the scanner is
                    Rectangle {
                        id: pill
                        readonly property var st: {
                            const s = Scanning.state
                            if (s === "listing") return { words: qsTr("Looking…"), kind: "" }
                            if (s === "opening") return { words: qsTr("Getting ready…"), kind: "" }
                            if (s === "previewing") return { words: qsTr("Previewing…"), kind: "busy" }
                            if (s === "scanning") return { words: Scanning.page > 1 ? qsTr("Page %1…").arg(Scanning.page) : qsTr("Scanning…"), kind: "busy" }
                            if (s === "saving") return { words: qsTr("Saving…"), kind: "busy" }
                            if (Scanning.listed && Scanning.scanners.length === 0) return { words: qsTr("None found"), kind: "" }
                            if (Scanning.trouble) return { words: qsTr("Not answering"), kind: "bad" }
                            if (dlg.ready) return { words: qsTr("Ready"), kind: "ok" }
                            return { words: "", kind: "" }
                        }
                        readonly property color hueC: st.kind === "ok" ? dlg.t.okDot : st.kind === "bad" ? dlg.t.danger : st.kind === "busy" ? dlg.t.accent : dlg.t.muted
                        visible: st.words !== ""
                        anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                        width: pillRow.implicitWidth + 16; height: 22
                        radius: dlg.c.square ? 0 : 11
                        color: dlg.c.mono ? dlg.t.popSolid : Paint.alpha(hueC, dlg.darkPop ? 0.22 : 0.13)
                        border.width: dlg.c.mono ? 1 : 0; border.color: dlg.t.text
                        Accessible.role: Accessible.StaticText
                        Accessible.name: st.words
                        Row {
                            id: pillRow
                            anchors.centerIn: parent
                            spacing: 6
                            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: dlg.c.square ? 0 : 3.5; color: dlg.c.mono ? dlg.t.text : pill.hueC }
                            Text { text: pill.st.words; font.family: dlg.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                                   color: dlg.c.mono ? dlg.t.text : dlg.darkPop ? Paint.mix(pill.hueC, "#FFFFFF", 0.55) : Paint.mix(pill.hueC, "#000000", 0.25) }
                        }
                    }
                }

                // Which scanner
                Dropdown {
                    visible: Scanning.scanners.length > 0
                    width: parent.width; height: 32; fontSize: 12.5
                    enabled: Scanning.state === ""
                    menu: dlg.host ? dlg.host.menu : null
                    options: Scanning.scanners.map((s) => ({ value: s.device, label: s.label })).concat([{ value: "", label: qsTr("Look for scanners again") }])
                    current: Scanning.device
                    onPicked: (v) => { if (v === "") Scanning.list(); else Scanning.choose(v) }
                }
                Column {
                    visible: Scanning.scanners.length === 0
                    width: parent.width
                    spacing: 4
                    Text {
                        width: parent.width; wrapMode: Text.Wrap
                        text: Scanning.state === "listing" ? qsTr("Looking for scanners on this network and plugged in. This takes a few seconds.")
                                                           : qsTr("No scanners found. Turn the scanner on, on this network or plugged in, then look again.")
                        color: dlg.t.muted; font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5)
                    }
                    LinkText { visible: Scanning.state === ""; text: qsTr("Look again"); onClicked: Scanning.list() }
                }

                // From the glass or the feeder
                Column {
                    width: parent.width
                    spacing: 6
                    FieldLabel { text: qsTr("From") }
                    Row {
                        width: parent.width
                        spacing: 8
                        Accessible.role: Accessible.Grouping
                        Accessible.name: qsTr("From")
                        Repeater {
                            model: [{ value: "glass", label: qsTr("The glass"), sub: qsTr("One page at a time"), path: "M2 15h26v8H2z M2 15l3-10h20l3 10 M7 19h7" },
                                    { value: "feeder", label: qsTr("The feeder"), sub: dlg.format === "pdf" ? qsTr("Many pages, one PDF") : qsTr("Many pages, one file each"),
                                      path: "M7 2h16v8H7z M2 12h26v11H2z M7 17h7" }]
                            delegate: PickTile {
                                id: fromTile
                                required property var modelData
                                width: (parent.width - 8) / 2; height: 52
                                name: modelData.label
                                on: dlg.source === modelData.value
                                usable: (modelData.value === "glass" ? dlg.opts.glass !== false : dlg.opts.feeder === true) && !dlg.running
                                onPicked: { dlg.source = modelData.value; dlg.previewIfIdle() }
                                Row {
                                    x: 12; anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - 24
                                    spacing: 10
                                    Drawing { anchors.verticalCenter: parent.verticalCenter; width: 30; height: 26; path: fromTile.modelData.path }
                                    Column {
                                        anchors.verticalCenter: parent.verticalCenter
                                        width: parent.width - 40
                                        Text { width: parent.width; elide: Text.ElideRight; text: fromTile.modelData.label; color: dlg.t.text
                                               font.family: dlg.t.font; font.pixelSize: Theme.fs(12.5); font.weight: fromTile.on ? Font.DemiBold : Font.Normal }
                                        Text { width: parent.width; elide: Text.ElideRight; text: fromTile.modelData.sub; color: dlg.t.muted
                                               font.family: dlg.t.font; font.pixelSize: Theme.fs(10.5) }
                                    }
                                }
                            }
                        }
                    }
                }

                // Colours, as the same picture three ways
                Column {
                    width: parent.width
                    spacing: 6
                    FieldLabel { text: qsTr("Colours") }
                    Row {
                        width: parent.width
                        spacing: 8
                        Accessible.role: Accessible.Grouping
                        Accessible.name: qsTr("Colours")
                        Repeater {
                            model: [{ value: "colour", label: qsTr("Colour") }, { value: "grey", label: qsTr("Grey") }, { value: "bw", label: qsTr("Black and white") }]
                            delegate: PickTile {
                                id: colourTile
                                required property var modelData
                                width: (parent.width - 16) / 3; height: colourCol.implicitHeight + 12
                                name: modelData.label
                                on: dlg.colours === modelData.value
                                usable: !dlg.running
                                onPicked: { dlg.colours = modelData.value; Scanning.showAs(modelData.value) }
                                Column {
                                    id: colourCol
                                    anchors.centerIn: parent
                                    spacing: 5
                                    Landscape {
                                        anchors.horizontalCenter: parent.horizontalCenter
                                        width: Math.min(96, colourTile.width - 14); height: Math.round(width * 46 / 96)
                                        pal: dlg.paletteFor(colourTile.modelData.value)
                                    }
                                    Text { anchors.horizontalCenter: parent.horizontalCenter; text: colourTile.modelData.label; color: dlg.t.text
                                           font.family: dlg.t.font; font.pixelSize: Theme.fs(11.5); font.weight: colourTile.on ? Font.DemiBold : Font.Normal }
                                }
                            }
                        }
                    }
                }

                // Detail, and what to save as
                Row {
                    width: parent.width
                    spacing: 10
                    Column {
                        width: (parent.width - 10) / 2
                        spacing: 6
                        FieldLabel { text: qsTr("Detail") }
                        Dropdown {
                            width: parent.width; height: 30; fontSize: 12.5
                            enabled: (dlg.opts.dpis || []).length > 0 && !dlg.running
                            menu: dlg.host ? dlg.host.menu : null
                            options: (dlg.opts.dpis || []).map((d) => ({ value: d, label: dlg.dpiLabel(d) }))
                            current: dlg.dpi
                            text: (dlg.opts.dpis || []).length > 0 ? labelFor(current) : qsTr("As the scanner does it")
                            onPicked: (v) => dlg.dpi = v
                        }
                    }
                    Column {
                        width: (parent.width - 10) / 2
                        spacing: 6
                        FieldLabel { text: qsTr("Save as") }
                        Choices {
                            width: parent.width
                            name: qsTr("Save as")
                            enabled: !dlg.running
                            options: [{ value: "pdf", label: qsTr("PDF") }, { value: "png", label: qsTr("PNG") }, { value: "jpeg", label: qsTr("JPEG") }]
                            current: dlg.format
                            onPicked: (v) => dlg.format = v
                        }
                    }
                }
            }

            Column {
                id: choicesBottom
                anchors.bottom: parent.bottom
                width: parent.width
                spacing: 10
                // How far it's got
                Column {
                    visible: Scanning.state === "scanning" || Scanning.state === "saving"
                    width: parent.width
                    spacing: 5
                    Text {
                        id: progressWords
                        text: Scanning.state === "saving" ? qsTr("Saving in Documents…")
                            : Scanning.progress >= 0 ? qsTr("Scanning page %1 · %2%").arg(Math.max(1, Scanning.page)).arg(Math.round(Scanning.progress * 100))
                            : qsTr("Scanning page %1").arg(Math.max(1, Scanning.page))
                        color: dlg.t.text; font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Rectangle {
                        width: parent.width; height: 6
                        radius: dlg.c.square ? 0 : 3
                        color: dlg.c.mono ? dlg.t.popSolid : Paint.alpha(dlg.t.text, 0.15)
                        border.width: dlg.c.mono ? 1 : 0; border.color: dlg.t.text
                        Accessible.role: Accessible.ProgressBar
                        Accessible.name: progressWords.text
                        Rectangle {
                            height: parent.height; radius: parent.radius
                            width: parent.width * (Scanning.state === "saving" ? 1 : Math.max(0, Scanning.progress))
                            color: dlg.c.mono ? dlg.t.text : dlg.t.accent
                        }
                    }
                }
                // Where it goes
                Rectangle {
                    width: parent.width; height: fileRow.implicitHeight + 18
                    radius: dlg.c.square ? 0 : 7
                    color: dlg.glassTheme ? Qt.rgba(1, 1, 1, 0.08) : dlg.c.mono ? "transparent" : dlg.classic ? Qt.rgba(0, 0, 0, 0.06) : dlg.darkPop ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.04)
                    Row {
                        id: fileRow
                        x: 10; y: 9
                        width: parent.width - 20
                        spacing: 8
                        FxIcon { anchors.verticalCenter: parent.verticalCenter; iconId: "documents"; size: 24 }
                        Column {
                            anchors.verticalCenter: parent.verticalCenter
                            width: parent.width - 32 - (openLink.visible ? openLink.width + 8 : 0)
                            Text {
                                width: parent.width; elide: Text.ElideMiddle
                                text: dlg.savedPath !== "" ? (dlg.savedPages > 1 ? qsTr("Saved: %1 · %2 pages") : qsTr("Saved: %1"))
                                                             .arg(dlg.savedPath.substring(dlg.savedPath.lastIndexOf("/") + 1)).arg(dlg.savedPages)
                                                           : dlg.fileName
                                color: dlg.t.text; font.family: dlg.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                            }
                            Text {
                                width: parent.width; wrapMode: Text.Wrap
                                text: dlg.format === "pdf" ? qsTr("In Documents. Pages from the feeder go into the same PDF.")
                                                           : qsTr("In Documents. Pages from the feeder are saved one file each.")
                                color: dlg.t.muted; font.family: dlg.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                        LinkText {
                            id: openLink
                            visible: dlg.savedPath !== ""
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Open")
                            onClicked: {
                                const why = Scanning.open(dlg.savedPath)
                                if (why && dlg.host) dlg.host.toast(why)
                            }
                        }
                    }
                }
                Text {
                    visible: Scanning.error !== ""
                    width: parent.width; wrapMode: Text.Wrap
                    text: Scanning.error
                    color: dlg.c.mono ? dlg.t.text : dlg.darkPop ? Paint.mix(dlg.t.danger, "#FFFFFF", 0.35) : dlg.t.danger
                    font.family: dlg.t.font; font.pixelSize: Theme.fs(12)
                    Accessible.role: Accessible.AlertMessage
                    Accessible.name: text
                }
                Row {
                    anchors.right: parent.right
                    spacing: 8
                    PushButton { height: 32; text: qsTr("Close"); onClicked: dlg.close() }
                    PushButton {
                        height: 32
                        text: Scanning.preview !== "" ? qsTr("Preview again") : qsTr("Preview")
                        enabled: dlg.ready && dlg.source === "glass" && dlg.opts.glass === true
                        onClicked: Scanning.runPreview(dlg.colours)
                    }
                    PushButton {
                        height: 32; padding: 20
                        primary: !dlg.running
                        danger: dlg.running
                        text: dlg.running ? qsTr("Stop") : qsTr("Scan")
                        enabled: dlg.running || (dlg.ready && (dlg.source === "glass" ? dlg.opts.glass === true : dlg.opts.feeder === true))
                        onClicked: dlg.running ? Scanning.cancel() : dlg.startScan()
                    }
                }
            }
        }
    }
}
