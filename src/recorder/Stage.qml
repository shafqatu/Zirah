import QtQuick
import Zirah.Ui
import Zirah.Recorder
import "RecorderIcons.js" as Icons

// The stage, as the board draws it: black (the theme's own dark in the
// classic themes, white in Mono), with
//   record   the state and the source, the time in big figures, the live
//            waveform with marker flags, the segmented meter, and the bar:
//            Marker · Record/Pause · Done
//   edit     a recording's waveform with a ruler, the selection's handles and
//            the playhead, and the bar: play · time · trim, cut, split, noise, undo
//   noise    before and after, the stretch the noise was learned from marked
//   details  the waveform with the markers above it, speed and skip silences
Item {
    id: stage
    property string mode: "record"
    property var editor: RecorderApp.editor
    property string sourceText: Recorder.sourceLabel
    property bool consent: false                 // the computer-sound card shows
    property string pane: ""
    signal sourcesClicked()
    signal qualityClicked()
    signal noiseClicked()
    signal detailsClicked()
    signal newRecordingClicked()
    signal consentAnswered(bool allow, bool always)
    function toast(text, action) { toastBox.show(text, action) }

    readonly property bool fileMode: mode !== "record"
    readonly property string recState: Recorder.state
    readonly property bool live: recState === "recording" || recState === "paused"
    readonly property bool playingThis: Player.path === editor.path
    readonly property real playhead: playingThis ? Player.position : 0
    readonly property var t: Theme.t

    // ---- record ----------------------------------------------------------------------------------
    Item {
        id: recordView
        anchors.fill: parent
        visible: !stage.fileMode

        // The state and what is recorded
        Row {
            x: 26; y: 22
            spacing: 9
            Rectangle {
                id: pill
                anchors.verticalCenter: parent.verticalCenter
                width: pillRow.implicitWidth + 18; height: 24
                radius: Tokens.square ? 0 : 12
                readonly property bool rec: stage.recState === "recording"
                readonly property bool paused: stage.recState === "paused"
                color: rec ? Tokens.rec : paused ? Tokens.pause : Tokens.readyBg
                border.width: Tokens.mono && !rec && !paused ? 1 : 0
                border.color: "#000000"
                Row {
                    id: pillRow
                    anchors.centerIn: parent
                    spacing: 6
                    Rectangle {
                        anchors.verticalCenter: parent.verticalCenter
                        width: 8; height: 8; radius: Tokens.square ? 0 : 4
                        color: pill.rec ? "#FFFFFF" : pill.paused ? Tokens.pauseInk : Tokens.stageInk
                    }
                    Text {
                        anchors.verticalCenter: parent.verticalCenter
                        text: pill.rec ? qsTr("Recording") : pill.paused ? qsTr("Paused") : stage.recState === "saving" ? qsTr("Saving") : stage.recState === "countdown" ? qsTr("Starting") : qsTr("Ready")
                        color: pill.rec ? "#FFFFFF" : pill.paused ? Tokens.pauseInk : Tokens.stageInk
                        font.family: stage.t.font; font.pixelSize: Theme.fs(12.5); font.weight: Font.Bold
                    }
                }
            }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                // (cut short before the preset at the right, in a narrow window)
                width: Math.max(0, Math.min(Math.ceil(sourceWords.advanceWidth) + 1, stage.width - 26 - pill.width - 9 - presetBadge.width - 26 - 16))
                elide: Text.ElideRight
                TextMetrics { id: sourceWords; text: stage.sourceText; font.family: stage.t.font; font.pixelSize: Theme.fs(13) }
                text: stage.sourceText
                color: Tokens.stageMuted
                font.family: stage.t.font; font.pixelSize: Theme.fs(13)
                MouseArea { anchors.fill: parent; cursorShape: Qt.PointingHandCursor; enabled: !stage.live; onClicked: stage.sourcesClicked() }
            }
        }
        // The preset, which opens Quality & space
        Rectangle {
            id: presetBadge
            anchors.right: parent.right; anchors.rightMargin: 26
            y: 22
            width: presetText.implicitWidth + 16; height: 24
            radius: Tokens.square ? 0 : 4
            color: presetMouse.containsMouse && !stage.live ? Tokens.hover : "transparent"
            border.width: 1; border.color: Tokens.badgeBorder
            Text {
                id: presetText
                anchors.centerIn: parent
                text: Recorder.presetLabel
                color: Tokens.badgeInk
                font.family: stage.t.font; font.pixelSize: Theme.fs(11.5); font.weight: Font.DemiBold
            }
            MouseArea { id: presetMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; enabled: !stage.live; onClicked: stage.qualityClicked() }
        }
        // The time so far (or the countdown)
        Text {
            id: timer
            x: 24; y: 50
            text: stage.recState === "countdown" ? String(Recorder.countdownLeft) : (stage.live || stage.recState === "saving" ? Recorder.elapsedText : "00:00.0")
            color: Tokens.stageInk
            font.family: stage.t.font; font.pixelSize: 66; font.weight: Font.Medium
            font.features: { "tnum": 1 }
        }
        Rectangle { id: topLine; x: 26; y: 136; width: parent.width - 52; height: 1; color: Tokens.stageLine }
        Waveform {
            id: liveWave
            x: 26; y: topLine.y + 1
            width: parent.width - 52
            height: bottomLine.y - y
            live: true
            span: 40
            barWidth: 3; barGap: 2
            dim: stage.recState === "paused"
            markers: Recorder.markers
            color: Tokens.wave; dimColor: Tokens.waveOld
            markerColor: Tokens.flag; markerTextColor: Tokens.flagInk
            playheadColor: stage.live || stage.recState === "saving" ? Tokens.rec : "transparent"
            lineColor: Tokens.centerLine
        }
        // Nothing recorded yet: the playhead waits three quarters across, as the board shows it
        Rectangle {
            visible: !stage.live && stage.recState !== "saving"
            x: liveWave.x + liveWave.width * 0.747; y: liveWave.y - 6
            width: 2; height: liveWave.height + 12
            color: Tokens.rec
        }
        Rectangle { id: bottomLine; x: 26; width: parent.width - 52; height: 1; color: Tokens.stageLine; anchors.bottom: meter.top; anchors.bottomMargin: 12 }
        LevelMeter {
            id: meter
            x: 26; width: parent.width - 52
            anchors.bottom: status.top; anchors.bottomMargin: 6
            level: stage.recState === "paused" ? -90 : Recorder.level
            clipping: Recorder.clipping
        }
        Text {
            id: status
            x: 26; width: parent.width - 52
            anchors.bottom: recordBar.top; anchors.bottomMargin: 34
            elide: Text.ElideRight
            text: Recorder.clipping && stage.live ? qsTr("Too loud: move back a little, or turn the level down in Sources") : Recorder.statusText
            color: Recorder.clipping && stage.live ? Tokens.rec : Tokens.stageMuted
            font.family: stage.t.font; font.pixelSize: Theme.fs(12.5)
        }
        ControlBar {
            id: recordBar
            x: 14; width: parent.width - 28
            y: parent.height - height - 14
        }
    }

    // ---- a recording ------------------------------------------------------------------------------
    Item {
        id: fileView
        anchors.fill: parent
        visible: stage.fileMode

        Text {
            id: fileTitle
            x: 24; y: 18
            width: Math.min(implicitWidth, parent.width - 340)
            elide: Text.ElideRight
            text: stage.editor.name
            color: Tokens.stageInk
            font.family: stage.t.font; font.pixelSize: Theme.fs(20); font.weight: Font.Bold
        }
        Text {
            anchors.left: fileTitle.right; anchors.leftMargin: 10
            anchors.baseline: fileTitle.baseline
            text: stage.editor.summary
            color: Tokens.stageMuted
            font.family: stage.t.font; font.pixelSize: Theme.fs(12.5)
        }
        Row {
            anchors.right: parent.right; anchors.rightMargin: 18
            y: 16
            spacing: 6
            IconButton {
                icon: Icons.info; tip: qsTr("Details & share"); command: "details"; size: 30; iconSize: 16
                ink: Tokens.stageInk; on: stage.pane === "details"
                onClicked: stage.detailsClicked()
            }
            IconButton {
                icon: Icons.mic; tip: qsTr("New recording"); command: "newRecording"; size: 30; iconSize: 16
                ink: Tokens.stageInk
                onClicked: stage.newRecordingClicked()
            }
        }

        // The ruler: every two minutes (or what fits)
        Item {
            id: ruler
            visible: stage.mode !== "noise"
            x: 24; y: 54; width: parent.width - 48; height: 16
            readonly property real d: Math.max(1, stage.editor.duration)
            readonly property real step: [1, 2, 5, 10, 15, 30, 60, 120, 300, 600, 900, 1800, 3600].find((s) => d / s <= 8) || 7200
            Repeater {
                model: Math.floor(ruler.d / ruler.step) + 1
                Text {
                    required property int index
                    x: Math.min(ruler.width - width, index * ruler.step / ruler.d * ruler.width - (index === 0 ? 0 : width / 2))
                    text: RecorderApp.minutes(index * ruler.step)
                    color: Tokens.stageMuted
                    font.family: stage.t.font; font.pixelSize: Theme.fs(10.5)
                }
            }
        }
        Rectangle { visible: stage.mode !== "noise"; x: 24; y: 82; width: parent.width - 48; height: 1; color: Tokens.stageLine }

        // Edit and details: the whole recording
        Waveform {
            id: fileWave
            visible: stage.mode === "edit" || stage.mode === "details"
            x: 24; y: 83
            width: parent.width - 48
            height: fileBottom.y - y
            peaks: stage.editor.peaks
            duration: stage.editor.duration
            position: stage.playhead
            markers: stage.editor.markers
            flagsAtBottom: stage.mode === "edit"
            selectionFrom: stage.mode === "edit" ? stage.editor.selectionFrom : -1
            selectionTo: stage.mode === "edit" ? stage.editor.selectionTo : -1
            barWidth: 2; barGap: 1
            centerLine: false
            color: stage.mode === "details" ? Tokens.waveOld : Tokens.wave
            dimColor: stage.mode === "edit" ? Tokens.wave : Tokens.waveOld
            selectionColor: Tokens.sel; handleColor: Tokens.selLine
            markerColor: Tokens.flag; markerTextColor: Tokens.flagInk
            playheadColor: Tokens.rec

            // Click: the playhead goes there. Drag: a selection (or its edges)
            MouseArea {
                anchors.fill: parent
                property real downAt: 0
                property int dragging: 0          // 0 new, 1 from-edge, 2 to-edge
                preventStealing: true
                cursorShape: Qt.IBeamCursor
                onPressed: (m) => {
                    downAt = fileWave.timeAt(m.x)
                    const e = stage.editor
                    if (stage.mode === "edit" && e.selectionFrom >= 0 && Math.abs(fileWave.xAt(e.selectionFrom) - m.x) < 8) dragging = 1
                    else if (stage.mode === "edit" && e.selectionTo >= 0 && Math.abs(fileWave.xAt(e.selectionTo) - m.x) < 8) dragging = 2
                    else dragging = 0
                }
                onPositionChanged: (m) => {
                    if (stage.mode !== "edit") return
                    const at = fileWave.timeAt(m.x)
                    if (dragging === 1) stage.editor.selectionFrom = at
                    else if (dragging === 2) stage.editor.selectionTo = at
                    else if (Math.abs(at - downAt) * fileWave.width / Math.max(1, stage.editor.duration) > 4) stage.editor.select(downAt, at)
                }
                onClicked: (m) => {
                    if (dragging !== 0) return
                    const at = fileWave.timeAt(m.x)
                    if (Math.abs(at - downAt) * fileWave.width / Math.max(1, stage.editor.duration) <= 4) {
                        if (stage.mode === "edit") stage.editor.clearSelection()
                        Player.seek(at)
                    }
                }
            }
        }

        // Noise: before and after the preview, the learned stretch marked
        Column {
            visible: stage.mode === "noise"
            x: 24; y: 54
            width: parent.width - 48
            height: fileBottom.y - y
            spacing: 0
            readonly property real waveHeight: (height - 2 * 34) / 2
            Text { height: 24; text: qsTr("BEFORE"); color: Tokens.stageMuted; font.family: stage.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold }
            Rectangle { width: parent.width; height: 1; color: Tokens.stageLine }
            Waveform {
                id: beforeWave
                width: parent.width; height: parent.waveHeight
                peaks: stage.editor.previewBeforePeaks
                viewFrom: 0; viewTo: 10
                readonly property real at: stage.editor.previewAt
                noiseFrom: stage.editor.noiseFrom >= 0 ? stage.editor.noiseFrom - at : -1
                noiseTo: stage.editor.noiseTo - at
                noiseLabel: qsTr("The noise, learned here")
                barWidth: 3; barGap: 2; centerLine: false
                color: Tokens.before; noiseColor: Tokens.quiet; markerColor: Tokens.flag; markerTextColor: Tokens.flagInk
                // Drag over a quieter part to learn from it instead
                MouseArea {
                    anchors.fill: parent
                    property real downAt: 0
                    cursorShape: Qt.IBeamCursor
                    onPressed: (m) => downAt = beforeWave.timeAt(m.x)
                    onReleased: (m) => {
                        const a = Math.min(downAt, beforeWave.timeAt(m.x)), b = Math.max(downAt, beforeWave.timeAt(m.x))
                        if (b - a < 0.1) return
                        stage.editor.noiseFrom = a + beforeWave.at
                        stage.editor.noiseTo = b + beforeWave.at
                        stage.editor.makePreview(beforeWave.at)
                    }
                }
            }
            Rectangle { width: parent.width; height: 1; color: Tokens.stageLine }
            Item { width: 1; height: 8 }
            Text {
                height: 24
                text: qsTr("AFTER · %1").arg(({ light: qsTr("LIGHT"), medium: qsTr("MEDIUM"), strong: qsTr("STRONG") })[stage.editor.noiseStrength])
                color: Tokens.stageMuted; font.family: stage.t.font; font.pixelSize: Theme.fs(11); font.weight: Font.Bold
            }
            Rectangle { width: parent.width; height: 1; color: Tokens.stageLine }
            Waveform {
                width: parent.width; height: parent.waveHeight
                peaks: stage.editor.previewAfterPeaks
                viewFrom: 0; viewTo: 10
                barWidth: 3; barGap: 2; centerLine: false
                color: Tokens.after
            }
            Rectangle { width: parent.width; height: 1; color: Tokens.stageLine }
        }
        Text {
            visible: stage.mode === "noise" && !stage.editor.previewReady
            anchors.centerIn: parent
            text: stage.editor.busy ? qsTr("Listening for the noise…") : ""
            color: Tokens.stageMuted
            font.family: stage.t.font; font.pixelSize: Theme.fs(13)
        }

        Rectangle { id: fileBottom; visible: stage.mode !== "noise"; x: 24; width: parent.width - 48; height: 1; color: Tokens.stageLine; y: editBar.y - (stage.mode === "noise" ? 26 : 58) }

        // Under the waveform: what a cut does here, or speed and silences
        Row {
            visible: stage.mode === "edit"
            x: 24; y: fileBottom.y + 12
            spacing: 8
            PathIcon { anchors.verticalCenter: parent.verticalCenter; size: 14; lineWidth: 2.2; path: Icons.check; color: Tokens.stageMuted }
            Text {
                anchors.verticalCenter: parent.verticalCenter
                text: stage.editor.busy ? qsTr("Working… %1%").arg(Math.round(stage.editor.progress * 100)) : stage.editor.cutNote
                color: Tokens.stageMuted
                font.family: stage.t.font; font.pixelSize: Theme.fs(12)
            }
        }
        Item {
            id: speedLine
            visible: stage.mode === "details"
            x: 24; y: fileBottom.y + 10
            width: parent.width - 48
            // (Skip silences goes under the speeds when the two don't fit side by side)
            readonly property bool twoLines: speedRow.width + skipRow.width + 16 > width
            height: twoLines ? 60 : 26
            Row {
                id: speedRow
                y: Math.round((26 - height) / 2)
                spacing: 6
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Speed"); color: Tokens.stageInk; font.family: stage.t.font; font.pixelSize: Theme.fs(12.5); rightPadding: 4 }
                Repeater {
                    model: [1, 1.25, 1.5, 2]
                    Chip {
                        required property var modelData
                        onStage: true
                        text: modelData + "×"
                        on: Math.abs(Player.speed - modelData) < 0.01
                        onClicked: Player.speed = modelData
                    }
                }
            }
            Row {
                id: skipRow
                x: speedLine.twoLines ? 0 : parent.width - width
                y: (speedLine.twoLines ? 34 : 0) + Math.round((26 - height) / 2)
                spacing: 8
                Text { anchors.verticalCenter: parent.verticalCenter; text: qsTr("Skip silences"); color: Tokens.stageInk; font.family: stage.t.font; font.pixelSize: Theme.fs(12.5) }
                Toggle { anchors.verticalCenter: parent.verticalCenter; checked: Player.skipSilence; name: qsTr("Skip silences"); onToggled: (on) => Player.skipSilence = on }
            }
        }
        EditBar {
            id: editBar
            x: 14; width: parent.width - 28
            y: parent.height - height - 14
            editor: stage.editor
            noiseOn: stage.pane === "noise"
            onNoiseClicked: stage.noiseClicked()
        }
    }

    // The computer-sound question
    ConsentCard {
        anchors.horizontalCenter: parent.horizontalCenter
        y: 160
        width: Math.min(470, parent.width - 40)
        visible: stage.consent
        both: Recorder.consentFor !== "computer"
        onAnswered: (allow, always) => stage.consentAnswered(allow, always)
    }

    Toast {
        id: toastBox
        anchors.horizontalCenter: parent.horizontalCenter
        y: parent.height - 84 - height - 10
    }
}
