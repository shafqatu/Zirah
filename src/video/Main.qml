import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Video
import "VideoIcons.js" as Icons

// Zirah Video, as the VideoPlayer board draws it: the window is the theme's
// backdrop (as in USB Maker); the video floats on it in a black panel with
// the controls over its bottom, and a side panel (subtitles, sound, up next,
// loops and frames, the picture) floats beside it when one is open.
Window {
    id: root
    objectName: "main"
    readonly property var demo: VideoApp.demo
    readonly property bool demoMode: demo.step !== undefined
    readonly property string demoStep: demoMode ? demo.step : ""
    width: demoMode ? 1068 : 1120
    height: demoMode ? 742 : 720
    // Wider while a side panel is open: its 300 and the control bar beside it need the room
    minimumWidth: pane !== "" && hasFile ? 850 : 560; minimumHeight: 380
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: VideoApp.title !== "" ? qsTr("%1 — Zirah Video").arg(VideoApp.title) : qsTr("Zirah Video")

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
    readonly property var player: VideoApp.player
    readonly property bool full: visibility === Window.FullScreen
    readonly property bool maximized: visibility === Window.Maximized || full
    readonly property real radius: maximized ? 0 : t.appRadius
    readonly property bool hasFile: player.path !== ""

    // The open side panel: subtitles, sound, next, loop, picture or ""
    property string pane: ({ "Subtitles": "subtitles", "Sound": "sound", "Up next": "next", "Loop & frames": "loop", "Picture": "picture" })[demoStep] || ""
    function togglePane(name) { pane = pane === name ? "" : name; showControls() }
    readonly property bool sheetOpen: about.visible || address.visible || openSheet.visible || subFiles.visible
    // A sheet closing leaves the keyboard in its now hidden text field, which would take
    // the player's keys (Space as a letter, arrows as cursor moves): give it back
    // (The window's content is a focus scope: asking it for focus would hand it straight back
    // to the hidden field, so the hidden items let go of it themselves.)
    onSheetOpenChanged: if (!sheetOpen) Qt.callLater(() => {
        for (let i = 0; i < 8; ++i) {
            const f = root.activeFocusItem
            if (!f || f.visible) return
            f.focus = false
        }
    })

    // The controls hide while a video plays and the pointer is still
    property bool controlsShown: true
    readonly property bool controlsVisible: demoMode || controlsShown || !player.loaded || player.paused || player.ended || pane !== "" || moreMenu.visible || sheetOpen
    function showControls() { controlsShown = true; hideTimer.restart() }
    Timer { id: hideTimer; interval: 2600; onTriggered: if (!controlBar.hovered) root.controlsShown = false }

    // Where the episode and its show come from
    readonly property var entry: VideoApp.playlistIndex >= 0 && VideoApp.playlistIndex < VideoApp.playlist.length ? VideoApp.playlist[VideoApp.playlistIndex] : null
    readonly property string showTitle: entry ? entry.title : player.mediaTitle
    readonly property string showLine: entry && entry.episode !== "" ? entry.episode + " · " + entry.name : ""
    readonly property var badges: {
        const b = []
        if (player.video.sizeLabel) b.push({ text: player.video.sizeLabel + (player.video.hdr ? " · " + player.video.hdr : ""), warm: false })
        for (const a of player.audioTracks) if (a.id === player.aid && a.badge !== "" && a.badge !== "2.0" && a.badge !== "mono") b.push({ text: a.badge, warm: false })
        if (player.paused && demoStep === "Loop & frames") b.unshift({ text: qsTr("Paused"), warm: false })
        if (player.loopA >= 0 && player.loopB > player.loopA) b.push({ text: qsTr("Loop A–B"), warm: true })
        return b
    }

    // Subtitles rise above the control bar while it shows
    readonly property real subRoom: controlBar.visible && view.height > 0 ? (controlBar.height + 24) / view.height : 0
    onSubRoomChanged: player.setSubRoom(subRoom)

    Component.onCompleted: {
        VideoApp.setAwakeWindow(root)
        player.setSubRoom(subRoom)
        if (demoStep === "On top") VideoApp.setPip(true)
    }
    Connections {
        target: VideoApp
        function onOpenRequested(paths) { VideoApp.open(paths[0]) }
        function onRaiseRequested() { root.raise(); root.requestActivate() }
        function onPipChanged() {
            VideoApp.setAwakeWindow(VideoApp.pip ? pipWindow : root)
            if (VideoApp.pip) pipWindow.comeHome(root.backHereOnScreen())   // (before its first frame: no jump)
        }
        function onCountdown(seconds) { nextCard.seconds = seconds }
        function onToast(title, text) { toast.show(title + (text !== "" ? " " + text : "")) }
    }
    Connections {
        target: root.player
        function onClipSaved(path) { toast.show(qsTr("Clip saved in Videos › Clips"), qsTr("Show")); toast.lastPath = path }
        function onClipFailed(why) { toast.show(why) }
    }

    // Full screen and back. Leaving full screen, Qt on Wayland keeps the screen's size for the
    // window, so the size from before (or maximized) is put back once the desktop has answered
    property size windowedSize: Qt.size(0, 0)
    property bool wasMaximized: false
    function toggleFull() { if (full) leaveFull(); else enterFull() }
    function enterFull() {
        if (!full) { windowedSize = Qt.size(width, height); wasMaximized = visibility === Window.Maximized }
        showFullScreen()
    }
    function leaveFull() {
        if (wasMaximized) { showMaximized(); return }
        showNormal()
        restoreSize.restart()
    }
    Timer {
        id: restoreSize
        interval: 150
        onTriggered: if (root.visibility === Window.Windowed && root.windowedSize.width > 0) { root.width = root.windowedSize.width; root.height = root.windowedSize.height }
    }
    // Where "Bring it back here" and its note are on the screen, for the small
    // window to keep clear of (PipWindow.comeHome), or null on another screen.
    // Wayland doesn't tell an app where its window is, but a maximized or
    // full-screen one ends at the screen's right and bottom edges (only the top
    // bar keeps room; the dock none), and the desktop opens every other window in
    // the middle of the room under the top bar (wayfire.ini [place] mode =
    // center): there, unless it has been moved since
    function backHereOnScreen() {
        if (!hasFile || Screen.name !== pipWindow.screenName) return null
        const bar = maximized ? Screen.height - height : (Theme.t.barHeight || 30)
        const ox = maximized ? Screen.width - width : (Screen.width - width) / 2
        const oy = maximized ? bar : bar + (Screen.height - bar - height) / 2
        // (worked out from the note's parts: just turned on, it isn't shown, nor laid out, yet)
        const c = pipNote.parent.mapToItem(null, pipNote.parent.width / 2, pipNote.parent.height / 2)   // its centre
        const w = Math.max(pipNoteIcon.width, pipNoteText.implicitWidth, backHere.width)
        const h = pipNoteIcon.height + pipNote.spacing + pipNoteText.implicitHeight + pipNote.spacing + backHere.height
        const note = Qt.rect(ox + c.x - w / 2, oy + c.y - h / 2, w, h)
        const button = Qt.rect(ox + c.x - backHere.width / 2, note.y + h - backHere.height, backHere.width, backHere.height)
        return { areas: [note, button], top: bar }   // (the whole note if there's room, else the button)
    }
    function goBack() {
        if (moreMenu.visible) { moreMenu.close(); return }
        if (about.visible) { about.visible = false; return }
        if (address.visible) { address.visible = false; return }
        if (openSheet.visible) { openSheet.visible = false; return }
        if (subFiles.visible) { subFiles.visible = false; return }
        if (full) { leaveFull(); return }
        if (pane !== "") { pane = ""; return }
    }
    function saveFrame() {
        const path = player.saveFrame(VideoApp.settings.saveWithSubs !== false)
        if (path !== "") { toast.show(qsTr("Saved in Pictures › Video frames"), qsTr("Show")); toast.lastPath = path }
        else toast.show(qsTr("The frame couldn't be saved"))
    }
    // ---- commands: one list (CommandList.qml) for the menu button, F10, the top bar and the check ----
    // (with nothing open the control bar hides, ⋯ with it: the list still has everything)
    CommandList {
        id: commands
        window: root
        appName: qsTr("Video")
        helpAbout: "app:org.zirah.Video"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"),
                { id: "playback", title: qsTr("Playback"), icon: Icons.play, upright: true },
                { id: "sound", title: qsTr("Sound"), icon: Icons.volume },
                { id: "subtitles", title: qsTr("Subtitles"), icon: Icons.cc }]
        entries: () => {
            const p = root.player
            const file = root.hasFile
            const openFirst = qsTr("Open a video first")
            const picture = p.loaded && p.hasVideo
            const playFirst = qsTr("Play a video first")
            const chapters = (p.chapters || []).length > 0
            const hasNext = VideoApp.playlistIndex >= 0 && VideoApp.playlistIndex < VideoApp.playlist.length - 1
            const looping = p.loopA >= 0 && p.loopB > p.loopA
            const tracks = p.subtitleTracks || []
            const subs = tracks.length > 0
            const noSubs = file ? qsTr("This video has no subtitles") : openFirst
            const resume = VideoApp.resume.position !== undefined
            const pane = (id, name, label, words) => ({ id: id, menu: "view", label: label, checked: root.pane === name, enabled: file,
                                                         reason: openFirst, words: words })
            return [
                commands.std("open", { words: qsTr("load file video movie") }),
                { id: "address", menu: "file", label: qsTr("Open a Web Address…"), shortcut: "Ctrl+L", words: qsTr("url link stream online") },
                { id: "show", menu: "file", label: qsTr("Show in Files"), enabled: file && !p.isWeb,
                  reason: file ? qsTr("Only for a video file, not a web address") : openFirst, words: qsTr("folder") },
                { separator: true, menu: "file" },
                { id: "frame", menu: "file", label: qsTr("Save This Frame"), shortcut: "S", enabled: picture, reason: playFirst,
                  words: qsTr("picture screenshot still png") },
                { id: "saveClip", menu: "file", label: qsTr("Save the Loop as a Clip"), enabled: looping && !p.isWeb,
                  reason: p.isWeb ? qsTr("Only for a video file, not a web address") : qsTr("Mark A and B first"), words: qsTr("cut a to b excerpt") },
                { id: "addSubtitleFile", menu: "file", label: qsTr("Add a Subtitle File…"), enabled: file, reason: openFirst, words: qsTr("srt captions") },
                { separator: true, menu: "file" },
                { id: "carryOn", menu: "file", label: resume ? qsTr("Carry On from %1").arg(VideoApp.resume.label || "") : qsTr("Carry On"),
                  enabled: resume, reason: qsTr("Only for a video stopped part-way before"), words: qsTr("resume continue where I stopped") },
                { id: "startOver", menu: "file", label: qsTr("Start Over"), enabled: resume, reason: qsTr("Only for a video stopped part-way before"),
                  words: qsTr("beginning restart") },

                { id: "copy", menu: "edit", label: qsTr("Copy This Frame"), enabled: picture, reason: playFirst, words: qsTr("clipboard picture still") },

                commands.std("fullScreen", { label: root.full ? qsTr("Leave Full Screen") : qsTr("Full Screen"), shortcut: "F" }),
                { id: "pip", menu: "view", label: qsTr("Picture in Picture"), shortcut: "P", checked: VideoApp.pip, enabled: file || VideoApp.pip,
                  reason: openFirst, words: qsTr("small window on top float") },
                { id: "stopPip", menu: "view", label: qsTr("Stop and Close Picture in Picture"), enabled: VideoApp.pip,
                  reason: qsTr("Picture in picture is off"), words: qsTr("small window") },
                { separator: true, menu: "view" },
                pane("subtitlesPane", "subtitles", qsTr("Subtitles Panel"), qsTr("captions size timing")),
                pane("soundPane", "sound", qsTr("Sound and Speed"), qsTr("audio track volume")),
                pane("loopPane", "loop", qsTr("Loops and Frames"), qsTr("repeat a b frame step")),
                pane("nextPane", "next", qsTr("Up Next and Chapters"), qsTr("playlist folder episodes")),
                pane("picturePane", "picture", qsTr("The Picture"), qsTr("brightness colour crop zoom")),
                { separator: true, menu: "view" },
                { id: "closePane", menu: "view", label: qsTr("Close the Panel"), shortcut: root.full ? "" : "Esc", enabled: root.pane !== "" && file,
                  reason: qsTr("No panel is open"), words: qsTr("hide") },

                { id: "playPause", menu: "playback", label: !file || p.paused || p.ended ? qsTr("Play") : qsTr("Pause"), shortcut: "Space", enabled: file,
                  reason: openFirst, words: qsTr("start stop resume") },
                { separator: true, menu: "playback" },
                { id: "back10", menu: "playback", label: qsTr("Back 10 Seconds"), enabled: file, reason: openFirst, words: qsTr("rewind") },
                { id: "forward10", menu: "playback", label: qsTr("On 10 Seconds"), enabled: file, reason: openFirst, words: qsTr("forward skip") },
                { id: "seekBack5", menu: "playback", label: qsTr("Back 5 Seconds"), shortcut: "Left", enabled: file, reason: openFirst, words: qsTr("rewind") },
                { id: "seekForward5", menu: "playback", label: qsTr("On 5 Seconds"), shortcut: "Right", enabled: file, reason: openFirst,
                  words: qsTr("forward skip") },
                { id: "seekBack60", menu: "playback", label: qsTr("Back a Minute"), shortcut: "Shift+Left", enabled: file, reason: openFirst,
                  words: qsTr("rewind 60 seconds") },
                { id: "seekForward60", menu: "playback", label: qsTr("On a Minute"), shortcut: "Shift+Right", enabled: file, reason: openFirst,
                  words: qsTr("forward skip 60 seconds") },
                { separator: true, menu: "playback" },
                { id: "previousChapter", menu: "playback", label: qsTr("Previous Chapter"), shortcut: "PgUp", enabled: chapters,
                  reason: file ? qsTr("This video has no chapters") : openFirst },
                { id: "nextChapter", menu: "playback", label: qsTr("Next Chapter"), shortcut: "PgDown", enabled: chapters,
                  reason: file ? qsTr("This video has no chapters") : openFirst },
                { id: "nextVideo", menu: "playback", label: qsTr("Next Video"), shortcut: "N", enabled: hasNext, reason: qsTr("Nothing comes next"),
                  words: qsTr("episode playlist skip") },
                { id: "autoNext", menu: "playback", label: qsTr("Play the Next One by Itself"), checked: VideoApp.settings.autoNext === true,
                  words: qsTr("autoplay episode") },
                { separator: true, menu: "playback" },
                { id: "previousFrame", menu: "playback", label: qsTr("Back One Frame"), shortcut: ",", enabled: picture, reason: playFirst, words: qsTr("step") },
                { id: "nextFrame", menu: "playback", label: qsTr("On One Frame"), shortcut: ".", enabled: picture, reason: playFirst, words: qsTr("step") },
                { id: "markLoop", menu: "playback", label: p.loopA < 0 ? qsTr("Mark A Here") : p.loopB < 0 ? qsTr("Mark B Here") : qsTr("Clear the Loop"),
                  shortcut: "L", enabled: p.loaded, reason: playFirst, words: qsTr("loop repeat a b") },
                { separator: true, menu: "playback" },
                { id: "speed", menu: "playback", label: qsTr("Speed"), enabled: file, reason: openFirst, words: qsTr("faster slower"),
                  submenu: [0.5, 0.75, 1, 1.25, 1.5, 1.75, 2].map((v) => ({ id: "speed:" + v, label: v + "×", checked: Math.abs(p.speed - v) < 0.01 })) },
                { id: "slower", menu: "playback", label: qsTr("Slower"), shortcut: "[", enabled: file, reason: openFirst, words: qsTr("speed") },
                { id: "faster", menu: "playback", label: qsTr("Faster"), shortcut: "]", enabled: file, reason: openFirst, words: qsTr("speed") },
                { id: "normalSpeed", menu: "playback", label: qsTr("Normal Speed"), shortcut: "Backspace", enabled: file, reason: openFirst,
                  words: qsTr("speed 1×") },
                { separator: true, menu: "playback" },
                { id: "private", menu: "playback", label: qsTr("Don’t Remember Where I Stop"), checked: VideoApp.settings["private"] === true,
                  words: qsTr("privacy history resume") },
                { id: "forget", menu: "playback", label: qsTr("Forget Where I Stopped in Every Video"), words: qsTr("privacy history clear resume") },

                { id: "mute", menu: "sound", label: qsTr("Mute"), shortcut: "M", checked: p.muted === true, words: qsTr("sound off silence") },
                { id: "volumeUp", menu: "sound", label: qsTr("Volume Up"), shortcut: "Up", words: qsTr("louder") },
                { id: "volumeDown", menu: "sound", label: qsTr("Volume Down"), shortcut: "Down", words: qsTr("quieter softer") },
                { separator: true, menu: "sound" },
                { id: "device", menu: "sound", label: qsTr("Where the Sound Plays"), enabled: (p.audioDevices || []).length > 0,
                  reason: qsTr("No sound outputs"), words: qsTr("speakers headphones output"),
                  submenu: (p.audioDevices || []).map((d, i) => ({ id: "device:" + i, label: d.name === "auto" ? qsTr("Wherever sound goes now") : d.description,
                                                                   checked: d.name === p.audioDevice })) },

                { id: "cycleSubtitles", menu: "subtitles", label: qsTr("Next Subtitle Track"), shortcut: "V", enabled: subs, reason: noSubs,
                  words: qsTr("captions language") },
                { id: "subtitlesOff", menu: "subtitles", label: qsTr("Subtitles Off"), shortcut: "J", checked: subs && p.sid === 0,
                  enabled: subs, reason: noSubs, words: qsTr("captions hide") },
                { id: "subtitleTrack", menu: "subtitles", label: qsTr("Subtitle Track"), enabled: subs, reason: noSubs, words: qsTr("captions language"),
                  submenu: tracks.map((tr) => ({ id: "sub:" + tr.id, label: tr.title, checked: p.sid === tr.id })) },
                { id: "secondSubtitles", menu: "subtitles", label: qsTr("A Second Language on Top"),
                  checked: VideoApp.settings.secondSubs === true || p.secondarySid > 0, enabled: tracks.length > 1,
                  reason: subs ? qsTr("This video has only one subtitle track") : noSubs, words: qsTr("captions two learning") },

                { id: "about", menu: "help", label: qsTr("What Plays, and What Doesn’t"), words: qsTr("formats codecs drm netflix") }]
        }
        onTriggered: (id) => root.run(id)
    }
    function tipOf(id) { return commands.tipOf(id) }
    // ⋯ on the control bar: the same entries as the list
    function openMore(from) {
        const all = commands.collect(true).entries
        // (in a narrow window the bar's loops, picture and picture-in-picture are here first)
        const ids = (controlBar.cramped ? ["loopPane", "picturePane", "pip", "-"] : [])
            .concat(["open", "address", "show", "-", "frame", "copy", "-", "private", "forget", "-", "about"])
        const list = ids.map((id) => id === "-" ? { separator: true } : all.find((e) => e && e.id === id)).filter((e) => !!e)
        const p = from.mapToItem(frame, 0, 0)
        moreMenu.menuWidth = 280
        moreMenu.openAt(Math.max(8, p.x - 280 + from.width), p.y - 8 - list.length * 30, list)
    }
    function openSpeed(from) {
        const p = from.mapToItem(frame, 0, 0)
        moreMenu.menuWidth = 150
        moreMenu.openAt(p.x - 40, p.y - 8 - 7 * 30, [0.5, 0.75, 1, 1.25, 1.5, 1.75, 2].map((s) => ({ id: "speed:" + s, label: s + "×", checked: Math.abs(player.speed - s) < 0.01 })))
    }
    function openDevices(from) {
        const p = from.mapToItem(frame, 0, from.height + 4)
        moreMenu.menuWidth = Math.max(240, from.width)
        moreMenu.openAt(p.x, p.y, player.audioDevices.map((d, i) => ({ id: "device:" + i, label: d.name === "auto" ? qsTr("Wherever sound goes now") : d.description, checked: d.name === player.audioDevice })))
    }
    function run(id) {
        if (id.startsWith("speed:")) { player.setSpeed(parseFloat(id.slice(6))); return }
        if (id.startsWith("device:")) { const d = player.audioDevices[Number(id.slice(7))]; if (d) player.setAudioDevice(d.name); return }
        if (id.startsWith("sub:")) { player.setSubtitleTrack(Number(id.slice(4))); return }
        switch (id) {
        case "open": openSheet.open(); break
        case "address": address.open(); break
        case "show": VideoApp.showInFiles(player.path); break
        case "frame": saveFrame(); break
        case "saveClip": player.saveClip(); break
        case "addSubtitleFile": subFiles.open(); break
        case "carryOn": VideoApp.carryOn(); break
        case "startOver": VideoApp.startOver(); break
        case "copy": if (player.copyFrame(VideoApp.settings.saveWithSubs !== false)) toast.show(qsTr("Frame copied")); break
        case "fullScreen": toggleFull(); break
        case "pip": VideoApp.setPip(!VideoApp.pip); break
        case "stopPip": player.setPaused(true); VideoApp.setPip(false); break
        case "subtitlesPane": togglePane("subtitles"); break
        case "soundPane": togglePane("sound"); break
        case "loopPane": togglePane("loop"); break
        case "nextPane": togglePane("next"); break
        case "picturePane": togglePane("picture"); break
        case "closePane": pane = ""; break
        case "playPause": player.togglePause(); showControls(); break
        case "back10": player.seekBy(-10); showControls(); break
        case "forward10": player.seekBy(10); showControls(); break
        case "seekBack5": player.seekBy(-5); showControls(); break
        case "seekForward5": player.seekBy(5); showControls(); break
        case "seekBack60": player.seekBy(-60); break
        case "seekForward60": player.seekBy(60); break
        case "previousChapter": player.chapterStep(-1); break
        case "nextChapter": player.chapterStep(1); break
        case "nextVideo": VideoApp.next(); break
        case "autoNext": VideoApp.set("autoNext", VideoApp.settings.autoNext !== true); break
        case "previousFrame": player.frameStep(false); break
        case "nextFrame": player.frameStep(true); break
        case "markLoop": player.markLoop(); showControls(); break
        case "slower": player.setSpeed(Math.max(0.25, player.speed - 0.25)); break
        case "faster": player.setSpeed(Math.min(4, player.speed + 0.25)); break
        case "normalSpeed": player.setSpeed(1); break
        case "private": VideoApp.set("private", VideoApp.settings["private"] !== true); break
        case "forget": VideoApp.forgetAll(); toast.show(qsTr("Forgotten: no video remembers where you stopped")); break
        case "mute": player.toggleMute(); break
        case "volumeUp": player.setVolume(player.volume + 5); showControls(); break
        case "volumeDown": player.setVolume(player.volume - 5); showControls(); break
        case "cycleSubtitles": player.cycleSubtitles(); break
        case "subtitlesOff": player.setSubtitleTrack(0); break
        case "secondSubtitles": {
            const on = !(VideoApp.settings.secondSubs === true || player.secondarySid > 0)
            VideoApp.set("secondSubs", on)
            if (on) {
                const tracks = player.subtitleTracks || []
                for (let i = 0; i < tracks.length; ++i) if (tracks[i].id !== player.sid) { player.setSecondarySubtitle(tracks[i].id); break }
            } else player.setSecondarySubtitle(0)
            break
        }
        case "about": about.visible = true; break
        }
    }

    // ---- keys ---------------------------------------------------------------------------------------
    // The player's keys work in the picture-in-picture window as well (a window's
    // shortcuts are its own, and that one has none): they're the app's, while this
    // window or that one is the active one
    component Key: Shortcut { context: Qt.ApplicationShortcut; enabled: !root.sheetOpen && (root.active || pipWindow.active) }
    // These only here: they open a sheet in this window, or fill the screen with it
    component WindowKey: Shortcut { enabled: !root.sheetOpen }
    Key { sequence: "Space"; onActivated: root.run("playPause") }
    Key { sequence: "K"; onActivated: root.player.togglePause() }
    Key { sequence: "Left"; onActivated: root.run("seekBack5") }
    Key { sequence: "Right"; onActivated: root.run("seekForward5") }
    Key { sequence: "Shift+Left"; onActivated: root.run("seekBack60") }
    Key { sequence: "Shift+Right"; onActivated: root.run("seekForward60") }
    Key { sequence: "Up"; onActivated: root.run("volumeUp") }
    Key { sequence: "Down"; onActivated: root.run("volumeDown") }
    Key { sequence: "M"; onActivated: root.run("mute") }
    WindowKey { sequences: ["F", "F11"]; onActivated: root.run("fullScreen") }
    Key { sequence: ","; onActivated: root.run("previousFrame") }
    Key { sequence: "."; onActivated: root.run("nextFrame") }
    Key { sequence: "L"; onActivated: root.run("markLoop") }
    Key { sequence: "V"; onActivated: root.run("cycleSubtitles") }
    Key { sequence: "J"; onActivated: root.run("subtitlesOff") }
    Key { sequence: "S"; onActivated: root.run("frame") }
    Key { sequence: "P"; onActivated: root.run("pip") }
    Key { sequence: "["; onActivated: root.run("slower") }
    Key { sequence: "]"; onActivated: root.run("faster") }
    Key { sequence: "Backspace"; onActivated: root.run("normalSpeed") }
    Key { sequence: "PgUp"; onActivated: root.run("previousChapter") }
    Key { sequence: "PgDown"; onActivated: root.run("nextChapter") }
    Key { sequence: "N"; onActivated: root.run("nextVideo") }
    WindowKey { sequence: StandardKey.Open; onActivated: root.run("open") }
    WindowKey { sequence: "Ctrl+L"; onActivated: root.run("address") }
    Shortcut { sequence: "Escape"; onActivated: root.goBack() }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: root.full ? 0 : root.t.panelGap
        WindowBackdrop { anchors.fill: parent; radius: root.radius; visible: !root.full }
        Rectangle { anchors.fill: parent; color: "#000000"; visible: root.full }

        TitleBar {
            id: titleBar
            visible: !root.full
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
            y: root.full ? 0 : titleBar.height + (root.t.titleClear ? 0 : frame.gap)
            width: parent.width - 2 * frame.gap
            height: parent.height - y - frame.gap
            readonly property bool sideShown: root.pane !== "" && root.hasFile

            // The video, on black
            Item {
                id: stageBox
                width: panels.sideShown && !root.full ? parent.width - side.width - frame.gap : parent.width
                height: parent.height
                // Shadow and edge as the theme's panels have them
                Rectangle {
                    visible: !root.full && !root.t.hardShadow && root.t.panelShadow !== "transparent"
                    x: 0; y: 4; width: parent.width; height: parent.height
                    radius: Tokens.stageRadius + 2
                    color: root.t.panelShadow
                    opacity: 0.8
                }
                Rectangle {
                    visible: !root.full && root.t.hardShadow === true
                    x: 3; y: 3; width: parent.width; height: parent.height
                    color: root.t.panelShadow
                }
                Rectangle {
                    id: stage
                    anchors.fill: parent
                    radius: root.full ? 0 : Tokens.stageRadius
                    color: Tokens.stage
                    border.width: root.full ? 0 : 1
                    border.color: Tokens.mono || Tokens.classic ? root.t.panelBorder : Qt.rgba(1, 1, 1, 0.14)
                    clip: true

                    Loader {
                        id: view
                        anchors.fill: parent
                        // Inside the rounded corners
                        anchors.margins: root.full || Tokens.square ? (root.full ? 0 : 1) : 4
                        visible: root.hasFile && !VideoApp.pip
                        sourceComponent: VideoApp.softwareRender ? swView : glView
                    }
                    Component { id: swView; VideoViewSW { player: root.player; active: !VideoApp.pip } }
                    Component { id: glView; VideoViewGL { player: root.player; active: !VideoApp.pip } }

                    // Music: a big note instead of a picture
                    PathIcon {
                        visible: root.player.loaded && !root.player.hasVideo
                        anchors.centerIn: parent; anchors.verticalCenterOffset: -30
                        size: 110; lineWidth: 1.2
                        path: Icons.audio
                        color: Qt.rgba(1, 1, 1, 0.5)
                    }

                    Accessible.role: Accessible.Graphic
                    Accessible.name: root.hasFile ? qsTr("The video. Click to play or pause, double-click for full screen") : qsTr("No video open")
                    MouseArea {
                        anchors.fill: parent
                        hoverEnabled: true
                        acceptedButtons: Qt.LeftButton
                        cursorShape: root.full && !root.controlsVisible ? Qt.BlankCursor : Qt.ArrowCursor
                        onPositionChanged: root.showControls()
                        onClicked: if (root.hasFile) root.player.togglePause()
                        onDoubleClicked: { if (root.hasFile) { root.player.togglePause(); root.toggleFull() } }
                        onWheel: (w) => root.player.setVolume(root.player.volume + (w.angleDelta.y > 0 ? 5 : -5))
                    }

                    EmptyState {
                        anchors.fill: parent
                        visible: !root.hasFile
                        onOpenClicked: openSheet.open()
                        onAddressClicked: address.open()
                    }
                    // Playing in the small window
                    Column {
                        id: pipNote
                        visible: VideoApp.pip && root.hasFile
                        anchors.centerIn: parent
                        spacing: 12
                        PathIcon { id: pipNoteIcon; anchors.horizontalCenter: parent.horizontalCenter; size: 46; lineWidth: 1.5; path: Icons.pip; color: Qt.rgba(1, 1, 1, 0.6) }
                        Text { id: pipNoteText; anchors.horizontalCenter: parent.horizontalCenter; text: qsTr("Playing in the small window, above your other windows"); color: "#FFFFFF"; font.family: root.t.font; font.pixelSize: Theme.fs(14); font.weight: Font.DemiBold }
                        Rectangle {
                            id: backHere
                            anchors.horizontalCenter: parent.horizontalCenter
                            width: backText.implicitWidth + 28; height: 32
                            radius: Tokens.square ? 0 : 8
                            color: "transparent"; border.width: 1; border.color: Qt.rgba(1, 1, 1, 0.4)
                            Text { id: backText; anchors.centerIn: parent; text: qsTr("Bring it back here"); color: "#FFFFFF"; font.family: root.t.font; font.pixelSize: Theme.fs(12.5) }
                            Accessible.role: Accessible.Button; Accessible.name: qsTr("Bring it back here")
                            MouseArea { id: backHereMouse; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: VideoApp.setPip(false) }
                            HoverTip { target: backHere; hovered: backHereMouse.containsMouse; text: qsTr("Bring it back here") + " (P)" }
                        }
                    }
                    // Something went wrong
                    Rectangle {
                        visible: root.player.error !== "" && !root.player.loaded && root.hasFile
                        anchors.centerIn: parent
                        width: Math.min(parent.width - 60, errText.implicitWidth + 40); height: 54
                        radius: Tokens.square ? 0 : 10
                        color: Tokens.cardBg; border.width: 1; border.color: Tokens.cardBorder
                        Text { id: errText; anchors.centerIn: parent; width: parent.width - 30; wrapMode: Text.WordWrap; horizontalAlignment: Text.AlignHCenter; text: root.player.error; color: Tokens.cardInk; font.family: root.t.font; font.pixelSize: Theme.fs(13) }
                    }

                    TopInfo {
                        width: parent.width
                        visible: root.hasFile && root.controlsVisible && !VideoApp.pip
                        player: root.player
                        title: root.showTitle
                        subtitle: root.showLine
                        badges: root.badges
                    }
                    // The frame counter over the picture while stepping
                    Rectangle {
                        visible: root.demoStep === "Loop & frames" || (root.pane === "loop" && root.player.paused && root.hasFile)
                        x: 18; y: 62
                        width: counter.implicitWidth + 18; height: 24
                        radius: Tokens.square ? 0 : 6
                        color: Tokens.badgeBg; border.width: 1; border.color: Tokens.badgeBorder
                        Text {
                            id: counter
                            anchors.centerIn: parent
                            text: "❚❚  " + VideoApp.clockMs(root.player.position) + " · " + qsTr("frame %1").arg(Number(root.player.frameNumber).toLocaleString(Qt.locale(), "f", 0))
                            color: Tokens.badgeInk
                            font.family: "JetBrains Mono"; font.pixelSize: Theme.fs(11)
                        }
                    }

                    NextCard {
                        id: nextCard
                        anchors.right: parent.right; anchors.rightMargin: 16
                        y: 62
                        onCancelled: { seconds = 0 }
                    }
                    ResumeCard {
                        anchors.left: parent.left; anchors.leftMargin: 16
                        anchors.bottom: controlBar.top; anchors.bottomMargin: 12
                        player: root.player
                    }
                    Toast {
                        id: toast
                        property string lastPath: ""
                        anchors.horizontalCenter: parent.horizontalCenter
                        anchors.bottom: controlBar.top; anchors.bottomMargin: 12
                        onActionClicked: VideoApp.showInFiles(lastPath)
                    }

                    ControlBar {
                        id: controlBar
                        readonly property bool hovered: barHover.hovered
                        HoverHandler { id: barHover }
                        x: 14; width: parent.width - 28
                        y: parent.height - height - 14
                        visible: root.hasFile && root.controlsVisible && !VideoApp.pip
                        player: root.player
                        pane: root.pane
                        fullScreen: root.full
                        demoHover: root.demoStep === "Playing" ? 0.335 : -1
                        onPaneClicked: (name) => root.togglePane(name)
                        onFullClicked: root.toggleFull()
                        onPipClicked: VideoApp.setPip(!VideoApp.pip)
                        onMoreClicked: (from) => root.openMore(from)
                        onSpeedClicked: (from) => root.openSpeed(from)
                    }

                    DropArea {
                        anchors.fill: parent
                        onDropped: (drop) => { if (drop.hasUrls) VideoApp.open(drop.urls[0].toString()) }
                    }
                }
            }

            // The side panel
            Panel {
                id: side
                kind: "side"
                visible: panels.sideShown
                anchors.right: parent.right
                anchors.rightMargin: root.full ? 14 : 0
                y: root.full ? 14 : 0
                width: 300
                height: root.full ? parent.height - 28 - controlBar.height - 14 : parent.height
                Loader {
                    anchors.fill: parent
                    sourceComponent: ({ subtitles: subtitlesPane, sound: soundPane, next: nextPane, loop: loopPane, picture: picturePane })[root.pane] || null
                }
            }
            Component { id: subtitlesPane; SubtitlesPanel { player: root.player; onCloseClicked: root.pane = ""; onAddFile: subFiles.open() } }
            Component { id: soundPane; SoundPanel { player: root.player; onCloseClicked: root.pane = ""; onDeviceMenu: (from) => root.openDevices(from) } }
            Component { id: nextPane; UpNextPanel { player: root.player; onCloseClicked: root.pane = "" } }
            Component {
                id: loopPane
                LoopPanel {
                    player: root.player
                    onCloseClicked: root.pane = ""
                    onSaved: (path) => { if (path !== "") { toast.show(qsTr("Saved in Pictures › Video frames"), qsTr("Show")); toast.lastPath = path } }
                }
            }
            Component { id: picturePane; PicturePanel { player: root.player; onCloseClicked: root.pane = "" } }
        }

        AboutSheet { id: about; anchors.fill: parent; visible: root.demoStep === "What plays"; onClosed: visible = false }
        AddressSheet {
            id: address; anchors.fill: parent; visible: false
            onClosed: visible = false
            onPlay: (a) => { if (VideoApp.openAddress(a)) visible = false }
        }
        OpenSheet {
            id: openSheet; anchors.fill: parent; visible: false
            onClosed: visible = false
            onChosen: (path) => { visible = false; VideoApp.open(path) }
        }
        SubtitleFileSheet {
            id: subFiles; anchors.fill: parent; visible: false
            onClosed: visible = false
            onChosen: (path) => { visible = false; root.player.addSubtitleFile(path) }
        }
        ContextMenu {
            id: moreMenu
            anchors.fill: parent
            onChosen: (id) => root.run(id)
        }
    }

    PipWindow {
        id: pipWindow
        player: root.player
        commands: commands
        demoMode: root.demoMode
        visible: VideoApp.pip
    }
}
