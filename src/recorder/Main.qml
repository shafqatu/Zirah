import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Recorder
import "RecorderIcons.js" as Icons

// Zirah Recorder, as the canvas board "Recorder" draws it, in Zirah
// Video's look: the window is the theme's backdrop (as in USB Maker) with
// floating panels on it. On the left the recordings; in the middle the
// stage (recording, or the open recording); on the right, instead of the
// list, a side panel: Sources, Quality & space, Reduce noise, Details & share.
Window {
    id: root
    objectName: "main"
    readonly property var demo: RecorderApp.demo
    readonly property bool demoMode: demo.step !== undefined
    readonly property string demoStep: demoMode ? demo.step : ""
    width: 1068
    height: 742
    minimumWidth: 720; minimumHeight: 520
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: view === "file" && editor.valid ? qsTr("%1 — Zirah Recorder").arg(editor.name) : qsTr("Zirah Recorder")

    // The desktop's look, live (or the one --screenshot asks for)
    Binding { target: Theme; property: "name"; value: root.demoMode ? root.demo.theme : Appearance.theme }
    Binding { target: Theme; property: "night"; value: root.demoMode ? root.demo.dark === true : Appearance.dark }
    Binding { target: Theme; property: "level"; value: root.demoMode ? "Basic" : Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            if (root.demoMode) return ""
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: root.demoMode ? "" : Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: root.demoMode ? true : Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: root.demoMode ? "" : Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: root.demoMode ? "" : Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: root.demoMode ? 1.0 : Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property var editor: RecorderApp.editor
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius

    // record: the recorder on the stage; file: a recording open (edit, noise, details)
    property string view: ({ "Edit": "file", "Noise": "file", "Details & share": "file" })[demoStep] || "record"
    // The side panel instead of the list: sources, quality, noise, details or ""
    property string pane: ({ "Sources": "sources", "Quality & space": "quality", "Noise": "noise", "Details & share": "details" })[demoStep] || ""
    function togglePane(name) { pane = pane === name ? "" : name }
    readonly property string stageMode: view === "record" ? "record" : pane === "noise" ? "noise" : pane === "details" ? "details" : "edit"

    // The level meter runs while the recorder shows and the window is in front
    // The level before recording, only while picking a source: otherwise the
    // microphone (and the top bar's orange light) stays off until Record
    Binding { target: Recorder; property: "listening"; value: !root.demoMode && root.view === "record" && root.pane === "sources" && root.active; when: !root.demoMode }
    Binding { target: Sources; property: "metering"; value: root.pane === "sources" && root.active; when: !root.demoMode }
    Binding { target: Sources; property: "meterComputer"; value: Recorder.computerSoundAlways; when: !root.demoMode }
    Binding { target: Sources; property: "watching"; value: root.pane === "sources"; when: !root.demoMode }

    function openRecording(path) {
        if (Recorder.busy && view === "record") { /* recording goes on; the file opens beside it */ }
        editor.path = path
        view = "file"
        if (pane === "sources" || pane === "quality") pane = ""
        Player.markers = editor.markers
        Player.open(path, false)
    }
    function showRecorder() {
        view = "record"
        if (pane === "noise" || pane === "details") pane = ""
        Player.pause()
    }
    function deleteCurrent() {
        if (view !== "file" || !editor.valid) return
        const name = editor.name, path = editor.path
        Player.close()
        if (Recordings.remove(path)) {
            stage.toast(qsTr("“%1” is in the Trash.").arg(name))
            const next = Recordings.at(0)
            if (next.path) openRecording(next.path)
            else showRecorder()
        }
    }
    function addMarker() {
        if (view === "record") Recorder.addMarker()
        else if (editor.valid) editor.addMarker(Player.path === editor.path ? Player.position : 0)
    }
    function goBack() {
        if (Recorder.needsConsent) { Recorder.answerConsent(false, false); return }
        if (pane !== "") { closePane(); return }
    }
    function closePane() {
        if (pane === "noise") Player.open(editor.path, false)
        pane = ""
    }

    Component.onCompleted: {
        Recordings.refresh()
        if (demoMode && root.view === "file") editor.selectionChanged()
    }
    Connections {
        target: Recorder
        function onSaved(path) { stage.toast(qsTr("Saved in Music › Recordings"), qsTr("Show")); stage.lastPath = path }
        function onMessageChanged() { if (Recorder.message !== "") stage.toast(Recorder.message) }
    }
    Connections {
        target: root.editor
        function onDone(what, ok, message) {
            if (message !== "") stage.toast(message)
            if (ok && what === "noise") root.closePane()
            if (ok) Player.markers = root.editor.markers
            if (ok && what !== "preview" && what !== "markers" && what !== "tags") Player.open(root.editor.path, false)
        }
        function onErrorChanged() { if (root.editor.error !== "") stage.toast(root.editor.error) }
    }
    onPaneChanged: {
        if (pane === "noise" && editor.valid && !demoMode) { editor.findQuietStretch(); editor.makePreview(-1) }
    }

    // ---- commands: one list (CommandList.qml) for the menu button, F10, the top bar and the check ----
    readonly property bool fileOpen: view === "file" && editor.valid
    readonly property bool live: Recorder.state === "recording" || Recorder.state === "paused"
    CommandList {
        id: commands
        window: root
        appName: qsTr("Recorder")
        helpAbout: "app:org.zirah.Recorder"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"),
                { id: "recording", title: qsTr("Recording"), icon: Icons.mic },
                { id: "playback", title: qsTr("Playback"), icon: Icons.play }]
        entries: () => {
            const open = root.fileOpen
            const openFirst = qsTr("Open a recording first")
            const busy = root.editor.busy
            const hasSel = root.editor.selectionFrom >= 0 && root.editor.selectionTo > root.editor.selectionFrom
            const here = Player.path === root.editor.path
            const left = Recorder.leftovers.length > 0 ? Recorder.leftovers[0] : null
            const recs = []
            for (let i = 0; i < Math.min(Recordings.count, 40); ++i) {
                const r = Recordings.at(i)
                recs.push({ id: "open:" + i, label: r.name || "", checked: r.path === root.editor.path && root.view === "file" })
            }
            const marks = open ? (root.editor.markers || []) : []
            const state = Recorder.state
            const consent = Recorder.needsConsent
            const both = Recorder.consentFor !== "computer"
            const notRecording = qsTr("Nothing is being recorded")
            const markers = (Player.markers || []).length > 0
            return [
                { id: "newRecording", menu: "file", label: qsTr("New Recording"), checked: root.view === "record", words: qsTr("record microphone") },
                { id: "openRecording", menu: "file", label: qsTr("Open Recording"), enabled: recs.length > 0,
                  reason: Recordings.search !== "" ? qsTr("Nothing matches the search") : qsTr("No recordings yet"), words: qsTr("list recordings"),
                  submenu: recs },
                { separator: true, menu: "file" },
                { id: "share", menu: "file", label: qsTr("Nearby Share…"), enabled: open, reason: openFirst, words: qsTr("send phone") },
                { id: "showInFiles", menu: "file", label: qsTr("Show in Files"), enabled: open, reason: openFirst, words: qsTr("folder") },
                { id: "openInAudio", menu: "file", label: qsTr("Open in Zirah Audio"), enabled: open, reason: openFirst, words: qsTr("music player") },
                { separator: true, menu: "file" },
                { id: "recover", menu: "file", label: left ? qsTr("Finish “%1”").arg(left.name) : qsTr("Finish an Unfinished Recording"),
                  enabled: !!left, reason: qsTr("Nothing was left unfinished"), words: qsTr("recover leftover crash") },
                { id: "discardLeftover", menu: "file", label: left ? qsTr("Put “%1” in the Trash").arg(left.name) : qsTr("Put an Unfinished Recording in the Trash"),
                  enabled: !!left, reason: qsTr("Nothing was left unfinished"), words: qsTr("leftover delete") },
                { separator: true, menu: "file" },
                { id: "delete", menu: "file", label: qsTr("Move to Trash"), shortcut: "Del", enabled: open, reason: openFirst,
                  words: qsTr("delete remove erase") },

                commands.std("undo", { label: open && root.editor.undoText !== "" ? root.editor.undoText : qsTr("Undo"),
                                       enabled: open && root.editor.canUndo && !busy, reason: qsTr("Nothing to undo") }),
                { separator: true, menu: "edit" },
                { id: "trim", menu: "edit", label: qsTr("Trim to Selection"), enabled: open && hasSel && !busy,
                  reason: open ? qsTr("Select part of the recording first") : openFirst, words: qsTr("keep crop") },
                { id: "cutOut", menu: "edit", label: qsTr("Cut Out"), enabled: open && hasSel && !busy,
                  reason: open ? qsTr("Select part of the recording first") : openFirst, words: qsTr("remove delete selection") },
                { id: "split", menu: "edit", label: qsTr("Split Here"),
                  enabled: open && !busy && here && Player.position > 0.1 && Player.position < root.editor.duration - 0.1,
                  reason: open ? qsTr("Play to where it should split first") : openFirst, words: qsTr("two parts playhead") },
                { id: "reduceNoise", menu: "edit", label: qsTr("Reduce Noise…"), checked: root.pane === "noise", enabled: open && !busy,
                  reason: openFirst, words: qsTr("hiss hum clean") },
                { id: "applyNoise", menu: "edit", label: qsTr("Apply Noise Reduction"), enabled: root.pane === "noise" && open && !busy,
                  reason: qsTr("Reduce noise first"), words: qsTr("hiss hum") },
                { id: "removeMarker", menu: "edit", label: qsTr("Remove Marker"), enabled: marks.length > 0,
                  reason: open ? qsTr("This recording has no markers") : openFirst, words: qsTr("delete flag"),
                  submenu: marks.map((m, i) => ({ id: "removeMarker:" + i, label: m.name || qsTr("Marker %1").arg(i + 1) })) },
                { separator: true, menu: "edit" },
                commands.std("find", { label: qsTr("Search Recordings"), enabled: panels.width >= 760, reason: qsTr("The window is too narrow for the list"),
                                       words: qsTr("find names notes markers") }),

                { id: "sources", menu: "view", label: qsTr("Sources"), checked: root.pane === "sources", enabled: !root.live,
                  reason: qsTr("Not while recording"), words: qsTr("microphone record from computer sound") },
                { id: "quality", menu: "view", label: qsTr("Quality & Space"), checked: root.pane === "quality", enabled: !root.live,
                  reason: qsTr("Not while recording"), words: qsTr("format opus flac size") },
                { id: "details", menu: "view", label: qsTr("Details & Share"), checked: root.pane === "details", enabled: open, reason: openFirst,
                  words: qsTr("rename title tags info") },
                { separator: true, menu: "view" },
                { id: "closePane", menu: "view", label: qsTr("Close the Panel"), shortcut: "Esc", enabled: root.pane !== "", reason: qsTr("No panel is open"),
                  words: qsTr("hide") },

                { id: "record", menu: "recording", label: qsTr("Record"), shortcut: "R", enabled: state === "idle",
                  reason: state === "saving" ? qsTr("Saving the last recording") : qsTr("Recording already"), words: qsTr("start microphone") },
                { id: "pauseRecording", menu: "recording", label: state === "paused" ? qsTr("Resume Recording") : qsTr("Pause Recording"),
                  shortcut: root.view === "record" ? "Space" : "", enabled: root.live, reason: notRecording, words: qsTr("go on") },
                { id: "stop", menu: "recording", label: qsTr("Stop and Keep"), shortcut: "S", enabled: Recorder.busy && state !== "saving", reason: notRecording,
                  words: qsTr("done finish save") },
                { id: "addMarker", menu: "recording", label: qsTr("Add a Marker"), shortcut: "M", enabled: root.view === "record" ? root.live : open,
                  reason: root.view === "record" ? notRecording : openFirst, words: qsTr("flag bookmark") },
                { separator: true, menu: "recording" },
                { id: "consentAllow", menu: "recording", label: both ? qsTr("Record Both") : qsTr("Record It"), enabled: consent,
                  reason: qsTr("Only when Recorder asks about the computer’s sound"), words: qsTr("computer sound allow") },
                { id: "consentDeny", menu: "recording", label: both ? qsTr("Only the Microphone") : qsTr("Don’t Record It"), shortcut: consent ? "Esc" : "",
                  enabled: consent, reason: qsTr("Only when Recorder asks about the computer’s sound"), words: qsTr("computer sound cancel") },

                { id: "playPause", menu: "playback", label: here && Player.playing ? qsTr("Pause") : qsTr("Play"),
                  shortcut: root.view === "file" ? "Space" : "", enabled: open, reason: openFirst, words: qsTr("listen") },
                { separator: true, menu: "playback" },
                { id: "back15", menu: "playback", label: qsTr("Back 15 Seconds"), shortcut: "J", enabled: open, reason: openFirst, words: qsTr("rewind") },
                { id: "forward15", menu: "playback", label: qsTr("On 15 Seconds"), shortcut: "L", enabled: open, reason: openFirst, words: qsTr("forward skip") },
                { id: "seekBack5", menu: "playback", label: qsTr("Back 5 Seconds"), shortcut: "Left", enabled: open, reason: openFirst, words: qsTr("rewind") },
                { id: "seekForward5", menu: "playback", label: qsTr("On 5 Seconds"), shortcut: "Right", enabled: open, reason: openFirst, words: qsTr("forward skip") },
                { id: "previousMarker", menu: "playback", label: qsTr("Previous Marker"), shortcut: "PgUp", enabled: open && markers,
                  reason: open ? qsTr("This recording has no markers") : openFirst, words: qsTr("flag") },
                { id: "nextMarker", menu: "playback", label: qsTr("Next Marker"), shortcut: "PgDown", enabled: open && markers,
                  reason: open ? qsTr("This recording has no markers") : openFirst, words: qsTr("flag") },
                { separator: true, menu: "playback" },
                { id: "speed", menu: "playback", label: qsTr("Speed"), enabled: open, reason: openFirst, words: qsTr("faster slower"),
                  submenu: [1, 1.25, 1.5, 2].map(v => ({ id: "speed:" + v, label: v + "×", checked: Math.abs(Player.speed - v) < 0.01 })) },
                { id: "skipSilence", menu: "playback", label: qsTr("Skip Silences"), checked: Player.skipSilence, enabled: open, reason: openFirst,
                  words: qsTr("quiet pauses") }]
        }
        onTriggered: (id) => root.run(id)
    }
    function tipOf(id) { return commands.tipOf(id) }
    function run(id) {
        const [what, n] = id.split(":")
        switch (what) {
        case "newRecording": showRecorder(); break
        case "open": { const r = Recordings.at(Number(n)); if (r && r.path) openRecording(r.path); break }
        case "share": editor.share(); break
        case "showInFiles": editor.showInFiles(); break
        case "openInAudio": editor.openInAudio(); break
        case "recover": if (Recorder.leftovers.length > 0) Recorder.recover(Recorder.leftovers[0].path); break
        case "discardLeftover": if (Recorder.leftovers.length > 0) Recorder.discardLeftover(Recorder.leftovers[0].path); break
        case "delete": deleteCurrent(); break
        case "undo": if (editor.canUndo) editor.undo(); break
        case "trim": editor.trimToSelection(); break
        case "cutOut": editor.cutSelection(); break
        case "split": editor.splitAt(Player.position); break
        case "reduceNoise": if (pane === "noise") closePane(); else pane = "noise"; break
        case "applyNoise": editor.applyNoiseReduction(); break
        case "removeMarker": editor.removeMarker(Number(n)); break
        case "find":
            // The list is where the search is: it shows again once the side panel closes
            if (pane !== "") closePane()
            Qt.callLater(list.focusSearch)
            break
        case "sources": togglePane("sources"); break
        case "quality": togglePane("quality"); break
        case "details": togglePane("details"); break
        case "closePane": closePane(); break
        case "record": showRecorder(); Recorder.record(); break
        case "pauseRecording": Recorder.togglePause(); break      // (Space: idle, it starts one, as it always did)
        case "stop": if (Recorder.busy) Recorder.stop(); break
        case "addMarker": addMarker(); break
        case "consentAllow": Recorder.answerConsent(true, false); break
        case "consentDeny": Recorder.answerConsent(false, false); break
        case "playPause":
            if (Player.path !== editor.path) Player.open(editor.path, true)
            else Player.togglePlay()
            break
        case "back15": Player.skip(-15); break
        case "forward15": Player.skip(15); break
        case "seekBack5": Player.skip(-5); break
        case "seekForward5": Player.skip(5); break
        case "previousMarker": Player.previousMarker(); break
        case "nextMarker": Player.nextMarker(); break
        case "speed": Player.speed = Number(id.slice(6)); break
        case "skipSilence": Player.skipSilence = !Player.skipSilence; break
        }
    }

    // ---- keys ---------------------------------------------------------------------------------------
    readonly property bool typing: activeFocusItem !== null && activeFocusItem.hasOwnProperty("cursorPosition")
    component Key: Shortcut { enabled: !root.typing && !root.demoMode }
    Key { sequence: "R"; onActivated: root.run("record") }
    Key { sequence: "Space"; onActivated: root.run(root.view === "record" ? "pauseRecording" : "playPause") }
    Key { sequence: "M"; onActivated: root.run("addMarker") }
    Key { sequence: "S"; onActivated: root.run("stop") }
    Key { sequence: "Left"; onActivated: root.run("seekBack5") }
    Key { sequence: "Right"; onActivated: root.run("seekForward5") }
    Key { sequence: "J"; onActivated: root.run("back15") }
    Key { sequence: "L"; onActivated: root.run("forward15") }
    Key { sequence: "PgUp"; onActivated: root.run("previousMarker") }
    Key { sequence: "PgDown"; onActivated: root.run("nextMarker") }
    Key { sequence: "Delete"; onActivated: root.run("delete") }
    Key { sequence: "Ctrl+Z"; onActivated: root.run("undo") }
    // (as Edit › Search Recordings: a side panel over the list closes first)
    Shortcut { sequence: StandardKey.Find; onActivated: commands.run("find") }
    Shortcut { sequence: "Escape"; onActivated: root.goBack() }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: root.t.panelGap
        WindowBackdrop { anchors.fill: parent; radius: root.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: root.title
            commands: commands
            clear: true
            active: root.active || root.demoMode
            maximized: root.maximized
            radius: root.radius
            onCloseClicked: root.close()
            onMinimizeClicked: WindowControl.minimize(root)
            onMaximizeClicked: WindowControl.toggleMaximize(root)
            onDragStarted: WindowControl.startMove(root)
        }

        Item {
            id: panels
            x: frame.gap
            y: titleBar.height + (root.t.titleClear ? 0 : frame.gap)
            width: parent.width - 2 * frame.gap
            height: parent.height - y - frame.gap
            readonly property bool sideShown: root.pane !== ""
            readonly property bool listShown: !sideShown && width >= 760

            Panel {
                id: listPanel
                kind: "side"
                visible: panels.listShown
                width: 268; height: parent.height
                RecordingsList {
                    id: list
                    anchors.fill: parent
                    current: root.editor.path
                    recordView: root.view === "record"
                    onOpenRecording: (path) => root.openRecording(path)
                    onOpenLive: root.showRecorder()
                }
            }

            // The stage, with its shadow and edge as the theme's panels have them
            Item {
                id: stageBox
                x: panels.listShown ? listPanel.width + frame.gap : 0
                width: parent.width - x - (panels.sideShown ? side.width + frame.gap : 0)
                height: parent.height
                Rectangle {
                    visible: !root.t.hardShadow && root.t.panelShadow !== "transparent"
                    x: 0; y: 4; width: parent.width; height: parent.height
                    radius: Tokens.stageRadius + 2
                    color: root.t.panelShadow
                    opacity: 0.8
                }
                Rectangle {
                    visible: root.t.hardShadow === true
                    x: 3; y: 3; width: parent.width; height: parent.height
                    color: root.t.panelShadow
                }
                Rectangle {
                    anchors.fill: parent
                    radius: Tokens.stageRadius
                    color: Tokens.stage
                    border.width: 1
                    border.color: Tokens.stageBorder
                    clip: true
                    Stage {
                        id: stage
                        property string lastPath: ""
                        anchors.fill: parent
                        mode: root.stageMode
                        pane: root.pane
                        consent: Recorder.needsConsent || root.demo.consent === true
                        sourceText: root.demo.consent === true ? qsTr("%1 + this computer’s sound").arg(Recorder.sourceLabel) : Recorder.sourceLabel
                        onSourcesClicked: root.togglePane("sources")
                        onQualityClicked: root.togglePane("quality")
                        onNoiseClicked: root.pane === "noise" ? root.closePane() : root.pane = "noise"
                        onDetailsClicked: root.togglePane("details")
                        onNewRecordingClicked: root.showRecorder()
                        onConsentAnswered: (allow, always) => Recorder.answerConsent(allow, always)
                    }
                    DropArea {
                        anchors.fill: parent
                        onDropped: (drop) => { if (drop.hasUrls) root.openRecording(drop.urls[0].toString().replace("file://", "")) }
                    }
                }
            }

            // The side panel
            Panel {
                id: side
                kind: "side"
                visible: panels.sideShown
                anchors.right: parent.right
                width: 316; height: parent.height
                Loader {
                    anchors.fill: parent
                    sourceComponent: ({ sources: sourcesPane, quality: qualityPane, noise: noisePane, details: detailsPane })[root.pane] || null
                }
            }
            Component { id: sourcesPane; SourcesPanel { onCloseClicked: root.closePane() } }
            Component { id: qualityPane; QualityPanel { onCloseClicked: root.closePane() } }
            Component { id: noisePane; NoisePanel { editor: root.editor; onCloseClicked: root.closePane(); onCancelClicked: root.closePane() } }
            Component { id: detailsPane; DetailsPanel { editor: root.editor; onCloseClicked: root.closePane() } }
        }
    }
}
