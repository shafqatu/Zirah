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

    // ---- keys ---------------------------------------------------------------------------------------
    readonly property bool typing: activeFocusItem !== null && activeFocusItem.hasOwnProperty("cursorPosition")
    component Key: Shortcut { enabled: !root.typing && !root.demoMode }
    Key { sequence: "R"; onActivated: { root.showRecorder(); Recorder.record() } }
    Key { sequence: "Space"; onActivated: root.view === "record" ? Recorder.togglePause() : Player.togglePlay() }
    Key { sequence: "M"; onActivated: root.addMarker() }
    Key { sequence: "S"; onActivated: if (Recorder.busy) Recorder.stop() }
    Key { sequence: "Left"; onActivated: Player.skip(-5) }
    Key { sequence: "Right"; onActivated: Player.skip(5) }
    Key { sequence: "J"; onActivated: Player.skip(-15) }
    Key { sequence: "L"; onActivated: Player.skip(15) }
    Key { sequence: "PgUp"; onActivated: Player.previousMarker() }
    Key { sequence: "PgDown"; onActivated: Player.nextMarker() }
    Key { sequence: "Delete"; onActivated: root.deleteCurrent() }
    Key { sequence: "Ctrl+Z"; onActivated: if (root.editor.canUndo) root.editor.undo() }
    Shortcut { sequence: StandardKey.Find; onActivated: list.focusSearch() }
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
