import QtQuick
import Zirah.Ui
import Zirah.App
import Zirah.ControlPanel

// Control Panel › Search › By meaning (canvas board SearchMeaningAround): off
// until it's turned on, then the files read once, newest first, then what the
// files are about, as clouds of dots. The service (zirah-search, through the
// Meaning singleton) knows all of it; the model is fetched and run by
// zirah-aid, behind walls. One question more than drawn: pictures can be
// added later, and the two rules changed after the first reading too.
Column {
    id: view
    property var host
    spacing: 12
    readonly property var st: Meaning.status
    readonly property var model: st.model || ({})
    readonly property string look: !st.on ? "off" : (model.state || "") !== "" || !(model.words || {}).here ? "fetching" : ((st.read || 0) < (st.files || 0) && (st.once !== true || (st.files - st.read) * 5 > st.files)) || (st.files || 0) === 0 ? "first" : "knows"
    readonly property int toRead: Math.max(0, (st.files || 0) - (st.read || 0))
    readonly property color hue: "#7C3AED"
    readonly property color heroInk: VirusLook.mono ? VirusLook.ink : VirusLook.hue(hue).ink
    function n(x) { return Number(x || 0).toLocaleString(Qt.locale(), "f", 0) }
    function mb(b) { return (b || 0) < 1e6 ? qsTr("%1 KB").arg(n(Math.round((b || 0) / 1e3))) : qsTr("%1 MB").arg(n(Math.round(b / 1e6))) }
    // While it's fetching or reading, the numbers move: asked again now and then
    Timer { interval: view.look === "fetching" ? 1500 : 5000; running: view.visible && (view.look === "fetching" || view.look === "first"); repeat: true; onTriggered: Meaning.refresh() }
    Component.onCompleted: Meaning.refresh()

    readonly property var headerItem: ({ id: "search", bg: "#EDE4FD", fg: "#6D28D9", d: "M14 3H6v18h5 M14 3l4 4v3 M14 3v4h4 M16 12a4 4 0 1 0 0 8a4 4 0 1 0 0-8z M19 19l2.5 2.5",
                                         crumb: qsTr("Personal › Search"), back: () => view.back(), label: qsTr("By meaning"),
                                         long: look === "knows" ? qsTr("Your files, grouped by what they’re about. Only you can see this.")
                                             : look === "first" ? qsTr("Reading your files once. Search already works with names and exact words.")
                                             : look === "fetching" ? qsTr("Fetching the part that understands words. Search works as always meanwhile.")
                                             : qsTr("Off until you turn it on. It works without the professor’s AI, and he without it.") })
    signal back()
    readonly property bool pausedHour: view.st.waiting !== undefined && (SearchCenter.status.pausedUntil || 0) > Date.now() / 1000
    property Component headerTools: look === "first" ? pauseTool : look === "knows" ? hourTool : null
    Component {
        id: pauseTool
        PushButton { text: ((SearchCenter.settings || {}).meaning || {}).paused ? qsTr("Go on") : qsTr("Pause"); onClicked: { SearchCenter.set("meaning.paused", !((SearchCenter.settings || {}).meaning || {}).paused); Meaning.refresh() } }
    }
    Component {
        id: hourTool
        PushButton { text: view.pausedHour ? qsTr("Resume now") : qsTr("Pause for an hour"); onClicked: { SearchCenter.pause(view.pausedHour ? 0 : 60); Meaning.refresh() } }
    }

    component Words: Text { wrapMode: Text.Wrap; color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5) }
    component Strong: Text { color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }

    Words { visible: Meaning.error !== ""; width: parent.width; text: Meaning.error; color: VirusLook.badInk }

    // ---- the map: a cloud of dots for each thing the files are about -------------------------------
    component Map: Item {
        id: map
        property var topics: []          // [{id, label, colour, x, y, files, dots}]
        property bool toCome: false      // rings for what's still to be read
        property real share: 1           // how much of it is read
        property bool asking: false      // the bubble, pointing at Trips
        property string chosen: ""
        property var shownFiles: null    // {label, total, files} of the chosen one
        property bool numbers: true
        signal picked(string id)
        property bool opened: false      // the pop shows all of them, not four
        onChosenChanged: opened = false
        signal all(string id)
        readonly property real s: Math.min(1.35, width / 754)
        readonly property real offX: (width - 754 * s) / 2
        function px(x) { return offX + x * 754 * s }
        function py(y) { return (y * 284 + (height > 300 * s ? (y > 0.5 ? 50 : 8) : 0)) * s }
        Rectangle { anchors.fill: parent; radius: VirusLook.boxR; color: VirusLook.mono ? VirusLook.paper : VirusLook.classic ? (VirusLook.unix && !VirusLook.dk ? "#D3D6DE" : Theme.c.bg) : VirusLook.dk ? Qt.rgba(1, 1, 1, 0.03) : Qt.rgba(1, 1, 1, 0.65)
                    border.width: VirusLook.mono ? 1 : 0; border.color: VirusLook.ink }
        Canvas {
            id: dots
            anchors.fill: parent
            property bool upright: false     // turns round with its labels in Urdu and the like
            onPaint: {
                const g = getContext("2d")
                g.reset()
                let seed = 7
                const rnd = () => { seed = (seed * 16807) % 2147483647; return seed / 2147483647 }
                for (const t of map.topics) {
                    const h = VirusLook.hue(t.colour)
                    const x = map.px(t.x), y = map.py(t.y), big = Math.min(1, 0.62 + (t.dots.length || 0) / 120)
                    const rx = 50 * big * map.s, ry = 31 * big * map.s
                    g.beginPath(); g.ellipse(x - rx - 11, y - ry - 9, 2 * rx + 22, 2 * ry + 18)
                    if (VirusLook.mono) { g.strokeStyle = VirusLook.ink; g.lineWidth = 1; g.stroke() }
                    else { g.fillStyle = h.soft; g.fill() }
                    if (map.chosen === t.id) {
                        g.strokeStyle = VirusLook.mono ? VirusLook.ink : Theme.c.accent; g.lineWidth = 2
                        g.beginPath(); g.ellipse(x - rx - 11, y - ry - 9, 2 * rx + 22, 2 * ry + 18); g.stroke()
                    }
                    if (map.toCome && map.share < 1) {
                        g.strokeStyle = VirusLook.mono ? VirusLook.ink : VirusLook.dk ? Qt.rgba(1, 1, 1, 0.3) : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.28); g.lineWidth = 1
                        const rings = Math.max(4, Math.round(26 * (1 - map.share)))
                        for (let i = 0; i < rings; ++i) {
                            const a = rnd() * 6.283, r = Math.sqrt(rnd()) * (0.55 + 0.45 * rnd()), q = 1.7 + rnd() * 1.4
                            g.beginPath(); g.ellipse(x + rx * r * Math.cos(a) - q, y + ry * r * Math.sin(a) - q, 2 * q, 2 * q); g.stroke()
                        }
                    }
                    g.fillStyle = VirusLook.mono ? VirusLook.ink : VirusLook.dk ? h.ink : VirusLook.classic ? h.ink : t.colour
                    for (const d of t.dots) {
                        const q = 1.7 + rnd() * 1.4
                        g.beginPath(); g.ellipse(x + rx * d[0] - q, y + ry * d[1] - q, 2 * q, 2 * q); g.fill()
                    }
                }
                if (map.asking) {
                    const tx = map.px(0.387), ty = map.py(0.261) - 2
                    g.strokeStyle = VirusLook.mono ? VirusLook.ink : Theme.c.accent
                    g.lineWidth = 2.6; g.beginPath(); g.ellipse(tx - 9, ty - 9, 18, 18); g.stroke()
                    g.lineWidth = 2; g.lineCap = "round"
                    // A dotted line, drawn dot by dot (setLineDash isn't there on every renderer)
                    const x0 = bubble.x + bubble.width - 6, y0 = bubble.y + bubble.height + 3, steps = Math.round(Math.hypot(tx - x0, ty - y0) / 7)
                    for (let i = 0; i < steps - 1; ++i) {
                        const a = i / steps, b = (i + 0.3) / steps
                        g.beginPath(); g.moveTo(x0 + (tx - x0) * a, y0 + (ty - y0) * a); g.lineTo(x0 + (tx - x0) * b, y0 + (ty - y0) * b); g.stroke()
                    }
                }
            }
            readonly property string looks: Theme.name + Theme.c.bg + Theme.c.accent
            onLooksChanged: requestPaint()
            onWidthChanged: requestPaint()
            Connections { target: map; function onTopicsChanged() { dots.requestPaint() } function onChosenChanged() { dots.requestPaint() } function onShareChanged() { dots.requestPaint() } }
        }
        Repeater {
            model: map.topics
            delegate: Item {
                id: tag
                required property var modelData
                readonly property real big: Math.min(1, 0.62 + (modelData.dots.length || 0) / 120)
                readonly property real rx: 50 * big * map.s + 11
                readonly property real ry: 31 * big * map.s + 9
                x: map.px(modelData.x) - rx; y: map.py(modelData.y) - ry
                width: 2 * rx; height: 2 * ry + 16
                activeFocusOnTab: map.numbers && modelData.files > 0
                Accessible.role: Accessible.Button
                Accessible.name: modelData.label
                Keys.onReturnPressed: map.picked(modelData.id)
                Rectangle {
                    anchors.horizontalCenter: parent.horizontalCenter
                    y: 2 * tag.ry - 8
                    width: tagRow.implicitWidth + 12; height: tagRow.implicitHeight + 3
                    radius: VirusLook.pillR
                    color: VirusLook.mono ? VirusLook.paper : VirusLook.dk ? Qt.rgba(30 / 255, 30 / 255, 33 / 255, 0.85) : VirusLook.unix ? "#D3D6DE" : Qt.rgba(1, 1, 1, 0.85)
                    border.width: tag.activeFocus ? 1 : 0; border.color: Theme.c.accent
                    Row {
                        id: tagRow
                        anchors.centerIn: parent
                        spacing: 4
                        Text { text: tag.modelData.label; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                        Text { visible: map.numbers; text: view.n(tag.modelData.files); color: Theme.c.muted; font.family: Theme.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
                MouseArea { anchors.fill: parent; enabled: map.numbers && tag.modelData.files > 0; cursorShape: enabled ? Qt.PointingHandCursor : Qt.ArrowCursor; onClicked: map.picked(tag.modelData.id) }
            }
        }
        Rectangle {
            id: bubble
            visible: map.asking
            x: 14; y: 14
            width: bubbleText.implicitWidth + 24; height: bubbleText.implicitHeight + 14
            radius: VirusLook.cardR
            color: VirusLook.mono ? VirusLook.ink : Theme.c.accent
            Text { id: bubbleText; anchors.centerIn: parent; text: qsTr("“the hotel booking from March”"); color: VirusLook.mono ? VirusLook.paper : Theme.t.onAccent; font.family: Theme.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
            onXChanged: dots.requestPaint()
            onWidthChanged: dots.requestPaint()
        }
        // The chosen cloud's newest files
        Rectangle {
            id: pop
            visible: map.chosen !== "" && map.shownFiles !== null
            x: 20; y: 14; z: 4
            width: 216; height: Math.min(popCol.implicitHeight + 18, map.height - 28)
            radius: VirusLook.cardR
            color: Theme.t.popSolid !== undefined ? Theme.t.popSolid : Theme.c.bg
            border.width: 1; border.color: VirusLook.mono ? VirusLook.ink : Theme.c.cardBorder
            MouseArea { anchors.fill: parent }
            Flickable {
                anchors.fill: parent; anchors.margins: 1
                contentHeight: popCol.implicitHeight + 18
                clip: true; boundsBehavior: Flickable.StopAtBounds
                interactive: map.opened
            Column {
                id: popCol
                x: 10; y: 9; width: parent.width - 20
                spacing: 6
                Item {
                    width: parent.width; height: Math.max(popName.implicitHeight, popAll.implicitHeight)
                    Text { id: popName; width: parent.width - popAll.implicitWidth - 8; elide: Text.ElideRight; text: (map.shownFiles || {}).label || ""; color: Theme.c.text; font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                    LinkText { id: popAll; anchors.right: parent.right; text: qsTr("All %1 ›").arg(view.n((map.shownFiles || {}).total)); visible: !map.opened && ((map.shownFiles || {}).total || 0) > 4; onClicked: { map.opened = true; map.all(map.chosen) } }
                }
                Repeater {
                    model: ((map.shownFiles || {}).files || []).slice(0, map.opened ? 300 : 4)
                    delegate: Row {
                        required property var modelData
                        spacing: 7
                        SearchBadgeSmall { name: modelData.name; photo: modelData.group === "photo" ? modelData.thumb || "" : "" }
                        Text {
                            anchors.verticalCenter: parent.verticalCenter
                            width: popCol.width - 26; elide: Text.ElideMiddle
                            text: modelData.name; color: fileMouse.containsMouse ? Theme.c.accent : Theme.c.text
                            font.family: Theme.t.font; font.pixelSize: Theme.fs(11.5)
                            MouseArea { id: fileMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Meaning.openFile(modelData.path)
                                        Accessible.role: Accessible.Link; Accessible.name: modelData.name }
                        }
                    }
                }
            }
            }
        }
    }
    // A tiny page with the kind on it, or the picture itself
    component SearchBadgeSmall: Item {
        property string name
        property string photo
        width: 18; height: 20
        readonly property string ext: { const i = name.lastIndexOf("."); return i > 0 ? name.slice(i + 1).toUpperCase().slice(0, 4) : "" }
        Rectangle {
            visible: parent.photo === ""
            anchors.fill: parent; radius: VirusLook.square ? 0 : 3
            color: "#FFFFFF"; border.width: 1; border.color: VirusLook.mono ? VirusLook.ink : "#CBD5E1"
            Rectangle {
                anchors.horizontalCenter: parent.horizontalCenter; anchors.bottom: parent.bottom; anchors.bottomMargin: 4
                width: Math.min(parent.width - 2, extText.implicitWidth + 4); height: 8; radius: VirusLook.square ? 0 : 2
                color: VirusLook.mono ? VirusLook.ink : ({ PDF: "#DC2626", ODT: "#2563EB", DOCX: "#2563EB", DOC: "#2563EB", MD: "#7C3AED", ODS: "#16A34A", XLSX: "#16A34A", EPUB: "#B45309" })[parent.parent.ext] || "#475569"
                visible: extText.text !== ""
                Text { id: extText; anchors.centerIn: parent; text: parent.parent.parent.ext; color: "#FFFFFF"; font.family: Theme.t.font; font.pixelSize: 6; font.weight: Font.Bold }
            }
        }
        RoundPicture { visible: parent.photo !== ""; anchors.fill: parent; source: parent.photo; radius: VirusLook.square ? 0 : 3 }
    }

    // ---- turn it on -----------------------------------------------------------------------------------
    property bool withWords: true
    property bool withPictures: true
    readonly property real wordsBytes: (model.words || {}).bytes || 309855456
    readonly property real picturesBytes: (model.pictures || {}).bytes || 554821056
    // What's to be fetched: a part that's already here needs no fetching
    readonly property real toFetch: ((model.words || {}).here ? 0 : wordsBytes) + (withPictures && !(model.pictures || {}).here ? picturesBytes : 0)
    // The drawing's own clouds, to show the idea: no numbers, as nothing has been read
    readonly property var sampleTopics: {
        const T = [["trips", qsTr("Trips"), 0.387, 0.261, "#2563EB", 46], ["sea", qsTr("The sea"), 0.541, 0.218, "#0891B2", 34], ["snow", qsTr("Snow"), 0.66, 0.345, "#64748B", 20], ["dogs", qsTr("Dogs"), 0.82, 0.261, "#B45309", 46],
                   ["home", qsTr("Home and rent"), 0.141, 0.725, "#0F766E", 34], ["money", qsTr("Money"), 0.313, 0.669, "#16A34A", 40], ["school", qsTr("School"), 0.493, 0.761, "#7C3AED", 46], ["food", qsTr("Food"), 0.682, 0.746, "#DC2626", 38],
                   ["family", qsTr("Family"), 0.867, 0.704, "#DB2777", 56], ["code", qsTr("Code"), 0.149, 0.289, "#475569", 40]]
        let seed = 7
        const rnd = () => { seed = (seed * 16807) % 2147483647; return seed / 2147483647 }
        return T.map(([id, label, x, y, colour, n]) => ({ id: id, label: label, x: x, y: y, colour: colour, files: 0,
            dots: Array.from({ length: n }, () => { const a = rnd() * 6.283, r = Math.sqrt(rnd()) * (0.55 + 0.45 * rnd()); return [r * Math.cos(a), r * Math.sin(a)] }) }))
    }
    Column {
        visible: view.look === "off" && Meaning.known
        width: parent.width
        spacing: 12
        HeroCard {
            hue: view.hue
            width: parent.width; height: onTitle.y + onTitle.height + 10 + onMap.height + 14
            Text { id: onTitle; x: 14; y: 12; text: qsTr("Find it in your own words"); color: view.heroInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
            Words { anchors.left: onTitle.right; anchors.leftMargin: 12; anchors.baseline: onTitle.baseline; width: parent.width - x - 14; elide: Text.ElideRight; maximumLineCount: 1; text: qsTr("Your words land next to the files that mean the same."); font.pixelSize: Theme.fs(12.5) }
            Map { id: onMap; x: 13; y: onTitle.y + onTitle.height + 10; width: parent.width - 26; height: Math.round(284 * s); topics: view.sampleTopics; asking: true; numbers: false }
        }
        Row {
            id: parts
            width: parent.width
            spacing: 12
            PlainCard {
                width: (parent.width - 12) / 2; height: Math.max(wordsCol.implicitHeight, picsCol.implicitHeight, 62) + 24
                // A letter, with the line it's about marked
                Rectangle {
                    x: 14; anchors.verticalCenter: parent.verticalCenter; width: 62; height: 62; radius: VirusLook.boxR
                    color: VirusLook.dk && !VirusLook.mono ? "#E7E5E4" : "#FFFFFF"; border.width: 1; border.color: VirusLook.mono ? VirusLook.ink : Theme.c.cardBorder
                    Column {
                        x: 9; y: 10; width: 44; spacing: 5
                        Rectangle { width: 24; height: 5; color: VirusLook.mono ? "#000000" : "#334155" }
                        Rectangle { width: 44; height: 3; color: VirusLook.mono ? "#000000" : "#CBD5E1" }
                        Rectangle { width: 44; height: 7; color: VirusLook.mono ? "#000000" : "#7C3AED" }
                        Rectangle { width: 44; height: 3; color: VirusLook.mono ? "#000000" : "#CBD5E1" }
                        Rectangle { width: 30; height: 3; color: VirusLook.mono ? "#000000" : "#CBD5E1" }
                    }
                }
                Column {
                    id: wordsCol
                    x: 89; anchors.verticalCenter: parent.verticalCenter; width: parent.width - x - 66; spacing: 3
                    Row { spacing: 5; Strong { id: wt; text: qsTr("Words"); font.pixelSize: Theme.fs(13.5) } Words { anchors.baseline: wt.baseline; text: view.mb(view.wordsBytes) } }
                    Words { width: parent.width; text: qsTr("Documents, notes, PDFs and e-books. Good in most languages, less sure in Urdu, and not yet in Pashto.") }
                }
                FSwitch { anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; checked: view.withWords; onToggled: (on) => view.withWords = on; Accessible.role: Accessible.CheckBox; Accessible.name: qsTr("Words"); Accessible.checked: checked }
            }
            PlainCard {
                width: (parent.width - 12) / 2; height: parent.children[0].height
                Item {
                    x: 14; anchors.verticalCenter: parent.verticalCenter; width: 70; height: 62
                    Photo { x: 14; y: 0; width: 48; height: 38; rotation: 6; cake: true }
                    Photo { x: 0; y: 19; width: 56; height: 42; rotation: -4 }
                }
                Column {
                    id: picsCol
                    x: 97; anchors.verticalCenter: parent.verticalCenter; width: parent.width - x - 66; spacing: 3
                    Row { spacing: 5; Strong { id: pt; text: qsTr("Pictures"); font.pixelSize: Theme.fs(13.5) } Words { anchors.baseline: pt.baseline; text: qsTr("%1 MB more").arg(view.n(Math.round(view.picturesBytes / 1e6))) } }
                    Words { width: parent.width; text: qsTr("Photos and drawings, found by what’s in them. Never who’s in them.") }
                }
                FSwitch { anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; checked: view.withPictures; onToggled: (on) => view.withPictures = on; Accessible.role: Accessible.CheckBox; Accessible.name: qsTr("Pictures"); Accessible.checked: checked }
            }
        }
        PlainCard {
            width: parent.width; height: facts.implicitHeight + 22
            Flow {
                id: facts
                x: 14; y: 11; width: parent.width - 28
                spacing: 10
                Repeater {
                    model: [{ hue: "#16A34A", d: "M6 11h12v9H6z M8.5 11V8a3.5 3.5 0 0 1 7 0v3", title: qsTr("Stays here"), text: qsTr("Never goes online") },
                            { hue: "#2563EB", d: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z", title: qsTr("Walled in"), text: qsTr("Sees one file at a time") },
                            { hue: "#DB2777", d: "M3 3l18 18 M10.6 6.1A9.6 9.6 0 0 1 12 6c5.5 0 9 6 9 6a15 15 0 0 1-2.3 3 M6.6 6.6C4.3 8.1 3 12 3 12s3.5 6 9 6a8.6 8.6 0 0 0 4.4-1.2", title: qsTr("No faces"), text: qsTr("Knows no one’s name") },
                            { hue: "#64748B", d: "M5 7h14 M9 7V5h6v2 M7 7l1 12h8l1-12", title: qsTr("Undo any time"), text: qsTr("Forgets it all at once") }]
                    delegate: Row {
                        required property var modelData
                        width: Math.max(implicitWidth, (facts.width - 30) / 4)
                        spacing: 9
                        IconBox { size: 28; path: modelData.d; hue: modelData.hue }
                        Column { anchors.verticalCenter: parent.verticalCenter; Strong { text: modelData.title } Words { text: modelData.text; font.pixelSize: Theme.fs(11) } }
                    }
                }
            }
        }
        Item {
            width: parent.width; height: Math.max(onFoot.implicitHeight, onButtons.height)
            Words { id: onFoot; anchors.verticalCenter: parent.verticalCenter; width: parent.width - onButtons.width - 16; text: qsTr("EmbeddingGemma 2 by Google, free to use (Apache 2.0). Fetched once and checked.") }
            Row {
                id: onButtons
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                PushButton { text: qsTr("Not now"); onClicked: view.back() }
                PushButton {
                    primary: true; enabled: view.withWords
                    text: view.toFetch > 0 ? qsTr("Turn on · %1 MB").arg(view.n(Math.round(view.toFetch / 1e6))) : qsTr("Turn on")
                    onClicked: Meaning.turnOn(view.withPictures)
                }
            }
        }
    }
    // Two painted photos: a beach with an umbrella, a cake with candles
    component Photo: Canvas {
        property bool cake: false
        readonly property string looks: Theme.name + Theme.c.bg
        onLooksChanged: requestPaint()
        onPaint: {
            const g = getContext("2d"); g.reset()
            const s = width / 160, m = VirusLook.mono
            g.scale(s, height / 110)
            const f = (c, d) => { g.fillStyle = c; g.beginPath(); d(); g.fill(); if (m) { g.strokeStyle = "#000000"; g.lineWidth = 3; g.stroke() } }
            if (cake) {
                f(m ? "#FFFFFF" : "#FDE7D3", () => g.rect(0, 0, 160, 110))
                f(m ? "#FFFFFF" : "#B45309", () => g.rect(40, 60, 80, 30))
                f(m ? "#FFFFFF" : "#FBCFE8", () => g.rect(40, 48, 80, 16))
                for (const x of [55, 80, 105]) { f(m ? "#000000" : "#F472B6", () => g.rect(x - 2, 30, 4, 18)); f(m ? "#000000" : "#F59E0B", () => g.ellipse(x - 4, 20, 8, 10)) }
            } else {
                f(m ? "#FFFFFF" : "#BAE6FD", () => g.rect(0, 0, 160, 110))
                f(m ? "#FFFFFF" : "#0EA5E9", () => g.rect(0, 52, 160, 26))
                f(m ? "#FFFFFF" : "#FDE68A", () => g.rect(0, 76, 160, 34))
                f(m ? "#000000" : "#FBBF24", () => g.ellipse(116, 12, 20, 20))
                f(m ? "#000000" : "#92400E", () => g.rect(46, 44, 4, 46))
                f(m ? "#FFFFFF" : "#EF4444", () => { g.moveTo(20, 50); g.quadraticCurveTo(48, 14, 76, 50); g.closePath() })
            }
            g.strokeStyle = m ? "#000000" : "#FFFFFF"; g.lineWidth = 8; g.strokeRect(0, 0, 160, 110)
        }
    }

    // ---- being fetched --------------------------------------------------------------------------------
    HeroCard {
        hue: view.hue
        visible: view.look === "fetching"
        width: parent.width; height: fetchCol.implicitHeight + 32
        Column {
            id: fetchCol
            x: 18; y: 16; width: parent.width - 36
            spacing: 10
            readonly property bool failed: view.model.state === "failed"
            Text {
                width: parent.width; wrapMode: Text.Wrap
                text: fetchCol.failed ? (view.model.why === "space" ? qsTr("There isn’t enough room on the disk") : qsTr("It couldn’t be fetched"))
                    : view.model.state === "checking" ? qsTr("Checking it") : view.model.state === "waiting" ? qsTr("Waiting for the internet")
                    : view.model.fetching === "pictures" ? qsTr("Fetching the part for pictures") : qsTr("Fetching the part for words")
                color: view.heroInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold
            }
            ProgressLine { width: parent.width; height: 8; visible: !fetchCol.failed; value: view.model.total > 0 ? view.model.done / view.model.total : -1; name: qsTr("How much is here") }
            Words {
                width: parent.width; font.pixelSize: Theme.fs(12.5)
                text: {
                    const m = view.model
                    if (fetchCol.failed) return m.why === "space" ? qsTr("%1 more are needed. Make some room, then try again.").arg(view.mb(m.needs))
                                              : m.why === "wrong" || m.why === "size" ? qsTr("What came wasn’t the file Zirah expects, so it was thrown away.")
                                              : qsTr("Nothing is lost: it goes on from where it stopped.")
                    if (m.state === "waiting") return m.why === "offline" ? qsTr("%1 of %2 are here. It goes on by itself.").arg(view.mb(m.done)).arg(view.mb(m.total))
                                                                        : qsTr("This connection may cost money, so it waits for another one. %1 of %2 are here.").arg(view.mb(m.done)).arg(view.mb(m.total))
                    if (m.state === "checking") return qsTr("Its fingerprint must match the one Zirah came with.")
                    if (!m.total) return qsTr("Starting…")
                    const left = m.perSecond > 0 ? Math.round((m.total - m.done) / m.perSecond) : 0
                    const part = qsTr("%1 of %2").arg(view.mb(m.done)).arg(view.mb(m.total))
                    if (left <= 0) return part
                    return part + " · " + (left < 90 ? qsTr("about a minute left") : left < 5400 ? qsTr("about %1 minutes left").arg(view.n(Math.round(left / 60))) : qsTr("about %1 hours left").arg(view.n(Math.round(left / 3600))))
                }
            }
            Row {
                spacing: 8
                PushButton { visible: fetchCol.failed; primary: true; text: qsTr("Try again"); onClicked: Meaning.retryDownload() }
                PushButton { text: qsTr("Stop and turn off"); onClicked: Meaning.stop() }
            }
            // What it's for, meanwhile
            Map { width: parent.width; height: Math.round(284 * s); topics: view.sampleTopics; asking: true; numbers: false }
        }
    }

    // ---- the first time --------------------------------------------------------------------------------
    readonly property real share: (st.files || 0) > 0 ? (st.read || 0) / st.files : 0
    function doneBy(secs) {
        if (!secs) return ""
        const at = new Date(Date.now() + secs * 1000), now = new Date()
        const days = Math.round((new Date(at.getFullYear(), at.getMonth(), at.getDate()) - new Date(now.getFullYear(), now.getMonth(), now.getDate())) / 86400000)
        if (secs < 90) return qsTr("Done in a minute")
        if (secs < 3600) return qsTr("Done in %1 minutes").arg(n(Math.max(1, Math.round(secs / 60))))
        if (days === 0) return qsTr("Done today")
        if (days === 1) return at.getHours() < 12 ? qsTr("Done by tomorrow morning") : qsTr("Done tomorrow")
        return qsTr("Done in %1 days").arg(n(days))
    }
    Column {
        visible: view.look === "first"
        width: parent.width
        spacing: 12
        HeroCard {
            hue: view.hue
            width: parent.width; height: firstMap.y + firstMap.height + 14
            Text { id: readNow; x: 14; y: 10; text: view.n(view.st.read); color: view.heroInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(26); font.weight: Font.DemiBold }
            Words { anchors.left: readNow.right; anchors.leftMargin: 10; anchors.baseline: readNow.baseline; text: qsTr("of %1 files read").arg(view.n(view.st.files)); font.pixelSize: Theme.fs(13) }
            Strong { anchors.right: parent.right; anchors.rightMargin: 14; anchors.baseline: readNow.baseline
                     text: view.st.trouble ? "" : view.st.waiting ? view.st.waiting : view.doneBy(view.st.leftSeconds) }
            ProgressLine { id: firstBar; x: 14; y: readNow.y + readNow.height + 6; width: parent.width - 28; height: 8; value: view.share; name: qsTr("Files read") }
            Words { id: firstWhy; x: 14; y: firstBar.y + 14; width: parent.width - 28; visible: (view.st.trouble || "") !== ""; height: visible ? implicitHeight : 0; text: view.st.trouble || "" }
            Map { id: firstMap; x: 13; y: firstWhy.visible ? firstWhy.y + firstWhy.height + 8 : firstBar.y + 18; width: parent.width - 26; height: Math.round(284 * s); topics: view.st.topics || []; toCome: true; share: view.share; numbers: false }
        }
        Row {
            width: parent.width
            spacing: 12
            PlainCard {
                width: (parent.width - 12) / 2; height: Math.max(yearsCol.implicitHeight + 24, rulesCard.implicitHeight)
                Column {
                    id: yearsCol
                    x: 14; y: 12; width: parent.width - 28
                    spacing: 9
                    Strong { text: qsTr("Newest first") }
                    Repeater {
                        model: view.st.years || []
                        delegate: Item {
                            required property var modelData
                            readonly property int pct: modelData.files > 0 ? Math.floor(modelData.read / modelData.files * 100) : 100
                            width: yearsCol.width; height: 16
                            Strong { id: yl; width: 48; elide: Text.ElideRight; anchors.verticalCenter: parent.verticalCenter; text: modelData.year > 0 ? modelData.year : qsTr("Older"); font.pixelSize: Theme.fs(12) }
                            ProgressLine { anchors.left: yl.right; anchors.leftMargin: 8; anchors.right: yn.left; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter; height: 8; value: modelData.files > 0 ? modelData.read / modelData.files : 1; name: yl.text }
                            Words { id: yn; anchors.right: ys.left; anchors.rightMargin: 8; width: 82; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; maximumLineCount: 1; text: qsTr("%1 files").arg(view.n(modelData.files)); font.pixelSize: Theme.fs(11) }
                            Strong { id: ys; anchors.right: parent.right; width: 56; horizontalAlignment: Text.AlignRight; anchors.verticalCenter: parent.verticalCenter; text: pct >= 100 ? qsTr("Done") : pct > 0 ? qsTr("%1%").arg(view.n(pct)) : qsTr("Waiting"); font.pixelSize: Theme.fs(11) }
                        }
                    }
                }
            }
            Rules { id: rulesCard; width: (parent.width - 12) / 2; height: parent.children[0].height }
        }
        Item {
            width: parent.width; height: 32
            Words { anchors.verticalCenter: parent.verticalCenter; width: parent.width - firstButtons.width - 16; text: qsTr("Filled dots are read. Rings are still to come.") }
            Row {
                id: firstButtons
                anchors.right: parent.right; spacing: 8
                PushButton { text: qsTr("Turn off…"); onClicked: view.forget() }
                PushButton { text: view.st.everything ? qsTr("Only when I’m away") : qsTr("Read everything now"); onClicked: view.st.everything ? Meaning.pause(0) : Meaning.readNow() }
            }
        }
    }
    component Rules: PlainCard {
        id: rules
        implicitHeight: rulesCol.implicitHeight
        property bool pictures: !view.st.wantsPictures
        Column {
            id: rulesCol
            width: parent.width; anchors.verticalCenter: parent.verticalCenter
            Repeater {
                model: [{ key: "mains", hue: "#16A34A", d: "M4 8h14v8H4z M18 11h2v2h-2 M7 10v4 M10 10v4", title: qsTr("Only while it’s charging"), text: qsTr("On battery it waits") },
                        { key: "away", hue: "#2563EB", d: "M12 3a9 9 0 1 0 0 18a9 9 0 1 0 0-18z M12 7v5l3 2", title: qsTr("Only when you’re away"), text: qsTr("It stops the moment you touch the mouse") },
                        { key: "pictures", hue: "#DB2777", d: "M4 5h16v14H4z M4 16l4.5-5 3.5 4 2.5-2.500L20 17 M15 9.500h.01", title: qsTr("Pictures too"), text: (view.model.pictures || {}).here ? qsTr("Photos and drawings, found by what’s in them") : qsTr("Photos and drawings: %1 to fetch").arg(view.mb(view.picturesBytes)) }]
                delegate: Item {
                    id: rule
                    required property var modelData
                    required property int index
                    width: rulesCol.width; height: ruleWords.implicitHeight + 22
                    Rectangle { visible: rule.index > 0; width: parent.width; height: 1; color: VirusLook.line }
                    IconBox { id: ruleIcon; x: 14; anchors.verticalCenter: parent.verticalCenter; size: 30; path: rule.modelData.d; hue: rule.modelData.hue }
                    Column {
                        id: ruleWords
                        anchors.left: ruleIcon.right; anchors.leftMargin: 11; anchors.right: ruleSwitch.left; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Strong { width: parent.width; wrapMode: Text.Wrap; text: rule.modelData.title }
                        Words { width: parent.width; text: rule.modelData.text; font.pixelSize: Theme.fs(11) }
                    }
                    FSwitch {
                        id: ruleSwitch
                        anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                        checked: rule.modelData.key === "pictures" ? view.st.wantsPictures === true : view.st[rule.modelData.key] !== false
                        onToggled: (on) => Meaning.set(rule.modelData.key, on)
                        Accessible.role: Accessible.CheckBox; Accessible.name: rule.modelData.title; Accessible.checked: checked
                    }
                }
            }
        }
    }

    // ---- what it knows ----------------------------------------------------------------------------------
    property string chosen: ""
    property var chosenFiles: null
    Connections { target: Meaning; function onTopicReady(id, topic) { if (id === view.chosen) view.chosenFiles = topic } }
    function pick(id) { if (view.chosen === id) { view.chosen = ""; view.chosenFiles = null } else { view.chosen = id; view.chosenFiles = null; Meaning.topic(id, 4) } }
    function forget() {
        host.confirm.ask(qsTr("Forget everything search learnt by meaning?"),
                         qsTr("It goes back to names and exact words, at once. Your files stay as they are. The downloaded part (%1) can stay for another time, or go too.").arg(mb(wordsBytes + ((model.pictures || {}).here ? picturesBytes : 0))),
                         qsTr("Forget and delete it"), () => Meaning.turnOff(true), { alt: qsTr("Forget, keep the download"), onAlt: () => Meaning.turnOff(false) })
    }
    readonly property int leftOut: ((SearchCenter.settings || {}).leftOut || []).length
    Column {
        visible: view.look === "knows"
        width: parent.width
        spacing: 12
        HeroCard {
            hue: view.hue
            width: parent.width; height: knowsMap.y + knowsMap.height + 14
            Text { id: knowsTitle; x: 14; y: 12; text: qsTr("What your files are about"); color: view.heroInk; font.family: Theme.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.DemiBold }
            Words { anchors.left: knowsTitle.right; anchors.leftMargin: 12; anchors.baseline: knowsTitle.baseline; width: parent.width - x - 14; elide: Text.ElideRight; maximumLineCount: 1; text: qsTr("Things that mean the same sit close together."); font.pixelSize: Theme.fs(12.5) }
            Map {
                id: knowsMap
                x: 13; y: knowsTitle.y + knowsTitle.height + 10; width: parent.width - 26; height: Math.round(334 * s)
                topics: view.st.topics || []
                chosen: view.chosen; shownFiles: view.chosenFiles
                onPicked: (id) => view.pick(id)
                onAll: (id) => Meaning.topic(id, 300)
            }
        }
        Row {
            id: knowsRow
            width: parent.width
            spacing: 12
            property real tallest: 78        // all three as tall as the one with the most to say
            function measure() {
                let h = 78
                for (let i = 0; i < knowsCards.count; ++i) { const c = knowsCards.itemAt(i); if (c) h = Math.max(h, c.needs) }
                tallest = h
            }
            readonly property var cards: [
                { hue: "#7C3AED", d: "M12 3l9 5-9 5-9-5z M3 12l9 5 9-5 M3 16l9 5 9-5", title: view.mb(view.st.bytes),
                  text: SearchCenter.disk.encrypted ? qsTr("For %1 files, in your home, inside the encrypted disk").arg(view.n(view.st.read)) : qsTr("For %1 files, in your home").arg(view.n(view.st.read)) },
                { hue: "#16A34A", d: "M3 3l18 18 M10.6 6.1A9.600 9.600 0 0 1 12 6c5.500 0 9 6 9 6a15 15 0 0 1-2.300 3 M6.600 6.600C4.300 8.100 3 12 3 12s3.500 6 9 6a8.600 8.600 0 0 0 4.400-1.200", title: qsTr("Never read"),
                  text: view.leftOut === 0 ? qsTr("Passwords, Mail and hidden folders") : view.leftOut === 1 ? qsTr("Passwords, Mail, hidden folders, and a folder of yours") : qsTr("Passwords, Mail, hidden folders, and %1 folders of yours").arg(view.n(view.leftOut)) },
                { hue: "#64748B", d: "M12 4a8 8 0 1 0 0 16a8 8 0 1 0 0-16z M12 11v5 M12 8h.01", title: qsTr("The names"), text: qsTr("From a fixed list of everyday words. Nothing is guessed about you") }]
            Repeater {
                id: knowsCards
                model: knowsRow.cards
                delegate: PlainCard {
                    required property var modelData
                    readonly property real needs: cardWords.implicitHeight + 24
                    width: (knowsRow.width - 24) / 3; height: knowsRow.tallest
                    onNeedsChanged: knowsRow.measure()
                    Component.onCompleted: knowsRow.measure()
                    IconBox { id: kb; x: 14; anchors.verticalCenter: parent.verticalCenter; size: 30; path: modelData.d; hue: modelData.hue }
                    Column {
                        id: cardWords
                        anchors.left: kb.right; anchors.leftMargin: 11; anchors.right: parent.right; anchors.rightMargin: 10; anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Strong { text: modelData.title }
                        Words { width: parent.width; text: modelData.text; font.pixelSize: Theme.fs(11); maximumLineCount: 4; elide: Text.ElideRight }
                    }
                }
            }
        }
        Rules { width: parent.width; height: implicitHeight }
        Item {
            width: parent.width; height: 32
            Words { anchors.verticalCenter: parent.verticalCenter; width: parent.width - knowsButtons.width - 16; 
                    text: view.toRead === 0 ? qsTr("A deleted file is forgotten at once.")
                        : (view.toRead === 1 ? qsTr("1 file still to read") : qsTr("%1 files still to read").arg(view.n(view.toRead))) + (view.st.waiting ? " · " + view.st.waiting : "") }
            Row {
                id: knowsButtons
                anchors.right: parent.right; spacing: 8
                PushButton { text: qsTr("Leave out a folder…"); onClicked: view.leaveOut() }
                PushButton { text: qsTr("Forget everything…"); onClicked: view.forget() }
            }
        }
    }
    signal leaveOut()
}
