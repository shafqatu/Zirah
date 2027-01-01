import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint

// Control Panel › Hardware: every part of this computer and its driver. At
// the top, the computer drawn as a board: its processor with a square for
// each core, the memory sticks filled as far as memory is in use, the
// graphics, the disk (locked when encrypted) and the ports, each lit when
// it's there and counted; a part takes you to its card. Under it, the
// firmware (fwupd's security ladder, this computer's firmware and where each
// part's updates come from: HwFirmware.qml), each kind of part with the
// driver each one uses, and a report to share. The disk opens Hardware ›
// Storage (each disk's health: HwStorage.qml; --page hardware/storage, or
// hardware/storage/<disk> for one disk's every reading).
Column {
    id: page
    property var host
    spacing: 14
    // "" (this page) or "storage"; storageKey: one disk's every reading
    property string view: ""
    property string storageKey: ""
    function go(v) {
        const parts = (v || "").split("/")
        view = parts[0] === "storage" ? "storage" : ""
        storageKey = parts[0] === "storage" ? (parts[1] || "") : ""
        let p = page.parent
        while (p && p.contentY === undefined) p = p.parent
        if (p) p.contentY = 0
    }
    onHostChanged: if (host && host.subPage) Qt.callLater(() => page.go(host.subPage))
    Connections {
        target: ControlPanel
        function onPageRequested(p) {
            if (p === "hardware") page.go("")
            else if (p.startsWith("hardware/")) page.go(p.slice(9))
        }
    }
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property color hueColor: "#334155"
    readonly property var hue: Paint.hue(hueColor, t, c)
    readonly property var f: Hardware.facts || ({})
    readonly property real memFrac: f.memTotal > 0 ? Math.min(1, f.memUsed / f.memTotal) : 0

    function count(key) {
        const g = Hardware.groups.find((x) => x.key === key)
        return g ? g.rows.length : 0
    }
    function show(key) {
        if (key === "Storage") { go("storage"); return }
        const i = Hardware.groups.findIndex((x) => x.key === key)
        if (i >= 0 && page.host) page.host.scrollToItem(groups.itemAt(i))
    }
    function humanSize(bytes) {
        if (!(bytes > 0)) return ""
        const units = ["B", "kB", "MB", "GB", "TB"]
        let v = bytes, i = 0
        while (v >= 1000 && i < units.length - 1) { v /= 1000; ++i }
        return (v < 10 && i > 0 ? v.toFixed(1) : Math.round(v)) + " " + units[i]
    }

    readonly property var glyphs: ({
        "Processor": "M8 8h8v8H8z M5 5h14v14H5z M9 2v3 M15 2v3 M9 19v3 M15 19v3 M2 9h3 M2 15h3 M19 9h3 M19 15h3",
        "Memory": "M3 8h18v8H3z M7 8v8 M11 8v8 M15 8v8 M6 16v3 M18 16v3",
        "Graphics": "M3 6h18v12H3z M9 12a3 3 0 1 0 6 0a3 3 0 1 0-6 0 M3 18v2",
        "Storage": "M5 5h14l2 7v6H3v-6z M3 12h18 M7 15.5h.01",
        "Network": "M2 9a15 15 0 0 1 20 0 M5 12.5a10 10 0 0 1 14 0 M8.5 16a5 5 0 0 1 7 0 M12 19.5h.01",
        "Sound and camera": "M4 10v4h4l5 4V6L8 10z M16 9a4 4 0 0 1 0 6 M19 6a8 8 0 0 1 0 12",
        "USB devices": "M9 3h6v5H9z M7 8h10v9a4 4 0 0 1-4 4h-2a4 4 0 0 1-4-4z",
        "USB controllers": "M4 7h16v10H4z M8 11h2 M14 11h2 M8 14h8",
        "Other devices": "M4 4h7v7H4z M13 4h7v7h-7z M4 13h7v7H4z M13 13h7v7h-7z",
        "Firmware": "M6 3h12v18H6z M9 7h6 M9 11h6 M9 15h3" })

    // ---- Pieces ----------------------------------------------------------------
    component Glyph: Shape {
        property string d
        property color ink
        property real px: 18
        property real stroke: 2
        width: px; height: px
        preferredRendererType: Shape.CurveRenderer
        ShapePath { scale: Qt.size(px / 24, px / 24); strokeColor: ink; strokeWidth: stroke; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin; PathSvg { path: d } }
    }
    // A status pill: a dot and words, tinted by how it is
    component Pill: Rectangle {
        id: pill
        property string text
        property string kind: "none"        // ok | warn | bad | none
        readonly property color tone: kind === "ok" ? page.c.ok : kind === "warn" ? page.c.warn : kind === "bad" ? page.c.bad : page.c.muted
        width: pillRow.implicitWidth + 18; height: 22
        radius: page.c.square ? 0 : 11
        color: page.c.mono ? page.c.bg : Paint.alpha(tone, kind === "none" ? 0.1 : 0.14)
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        Row {
            id: pillRow
            anchors.centerIn: parent
            spacing: 6
            Rectangle { anchors.verticalCenter: parent.verticalCenter; width: 7; height: 7; radius: page.c.square ? 0 : 3.5; color: page.c.mono ? page.c.text : pill.tone }
            Text { anchors.verticalCenter: parent.verticalCenter; text: pill.text; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Medium }
        }
    }
    // A part on the board: lit when it's there, with its count; clicked, its card
    component Part: Rectangle {
        id: part
        property bool lit: true
        property string key
        property string label
        property string sub
        default property alias inside: partInner.data
        radius: page.c.square ? 0 : 5
        color: page.c.mono ? page.c.bg : lit ? Paint.alpha(board.litColor, 0.14) : Paint.alpha("#FFFFFF", 0.04)
        border.width: lit ? 1.5 : 1
        border.color: page.c.mono ? page.c.text : lit ? Paint.alpha(board.litColor, partMouse.containsMouse ? 1 : 0.75) : board.edge
        Item { id: partInner; anchors.fill: parent }
        MouseArea {
            id: partMouse
            anchors.fill: parent
            hoverEnabled: true
            enabled: part.key !== "" && (page.count(part.key) > 0 || part.key === "Storage")
            cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor
            onClicked: page.show(part.key)
        }
        Accessible.role: partMouse.enabled ? Accessible.Button : Accessible.Graphic
        Accessible.name: part.label + (part.sub ? ", " + part.sub : "")
        // Its name and count, also for a part that isn't there
        HoverHandler { id: partHover }
        HoverTip { target: part; hovered: partHover.hovered; text: part.label + (part.sub ? ", " + part.sub : "") }
    }
    // (given a width, longer words get smaller letters, then "…": the board's parts are drawn to size)
    component BoardText: Text {
        color: board.fg; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold
        fontSizeMode: Text.HorizontalFit; minimumPixelSize: Math.round(Theme.fs(8)); elide: Text.ElideRight
    }
    component BoardSub: Text {
        color: board.fgMuted; font.family: page.t.font; font.pixelSize: Theme.fs(9.5)
        fontSizeMode: Text.HorizontalFit; minimumPixelSize: Math.round(Theme.fs(7.5)); elide: Text.ElideRight
    }

    // ---- Hardware › Storage: the disks' health ------------------------------------------
    Loader {
        active: page.view === "storage"
        visible: active
        width: parent.width
        source: "HwStorage.qml"
        onLoaded: {
            item.host = Qt.binding(() => page.host)
            item.hwPage = page
            item.key = Qt.binding(() => page.storageKey)
        }
    }

    Text {
        visible: !Hardware.ready && page.view === ""
        text: qsTr("Looking at this computer…")
        color: page.c.muted
        font.family: page.t.font; font.pixelSize: Theme.fs(13)
    }

    // ---- The picture -------------------------------------------------------------
    PageHero {
        id: hero
        visible: Hardware.ready && page.view === ""
        width: parent.width
        hue: page.hueColor
        padding: 18
        // Side by side, or the picture above the words when the window is narrow
        Grid {
            id: heroRow
            width: parent.width
            columns: width >= 600 ? 2 : 1
            verticalItemAlignment: Grid.AlignVCenter
            spacing: 20

            // This computer, drawn as a board
            Rectangle {
                id: board
                readonly property color litColor: page.c.mono ? page.c.text : (page.t.style === "gray" || page.t.style === "unix") ? "#A5D8F3" : "#7DD3FC"
                // Mono draws it black on white, like its other pictures
                readonly property color fg: page.c.mono ? page.c.text : hero.d.text
                readonly property color fgMuted: page.c.mono ? page.c.text : hero.d.muted
                readonly property color edge: page.c.mono ? page.c.text : hero.d.chipBorder
                width: 340; height: 212
                radius: page.c.square ? 0 : 12
                border.width: page.c.mono ? 2 : 1
                border.color: page.c.mono ? page.c.text : Paint.alpha("#000000", 0.25)
                gradient: Gradient {
                    GradientStop { position: 0; color: page.c.mono ? page.c.bg : hero.d.a }
                    GradientStop { position: 1; color: page.c.mono ? page.c.bg : hero.d.b }
                }
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("This computer: %1, %2 of memory, %3 of storage").arg(page.f.cores ? qsTr("%1 cores").arg(page.f.cores) : "").arg(page.f.memTotalText || "").arg(page.humanSize(page.f.storageTotal))

                // Traces between the parts
                Shape {
                    anchors.fill: parent
                    visible: !page.c.mono
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: hero.d.soft; strokeWidth: 2; fillColor: "transparent"; capStyle: ShapePath.RoundCap; joinStyle: ShapePath.RoundJoin
                        PathSvg { path: "M108 60 H124 M108 84 H124 M60 112 V138 M84 112 V124 H200 V140 M184 60 H200 M226 98 V124 M296 98 V140 M20 180 H10 V20 H40" }
                    }
                }
                // Mounting holes
                Repeater {
                    model: [[8, 8], [324, 8], [8, 196], [324, 196]]
                    delegate: Rectangle {
                        required property var modelData
                        visible: !page.c.mono
                        x: modelData[0]; y: modelData[1]; width: 8; height: 8; radius: 4
                        color: "transparent"; border.width: 1.5; border.color: board.edge
                    }
                }

                // The processor: a square for each core
                Part {
                    id: cpu
                    key: "Processor"
                    label: qsTr("Processor")
                    sub: page.f.cpuModel || ""
                    x: 22; y: 22; width: 88; height: 88
                    lit: true
                    // Pins
                    Repeater {
                        model: 7
                        delegate: Item {
                            required property int index
                            Rectangle { x: 10 + index * 11; y: -5; width: 3; height: 4; color: board.edge }
                            Rectangle { x: 10 + index * 11; y: 89; width: 3; height: 4; color: board.edge }
                            Rectangle { x: -5; y: 10 + index * 11; width: 4; height: 3; color: board.edge }
                            Rectangle { x: 89; y: 10 + index * 11; width: 4; height: 3; color: board.edge }
                        }
                    }
                    Grid {
                        id: cores
                        readonly property int n: Math.max(1, Math.min(64, page.f.cores || 1))
                        readonly property int cols: Math.ceil(Math.sqrt(n))
                        readonly property real cell: Math.floor((60 - (cols - 1) * 3) / cols)
                        anchors.centerIn: parent
                        columns: cols
                        spacing: 3
                        Repeater {
                            model: cores.n
                            delegate: Rectangle {
                                width: cores.cell; height: cores.cell
                                radius: page.c.square ? 0 : Math.min(3, cores.cell / 4)
                                color: board.litColor
                                opacity: page.c.mono ? 1 : 0.9
                            }
                        }
                    }
                }
                BoardText { x: 22; y: 116; text: page.f.cores === 1 ? qsTr("1 core") : qsTr("%1 cores").arg(page.f.cores || "?") }
                BoardSub { x: 22; y: 131; width: 96; elide: Text.ElideRight; text: page.f.threads && page.f.threads !== page.f.cores ? qsTr("%1 threads").arg(page.f.threads) : (page.f.arch || "") }

                // Memory: four sticks, filled as far as memory is in use
                Item {
                    x: 126; y: 20; width: 56; height: 104
                    Accessible.role: Accessible.Graphic
                    Accessible.name: qsTr("Memory: %1, %2 in use").arg(page.f.memTotalText || "").arg(page.f.memUsedText || "")
                    Row {
                        spacing: 4
                        Repeater {
                            model: 4
                            delegate: Rectangle {
                                width: 11; height: 92
                                radius: page.c.square ? 0 : 2
                                color: page.c.mono ? page.c.bg : Paint.alpha("#FFFFFF", 0.06)
                                border.width: 1; border.color: page.c.mono ? board.fg : Paint.alpha(board.litColor, 0.6)
                                Rectangle {
                                    anchors.bottom: parent.bottom; anchors.bottomMargin: 2; x: 2
                                    width: parent.width - 4
                                    height: Math.max(2, (parent.height - 4) * page.memFrac)
                                    radius: page.c.square ? 0 : 1
                                    color: board.litColor
                                }
                                // Its chips
                                Column {
                                    x: 3; y: 8; spacing: 9
                                    Repeater { model: 4; delegate: Rectangle { width: 5; height: 10; color: Paint.alpha(page.c.mono ? board.fg : "#FFFFFF", page.c.mono ? 0 : 0.18); border.width: page.c.mono ? 1 : 0; border.color: board.fg } }
                                }
                            }
                        }
                    }
                }
                BoardText { x: 126; y: 116; width: Math.min(implicitWidth, 200 - 126 - 6); text: page.f.memTotalText || "" }
                BoardSub { x: 126; y: 131; width: Math.min(implicitWidth, 200 - 126 - 6); text: qsTr("%1% in use").arg(Math.round(page.memFrac * 100)) }

                // Graphics
                Part {
                    key: "Graphics"
                    label: qsTr("Graphics")
                    sub: page.f.gpus === 1 ? qsTr("1 GPU") : qsTr("%1 GPUs").arg(page.f.gpus || 0)
                    lit: page.f.gpus > 0
                    x: 200; y: 22; width: 118; height: 58
                    Rectangle {
                        id: fan
                        x: 10; anchors.verticalCenter: parent.verticalCenter
                        width: 38; height: 38; radius: 19
                        color: "transparent"; border.width: 1.5; border.color: page.f.gpus > 0 ? board.litColor : board.edge
                        Shape {
                            anchors.fill: parent
                            preferredRendererType: Shape.CurveRenderer
                            ShapePath { strokeColor: fan.border.color; strokeWidth: 1.5; fillColor: "transparent"; capStyle: ShapePath.RoundCap
                                        PathSvg { path: "M19 19 C 19 10, 26 8, 29 11 M19 19 C 28 19, 30 26, 27 29 M19 19 C 19 28, 12 30, 9 27 M19 19 C 10 19, 8 12, 11 9" } }
                        }
                    }
                    Column {
                        x: 56; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 56 - 6
                        BoardText { width: Math.min(implicitWidth, parent.width); text: qsTr("Graphics") }
                        BoardSub { width: Math.min(implicitWidth, parent.width); text: page.f.gpus === 1 ? qsTr("1 GPU") : qsTr("%1 GPUs").arg(page.f.gpus || 0) }
                    }
                }

                // The ports: network, sound, USB, firmware
                Grid {
                    x: 200; y: 92
                    columns: 2
                    spacing: 6
                    Repeater {
                        model: [{ key: "Network", label: qsTr("Network") }, { key: "Sound and camera", label: qsTr("Sound") },
                                { key: "USB devices", label: qsTr("USB") }, { key: "Firmware", label: qsTr("Firmware") }]
                        delegate: Part {
                            required property var modelData
                            readonly property int n: page.count(modelData.key)
                            key: modelData.key
                            label: modelData.label
                            sub: n === 1 ? qsTr("1 device") : qsTr("%1 devices").arg(n)
                            lit: n > 0
                            width: 56; height: 46
                            Glyph { anchors.horizontalCenter: parent.horizontalCenter; y: 6; px: 16; d: page.glyphs[modelData.key]; ink: parent.lit ? board.litColor : board.fgMuted }
                            BoardSub { anchors.horizontalCenter: parent.horizontalCenter; y: 26; width: Math.min(implicitWidth, parent.width - 4); horizontalAlignment: Text.AlignHCenter; text: modelData.label; color: parent.lit ? board.fg : board.fgMuted }
                            Rectangle {
                                visible: n > 1
                                x: parent.width - 10; y: -6
                                width: Math.max(16, nText.implicitWidth + 8); height: 16; radius: page.c.square ? 0 : 8
                                color: page.c.mono ? page.c.bg : board.litColor
                                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                Text { id: nText; anchors.centerIn: parent; text: String(n); color: page.c.mono ? page.c.text : "#0F172A"; font.family: page.t.font; font.pixelSize: Theme.fs(9.5); font.weight: Font.Bold }
                            }
                        }
                    }
                }

                // The disk
                Part {
                    key: "Storage"
                    label: qsTr("Storage")
                    sub: page.humanSize(page.f.storageTotal) + (page.f.encrypted ? ", " + qsTr("encrypted") : "")
                    lit: page.f.storageTotal > 0
                    x: 22; y: 156; width: 160; height: 38
                    // An M.2 stick: its chips and its notch
                    Row {
                        x: 8; anchors.verticalCenter: parent.verticalCenter
                        spacing: 5
                        Repeater { model: 3; delegate: Rectangle { width: 16; height: 18; radius: page.c.square ? 0 : 2; color: page.c.mono ? page.c.bg : Paint.alpha(board.litColor, 0.35); border.width: page.c.mono ? 1 : 0; border.color: board.fg } }
                    }
                    Column {
                        x: 74; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - 74 - (page.f.encrypted === true ? 26 : 6)
                        BoardText { width: Math.min(implicitWidth, parent.width); text: page.humanSize(page.f.storageTotal) || qsTr("No disk") }
                        BoardSub { width: Math.min(implicitWidth, parent.width); text: page.f.encrypted ? qsTr("Encrypted") : qsTr("Not encrypted") }
                    }
                    Glyph {
                        visible: page.f.encrypted === true
                        anchors.right: parent.right; anchors.rightMargin: 8; anchors.verticalCenter: parent.verticalCenter
                        px: 14; d: "M6 11h12v9H6z M8 11V8a4 4 0 0 1 8 0v3"; ink: board.litColor
                    }
                    // Its health (Zirah's disk watcher): a dot in the corner; Hardware › Storage says more
                    Rectangle {
                        visible: DiskHealth.worst === "ok" || DiskHealth.worst === "warn" || DiskHealth.worst === "bad"
                        x: parent.width - 6; y: -4
                        width: 10; height: 10; radius: page.c.square ? 0 : 5
                        color: page.c.mono ? page.c.bg : DiskHealth.worst === "bad" ? "#EF4444" : DiskHealth.worst === "warn" ? "#F59E0B" : "#22C55E"
                        border.width: page.c.mono ? 1.5 : 1; border.color: page.c.mono ? page.c.text : Paint.alpha("#000000", 0.35)
                        Accessible.role: Accessible.StaticText
                        Accessible.name: DiskHealth.worst === "bad" ? qsTr("A disk may fail soon") : DiskHealth.worst === "warn" ? qsTr("A disk needs care") : qsTr("Disks healthy")
                    }
                }
            }

            // What it is, in words
            Column {
                width: heroRow.columns === 2 ? parent.width - board.width - heroRow.spacing : parent.width
                spacing: 12
                Column {
                    width: parent.width
                    spacing: 2
                    Text { text: qsTr("THIS COMPUTER"); color: page.hue.ink; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.8 }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: page.f.machine || ControlPanel.about.hostName; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.DemiBold }
                    Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Linux %1 · %2").arg(ControlPanel.about.kernel).arg(ControlPanel.about.architecture); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                }
                Grid {
                    id: facts
                    width: parent.width
                    columns: 2
                    spacing: 8
                    Repeater {
                        model: Hardware.summary
                        delegate: Rectangle {
                            id: fact
                            required property var modelData
                            required property int index
                            width: (facts.width - facts.spacing) / 2
                            // (as tall as its words, with room under them for memory's bar)
                            height: Math.max(66, words.height + 24)
                            radius: page.c.itemRadius
                            color: page.c.mono ? page.c.bg : page.c.card
                            border.width: 1; border.color: page.c.mono ? page.c.text : page.hue.line
                            Column {
                                id: words
                                x: 11; y: 9
                                width: parent.width - 22
                                spacing: 1
                                Text { text: fact.modelData.label; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                                Text { width: parent.width; elide: Text.ElideRight; text: fact.modelData.value; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(14.5); font.weight: Font.DemiBold }
                                Text { width: parent.width; elide: Text.ElideRight; text: fact.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5) }
                            }
                            // Memory: how much is in use
                            Rectangle {
                                visible: fact.index === 1
                                x: 11; y: parent.height - 8
                                width: parent.width - 22; height: 3; radius: page.c.square ? 0 : 1.5
                                color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.1)
                                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                                Rectangle { width: parent.width * page.memFrac; height: parent.height; radius: parent.radius; color: page.c.mono ? page.c.text : page.hue.mid }
                            }
                        }
                    }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: qsTr("Click a part to see its devices and drivers.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                }
            }
        }
    }

    // ---- Firmware: fwupd's security ladder, this computer's firmware, every part's ----
    Loader {
        active: Hardware.ready && page.view === ""
        visible: active && status === Loader.Ready
        width: parent.width
        source: "HwFirmware.qml"
        onLoaded: item.host = Qt.binding(() => page.host)
    }

    // ---- The fingerprint reader (fingerprint login) --------------------------------
    FingerReaderCard {
        visible: Fingers.service && page.view === ""
        width: parent.width
    }

    // ---- Each kind of part --------------------------------------------------------
    Repeater {
        id: groups
        model: page.view === "" ? Hardware.groups : []
        delegate: Card {
            id: group
            required property var modelData
            readonly property int nonFree: modelData.rows.filter((r) => r.kind === "none" && r.driver.indexOf("·") > 0).length
            readonly property int missing: modelData.rows.filter((r) => r.kind === "warn").length
            width: page.width
            Item {
                width: parent.width; height: 52
                Rectangle {
                    id: groupIcon
                    x: 16; anchors.verticalCenter: parent.verticalCenter
                    width: 30; height: 30; radius: page.c.square ? 0 : 8
                    color: page.c.mono ? page.c.bg : page.hue.soft
                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                    Glyph { anchors.centerIn: parent; px: 17; d: page.glyphs[group.modelData.key] || page.glyphs["Other devices"]; ink: page.hue.ink }
                }
                Text {
                    id: groupTitle
                    anchors.left: groupIcon.right; anchors.leftMargin: 11; anchors.verticalCenter: parent.verticalCenter
                    text: group.modelData.label
                    color: page.c.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold
                    Accessible.role: Accessible.Heading
                }
                Rectangle {
                    anchors.left: groupTitle.right; anchors.leftMargin: 8; anchors.verticalCenter: parent.verticalCenter
                    width: countText.implicitWidth + 12; height: 18; radius: page.c.square ? 0 : 9
                    color: page.c.mono ? page.c.bg : Paint.alpha(page.c.text, 0.07)
                    border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                    Text { id: countText; anchors.centerIn: parent; text: String(group.modelData.rows.length); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
                }
                Text {
                    anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                    text: group.missing > 0 ? qsTr("Needs attention") : ""
                    color: page.c.warn; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                }
                Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
            }
            Repeater {
                model: group.modelData.rows
                delegate: Item {
                    id: dev
                    required property var modelData
                    required property int index
                    width: group.width
                    height: Math.max(52, devTexts.implicitHeight + 20)
                    Column {
                        id: devTexts
                        x: 57; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - 16 - devRight.width - 14
                        spacing: 1
                        Text { width: parent.width; wrapMode: Text.Wrap; text: dev.modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.Medium }
                        Text { width: parent.width; wrapMode: Text.Wrap; visible: text !== ""; text: dev.modelData.detail; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                    }
                    Row {
                        id: devRight
                        anchors.right: parent.right; anchors.rightMargin: 16; anchors.verticalCenter: parent.verticalCenter
                        spacing: 10
                        Pill { anchors.verticalCenter: parent.verticalCenter; text: dev.modelData.driver; kind: dev.modelData.kind }
                        PushButton {
                            visible: dev.modelData.action
                            anchors.verticalCenter: parent.verticalCenter
                            implicitHeight: 28; fontSize: 12
                            text: qsTr("Drivers…")
                            onClicked: page.host.open("drivers")
                        }
                    }
                    Rectangle { visible: dev.index < group.modelData.rows.length - 1; x: 57; anchors.bottom: parent.bottom; width: parent.width - 57; height: 1; color: page.c.divider }
                }
            }
        }
    }

    // ---- A report to share ----------------------------------------------------------
    Card {
        visible: Hardware.ready && page.view === ""
        width: parent.width
        padding: 14
        Item {
            width: parent.width
            height: Math.max(reportText.implicitHeight, reportButtons.height)
            Rectangle {
                id: reportIcon
                anchors.verticalCenter: parent.verticalCenter
                width: 34; height: 34; radius: page.c.square ? 0 : 8
                color: page.c.mono ? page.c.bg : page.hue.soft
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                Glyph { anchors.centerIn: parent; px: 18; d: "M7 3h7l4 4v14H7z M14 3v4h4 M10 12h5 M10 16h5"; ink: page.hue.ink }
            }
            Column {
                id: reportText
                anchors.left: reportIcon.right; anchors.leftMargin: 12
                anchors.right: reportButtons.left; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 1
                Text { text: qsTr("Hardware report"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Every part and its driver, as plain text for a message or a support request."); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            Row {
                id: reportButtons
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                PushButton { text: qsTr("Look again"); onClicked: Hardware.refresh() }
                PushButton {
                    text: qsTr("Copy report")
                    onClicked: { ControlPanel.copyText(Hardware.report); page.host.toast(qsTr("Copied. Paste it into a message or a support request.")) }
                }
                PushButton {
                    text: qsTr("Save report")
                    onClicked: {
                        const where = ControlPanel.saveText(qsTr("Hardware report.txt"), Hardware.report)
                        page.host.toast(where ? qsTr("Saved to %1.").arg(where.replace(/^\/home\/[^/]+/, "~")) : qsTr("Couldn't save the report."))
                    }
                }
            }
        }
    }
}
