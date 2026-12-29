import QtQuick
import QtQuick.Shapes
import Zirah.Ui
import Zirah.ControlPanel
import "Paint.js" as Paint
import "AiPaint.js" as AiPaint

// Control Panel › AI Assistant (the canvas board AISetup): one page in the
// states of Zirah's AI service (Ai, src/common/aiclient.h).
//   Off: the assistant drawn in its room (what you can hand it, what it can
//        never reach), what Zirah found about this computer with the memory
//        a model would take, and things people ask it.
//   Choose a model: the listed models with their size, speed and answers,
//        and whether each fits this computer (too-big ones greyed, with why).
//   Downloading: the ring, where the file comes from and through whom, and
//        the four checks before the assistant may read it.
//   Ready: on, with today's answers, the models kept here (Use, Remove: the
//        administrator's password), what you can hand it, when it gives its
//        memory back, the graphics chip, history, and who can ask it.
// History is its own page here (ai/history, AiHistoryView.qml). For
// pictures: --page ai/pick and ai/remove/<model id> open those at once.
Column {
    id: page
    property var host
    spacing: 14
    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property var ai: AiPaint.ai(t, c)
    readonly property var tone: AiPaint.tones(t, c)
    readonly property var ic: AiPaint.icons

    // ---- what the service says ---------------------------------------------------------
    readonly property var s: Ai.status || ({})
    readonly property var hw: s.hardware || ({})
    readonly property var gpu: hw.gpu || ({})
    readonly property var models: s.models || []
    readonly property var dl: s.download || ({})
    // An own model that didn't come and is gone from the list (0.9.9): not a
    // download any more, only why, above the page till OK or the next one
    readonly property bool dlDropped: dl.state === "failed" && dl.dropped === true
    readonly property bool dlActive: !!dl.id && !!dl.state && !dlDropped
    function notAddedWords(d) {
        const why = d.whyKey === "helper" ? qsTr("This is a helper that makes another model quicker, not a model of its own. Add the model it belongs to.") : (d.error || "")
        const t = qsTr("Couldn’t add %1: %2").arg(d.name || d.id || "").arg(why)
        return d.deleted ? t + " " + qsTr("The file was deleted.") : t
    }
    readonly property var inUse: models.find((m) => m.inUse) || null
    readonly property var here: models.filter((m) => m.installed).sort((a, b) => (b.inUse ? 1 : 0) - (a.inUse ? 1 : 0))
    readonly property var rec: models.find((m) => m.id === s.recommended) || null
    readonly property bool strict: s.level === "strict"
    function model(id) { return models.find((m) => m.id === id) || null }
    // Zirah's own list, and the models the person added (any .gguf chat model, 0.9.6)
    readonly property var listed: models.filter((m) => !m.own)
    readonly property bool anyOwn: models.some((m) => m.own === true)
    // The model on its way (an own one's entry is gone once copying it in failed)
    readonly property var dlModel: model(dl.id) || ({ id: dl.id || "", name: dl.name || dl.id || "", by: "", repo: "", bytes: dl.total || 0, own: dl.own === true })
    readonly property bool dlOwnFile: dlModel.own === true && !dlModel.repo
    // Add a model of your own: Ask Professor's sheet (a file, or a Hugging Face page).
    // While it's off, adding turns it on too, with the one administrator's password adding asks
    function addOwn() {
        const why = ControlPanel.openAppWith("org.zirah.Ask", ["--add-model"], "zirah-ask")
        if (why) page.host.toast(why)
    }
    // What a model needs beside the memory the AI may use (0.9.11): "Needs about 6 GB",
    // with a graphics card of its own when models.json names one
    function needWords(m) {
        const r = /, or an? (\d+(?:\.\d+)?) GB graphics card$/.exec(m.memText || "")
        return r ? qsTr("Needs about %1, or a graphics card with %2 GB").arg(AiPaint.gb(m.needGB || 0)).arg(r[1])
                 : qsTr("Needs about %1").arg(AiPaint.gb(m.needGB || 0))
    }
    // Memory: the computer's, what's in use now, what a model takes while awake
    readonly property real memGB: hw.memGB || 0
    property real usedGB: 0
    function readMemory() { usedGB = Ai.sample ? (s.sampleUsedGB || 0) : ControlPanel.memoryInUse() }
    Timer { interval: 15000; repeat: true; running: true; onTriggered: page.readMemory() }
    function awakeGB(m) {
        if (!m) return 0
        const eng = s.engine || {}
        if (m.inUse && eng.memMB > 0) return eng.memMB / 1024
        return m.needGB || 0
    }

    // ---- where we are --------------------------------------------------------------------
    property string view: ""                  // "" or "history"
    property bool picking: false              // Turn on… or Get another model: the list
    property string chosen: ""                // the model picked in the list
    property string pendingDownload: ""       // once it's on (it may ask for a password first)
    readonly property string mode: view === "history" ? "history"
                                 : !Ai.present ? "off"
                                 : picking ? "pick"
                                 : !Ai.on ? "off"
                                 : inUse ? "ready"
                                 : dlActive ? "download"
                                 : "pick"
    function go(v) {
        view = v || ""
        let p = page.parent
        while (p && p.contentY === undefined) p = p.parent
        if (p) p.contentY = 0
    }
    function openSub(sub) {
        // "…@600": then scrolled down that far (pictures of the page's lower half)
        const down = (sub || "").match(/@(\d+)$/)
        if (down) { sub = sub.slice(0, down.index); scrollLater.y = parseInt(down[1]); scrollLater.restart() }
        const parts = (sub || "").split("/")
        if (parts[0] === "history") go("history")
        else if (parts[0] === "pick") { go(""); startPicking() }
        else if (parts[0] === "remove" && parts[1]) { go(""); Qt.callLater(() => page.askRemove(parts[1])) }
        else go("")
    }
    onHostChanged: if (host && host.subPage) Qt.callLater(() => page.openSub(host.subPage))
    Connections {
        target: ControlPanel
        function onPageRequested(p) {
            if (p === "ai") page.go("")
            else if (p.startsWith("ai/")) page.openSub(p.slice(3))
        }
    }
    Component.onCompleted: readMemory()
    Timer {
        id: scrollLater
        property int y: 0
        interval: 500
        onTriggered: {
            let p = page.parent
            while (p && p.contentY === undefined) p = p.parent
            if (p) p.contentY = Math.max(0, Math.min(p.contentHeight - p.height, y))
        }
    }

    function startPicking() {
        const fit = models.filter((m) => m.fits && !m.installed)
        chosen = rec && !rec.installed ? rec.id : (fit.length ? fit[fit.length - 1].id : (models.length ? models[0].id : ""))
        picking = true
    }
    function turnOn() {
        Ai.clearError()
        if (here.length > 0) Ai.setOn(true)
        else startPicking()
    }
    // Download the model picked: turned on first (at Strict that asks for an
    // administrator's password), then the download, once it's on
    function getChosen() {
        const m = model(chosen)
        if (!m) return
        Ai.clearError()
        picking = false
        if (m.installed) { Ai.use(m.id); if (!Ai.on) Ai.setOn(true); return }
        if (Ai.on) Ai.download(m.id)
        else { pendingDownload = m.id; Ai.setOn(true) }
    }
    Connections {
        target: Ai
        function onChanged() {
            if (page.pendingDownload !== "" && Ai.on) { Ai.download(page.pendingDownload); page.pendingDownload = "" }
        }
        function onErrorChanged() { if (Ai.error !== "") page.pendingDownload = "" }
    }

    // The page's own button in its header: Turn off
    property Component headerTools: Ai.on && view === "" ? turnOffTool : null
    Component {
        id: turnOffTool
        AiButton { text: qsTr("Turn off"); icon: page.ic.power; enabled: Ai.busy === ""; onClicked: { Ai.clearError(); Ai.setOn(false) } }
    }

    // ---- words ---------------------------------------------------------------------------
    function gpuShort(name) { return (name || "").replace(/ graphics$/i, "") }
    function ownerOf(m) {
        if (!m) return ""
        const by = m.by || ""
        const file = by.match(/\(file by (.+)\)/)
        if (file) return qsTr("the %1’s").arg(file[1])
        return by.toLowerCase().endsWith("team") ? qsTr("the %1’s").arg(by) : qsTr("%1’s").arg(by)
    }
    function capital(text) { return text ? text.charAt(0).toUpperCase() + text.slice(1) : text }
    function fitWords() {
        const tiers = ["Tiny", "Small", "Medium", "Large"]
        const fit = tiers.filter((tr) => models.some((m) => m.tier === tr && m.fits))
        if (!fit.length) return qsTr("No model fits yet")
        if (fit.length === tiers.length) return qsTr("Every model fits")
        if (fit.length === 1) return qsTr("Only the %1 model fits").arg(fit[0])
        const shown = fit.filter((x) => x !== "Tiny")
        return shown.length === 1 ? qsTr("%1 models fit").arg(shown[0]) : qsTr("%1 and %2 models fit").arg(shown.slice(0, -1).join(", ")).arg(shown[shown.length - 1])
    }
    function stateWords() {
        const st = Ai.state
        if (st === "asleep") return qsTr("Asleep: wakes in a few seconds when asked")
        if (st === "starting") return qsTr("Waking up…")
        if (st === "ready") return qsTr("Awake: answers at once")
        if (st === "working") return (s.working && s.working.source) ? qsTr("Working: answering in %1").arg(s.working.source) : qsTr("Working on an answer")
        if (st === "paused") return s.pausedUntil > 0 ? qsTr("Paused until %1").arg(AiPaint.hhmm(s.pausedUntil)) : qsTr("Paused until you go on")
        if (st === "broken") return qsTr("Stopped: %1").arg(s.brokenWhy || qsTr("the engine didn’t start"))
        return ""
    }

    // ---- small pieces --------------------------------------------------------------------
    component Small: Text { color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); wrapMode: Text.Wrap }
    component Heading: Row {
        id: heading
        property string title
        property string sub
        // The width it has (0: as wide as its words): the words after the title
        // end in "…" rather than run into what's beside it (0.9.9: the two
        // cards' headings met at Larger text)
        property real room: 0
        spacing: 8
        Text { id: headTitle; text: parent.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
        Text {
            anchors.baseline: headTitle.baseline; visible: text !== "" && (heading.room <= 0 || width > 24)
            width: heading.room > 0 ? Math.max(0, Math.min(implicitWidth, heading.room - headTitle.implicitWidth - heading.spacing)) : implicitWidth
            elide: Text.ElideRight
            text: parent.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
        }
    }
    component Dots: Row {
        id: dots
        property int n: 0
        spacing: 3
        Accessible.role: Accessible.StaticText
        Accessible.name: qsTr("%1 of 5").arg(n)
        HoverHandler { id: dotsHover }
        HoverTip { target: dots; hovered: dotsHover.hovered; text: qsTr("%1 of 5").arg(dots.n) }
        Repeater {
            model: 5
            delegate: Rectangle {
                required property int index
                width: 8; height: 8; radius: page.c.square ? 0 : 4
                color: index < parent.n ? page.ai.mid : (page.c.mono ? page.c.bg : page.ai.track)
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
            }
        }
    }
    component TierPill: Rectangle {
        property string tier
        readonly property var h: AiPaint.hue(AiPaint.tierHue[tier] || AiPaint.AI, page.t, page.c)
        width: tierText.implicitWidth + 12; height: 17
        radius: page.c.square ? 0 : 5
        color: page.c.mono ? page.c.bg : h.soft
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        Text { id: tierText; anchors.centerIn: parent; text: parent.tier; color: parent.h.ink; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.DemiBold }
    }
    // A chip on the deep cards
    component DeepChip: Rectangle {
        id: chip
        property string text
        property string icon
        property var deep
        width: chipRow.implicitWidth + 18; height: 24
        radius: page.c.square ? 0 : 7
        color: deep ? deep.chip : "transparent"
        border.width: 1; border.color: deep ? deep.chipBorder : "transparent"
        Accessible.role: Accessible.StaticText
        Accessible.name: text
        Row {
            id: chipRow
            anchors.centerIn: parent
            spacing: 6
            PathIcon { visible: chip.icon !== ""; anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.4; path: chip.icon; color: chip.deep ? chip.deep.text : page.c.text }
            Text { anchors.verticalCenter: parent.verticalCenter; text: chip.text; color: chip.deep ? chip.deep.text : page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
        }
    }
    component IconSquare: Rectangle {
        property string path
        property color ink: page.ai.ink
        property color fill: page.ai.soft
        width: 32; height: 32
        radius: page.c.square ? 0 : 8
        color: page.c.mono ? page.c.bg : fill
        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
        PathIcon { anchors.centerIn: parent; size: 16; lineWidth: 2; path: parent.path; color: parent.ink }
    }
    component Link: Text {
        id: link
        property string tip: ""      // for one with no words of its own (✕)
        signal activated()
        color: page.c.mono ? page.c.text : page.c.accent
        font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
        font.underline: page.c.mono || linkMouse.containsMouse
        Accessible.role: Accessible.Link
        Accessible.name: text
        Accessible.onPressAction: activated()
        MouseArea { id: linkMouse; anchors.fill: parent; anchors.margins: -4; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: parent.activated() }
        HoverTip { target: link; hovered: linkMouse.containsMouse; text: link.tip }
    }

    // + a model of your own
    component AddOwnLink: Row {
        property alias text: addLink.text
        spacing: 7
        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.4; path: page.ic.plus; color: page.c.mono ? page.c.text : page.c.accent }
        Link { id: addLink; objectName: "aiAddOwn"; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Add a model of your own"); onActivated: page.addOwn() }
    }

    // ---- what's happening, or why not ----------------------------------------------------
    Rectangle {
        visible: Ai.error !== "" && page.mode !== "history"
        width: parent.width
        height: errText.implicitHeight + 18
        radius: page.c.square ? 0 : 8
        color: page.tone.bad.soft
        border.width: 1; border.color: page.tone.bad.line
        PathIcon { x: 12; y: 10; size: 15; lineWidth: 2.2; path: page.ic.warn; color: page.tone.bad.ink }
        Text {
            id: errText
            x: 36; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - 40
            wrapMode: Text.Wrap
            text: Ai.error === "Not allowed." ? qsTr("Not done: the administrator’s password wasn’t given.") : Ai.error
            color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Link { anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter; text: "✕"; Accessible.name: qsTr("Dismiss"); tip: qsTr("Dismiss"); onActivated: Ai.clearError() }
    }
    // Why a model you added isn't here (the Models menu says the same)
    Rectangle {
        objectName: "aiNotAdded"
        visible: page.dlDropped && page.mode !== "history"
        width: parent.width
        height: Math.max(notAddedText.implicitHeight, notAddedOk.height) + 18
        radius: page.c.square ? 0 : 8
        color: page.tone.bad.soft
        border.width: 1; border.color: page.tone.bad.line
        PathIcon { x: 12; y: 10; size: 15; lineWidth: 2.2; path: page.ic.warn; color: page.tone.bad.ink }
        Text {
            id: notAddedText
            x: 36; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - x - notAddedOk.width - 28
            wrapMode: Text.Wrap
            text: page.dlDropped ? page.notAddedWords(page.dl) : ""
            color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
        }
        AiButton {
            id: notAddedOk
            objectName: "aiNotAddedOk"
            anchors.right: parent.right; anchors.rightMargin: 12; anchors.verticalCenter: parent.verticalCenter
            width: Math.max(64, implicitWidth)
            text: qsTr("OK")
            enabled: Ai.busy === ""
            onClicked: Ai.cancelDownload()
        }
    }
    Row {
        visible: Ai.busy !== "" && page.mode !== "history"
        spacing: 8
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: 8; height: 8; radius: page.c.square ? 0 : 4
            color: page.ai.mid
            SequentialAnimation on opacity { loops: Animation.Infinite; running: Ai.busy !== ""; NumberAnimation { to: 0.25; duration: Theme.durBreath } NumberAnimation { to: 1; duration: Theme.durBreath } }
        }
        Text { text: Ai.busy + "…"; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
    }
    Rectangle {
        visible: !Ai.present && page.mode !== "history"
        width: parent.width
        height: absentText.implicitHeight + 20
        radius: page.c.square ? 0 : 8
        color: page.tone.warn.soft
        border.width: 1; border.color: page.tone.warn.line
        Text {
            id: absentText
            x: 14; anchors.verticalCenter: parent.verticalCenter
            width: parent.width - 28; wrapMode: Text.Wrap
            text: qsTr("Zirah’s AI service isn’t answering, so the professor’s AI can’t be turned on from here just now. Restarting the computer usually brings it back.")
            color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
        }
    }

    // ======================================================================================
    // Off: the room, this computer, things people ask
    // ======================================================================================
    PageHero {
        visible: page.mode === "off"
        width: parent.width
        hue: AiPaint.AI
        padding: 14
        Item {
            id: offTop
            readonly property bool narrow: width < 660
            width: parent.width
            height: narrow ? offWalls.height + 16 + offWords.implicitHeight : Math.max(offWalls.height, offWords.implicitHeight)
            AiWalls {
                id: offWalls
                width: offTop.narrow ? parent.width : Math.min(500, parent.width - 236)
                height: 200
                inside: qsTr("Off")
            }
            Column {
                id: offWords
                x: offTop.narrow ? 0 : offWalls.width + 22
                y: offTop.narrow ? offWalls.height + 16 : (parent.height - implicitHeight) / 2
                width: parent.width - x
                spacing: 10
                Row {
                    spacing: 9
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: offPill.implicitWidth + 14; height: 20
                        radius: page.c.square ? 0 : 10
                        color: page.c.mono ? page.c.bg : page.ai.card
                        border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
                        Text { id: offPill; anchors.centerIn: parent; text: qsTr("OFF"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(10.5); font.weight: Font.Bold; font.letterSpacing: 0.6 }
                    }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Nothing is running"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold }
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap; lineHeight: 1.15
                    text: page.here.length > 0
                          ? qsTr("Turn it on to use %1, already on this computer. It works without the internet.").arg((page.inUse || page.here[0]).name)
                          : qsTr("Turn it on to choose a model. The model is a file of numbers; it downloads once and then works without the internet.")
                    color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                Flow {
                    width: parent.width
                    spacing: 16
                    AiButton {
                        primary: true
                        text: page.here.length > 0 ? qsTr("Turn on") : qsTr("Turn on…")
                        icon: page.ic.sparkOne
                        enabled: Ai.present && Ai.busy === ""
                        onClicked: page.turnOn()
                    }
                    // Not only Zirah's five (0.9.8: with none of them here, Add a model was out of reach)
                    AddOwnLink { visible: Ai.present; height: 34 }
                }
                Small {
                    visible: page.strict
                    width: parent.width
                    text: qsTr("At Strict, turning it on asks for an administrator’s password.")
                }
            }
        }
    }

    // This computer: what Zirah found, and the room a model would take
    Card {
        visible: page.mode === "off" && Ai.present
        width: parent.width
        padding: 16
        spacing: 12
        Item {
            width: parent.width; height: 24
            Heading { anchors.verticalCenter: parent.verticalCenter; title: qsTr("This computer"); sub: qsTr("· what Zirah found") }
            Rectangle {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                width: fitRow.implicitWidth + 16; height: 22
                radius: page.c.square ? 0 : 6
                color: page.tone.ok.soft
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                Row {
                    id: fitRow
                    anchors.centerIn: parent
                    spacing: 5
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.6; path: page.ic.check; color: page.tone.ok.ink }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: page.fitWords(); color: page.tone.ok.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                }
            }
        }
        Row {
            id: hwRow
            width: parent.width
            spacing: 10
            Repeater {
                model: [
                    { d: page.ic.memory, value: AiPaint.gb(page.memGB), label: qsTr("Memory") },
                    { d: page.ic.gpu, value: page.gpu.name ? page.gpuShort(page.gpu.name) : qsTr("No graphics chip"),
                      label: !page.gpu.name ? qsTr("Answers come from the processor")
                           : !page.gpu.usable ? qsTr("Graphics, not used for answers")
                           : page.gpu.vramGB > 0 ? qsTr("Graphics, %1 of its own").arg(AiPaint.gb(page.gpu.vramGB))
                           : page.gpu.nvidia ? qsTr("Graphics, with memory of its own") : qsTr("Graphics, shares the memory") },
                    { d: page.ic.cpu, value: qsTr("%1 cores").arg(page.hw.cores || "?"), label: qsTr("Processor") }]
                delegate: Rectangle {
                    required property var modelData
                    width: (hwRow.width - 20) / 3; height: 48
                    radius: page.c.square ? 0 : 8
                    color: page.c.mono ? page.c.bg : "transparent"
                    border.width: 1; border.color: page.c.mono ? page.c.text : page.c.cardBorder
                    PathIcon { x: 12; anchors.verticalCenter: parent.verticalCenter; size: 20; lineWidth: 1.8; path: modelData.d; color: page.ai.ink }
                    Column {
                        x: 42; anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - x - 8
                        Text { width: parent.width; elide: Text.ElideRight; text: modelData.value; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                        Text { width: parent.width; elide: Text.ElideRight; text: modelData.label; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
            }
        }
        AiMemBar {
            width: parent.width
            totalGB: page.memGB; usedGB: page.usedGB
            readonly property var m: page.inUse || page.rec
            modelGB: page.awakeGB(m)
            modelLabel: m ? qsTr("%1 while awake").arg(m.name) : qsTr("A model")
        }
    }

    Card {
        visible: page.mode === "off"
        width: parent.width
        padding: 16
        AiAsks { width: parent.width }
    }

    // ======================================================================================
    // Choose a model, by this computer
    // ======================================================================================
    PageHero {
        visible: page.mode === "pick"
        width: parent.width
        hue: AiPaint.AI
        padding: 14
        Column {
            width: parent.width
            spacing: 10
            Row {
                width: parent.width
                spacing: 8
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2; path: page.ic.memory; color: page.ai.ink }
                Text {
                    anchors.verticalCenter: parent.verticalCenter
                    text: {
                        const host = (ControlPanel.about || {}).hostName || ""
                        const g = page.gpu.name ? qsTr(", %1").arg(page.gpu.name) : ""
                        return (Ai.sample ? qsTr("This computer") : (host || qsTr("This computer"))) + ": " + qsTr("%1 of memory").arg(AiPaint.gb(page.memGB)) + g + "."
                    }
                    color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("A model must fit in memory beside your apps."); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
            }
            // How much the AI may use, with the models on it (0.9.11)
            Rectangle { width: parent.width; height: 1; color: page.c.divider }
            AiMemoryCard {
                objectName: "aiMemoryPick"
                width: parent.width
                owner: page
                focusModel: page.model(page.chosen)
            }
        }
    }

    Card {
        id: list
        visible: page.mode === "pick"
        width: parent.width
        padding: 6
        spacing: 6
        // Columns: the radio, the model, size, speed, answers, fits
        readonly property real colSize: 66
        readonly property real colDots: 84
        readonly property real colFits: Math.min(190, width * 0.24)
        readonly property real colModel: width - 12 - 34 - colSize - 2 * colDots - colFits - 20
        Item {
            width: parent.width; height: 26
            Row {
                x: 46; anchors.verticalCenter: parent.verticalCenter
                Repeater {
                    model: [[qsTr("Model"), list.colModel], [qsTr("Size"), list.colSize], [qsTr("Speed here"), list.colDots], [qsTr("Answers"), list.colDots], [qsTr("Fits?"), list.colFits]]
                    delegate: Text { required property var modelData; width: modelData[1]; text: modelData[0]; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold }
                }
            }
            Rectangle { anchors.bottom: parent.bottom; width: parent.width; height: 1; color: page.c.divider }
        }
        Repeater {
            model: page.models
            delegate: Rectangle {
                id: row
                required property var modelData
                readonly property var m: modelData
                readonly property bool picked: page.chosen === m.id
                readonly property bool canPick: m.fits || m.installed
                width: list.width - 12; x: 0
                height: 50
                radius: page.c.square ? 0 : 8
                color: picked ? page.ai.soft : (rowMouse.containsMouse && canPick ? page.c.hover : "transparent")
                border.width: picked ? 2 : 1
                border.color: picked ? page.ai.mid : page.c.cardBorder
                opacity: canPick ? 1 : 0.55
                Accessible.role: Accessible.RadioButton
                Accessible.name: m.name + ", " + Ai.bytes(m.bytes) + ", " + fitText.text
                Accessible.checked: picked
                // The radio
                Rectangle {
                    x: 12; anchors.verticalCenter: parent.verticalCenter
                    width: 18; height: 18; radius: 9
                    color: row.picked ? page.ai.mid : "transparent"
                    border.width: row.picked ? 0 : 1.5
                    border.color: page.c.mono ? page.c.text : page.ai.dk ? Qt.rgba(1, 1, 1, 0.4) : page.ai.classic ? "#5E6373" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.3)
                    Rectangle { visible: row.picked; anchors.centerIn: parent; width: 8; height: 8; radius: 4; color: page.c.mono ? page.c.bg : "#FFFFFF" }
                }
                Row {
                    x: 46; anchors.verticalCenter: parent.verticalCenter
                    Column {
                        width: list.colModel
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 2
                        Row {
                            spacing: 7
                            Text { text: row.m.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold }
                            TierPill { anchors.verticalCenter: parent.verticalCenter; tier: row.m.tier }
                        }
                        Text {
                            width: parent.width - 8; elide: Text.ElideRight
                            text: row.m.own ? qsTr("Added by you · Not checked by Zirah") : row.m.by.replace(/ \(.*\)$/, "") + " · " + row.m.what
                            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                        }
                    }
                    Text { width: list.colSize; anchors.verticalCenter: parent.verticalCenter; text: Ai.bytes(row.m.bytes); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                    // Speed and answers are Zirah's own measures: not known for an own model
                    Item { width: list.colDots; height: 16; anchors.verticalCenter: parent.verticalCenter; Dots { visible: !row.m.own; anchors.verticalCenter: parent.verticalCenter; n: row.m.speed } Text { visible: row.m.own === true; anchors.verticalCenter: parent.verticalCenter; text: "—"; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12); Accessible.name: qsTr("Not known") } }
                    Item { width: list.colDots; height: 16; anchors.verticalCenter: parent.verticalCenter; Dots { visible: !row.m.own; anchors.verticalCenter: parent.verticalCenter; n: row.m.smart } Text { visible: row.m.own === true; anchors.verticalCenter: parent.verticalCenter; text: "—"; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12); Accessible.name: qsTr("Not known") } }
                    Column {
                        width: list.colFits
                        anchors.verticalCenter: parent.verticalCenter
                        spacing: 1
                        Row {
                            spacing: 4
                            readonly property color ink: row.m.installed || (row.m.fits && !row.m.recommended) ? page.tone.ok.ink : row.m.fits ? page.ai.ink : page.tone.warn.ink
                            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.6; path: row.m.fits || row.m.installed ? page.ic.check : page.ic.warn; color: parent.ink }
                            Text {
                                id: fitText
                                text: row.m.installed ? (row.m.inUse ? qsTr("In use here") : qsTr("On this computer"))
                                    : !row.m.fits ? qsTr("More than the AI may use")
                                    : row.m.recommended ? qsTr("Best for this computer") : qsTr("Fits this computer")
                                color: parent.ink; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold
                            }
                        }
                        Text { width: list.colFits - 6; elide: Text.ElideRight; text: page.needWords(row.m); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                    }
                }
                MouseArea { id: rowMouse; anchors.fill: parent; hoverEnabled: true; enabled: row.canPick; cursorShape: Qt.PointingHandCursor; onClicked: page.chosen = row.m.id }
            }
        }
        // Under the five (0.9.8): any other chat model, from a file or a Hugging Face page
        Rectangle {
            id: addRow
            objectName: "aiPickAddOwn"
            width: list.width - 12
            height: 50
            radius: page.c.square ? 0 : 8
            color: addMouse.containsMouse ? page.c.hover : "transparent"
            border.width: 1; border.color: page.c.cardBorder
            Accessible.role: Accessible.Button
            Accessible.name: addTitle.text
            Accessible.onPressAction: page.addOwn()
            Rectangle {
                x: 12; anchors.verticalCenter: parent.verticalCenter
                width: 18; height: 18; radius: page.c.square ? 0 : 9
                color: "transparent"
                border.width: 1.5
                border.color: page.c.mono ? page.c.text : page.c.accent
                PathIcon { anchors.centerIn: parent; size: 10; lineWidth: 2.6; path: page.ic.plus; color: page.c.mono ? page.c.text : page.c.accent }
            }
            Column {
                x: 46; anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - 12
                spacing: 2
                Text { id: addTitle; text: qsTr("Add a model of your own"); color: page.c.mono ? page.c.text : page.c.accent; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; font.underline: page.c.mono && addMouse.containsMouse }
                Text { width: parent.width; elide: Text.ElideRight; text: page.capital(qsTr("any chat model in a .gguf file, from this computer or Hugging Face")); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            MouseArea { id: addMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: page.addOwn() }
        }
        Item { width: 1; height: 2 }
    }

    Row {
        visible: page.mode === "pick"
        width: parent.width
        spacing: 8
        PathIcon { y: 2; size: 13; lineWidth: 2.2; path: page.ic.info; color: page.c.muted }
        Small {
            width: parent.width - 21
            // Zirah's list only: a model the person added has its own licence (0.9.8)
            text: (page.listed.length === 5 ? qsTr("All five are %1: free to use, at home or at work.") : qsTr("Every one is %1: free to use, at home or at work.")).arg((page.listed[0] || {}).license || "Apache 2.0")
                  + (page.anyOwn ? " " + qsTr("A model you add keeps its own licence; Zirah hasn’t checked it.") : "")
                  + " " + qsTr("Speed is a guess until the model has run here once. The list comes with Zirah updates.")
        }
    }

    // Where the file comes from, and the buttons
    Card {
        visible: page.mode === "pick"
        width: parent.width
        padding: 12
        Item {
            readonly property var m: page.model(page.chosen)
            width: parent.width; height: Math.max(36, fromWords.implicitHeight)
            IconSquare { id: fromIcon; anchors.verticalCenter: parent.verticalCenter; path: page.ic.fingerprint; ink: page.ai.ink; fill: page.ai.soft }
            Column {
                id: fromWords
                anchors.left: fromIcon.right; anchors.leftMargin: 12
                anchors.right: pickButtons.left; anchors.rightMargin: 12
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    readonly property var m: parent.parent.m
                    text: !m ? qsTr("Choose a model that fits")
                        : m.own ? (m.installed ? qsTr("%1 is on this computer, added by you").arg(m.name) : qsTr("Added by you · Not checked by Zirah"))
                        : m.installed ? qsTr("%1 is on this computer already, checked").arg(m.name)
                        : qsTr("From %1 own page, the exact file Zirah checked").arg(page.ownerOf(m))
                    color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
                Text {
                    visible: !!parent.parent.m
                    width: parent.width; elide: Text.ElideRight
                    readonly property var m: parent.parent.m
                    // An own model: where it came from (its page and file, or the file's name), with no list to be in
                    text: !m ? "" : m.own ? (m.repo ? "huggingface.co/" + m.repo + " · " + String(m.path || "").replace(/^.*\//, "") : String(m.from || ""))
                        : "huggingface.co/" + m.repo + " · " + m.file + " · " + qsTr("SHA-256 in Zirah’s list")
                    color: page.c.muted; font.family: page.t.monoFont; font.pixelSize: Theme.fs(11)
                }
                Small {
                    visible: page.strict && !Ai.on
                    width: parent.width
                    text: qsTr("At Strict, turning it on asks for an administrator’s password.")
                }
            }
            Row {
                id: pickButtons
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                AiButton {
                    text: page.picking ? qsTr("Cancel") : qsTr("Turn off")
                    onClicked: { if (page.picking) page.picking = false; else Ai.setOn(false) }
                }
                AiButton {
                    readonly property var m: page.model(page.chosen)
                    primary: true
                    enabled: !!m && (m.fits || m.installed) && Ai.busy === ""
                    icon: m && m.installed ? page.ic.check : page.ic.down
                    text: !m ? qsTr("Download") : m.installed ? qsTr("Use it") : qsTr("Download %1").arg(Ai.bytes(m.bytes))
                    onClicked: page.getChosen()
                }
            }
        }
    }

    // ======================================================================================
    // Downloading, then checked (also over Ready, while another model comes)
    // ======================================================================================
    component DownloadHero: PageHero {
        id: dh
        readonly property var m: page.dlModel
        readonly property real done: page.dl.done || 0
        readonly property real total: page.dl.total || m.bytes || 1
        readonly property real frac: Math.max(0, Math.min(1, done / total))
        readonly property string st: page.dl.state || ""
        hue: AiPaint.DEEP
        deep: true
        padding: 18
        Item {
            width: parent.width
            height: Math.max(ring.height, dlWords.implicitHeight, dlButtons.implicitHeight)
            // The ring: how much is here
            Item {
                id: ring
                width: 86; height: 86
                anchors.verticalCenter: parent.verticalCenter
                Shape {
                    anchors.fill: parent
                    preferredRendererType: Shape.CurveRenderer
                    ShapePath {
                        strokeColor: dh.d.track; strokeWidth: 9; fillColor: "transparent"
                        PathAngleArc { centerX: 43; centerY: 43; radiusX: 37; radiusY: 37; startAngle: 0; sweepAngle: 360 }
                    }
                    ShapePath {
                        strokeColor: dh.st === "failed" ? Qt.rgba(1, 0.7, 0.7, 1) : "#FFFFFF"
                        strokeWidth: 9; fillColor: "transparent"
                        capStyle: page.c.square ? ShapePath.FlatCap : ShapePath.RoundCap
                        PathAngleArc { centerX: 43; centerY: 43; radiusX: 37; radiusY: 37; startAngle: -90; sweepAngle: 360 * dh.frac }
                    }
                }
                Text {
                    anchors.centerIn: parent
                    text: dh.st === "checking" ? "✓" : Math.floor(dh.frac * 100) + "%"
                    color: dh.d.text; font.family: page.t.font; font.pixelSize: Theme.fs(19); font.weight: Font.Bold
                }
                Accessible.role: Accessible.ProgressBar
                Accessible.name: qsTr("%1 percent downloaded").arg(Math.floor(dh.frac * 100))
            }
            Column {
                id: dlWords
                anchors.left: ring.right; anchors.leftMargin: 20
                anchors.right: dlButtons.left; anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: dh.st === "waiting" ? qsTr("%1 waits for another network").arg(dh.m.name)
                        : dh.st === "checking" ? qsTr("Checking %1").arg(dh.m.name)
                        : dh.st === "failed" ? (page.dlOwnFile ? qsTr("%1 wasn’t added", "a model").arg(dh.m.name) : qsTr("%1 didn’t download").arg(dh.m.name))
                        : dh.st === "copying" ? qsTr("Copying %1 in").arg(dh.m.name)
                        : qsTr("Downloading %1").arg(dh.m.name)
                    color: dh.d.text; font.family: page.t.font; font.pixelSize: Theme.fs(17); font.weight: Font.Bold
                }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: {
                        const got = qsTr("%1 of %2").arg(Ai.bytes(dh.done).replace(/ GB$/, "")).arg(Ai.bytes(dh.total))
                        if (dh.st === "waiting") return qsTr("%1 so far. This network is metered, so it goes on by itself on one that isn’t.").arg(got)
                        if (dh.st === "checking") return qsTr("All %1 here. Comparing its fingerprint with Zirah’s list.").arg(Ai.bytes(dh.total))
                        if (dh.st === "failed") return page.dl.error || qsTr("It stopped.")
                        const rate = page.dl.rate || 0
                        if (rate <= 0) return got
                        const left = (dh.total - dh.done) / rate
                        const mins = Math.round(left / 60)
                        return got + " · " + qsTr("%1 a second").arg(Ai.bytes(rate)) + " · "
                               + (left < 90 ? qsTr("about a minute left") : qsTr("about %1 minutes left").arg(mins))
                    }
                    color: dh.d.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                // (about the network: not for a file copied in from this computer)
                Flow {
                    visible: dh.st !== "failed" && dh.st !== "copying"
                    width: parent.width; topPadding: 2
                    spacing: 6
                    DeepChip { deep: dh.d; icon: page.ic.meter; text: qsTr("Pauses on metered networks") }
                    DeepChip { deep: dh.d; icon: page.ic.restart; text: qsTr("Goes on after a restart") }
                    DeepChip { deep: dh.d; icon: page.ic.wifi; text: qsTr("Network Monitor shows it as “Zirah AI”") }
                }
            }
            Column {
                id: dlButtons
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                AiButton {
                    visible: dh.st === "failed" && !page.dlOwnFile
                    width: Math.max(140, implicitWidth)
                    deepCard: true; deep: dh.d
                    icon: page.ic.restart
                    text: qsTr("Try again")
                    onClicked: { Ai.clearError(); Ai.download(page.dl.id) }
                }
                // A file from this computer is added again from its file
                AiButton {
                    visible: dh.st === "failed" && page.dlOwnFile
                    width: Math.max(140, implicitWidth)
                    deepCard: true; deep: dh.d
                    icon: page.ic.plus
                    text: qsTr("Add a model of your own")
                    onClicked: { Ai.clearError(); Ai.cancelDownload(); page.addOwn() }
                }
                AiButton {
                    visible: dh.st === "failed"
                    width: Math.max(140, implicitWidth)
                    deepCard: true; ghost: true
                    text: qsTr("Choose another")
                    onClicked: { Ai.cancelDownload(); page.startPicking() }
                }
                AiButton {
                    visible: dh.st !== "failed" && dh.st !== "checking"
                    width: 104
                    deepCard: true; ghost: true
                    text: qsTr("Cancel")
                    enabled: Ai.busy === ""
                    onClicked: Ai.cancelDownload()
                }
            }
        }
    }

    DownloadHero { visible: page.mode === "download" || (page.mode === "ready" && page.dlActive); width: parent.width }

    // Where the file comes from, and through whom
    Card {
        visible: page.mode === "download"
        width: parent.width
        padding: 14
        Row {
            id: pathRow
            width: parent.width
            spacing: 0
            readonly property var m: page.dlModel
            readonly property real arrowW: 54
            readonly property real nodeW: (width - 2 * arrowW) / 3
            Repeater {
                model: [
                    // An own model from this computer comes from its file, not a page
                    page.dlOwnFile ? { d: page.ic.file, title: qsTr("Your file"), sub: String(pathRow.m.from || pathRow.m.name || ""), hot: false }
                                   : { d: page.ic.globe, title: "huggingface.co", sub: page.capital(qsTr("%1 own page, at a fixed version").arg(page.ownerOf(pathRow.m))), hot: false },
                    { arrow: true },
                    { d: page.ic.shield, title: qsTr("Zirah’s AI service"), sub: page.dlOwnFile ? qsTr("Copies and checks. Never runs the model") : qsTr("Downloads and checks. Never runs the model"), hot: true },
                    { arrow: true },
                    { d: page.ic.lock, title: qsTr("The models folder"), sub: qsTr("Read-only to the AI; never leaves"), hot: false }]
                delegate: Item {
                    required property var modelData
                    width: modelData.arrow ? pathRow.arrowW : pathRow.nodeW
                    height: 68
                    // An arrow, with a dot riding it
                    Item {
                        visible: !!modelData.arrow
                        anchors.fill: parent
                        Rectangle { x: 6; width: parent.width - 16; height: 2; anchors.verticalCenter: parent.verticalCenter; color: page.c.mono ? page.c.text : page.ai.dk ? Qt.rgba(1, 1, 1, 0.3) : page.ai.classic ? "#5E6373" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.25) }
                        PathIcon { anchors.right: parent.right; anchors.rightMargin: 4; anchors.verticalCenter: parent.verticalCenter; size: 12; lineWidth: 2.2; path: "M9 6l6 6-6 6"; color: page.c.mono ? page.c.text : page.ai.dk ? Qt.rgba(1, 1, 1, 0.45) : page.ai.classic ? "#5E6373" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.4) }
                        Rectangle { x: parent.width / 2 - 6; anchors.verticalCenter: parent.verticalCenter; width: 9; height: 9; radius: page.c.square ? 0 : 4.5; color: page.ai.mid }
                    }
                    Rectangle {
                        visible: !modelData.arrow
                        anchors.fill: parent
                        radius: page.c.square ? 0 : 8
                        color: modelData.hot ? page.ai.soft : (page.c.mono ? page.c.bg : "transparent")
                        border.width: modelData.hot && page.c.mono ? 2 : 1
                        border.color: modelData.hot ? page.ai.line : page.c.cardBorder
                        Rectangle {
                            id: nodeIcon
                            x: 10; anchors.verticalCenter: parent.verticalCenter
                            width: 34; height: 34; radius: page.c.square ? 0 : 8
                            color: modelData.hot ? page.ai.mid : (page.c.mono ? page.c.bg : page.ai.track)
                            border.width: page.c.mono && !modelData.hot ? 1 : 0; border.color: page.c.text
                            PathIcon { anchors.centerIn: parent; size: 17; lineWidth: 2; path: modelData.d || ""; color: modelData.hot ? (page.c.mono ? page.c.bg : "#FFFFFF") : page.ai.ink }
                        }
                        Column {
                            anchors.left: nodeIcon.right; anchors.leftMargin: 10
                            anchors.right: parent.right; anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 1
                            Text { width: parent.width; elide: Text.ElideRight; text: modelData.title || ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 2; elide: Text.ElideRight; text: modelData.sub || ""; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                        }
                    }
                }
            }
        }
    }

    // The four checks before the assistant may read the file
    Card {
        id: checks
        visible: page.mode === "download"
        width: parent.width
        readonly property var m: page.dlModel
        readonly property bool own: m.own === true
        readonly property string st: page.dl.state || ""
        readonly property bool sizeDone: (page.dl.done || 0) >= (page.dl.total || 1) || st === "checking"
        readonly property string err: page.dl.error || ""
        Item {
            width: parent.width; height: 36
            Text { x: 14; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Zirah checks the file before the AI may read it"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13.5); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
        }
        Repeater {
            model: [
                // An own model: from the page or file the person chose, and Hugging Face's fingerprint (a file has none to compare)
                { kind: "done", title: !checks.own ? qsTr("From the address Zirah lists") : page.dlOwnFile ? qsTr("From the file you chose") : qsTr("From the page you chose"),
                  sub: page.dlOwnFile ? String(checks.m.from || checks.m.name || "") : qsTr("huggingface.co/%1, pinned to one version").arg(checks.m.repo), state: qsTr("Done") },
                { kind: "done", title: qsTr("A model file and nothing else"), sub: qsTr("GGUF: numbers and words, no program code inside"), state: qsTr("Done") },
                { kind: checks.st === "failed" && /size|bigger/i.test(checks.err) ? "bad" : checks.sizeDone ? "done" : "now",
                  title: qsTr("Exactly the right size"), sub: qsTr("%1 bytes").arg(AiPaint.grouped(checks.m.bytes || 0)),
                  state: checks.st === "failed" && /size|bigger/i.test(checks.err) ? qsTr("Wrong") : checks.sizeDone ? qsTr("Done")
                       : qsTr("%1 of %2").arg(Ai.bytes(page.dl.done || 0).replace(/ GB$/, "")).arg(Ai.bytes(page.dl.total || checks.m.bytes || 0)) },
                page.dlOwnFile
                ? { kind: checks.st === "failed" && !/size|bigger|ended|disk|write/i.test(checks.err) ? "bad" : "wait",
                    title: qsTr("A chat model Zirah can run"), sub: qsTr("Its header is read again from the copy"),
                    state: checks.st === "failed" && !/size|bigger|ended|disk|write/i.test(checks.err) ? qsTr("Wrong") : qsTr("At the end") }
                : { kind: checks.st === "failed" && /fingerprint/i.test(checks.err) ? "bad" : checks.st === "checking" ? "now" : "wait",
                    title: qsTr("Exactly the right fingerprint"),
                    sub: checks.own ? qsTr("SHA-256, compared with the one Hugging Face gives") : qsTr("SHA-256, compared with the list inside Zirah’s sealed system"),
                    state: checks.st === "failed" && /fingerprint/i.test(checks.err) ? qsTr("Didn’t match") : checks.st === "checking" ? qsTr("Checking…") : qsTr("At the end") }]
            delegate: Item {
                required property var modelData
                width: checks.width; height: 39
                Rectangle { width: parent.width; height: 1; color: page.c.divider }
                Rectangle {
                    id: mark
                    x: 14; anchors.verticalCenter: parent.verticalCenter
                    width: 22; height: 22; radius: page.c.square ? 0 : 11
                    readonly property string k: modelData.kind
                    color: k === "done" ? page.tone.ok.fill : k === "bad" ? page.tone.bad.fill : k === "now" ? page.ai.soft : "transparent"
                    border.width: k === "done" || k === "bad" ? 0 : 1.5
                    border.color: k === "now" ? page.ai.line : (page.c.mono ? page.c.text : page.c.divider)
                    PathIcon {
                        anchors.centerIn: parent; size: 12; lineWidth: 2.6
                        path: mark.k === "done" ? page.ic.check : mark.k === "bad" ? page.ic.cross : mark.k === "now" ? page.ic.down : page.ic.clock
                        color: mark.k === "done" || mark.k === "bad" ? (page.c.mono ? page.c.bg : "#FFFFFF") : mark.k === "now" ? page.ai.ink : page.c.muted
                    }
                }
                Text { x: 48; width: parent.width * 0.33 - 30; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: modelData.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                Text { x: parent.width * 0.4; width: parent.width * 0.6 - stateText.width - 30; anchors.verticalCenter: parent.verticalCenter; elide: Text.ElideRight; text: modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
                Text {
                    id: stateText
                    anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                    text: modelData.state
                    color: modelData.kind === "done" ? page.tone.ok.ink : modelData.kind === "bad" ? page.tone.bad.ink : modelData.kind === "now" ? page.ai.ink : page.c.muted
                    font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
                }
            }
        }
    }

    // ======================================================================================
    // Ready: on, with today; the models here; what you can hand it; who can ask
    // ======================================================================================
    PageHero {
        id: readyHero
        visible: page.mode === "ready"
        width: parent.width
        hue: AiPaint.DEEP
        deep: true
        padding: 18
        readonly property var today: page.s.today || ({})
        readonly property var hours: today.hours || []
        // Ten hours: up to the last one with answers (or now)
        readonly property int lastHour: {
            let last = -1
            for (let i = 0; i < hours.length; ++i) if (hours[i] > 0) last = i
            return last >= 0 ? last : new Date().getHours()
        }
        readonly property int firstHour: Math.max(0, Math.min(14, lastHour - 8))
        readonly property var shown: Array.from({ length: 10 }, (_, i) => hours[firstHour + i] || 0)
        readonly property int most: Math.max(1, ...shown)
        Item {
            width: parent.width
            height: Math.max(64, readyWords.implicitHeight, todayBox.height)
            Item {
                id: readyIcon
                width: 56; height: 56
                anchors.verticalCenter: parent.verticalCenter
                FxIcon { id: readyPic; anchors.fill: parent; size: 56; iconId: "ai" }
                IconTile { visible: !readyPic.available; size: 56; path: page.ic.spark; fg: "#7E22CE"; bg: "#F3E8FF" }
            }
            Column {
                id: readyWords
                anchors.left: readyIcon.right; anchors.leftMargin: 18
                anchors.right: todayBox.left; anchors.rightMargin: 16
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                Flow {
                    width: parent.width
                    spacing: 10
                    Text { text: qsTr("On · %1").arg(page.inUse ? page.inUse.name : ""); color: readyHero.d.text; font.family: page.t.font; font.pixelSize: Theme.fs(18); font.weight: Font.Bold }
                    // A long "Stopped: …" wraps before the day's chart (0.9.8)
                    Text { width: Math.min(implicitWidth, parent.width); wrapMode: Text.Wrap; height: lineCount > 1 ? implicitHeight : Theme.fs(18) * 1.3; verticalAlignment: Text.AlignBottom; bottomPadding: 1; text: page.stateWords(); color: readyHero.d.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                }
                Flow {
                    width: parent.width
                    spacing: 6
                    DeepChip {
                        deep: readyHero.d; icon: page.ic.lock
                        text: page.s.wallsChecked > 0 ? qsTr("No internet: checked %1").arg(AiPaint.hhmm(page.s.wallsChecked)) : qsTr("No internet: checked at every start")
                    }
                    DeepChip {
                        deep: readyHero.d
                        readonly property bool usesGpu: (page.s.engine || {}).usesGpu === true || (page.gpu.usable === true && page.s.gpu !== "off" && Ai.state !== "ready" && Ai.state !== "working")
                        icon: usesGpu ? page.ic.gpu : page.ic.cpu
                        text: usesGpu ? qsTr("Graphics chip: %1").arg(page.gpuShort(page.gpu.name)) : qsTr("Processor: %1 cores").arg(page.hw.cores || "?")
                    }
                    DeepChip { deep: readyHero.d; icon: page.ic.fingerprint; text: qsTr("File fingerprint: matches") }
                    AiButton {
                        visible: Ai.state === "paused"
                        implicitHeight: 24; fontSize: 11.5; padding: 10
                        deepCard: true; deep: readyHero.d
                        text: qsTr("Go on now")
                        onClicked: Ai.resume()
                    }
                }
            }
            // Today, per hour
            Column {
                id: todayBox
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                width: Math.max(178, todayWords.implicitWidth)
                spacing: 4
                Row {
                    id: todayWords
                    spacing: 6
                    Text { id: todayN; text: String(readyHero.today.answers || 0); color: readyHero.d.text; font.family: page.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold }
                    Text {
                        anchors.baseline: todayN.baseline
                        readonly property real each: (readyHero.today.answers || 0) > 0 ? readyHero.today.ms / readyHero.today.answers / 1000 : 0
                        text: each > 0 ? qsTr("answers today · %1 s each").arg(each.toLocaleString(Qt.locale(), "f", 1)) : qsTr("answers today")
                        color: readyHero.d.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5)
                    }
                }
                Row {
                    height: 40
                    spacing: 4
                    Repeater {
                        model: readyHero.shown
                        delegate: Rectangle {
                            required property var modelData
                            anchors.bottom: parent.bottom
                            width: 14; height: 3 + modelData / readyHero.most * 36
                            color: modelData > 0 ? (page.c.mono ? page.c.bg : "#FFFFFF") : Qt.rgba(1, 1, 1, 0.25)
                            border.width: page.c.mono ? 1 : 0; border.color: page.c.bg
                        }
                    }
                }
                Item {
                    width: 176; height: 14
                    Repeater {
                        model: [0, 4, 8]
                        delegate: Text {
                            required property int modelData
                            x: modelData === 0 ? 0 : modelData === 8 ? parent.width - width : modelData * 18 + 7 - width / 2
                            text: (readyHero.firstHour + modelData) + ":00"
                            color: readyHero.d.muted; font.family: page.t.font; font.pixelSize: Theme.fs(10.5)
                        }
                    }
                }
                Accessible.role: Accessible.Graphic
                Accessible.name: qsTr("%1 answers today").arg(readyHero.today.answers || 0)
            }
        }
    }

    // How much of the memory the AI may use (0.9.11, board AIMemory)
    Card {
        visible: page.mode === "ready"
        width: parent.width
        padding: 16
        AiMemoryCard {
            objectName: "aiMemoryReady"
            width: parent.width
            owner: page
            focusModel: page.inUse
        }
    }

    Row {
        id: readyCards
        visible: page.mode === "ready"
        width: parent.width
        spacing: 12
        readonly property real colW: (width - spacing) / 2
        readonly property real tall: Math.max(modelsCol.fixedHeight, seesCol.implicitHeight)

        // The models kept here, and their space
        Rectangle {
            width: readyCards.colW; height: readyCards.tall
            radius: page.c.radius
            color: page.c.card
            border.width: 1; border.color: page.c.cardBorder
            Column {
                id: modelsCol
                width: parent.width
                Item { width: parent.width; height: 38; Heading { x: 14; room: parent.width - 28; anchors.verticalCenter: parent.verticalCenter; title: qsTr("Models on this computer"); sub: qsTr("for everyone who uses it") } }
                Repeater {
                    model: page.here
                    delegate: Item {
                        id: mrow
                        required property var modelData
                        width: modelsCol.width; height: 50
                        Rectangle { width: parent.width; height: 1; color: page.c.divider }
                        IconSquare {
                            id: mIcon
                            x: 14; anchors.verticalCenter: parent.verticalCenter
                            readonly property var h: AiPaint.hue(AiPaint.tierHue[mrow.modelData.tier] || AiPaint.AI, page.t, page.c)
                            fill: h.soft; ink: h.ink
                            path: mrow.modelData.inUse ? page.ic.sparkOne : page.ic.sparkOne
                        }
                        Column {
                            anchors.left: mIcon.right; anchors.leftMargin: 11
                            anchors.right: mActions.left; anchors.rightMargin: 8
                            anchors.verticalCenter: parent.verticalCenter
                            Text { width: parent.width; elide: Text.ElideRight; text: mrow.modelData.name; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold }
                            Text {
                                width: parent.width; elide: Text.ElideRight
                                text: [Ai.bytes(mrow.modelData.bytes), mrow.modelData.tier, mrow.modelData.own === true ? qsTr("added by you", "a model") : "", mrow.modelData.since ? qsTr("since %1").arg(AiPaint.shortDate(mrow.modelData.since)) : ""].filter((x) => x).join(" · ")
                                color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                        Row {
                            id: mActions
                            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                            spacing: 6
                            Rectangle {
                                visible: mrow.modelData.inUse
                                anchors.verticalCenter: parent.verticalCenter
                                width: inUseText.implicitWidth + 16; height: 22; radius: page.c.square ? 0 : 11
                                color: page.ai.soft; border.width: 1; border.color: page.ai.line
                                Text { id: inUseText; anchors.centerIn: parent; text: qsTr("In use"); color: page.ai.ink; font.family: page.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.DemiBold }
                            }
                            AiButton { visible: !mrow.modelData.inUse; implicitHeight: 26; fontSize: 12; padding: 10; text: qsTr("Use"); enabled: Ai.busy === ""; onClicked: Ai.use(mrow.modelData.id) }
                            // The one in use too when it's the only one (0.9.8: a helper added on 0.9.7 couldn't be removed)
                            AiButton { visible: !mrow.modelData.inUse || page.here.length === 1; implicitHeight: 26; fontSize: 12; padding: 10; text: qsTr("Remove"); enabled: Ai.busy === ""; onClicked: page.askRemove(mrow.modelData.id) }
                        }
                    }
                }
                Item {
                    width: parent.width; height: 40
                    Rectangle { width: parent.width; height: 1; color: page.c.divider }
                    Row {
                        x: 14; anchors.verticalCenter: parent.verticalCenter
                        spacing: 7
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.4; path: page.ic.plus; color: page.c.mono ? page.c.text : page.c.accent }
                        Link { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Get another model"); onActivated: page.startPicking() }
                        Text { anchors.verticalCenter: parent.verticalCenter; text: "·"; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                        // Any other chat model in a .gguf file (0.9.6): Ask Professor's Add a model
                        Link {
                            anchors.verticalCenter: parent.verticalCenter
                            text: qsTr("Add one of your own")
                            onActivated: page.addOwn()
                        }
                    }
                }
                // Room left over, then the disk at the foot
                Item { width: 1; height: Math.max(0, readyCards.tall - modelsCol.fixedHeight) }
                readonly property real fixedHeight: 38 + page.here.length * 50 + 40 + 64
                Item {
                    width: parent.width; height: 64
                    readonly property var dk: page.s.disk || ({})
                    Rectangle { width: parent.width; height: 1; color: page.c.divider }
                    Row {
                        x: 14; y: 14
                        spacing: 6
                        PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: page.ic.disk; color: page.c.muted }
                        Text { text: Ai.bytes(parent.parent.dk.modelsBytes || 0); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12); font.weight: Font.DemiBold }
                        Text { text: qsTr("for models · %1 of %2 free").arg(AiPaint.size(parent.parent.dk.freeBytes || 0)).arg(AiPaint.size(parent.parent.dk.totalBytes || 0)); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                    }
                    Rectangle {
                        id: diskBar
                        x: 14; y: 38
                        width: parent.width - 28; height: 8
                        radius: page.c.square ? 0 : 4
                        color: page.ai.track
                        border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                        clip: true
                        readonly property var dk: parent.dk
                        readonly property real total: Math.max(1, dk.totalBytes || 1)
                        readonly property real usedOther: Math.max(0, (dk.totalBytes || 0) - (dk.freeBytes || 0) - (dk.modelsBytes || 0))
                        Rectangle { width: Math.max(3, parent.width * (parent.dk.modelsBytes || 0) / parent.total); height: parent.height; radius: parent.radius; color: page.ai.mid }
                        Rectangle { x: Math.max(3, parent.width * (parent.dk.modelsBytes || 0) / parent.total); width: parent.width * parent.usedOther / parent.total; height: parent.height; color: page.ai.system }
                        Accessible.role: Accessible.Graphic
                        Accessible.name: qsTr("Disk: %1 for models, %2 free").arg(Ai.bytes(dk.modelsBytes || 0)).arg(Ai.bytes(dk.freeBytes || 0))
                    }
                }
            }
        }

        // What you can hand it, and the rest
        Rectangle {
            width: readyCards.colW; height: readyCards.tall
            radius: page.c.radius
            color: page.c.card
            border.width: 1; border.color: page.c.cardBorder
            Column {
                id: seesCol
                width: parent.width
                Item { width: parent.width; height: 38; Heading { x: 14; room: parent.width - 28; anchors.verticalCenter: parent.verticalCenter; title: qsTr("What you can hand it"); sub: qsTr("it never takes anything itself") } }
                Repeater {
                    model: [
                        { key: "selection", d: page.ic.text, title: qsTr("Text you select"), sub: qsTr("Select text anywhere, then press Super+Shift+Space") },
                        { key: "files", d: page.ic.file, title: qsTr("Files you drop on Ask Professor"), sub: qsTr("Text, Markdown and code, up to 1 MB each") },
                        { key: "explain", d: page.ic.shield, title: qsTr("Explain this request"), sub: qsTr("On security questions: the app, the site and the port") },
                        { key: "office", d: page.ic.doc, title: qsTr("In Zirah Office"),
                          sub: page.strict ? ((page.s.office || {}).on ? qsTr("Writes in documents; turned on at Strict by an administrator")
                                                                        : qsTr("Writes in documents; at Strict an administrator turns it on"))
                                           : qsTr("Writes in documents, marked as a change by “Professor (Zirah AI)” until you keep it") },
                        { key: "workflows", d: page.ic.flow, title: qsTr("In Zirah Workflows"), sub: qsTr("Summarise, Rewrite and Find dates boxes, on the text a workflow hands it") },
                        { key: "", d: page.ic.eye, title: qsTr("Your screen"), sub: qsTr("Not in this version") }]
                    delegate: Item {
                        id: seeRow
                        required property var modelData
                        readonly property bool on: modelData.key === "office" ? (page.s.office || {}).on === true
                                                   : modelData.key !== "" && (page.s.sees || {})[modelData.key] !== false
                        width: seesCol.width; height: Math.max(46, seeWords.implicitHeight + 14)
                        opacity: modelData.key === "" ? 0.5 : 1
                        Rectangle { width: parent.width; height: 1; color: page.c.divider }
                        IconSquare { id: seeIcon; x: 14; anchors.verticalCenter: parent.verticalCenter; path: seeRow.modelData.d }
                        Column {
                            id: seeWords
                            anchors.left: seeIcon.right; anchors.leftMargin: 11
                            anchors.right: seeToggle.left; anchors.rightMargin: 10
                            anchors.verticalCenter: parent.verticalCenter
                            Text { width: parent.width; wrapMode: Text.Wrap; text: seeRow.modelData.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                            Text { width: parent.width; wrapMode: Text.Wrap; text: seeRow.modelData.sub; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11) }
                        }
                        Toggle {
                            id: seeToggle
                            anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                            name: seeRow.modelData.title
                            enabled: seeRow.modelData.key !== ""
                            checked: seeRow.on
                            onToggled: (on) => Ai.setSee(seeRow.modelData.key, on)
                        }
                    }
                }
                // Zirah AI in Zirah Office: how it writes, and where
                Item {
                    id: officeRow
                    readonly property var o: page.s.office || ({})
                    visible: o.on === true
                    width: parent.width; height: visible ? officeCol.implicitHeight + 20 : 0
                    Rectangle { width: parent.width; height: 1; color: page.c.divider }
                    Column {
                        id: officeCol
                        x: 14; y: 10
                        width: parent.width - 28
                        spacing: 8
                        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("In Zirah Office: when it writes"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Segmented {
                            itemHeight: 26; fontSize: 11.5
                            enabled: !page.strict
                            options: [{ label: qsTr("Marked in the document"), value: false }, { label: qsTr("A draft in the panel first"), value: true }]
                            current: officeRow.o.draftFirst === true
                            Accessible.name: qsTr("In Zirah Office: when it writes")
                            onPicked: (v) => Ai.setOffice("draftFirst", v)
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: page.strict ? qsTr("At Strict, Zirah Office always shows a draft first.")
                                  : officeRow.o.draftFirst ? qsTr("Nothing changes in the document until you press Insert.")
                                  : qsTr("It writes in place as a change by “Professor (Zirah AI)”; Keep or Undo.")
                            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                        }
                        Repeater {
                            model: [{ key: "calc", title: qsTr("Formulas in Calc") }, { key: "impress", title: qsTr("Slides in Impress") }]
                            delegate: Item {
                                id: officeOpt
                                required property var modelData
                                width: officeCol.width; height: 30
                                Text { anchors.verticalCenter: parent.verticalCenter; text: officeOpt.modelData.title; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12) }
                                Toggle {
                                    anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                                    name: officeOpt.modelData.title
                                    checked: officeRow.o[officeOpt.modelData.key] !== false
                                    onToggled: (on) => Ai.setOffice(officeOpt.modelData.key, on)
                                }
                            }
                        }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: qsTr("“Ask about this document” always shows what goes and how big, every time. It hands the selection, your request, the document only when you ask, or the cells near the one you pick.")
                            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                }
                // Giving the memory back
                Item {
                    id: idleRow
                    readonly property bool stacked: width - 28 - idleSeg.width - 10 < 150
                    width: parent.width; height: stacked ? idleWords.implicitHeight + idleSeg.height + 30 : Math.max(56, idleWords.implicitHeight + 16)
                    Rectangle { width: parent.width; height: 1; color: page.c.divider }
                    Column {
                        id: idleWords
                        x: 14; y: idleRow.stacked ? 12 : (parent.height - implicitHeight) / 2
                        width: idleRow.stacked ? parent.width - 28 : parent.width - 28 - idleSeg.width - 10
                        Text { width: parent.width; wrapMode: Text.Wrap; text: qsTr("Give memory back when idle"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        Text {
                            width: parent.width; wrapMode: Text.Wrap
                            text: page.inUse ? qsTr("%1 takes %2 while it’s awake").arg(page.inUse.name).arg(AiPaint.gb(page.awakeGB(page.inUse))) : ""
                            color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                        }
                    }
                    Segmented {
                        id: idleSeg
                        x: idleRow.stacked ? 14 : parent.width - width - 14
                        y: idleRow.stacked ? idleWords.y + idleWords.implicitHeight + 8 : (parent.height - height) / 2
                        itemHeight: 26; fontSize: 11.5
                        options: [{ label: qsTr("1 min"), value: 1 }, { label: qsTr("5 min"), value: 5 }, { label: qsTr("30 min"), value: 30 }, { label: qsTr("Never"), value: 0 }]
                        current: page.s.idleMinutes !== undefined ? page.s.idleMinutes : 5
                        Accessible.name: qsTr("Give memory back when idle")
                        onPicked: (v) => Ai.setIdle(v)
                    }
                }
                // The graphics chip, when there's one it can use
                Item {
                    visible: page.gpu.usable === true
                    width: parent.width; height: visible ? Math.max(50, gpuWords.implicitHeight + 16) : 0
                    Rectangle { width: parent.width; height: 1; color: page.c.divider }
                    IconSquare { id: gpuIcon; x: 14; anchors.verticalCenter: parent.verticalCenter; path: page.ic.gpu }
                    Column {
                        id: gpuWords
                        anchors.left: gpuIcon.right; anchors.leftMargin: 11
                        anchors.right: gpuToggle.left; anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        Text { width: parent.width; elide: Text.ElideRight; text: qsTr("Use the graphics chip"); color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold }
                        // It failed the model (0.9.12): off until turned on again, which tries it again
                        Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 3; elide: Text.ElideRight
                               color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11)
                               text: page.s.gpuFailed === true ? qsTr("It couldn’t run the model, so the processor answers. Turn on to try again.")
                                                               : qsTr("%1: quicker answers").arg(page.gpuShort(page.gpu.name)) }
                    }
                    Toggle {
                        id: gpuToggle
                        anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter
                        name: qsTr("Use the graphics chip")
                        checked: page.s.gpu !== "off" && page.s.gpuFailed !== true
                        onToggled: (on) => Ai.setGpu(on ? "auto" : "off")
                    }
                }
                // History
                Item {
                    width: parent.width; height: Math.max(48, histWords.implicitHeight + 16)
                    Rectangle { width: parent.width; height: 1; color: page.c.divider }
                    PathIcon { id: histIcon; x: 16; anchors.verticalCenter: parent.verticalCenter; size: 16; lineWidth: 2; path: page.ic.history; color: page.ai.ink }
                    Text {
                        id: histWords
                        anchors.left: histIcon.right; anchors.leftMargin: 12
                        anchors.right: histLink.left; anchors.rightMargin: 10
                        anchors.verticalCenter: parent.verticalCenter
                        wrapMode: Text.Wrap
                        textFormat: Text.StyledText
                        readonly property int keep: AiHistory.keepDays
                        text: "<b>" + qsTr("History:") + "</b> "
                              + (keep === 0 ? qsTr("not kept")
                                 : keep < 0 ? qsTr("kept until you delete them, locked with your password") + " · " + (AiHistory.count === 1 ? qsTr("1 answer") : qsTr("%1 answers").arg(AiHistory.count))
                                 : (keep === 1 ? qsTr("kept 1 day, locked with your password") : qsTr("kept %1 days, locked with your password").arg(keep))
                                   + " · " + (AiHistory.count === 1 ? qsTr("1 answer") : qsTr("%1 answers").arg(AiHistory.count)))
                        color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12)
                    }
                    Link { id: histLink; anchors.right: parent.right; anchors.rightMargin: 14; anchors.verticalCenter: parent.verticalCenter; text: qsTr("History…"); onActivated: page.go("history") }
                }
            }
        }
    }

    // The professor's pictures (docs/design.md, "The professor's pictures"):
    // whether this computer can paint, what has to come first and how big,
    // how long a picture takes here; Remove asks an administrator
    Card {
        id: picCard
        visible: page.mode === "ready" && !!page.s.pictures
        width: parent.width
        padding: 14
        readonly property var ps: page.s.pictures || ({})
        readonly property var addon: Ai.picturesAddon || ({})
        readonly property var dl: page.s.download || ({})
        readonly property bool cant: (ps.cant || "") !== ""
        readonly property bool fileComing: dl.id !== undefined && dl.state !== "failed"
                                           && ((ps.files || []).some((f) => f.id === dl.id) || ((ps.coming || []).length > 0 && dl.id === ps.text))
        readonly property bool addonComing: addon.state === "installing" || addon.state === "waiting"
        readonly property bool getting: !ps.ready && (fileComing || addonComing || (ps.coming || []).length > 0)
        readonly property bool painting: !!(ps.painting && ps.painting.stage)
        Component.onCompleted: Ai.refreshPicturesAddon()
        function gb(b) { return (Math.max(0, b || 0) / 1e9).toFixed(1) }
        Item {
            width: parent.width; height: Math.max(96, picWords.implicitHeight)
            // A small painting on an easel: what this is about, at a glance
            Rectangle {
                id: canvas
                width: 96; height: 96
                anchors.verticalCenter: parent.verticalCenter
                radius: page.c.square ? 0 : 10
                clip: true
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                gradient: Gradient {
                    GradientStop { position: 0; color: page.c.mono ? page.c.bg : page.ai.dk ? "#312E81" : "#C7D2FE" }
                    GradientStop { position: 1; color: page.c.mono ? page.c.bg : page.ai.dk ? "#7E22CE" : "#F5D0FE" }
                }
                opacity: picCard.cant ? 0.45 : 1
                Rectangle { x: 58; y: 16; width: 22; height: 22; radius: 11; color: page.c.mono ? "transparent" : "#FDE68A"; border.width: page.c.mono ? 1.5 : 0; border.color: page.c.text }
                Rectangle { x: -30; y: 58; width: 110; height: 80; radius: 55; color: page.c.mono ? page.c.bg : page.ai.dk ? "#4C1D95" : "#A78BFA"; border.width: page.c.mono ? 1.5 : 0; border.color: page.c.text }
                Rectangle { x: 40; y: 68; width: 100; height: 80; radius: 50; color: page.c.mono ? page.c.bg : page.ai.dk ? "#6D28D9" : "#C4B5FD"; border.width: page.c.mono ? 1.5 : 0; border.color: page.c.text }
                // While he paints: the steps along the bottom
                Row {
                    visible: picCard.painting
                    x: 8; y: 84
                    spacing: 2
                    Repeater {
                        model: (picCard.ps.painting && picCard.ps.painting.total) || 8
                        delegate: Rectangle {
                            required property int index
                            width: (80 - 2 * 7) / 8; height: 4; radius: 2
                            color: index < ((picCard.ps.painting && picCard.ps.painting.done) || 0) ? "#FFFFFF" : Qt.rgba(1, 1, 1, 0.35)
                        }
                    }
                }
            }
            Column {
                id: picWords
                anchors.left: canvas.right; anchors.leftMargin: 16
                anchors.right: picActions.left; anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 4
                Heading { room: parent.width; title: qsTr("Pictures"); sub: qsTr("· the professor paints what you ask for") }
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    text: picCard.cant ? picCard.ps.cant
                          : picCard.painting ? (picCard.ps.painting.stage === "painting"
                                                ? qsTr("Painting now: step %1 of %2").arg(Math.min(picCard.ps.painting.done + 1, picCard.ps.painting.total)).arg(picCard.ps.painting.total)
                                                : qsTr("Painting now"))
                          : picCard.ps.ready ? qsTr("Ready. A picture takes %1 here, on the %2.").arg(Ai.aboutTime(picCard.ps.estimateSecs || 60))
                                                 .arg(picCard.ps.gpu ? qsTr("graphics chip") : qsTr("processor"))
                          : picCard.getting ? (picCard.addonComing ? qsTr("Getting the painting add-on… %1%").arg(picCard.addon.progress || 0)
                                               : picCard.dl.state === "checking" ? qsTr("Checking the download…")
                                               : picCard.dl.state === "waiting" ? qsTr("Waiting for a connection that isn’t metered")
                                               : qsTr("Downloading… %1 of %2 GB").arg(picCard.gb(picCard.dl.done)).arg(picCard.gb(picCard.dl.total)))
                          : qsTr("Ask for a picture and he answers in words at once, then paints it on this computer when you press Paint it. A one-time download of %1 GB; a picture then takes %2 here.")
                                .arg(picCard.gb(picCard.ps.needBytes)).arg(Ai.aboutTime(picCard.ps.estimateSecs || 60))
                    color: picCard.cant ? page.c.muted : page.c.text
                    font.family: page.t.font; font.pixelSize: Theme.fs(12.5)
                }
                // What it's made of
                Flow {
                    visible: !picCard.cant
                    width: parent.width
                    spacing: 6
                    Repeater {
                        model: (picCard.ps.files || []).concat([{ name: qsTr("Words read by %1").arg(picCard.ps.textName || "Qwen3 4B"), bytes: picCard.ps.textBytes, installed: picCard.ps.textInstalled, text: true }])
                        delegate: Rectangle {
                            required property var modelData
                            height: 22; width: chipText.implicitWidth + 16
                            radius: page.c.square ? 0 : 11
                            color: modelData.installed ? page.ai.soft : "transparent"
                            border.width: 1; border.color: modelData.installed ? page.ai.line : page.c.divider
                            Text {
                                id: chipText
                                anchors.centerIn: parent
                                text: modelData.text ? modelData.name : qsTr("%1 · %2").arg(modelData.name).arg(Ai.bytes(modelData.bytes || 0))
                                color: modelData.installed ? page.ai.ink : page.c.muted
                                font.family: page.t.font; font.pixelSize: Theme.fs(11)
                            }
                        }
                    }
                }
                // Coming
                Rectangle {
                    visible: picCard.getting
                    width: parent.width; height: 6; radius: page.c.square ? 0 : 3
                    color: page.ai.track
                    Rectangle {
                        height: parent.height; radius: parent.radius; color: page.ai.mid
                        width: parent.width * Math.max(0.02, Math.min(1, picCard.addonComing ? (picCard.addon.progress || 0) / 100
                                                                        : picCard.dl.total > 0 ? picCard.dl.done / picCard.dl.total : 0))
                    }
                }
                Small {
                    visible: !picCard.cant && (picCard.ps.ready || picCard.getting) === false && (picCard.addon.error || picCard.dl.error || "") !== ""
                    width: parent.width
                    text: picCard.addon.error || picCard.dl.error || ""
                    color: page.tone.bad ? page.tone.bad.ink : page.c.muted
                }
                Small {
                    visible: !picCard.cant && picCard.ps.painter !== true && picCard.addon.system !== true
                    width: parent.width
                    text: qsTr("Pictures come as an add-on on an installed Zirah; this copy can’t fetch add-ons.")
                }
            }
            Row {
                id: picActions
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 6
                AiButton {
                    visible: !picCard.cant && !picCard.ps.ready && !picCard.getting && (picCard.ps.painter === true || picCard.addon.system === true)
                    primary: true; implicitHeight: 30; fontSize: 12.5; padding: 12
                    text: qsTr("Get pictures · %1 GB").arg(picCard.gb(picCard.ps.needBytes))
                    enabled: Ai.busy === ""
                    onClicked: {
                        if (picCard.ps.painter !== true && picCard.addon.system === true) Ai.installPicturesAddon()
                        if ((picCard.ps.needBytes || 0) > 0) Ai.getPictures()
                    }
                }
                AiButton {
                    visible: picCard.getting && picCard.fileComing
                    implicitHeight: 30; fontSize: 12.5; padding: 12
                    text: qsTr("Stop")
                    onClicked: Ai.cancelDownload()
                }
                AiButton {
                    visible: !picCard.cant && (picCard.ps.files || []).some((f) => f.installed) && !picCard.getting
                    implicitHeight: 30; fontSize: 12.5; padding: 12
                    text: qsTr("Remove")
                    enabled: Ai.busy === ""
                    onClicked: Ai.removePictures()
                }
            }
        }
    }

    // Who can ask it: everyone with an account here, each with their own history
    Card {
        id: peopleCard
        visible: page.mode === "ready"
        width: parent.width
        padding: 14
        readonly property var people: Ai.sample && page.s.samplePeople ? page.s.samplePeople : Accounts.people
        readonly property var names: people.map((p) => p.fullName || p.name)
        Item {
            width: parent.width; height: Math.max(36, peopleWords.implicitHeight)
            Row {
                id: faces
                anchors.verticalCenter: parent.verticalCenter
                spacing: -8
                Repeater {
                    model: peopleCard.people.slice(0, 4)
                    delegate: Rectangle {
                        required property var modelData
                        required property int index
                        width: 32; height: 32; radius: page.c.square ? 0 : 16
                        color: page.c.mono ? page.c.text : AiPaint.people[index % AiPaint.people.length]
                        border.width: 2; border.color: page.c.mono ? page.c.bg : (page.ai.dk ? "#1E1E21" : "#FFFFFF")
                        Image { anchors.fill: parent; anchors.margins: 2; visible: !!modelData.picture && status === Image.Ready; source: modelData.picture || ""; sourceSize: Qt.size(64, 64); smooth: true }
                        Text {
                            anchors.centerIn: parent
                            visible: !modelData.picture
                            text: (modelData.fullName || modelData.name || "?").split(/\s+/).filter((x) => x).slice(0, 2).map((x) => x[0].toUpperCase()).join("")
                            color: page.c.mono ? page.c.bg : "#FFFFFF"; font.family: page.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.Bold
                        }
                    }
                }
            }
            Column {
                id: peopleWords
                anchors.left: faces.right; anchors.leftMargin: 14
                anchors.right: usersLink.left; anchors.rightMargin: 14
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text {
                    width: parent.width; wrapMode: Text.Wrap
                    readonly property var n: peopleCard.names
                    text: n.length <= 1 ? qsTr("Everyone with an account here can ask it")
                        : qsTr("Everyone with an account here can ask it: %1").arg(n.length === 2 ? qsTr("%1 and %2").arg(n[0]).arg(n[1])
                                                                                   : qsTr("%1 and %2").arg(n.slice(0, -1).join(", ")).arg(n[n.length - 1]))
                    color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.DemiBold
                }
                Small { width: parent.width; text: qsTr("Each person’s history is locked with their own password, so nobody else can read it, administrators included.") }
            }
            Link { id: usersLink; anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Users…"); onActivated: if (page.host) page.host.open("users") }
        }
    }

    // ======================================================================================
    // History (its own page)
    // ======================================================================================
    Loader {
        active: page.mode === "history"
        visible: active
        width: parent.width
        source: "AiHistoryView.qml"
        onLoaded: { item.page = page; item.host = page.host }
    }

    // ---- Removing a model: frees the space for everyone, so it asks the administrator ----
    property var removing: null
    function askRemove(id) {
        const m = model(id)
        if (!m || (m.inUse && page.here.length > 1)) return   // the service: switch to another first
        removing = m
        removeSheet.open = true
    }
    NetSheet {
        id: removeSheet
        host: page.host
        cardWidth: 520
        Row {
            width: parent.width
            spacing: 14
            Rectangle {
                width: 40; height: 40; radius: page.c.square ? 0 : 10
                color: page.tone.bad.soft
                border.width: page.c.mono ? 1 : 0; border.color: page.c.text
                PathIcon { anchors.centerIn: parent; size: 20; lineWidth: 2; path: page.ic.trash; color: page.tone.bad.ink }
            }
            Column {
                width: parent.width - 54
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Text { width: parent.width; wrapMode: Text.Wrap; text: page.removing ? qsTr("Remove %1?").arg(page.removing.name) : ""; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(16); font.weight: Font.DemiBold; Accessible.role: Accessible.Heading; Accessible.name: text }
                Text { width: parent.width; wrapMode: Text.Wrap; text: page.removing ? qsTr("Frees %1 for everyone on this computer.").arg(Ai.bytes(page.removing.bytes)) : ""; color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
            }
        }
        Column {
            width: parent.width
            spacing: 10
            Repeater {
                model: [
                    { d: page.ic.check, ok: true, text: page.removing && page.removing.inUse ? qsTr("The professor has no model until you choose one.")
                                                       : page.inUse ? qsTr("%1 stays in use, so nothing else changes.").arg(page.inUse.name) : qsTr("Nothing else changes.") },
                    { d: page.ic.history, ok: false, text: qsTr("Past answers stay in each person’s history.") },
                    { d: page.ic.down, ok: false, text: page.removing && page.removing.own === true ? qsTr("You can add it again from its file or page; Zirah checks it again.")
                                                                                                    : qsTr("You can download it again from the list; Zirah checks it again.") }]
                delegate: Row {
                    required property var modelData
                    spacing: 10
                    PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.4; path: modelData.d; color: modelData.ok ? page.tone.ok.ink : page.c.muted }
                    Text { anchors.verticalCenter: parent.verticalCenter; text: modelData.text; color: page.c.text; font.family: page.t.font; font.pixelSize: Theme.fs(12.5) }
                }
            }
        }
        Item {
            width: parent.width; height: 34
            Row {
                anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2; path: page.ic.key; color: page.c.muted }
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Asks for the administrator’s password"); color: page.c.muted; font.family: page.t.font; font.pixelSize: Theme.fs(11.5) }
            }
            Row {
                anchors.right: parent.right; anchors.verticalCenter: parent.verticalCenter
                spacing: 8
                DialogButton { text: qsTr("Cancel"); onClicked: removeSheet.close() }
                DialogButton { text: qsTr("Remove"); danger: true; onClicked: { if (page.removing) Ai.remove(page.removing.id); removeSheet.close() } }
            }
        }
    }
}
