import QtQuick
import QtQuick.Layouts
import QtQuick.Window
import QtMultimedia
import Zirah.Ui
import Zirah.App

// Trim, then save (board "ScreenshotRecord", step Trim). Opens when a
// recording stops: the recording plays on the left, the yellow ends under it
// cut the start and the end; on the right, Save as (MP4, WebM, GIF),
// Quality, the two sounds, and Delete, Copy and Save. The recording is
// already in Videos › Screen recordings when this opens, so closing the
// window loses nothing.
Window {
    id: win
    property string source: ""
    width: 1140; height: 690
    minimumWidth: 860; minimumHeight: 560
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: session.title !== "" ? session.title : qsTr("Screen recording")

    readonly property var t: Theme.t
    readonly property var c: Theme.c
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property bool square: t.winRadius === 0
    readonly property bool mono: t.style === "mono"

    // The choices
    property real start: 0
    property real end: session.duration
    property string format: session.formatNow === "webm" ? "webm" : "mp4"
    property string quality: "balanced"
    property bool mic: true
    property bool app: true
    readonly property var options: ({ start: start, end: end, format: format, quality: quality, mic: mic, app: app })
    readonly property bool gif: format === "gif"
    readonly property real kept: Math.max(0, end - start)
    readonly property bool playing: player.playbackState === MediaPlayer.PlayingState
    property string note: ""
    property bool noteBad: false

    TrimSession {
        id: session
        source: win.source
        onInfoChanged: if (ready) { win.start = 0; win.end = duration }
        onSaved: (path) => { win.say(qsTr("Saved in %1").arg(session.folderLabel), false); closeTimer.start() }
        onCopied: (path) => win.say(qsTr("Copied. Paste it into Files or a message."), false)
        onRemoved: win.close()
        onFailed: (message) => win.say(message, true)
    }
    function say(text, bad) { note = text; noteBad = bad; noteTimer.restart() }
    Timer { id: noteTimer; interval: 5000; onTriggered: win.note = "" }
    Timer { id: closeTimer; interval: 1200; onTriggered: win.close() }
    onClosing: { player.stop(); session.cancel() }

    MediaPlayer {
        id: player
        source: session.ready ? session.sourceUrl : ""
        videoOutput: view.videoSink
        audioOutput: AudioOutput {
            // Play what would be saved: nothing for GIF or with both sounds off
            muted: win.gif || (!win.mic && !win.app)
        }
        // Paused, so the first frame shows before anything plays
        onMediaStatusChanged: if (mediaStatus === MediaPlayer.LoadedMedia) pause()
        onPositionChanged: {
            if (win.playing && position >= win.end * 1000) {
                pause()
                setPosition(Math.round(win.start * 1000))
            }
        }
    }
    function togglePlay() {
        if (playing) { player.pause(); return }
        if (player.position < start * 1000 - 50 || player.position >= end * 1000 - 50) player.setPosition(Math.round(start * 1000))
        player.play()
    }
    function seek(time) { player.setPosition(Math.round(Math.max(0, Math.min(session.duration, time)) * 1000)) }

    // ---- the commands: one list for the menu card (F10), the top bar and search ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Screenshot")
        helpAbout: "app:org.zirah.Screenshot"
        closeKey: "Esc"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), { id: "playback", title: qsTr("Playback"), icon: "M7 5l12 7-12 7z", upright: true }]
        entries: () => {
            const busy = session.busy
            const busyText = session.busyWhat === "copy" ? qsTr("Copying…") : qsTr("Saving…")
            const notReady = qsTr("The recording couldn't be read")
            return [
                commands.std("save", { enabled: !busy && session.ready, reason: busy ? busyText : notReady, words: qsTr("keep export video gif") }),
                { id: "stopSaving", menu: "file", label: qsTr("Stop Saving"), shortcut: "Esc", enabled: busy, reason: qsTr("Nothing is being saved"),
                  words: qsTr("cancel") },
                { separator: true, menu: "file" },
                { id: "delete", menu: "file", label: qsTr("Move the Recording to Trash"), enabled: !busy, reason: busyText, words: qsTr("delete remove") },
                { id: "copy", menu: "edit", label: qsTr("Copy the Recording"), enabled: !busy && session.ready, reason: busy ? busyText : notReady,
                  words: qsTr("clipboard paste") },
                { id: "playPause", menu: "playback", label: win.playing ? qsTr("Pause") : qsTr("Play"), shortcut: "Space",
                  enabled: !busy && session.ready, reason: busy ? busyText : notReady, words: qsTr("play pause watch") },
                { id: "back1", menu: "playback", label: qsTr("Back 1 Second"), shortcut: "Left", enabled: session.ready, reason: notReady, words: qsTr("rewind") },
                { id: "forward1", menu: "playback", label: qsTr("On 1 Second"), shortcut: "Right", enabled: session.ready, reason: notReady, words: qsTr("forward skip") },
                { separator: true, menu: "playback" },
                { id: "setStart", menu: "playback", label: qsTr("Start Here"), shortcut: "I", enabled: session.ready, reason: notReady,
                  words: qsTr("trim cut beginning in") },
                { id: "setEnd", menu: "playback", label: qsTr("End Here"), shortcut: "O", enabled: session.ready, reason: notReady,
                  words: qsTr("trim cut finish out") }
            ]
        }
        onTriggered: (id) => win.run(id)
    }
    function run(id) {
        switch (id) {
        case "save": session.save(win.options); break
        case "stopSaving": session.cancel(); break
        case "delete": session.remove(); break
        case "copy": session.copy(win.options); break
        case "playPause": win.togglePlay(); break
        case "back1": win.seek(player.position / 1000 - 1); break
        case "forward1": win.seek(player.position / 1000 + 1); break
        case "setStart": win.start = Math.min(player.position / 1000, win.end - 0.5); break
        case "setEnd": win.end = Math.max(player.position / 1000, win.start + 0.5); break
        }
    }

    Shortcut { sequence: "Space"; enabled: !session.busy; onActivated: win.run("playPause") }
    Shortcut { sequence: "Left"; onActivated: win.run("back1") }
    Shortcut { sequence: "Right"; onActivated: win.run("forward1") }
    Shortcut { sequence: "I"; onActivated: win.run("setStart") }
    Shortcut { sequence: "O"; onActivated: win.run("setEnd") }
    Shortcut { sequence: "Escape"; onActivated: if (session.busy) win.run("stopSaving"); else win.close() }
    Shortcut { sequences: [StandardKey.Save]; onActivated: win.run("save") }

    // ---- window ---------------------------------------------------------------------
    Item {
        anchors.fill: parent

        Item {   // the page, rounded at the bottom
            anchors.fill: parent
            clip: true
            Rectangle { y: -win.radius - 1; width: parent.width; height: parent.height + win.radius + 1; radius: win.radius; color: win.c.bg }
        }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            active: win.active
            maximized: win.maximized
            radius: win.radius
            commands: commands
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }

        RowLayout {
            anchors.top: titleBar.bottom
            anchors.left: parent.left; anchors.right: parent.right; anchors.bottom: parent.bottom
            spacing: 0

            // ---- the recording ------------------------------------------------------
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.margins: 18
                spacing: 12

                Rectangle {
                    id: preview
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    color: win.t.wall
                    clip: true
                    Accessible.name: qsTr("Preview")

                    // The first frame from the strip until the player has one
                    Image {
                        anchors.fill: parent
                        visible: !view.hasFrame
                        source: session.thumbnails.length > 0 ? session.thumbnails[0] : ""
                        fillMode: Image.PreserveAspectFit
                    }
                    VideoSinkView { id: view; anchors.fill: parent }
                    MouseArea { anchors.fill: parent; onClicked: win.run("playPause") }

                    Rectangle {   // the big play button
                        id: bigPlay
                        anchors.centerIn: parent
                        visible: !win.playing && session.ready
                        width: 60; height: 60; radius: win.square ? 0 : 30
                        color: win.mono ? "#000000" : Qt.rgba(15 / 255, 23 / 255, 42 / 255, 0.72)
                        border.width: win.mono ? 1 : 0
                        border.color: "#FFFFFF"
                        PlayGlyph { anchors.centerIn: parent; anchors.horizontalCenterOffset: 1; size: 24; color: "#FFFFFF" }
                        MouseArea { id: bigPlayMouse; anchors.fill: parent; hoverEnabled: true; onClicked: win.run("playPause") }
                        HoverTip { target: bigPlay; hovered: bigPlayMouse.containsMouse; commands: commands; command: "playPause"; text: qsTr("Play") }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Play")
                    }

                    Text {   // couldn't read it
                        anchors.centerIn: parent
                        visible: session.problem !== ""
                        text: session.problem
                        color: "#FFFFFF"
                        font.family: win.t.font; font.pixelSize: Theme.fs(14)
                    }
                }

                RowLayout {
                    property bool upright: true      // (a player runs left to right in every language)
                    Layout.fillWidth: true
                    Layout.preferredHeight: 30
                    spacing: 12
                    Rectangle {   // play / pause
                        id: playButton
                        Layout.preferredWidth: 32; Layout.preferredHeight: 30
                        radius: win.square ? 0 : 6
                        color: playMouse.containsMouse ? Qt.darker(win.c.sBg, 1.04) : win.c.sBg
                        border.width: 1; border.color: win.c.sBorder
                        PathIcon {
                            anchors.centerIn: parent
                            visible: win.playing
                            size: 14; lineWidth: 2.6; color: win.c.sText
                            path: "M8 5v14 M16 5v14"
                        }
                        PlayGlyph { anchors.centerIn: parent; visible: !win.playing; size: 14; color: win.c.sText }
                        MouseArea { id: playMouse; anchors.fill: parent; hoverEnabled: true; onClicked: win.run("playPause") }
                        HoverTip { target: playButton; hovered: playMouse.containsMouse; commands: commands; command: "playPause"; text: win.playing ? qsTr("Pause") : qsTr("Play") }
                        Accessible.role: Accessible.Button
                        Accessible.name: win.playing ? qsTr("Pause") : qsTr("Play")
                    }
                    Text {
                        text: session.clock(player.position / 1000) + " / " + session.clock(session.duration)
                        color: win.c.text
                        font.family: win.t.font; font.pixelSize: Theme.fs(13); font.features: { "tnum": 1 }
                    }
                    Item { Layout.fillWidth: true }
                    Text {
                        text: qsTr("Kept: %1 to %2 · %3").arg(session.clock(win.start)).arg(session.clock(win.end)).arg(session.clock(win.kept))
                        color: win.c.muted
                        font.family: win.t.font; font.pixelSize: Theme.fs(13); font.features: { "tnum": 1 }
                    }
                }

                TrimTimeline {
                    property bool upright: true      // (time runs left to right in every language, as a player's)
                    Layout.fillWidth: true
                    Layout.preferredHeight: 54
                    duration: Math.max(0.1, session.duration)
                    start: win.start
                    end: win.end
                    position: player.position / 1000
                    thumbnails: session.thumbnails
                    onSeek: (time) => win.seek(time)
                    onStartMoved: (time) => { win.start = time; win.seek(time) }
                    onEndMoved: (time) => { win.end = time; win.seek(time) }
                }
            }

            Rectangle { Layout.fillHeight: true; Layout.preferredWidth: 1; color: win.c.divider }

            // ---- saving -------------------------------------------------------------
            ColumnLayout {
                Layout.preferredWidth: 320
                Layout.maximumWidth: 320
                Layout.fillHeight: true
                Layout.margins: 18
                spacing: 14
                enabled: !session.busy

                Choice {
                    label: qsTr("Save as")
                    options: [{ label: "MP4", value: "mp4" }, { label: "WebM", value: "webm" }, { label: "GIF", value: "gif" }]
                    current: win.format
                    onPicked: (v) => win.format = v
                    sub: win.gif && win.kept > 30
                         ? qsTr("This clip is longer than 30 seconds: as a GIF it will be large. GIF has no sound.")
                         : qsTr("MP4 plays on every computer and phone. GIF has no sound and suits clips under 30 seconds.")
                }
                Choice {
                    label: qsTr("Quality")
                    options: [{ label: qsTr("Smaller"), value: "smaller" }, { label: qsTr("Balanced"), value: "balanced" }, { label: qsTr("Best"), value: "best" }]
                    current: win.quality
                    onPicked: (v) => win.quality = v
                    sub: win.gif ? qsTr("Smaller GIFs have fewer frames and pixels.")
                                 : qsTr("Balanced keeps text sharp at about half the size of Best.")
                }

                ColumnLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    Text {
                        text: qsTr("Sound")
                        color: win.c.text
                        font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
                    }
                    // Each source on its own when both were recorded (kept apart);
                    // otherwise the switch for what was recorded keeps or drops it.
                    SoundRow {
                        visible: session.hasAudio && (session.micRecorded || !session.soundKnown)
                        label: session.soundKnown ? qsTr("Microphone") : qsTr("Sound")
                        checked: win.mic
                        onToggled: (on) => { win.mic = on; if (!session.soundKnown) win.app = on }
                    }
                    SoundRow {
                        visible: session.hasAudio && session.appRecorded
                        label: qsTr("Sound from apps")
                        checked: win.app
                        onToggled: (on) => win.app = on
                    }
                    Text {
                        visible: !session.hasAudio || (session.soundKnown && !session.micRecorded && !session.appRecorded) || win.gif
                        Layout.fillWidth: true
                        wrapMode: Text.Wrap
                        text: win.gif ? qsTr("GIF has no sound.") : qsTr("No sound was recorded.")
                        color: win.c.muted
                        font.family: win.t.font; font.pixelSize: Theme.fs(12)
                    }
                }

                Text {
                    Layout.fillWidth: true
                    wrapMode: Text.Wrap
                    text: {
                        if (!session.ready) return session.problem
                        let w = session.videoSize.width, h = session.videoSize.height, f = Math.round(session.fps)
                        if (win.gif) {
                            const look = { smaller: [10, 640], balanced: [15, 960], best: [20, 1280] }[win.quality]
                            const k = Math.min(1, look[1] / Math.max(1, w))
                            w = Math.round(w * k); h = Math.round(h * k); f = look[0]
                        }
                        return qsTr("About %1 · %2 · %3 × %4 · %5 fps").arg(session.sizeText(session.estimate(win.options)))
                            .arg(session.clock(win.kept)).arg(w).arg(h).arg(f)
                    }
                    color: win.c.muted
                    font.family: win.t.font; font.pixelSize: Theme.fs(12); font.features: { "tnum": 1 }
                }

                Item { Layout.fillHeight: true }

                Text {   // what just happened
                    Layout.fillWidth: true
                    visible: win.note !== ""
                    wrapMode: Text.Wrap
                    text: win.note
                    color: win.noteBad ? win.c.bad : win.c.text
                    font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                }

                RowLayout {
                    Layout.fillWidth: true
                    spacing: 8
                    // Delete: a page button with the danger colour on its label (board)
                    Rectangle {
                        Layout.preferredHeight: 32
                        Layout.preferredWidth: deleteText.implicitWidth + 24
                        radius: win.square ? 0 : Math.min(win.t.pRadius, 7)
                        border.width: 1; border.color: win.c.sBorder
                        gradient: Gradient {
                            GradientStop { position: 0; color: win.c.sBg }
                            GradientStop { position: 1; color: win.c.sBg2 }
                        }
                        Rectangle { anchors.fill: parent; radius: parent.radius; color: deleteMouse.pressed ? Qt.rgba(0, 0, 0, 0.12) : (deleteMouse.containsMouse ? win.c.hover : "transparent") }
                        Text {
                            id: deleteText
                            anchors.centerIn: parent
                            text: qsTr("Delete")
                            color: win.dangerInk
                            font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                        }
                        MouseArea { id: deleteMouse; anchors.fill: parent; hoverEnabled: true; onClicked: win.run("delete") }
                        Accessible.role: Accessible.Button
                        Accessible.name: qsTr("Delete the recording (it goes to the Trash)")
                    }
                    Item { Layout.fillWidth: true }
                    PushButton {
                        property string command: "copy"
                        Layout.preferredHeight: 32
                        text: session.busy && session.busyWhat === "copy" ? qsTr("Copying… %1%").arg(Math.round(session.progress * 100)) : qsTr("Copy")
                        fontSize: 13
                        onClicked: win.run(command)
                    }
                    PushButton {
                        id: saveButton
                        property string command: "save"
                        Layout.preferredHeight: 32
                        primary: true
                        padding: 18
                        text: session.busy && session.busyWhat === "save" ? qsTr("Saving… %1%").arg(Math.round(session.progress * 100)) : qsTr("Save")
                        fontSize: 13
                        onClicked: win.run(command)
                        HoverHandler { id: saveHover }
                        HoverTip { target: saveButton; hovered: saveHover.hovered && !session.busy; commands: commands; command: saveButton.command; text: qsTr("Save") }
                    }
                }
                Text {
                    text: session.busy ? qsTr("Esc stops") : qsTr("Saves in %1").arg(session.folderLabel)
                    color: win.c.muted
                    font.family: win.t.font; font.pixelSize: Theme.fs(12)
                }
            }
        }

        // Outline for the rounded themes (the compositor draws the classic ones)
        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }
    }

    readonly property color dangerInk: Theme.dark ? c.bad
        : ({ "mono": "#000000", "unix": "#8A1C2C", "gray": "#A3001B" })[t.style] || "#B91C1C"

    // A heading, a full-width row of choices and a line under it (board's panel)
    component Choice: ColumnLayout {
        id: choice
        property string label: ""
        property var options: []
        property string current: ""
        property string sub: ""
        signal picked(string value)
        Layout.fillWidth: true
        spacing: 6
        Text {
            text: choice.label
            color: win.c.text
            font.family: win.t.font; font.pixelSize: Theme.fs(13); font.weight: Font.DemiBold
        }
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 32
            radius: win.c.segRadius
            color: win.c.segBg
            border.width: win.c.segBorder === "transparent" ? 0 : 1
            border.color: win.c.segBorder
            Accessible.role: Accessible.PageTabList
            Accessible.name: choice.label
            Row {
                x: 2; y: 2
                spacing: 2
                Repeater {
                    model: choice.options
                    delegate: Rectangle {
                        id: opt
                        required property var modelData
                        required property int index
                        readonly property bool on: modelData.value === choice.current
                        width: (parent.parent.width - 4 - 2 * (choice.options.length - 1)) / choice.options.length
                        height: 28
                        radius: win.c.segRadius
                        color: on ? win.c.segSelBg : (optMouse.containsMouse ? win.c.hover : "transparent")
                        border.width: on && win.t.bevel ? 1 : 0
                        border.color: win.c.segBorder
                        Accessible.role: Accessible.RadioButton
                        Accessible.name: modelData.label
                        Accessible.checked: on
                        Text {
                            anchors.centerIn: parent
                            text: opt.modelData.label
                            color: opt.on ? win.c.segSelText : win.c.segText
                            font.family: win.t.font; font.pixelSize: Theme.fs(12.5)
                            font.weight: opt.on ? Font.DemiBold : Font.Normal
                        }
                        MouseArea { id: optMouse; anchors.fill: parent; hoverEnabled: true; onClicked: choice.picked(opt.modelData.value) }
                    }
                }
            }
        }
        Text {
            Layout.fillWidth: true
            wrapMode: Text.Wrap
            lineHeight: 1.15
            text: choice.sub
            color: win.c.muted
            font.family: win.t.font; font.pixelSize: Theme.fs(12)
        }
    }

    component SoundRow: RowLayout {
        id: row
        property string label: ""
        property bool checked: false
        signal toggled(bool on)
        Layout.fillWidth: true
        Text {
            Layout.fillWidth: true
            text: row.label
            color: win.c.text
            opacity: win.gif ? 0.5 : 1
            font.family: win.t.font; font.pixelSize: Theme.fs(13)
        }
        Toggle {
            name: row.label
            checked: row.checked && !win.gif
            enabled: !win.gif
            onToggled: (on) => row.toggled(on)
        }
    }
}
