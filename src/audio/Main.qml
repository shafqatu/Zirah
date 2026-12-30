import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Audio
import "AudioIcons.js" as Icons

// Zirah Audio, as the AudioPlayer board draws it: the window is the theme's
// backdrop (the USB Maker frame) with floating panels on it. The library has
// a sidebar (search, its lists, playlists) and a content panel (albums, an
// album, songs, artists…) with the playing bar floating at its foot; Now
// playing is a black stage with the cover and the words; Up next and Sound
// open as a panel on the right. Closing the window keeps the music playing.
Window {
    id: root
    objectName: "main"
    readonly property var demo: AudioApp.demo
    readonly property bool demoMode: demo.step !== undefined
    readonly property string demoStep: demoMode ? demo.step : ""
    width: demoMode ? 1068 : 1100
    height: demoMode ? 742 : 720
    // Wider while Up next or Sound is open beside the library or the stage: the
    // pane's 300 and the play bar's song, buttons and tools need the room
    minimumWidth: paneShown ? 950 : 640; minimumHeight: 440
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: view === "about" ? qsTr("What Zirah Audio plays")
         : view === "now" && AudioApp.title !== "" ? qsTr("%1 — Zirah Audio").arg(AudioApp.title) : qsTr("Zirah Audio")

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
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius

    // ---- where we are ----------------------------------------------------------------------------
    // view: albums, album, songs, artists, artist, recent, loved, recordings, playlist, search, now, about
    property string view: ({ "Album": "album", "Queue": "album", "Tags": "album", "Now playing": "now", "Sound": "now", "What plays": "about" })[demoStep] || "albums"
    property string pane: ({ "Queue": "queue", "Sound": "sound" })[demoStep] || ""
    property real albumId: demoMode ? (AudioApp.nowPlaying.albumId || 0) : 0
    property real artistId: 0
    property string artistName: ""
    property string playlist: ""
    property string playlistName: ""
    property string search: ""
    property string lastLibraryView: "albums"
    readonly property bool sidebarShown: view !== "now" && view !== "about"
    readonly property bool paneShown: pane !== "" && view !== "about"

    function go(v) {
        if (v !== "now" && v !== "about" && v !== "search") lastLibraryView = v
        view = v
    }
    function openAlbum(id) { albumId = id; go("album") }
    function openArtist(id, name) { artistId = id; artistName = name; go("artist") }
    function openPlaylist(path, name) { playlist = path; playlistName = name; go("playlist") }
    function togglePane(name) { pane = pane === name ? "" : name }
    function goBack() {
        if (menu.visible) { menu.close(); return }
        if (tags.visible) { tags.visible = false; return }
        if (ask.visible) { ask.visible = false; return }
        if (pane !== "") { pane = ""; return }
        if (view === "now" || view === "about" || view === "search" || view === "album" || view === "artist") { go(lastLibraryView === "album" ? "albums" : lastLibraryView); return }
    }

    onClosing: (close) => {
        // The music goes on with the window closed; with nothing playing, closing ends the app
        if (!root.demoMode && !AudioApp.playing) AudioApp.quit()
    }
    Connections {
        target: AudioApp
        function onRaiseRequested() { root.show(); root.raise(); root.requestActivate() }
        function onToast(title, text) { toast.show(title) }
    }

    // ---- menus ----------------------------------------------------------------------------------
    property var menuPaths: []
    property int menuIndex: -1
    property string menuKind: ""            // song, album, playlist, queue, output, more, addto
    property real menuAlbum: 0
    property string menuPlaylist: ""
    property string menuPlaylistName: ""

    function openMenuAt(from, x, y, width, entries) {
        const p = from.mapToItem(frame, x, y)
        menu.menuWidth = width
        menu.openAt(p.x, p.y, entries)
    }
    function songMenu(paths, index, from, x, y, inPlaylist) {
        menuKind = "song"; menuPaths = paths; menuIndex = index
        const path = paths[index]
        openMenuAt(from, x, y, 230, [
            { id: "play", label: qsTr("Play") },
            { id: "next", label: qsTr("Play next") },
            { id: "queue", label: qsTr("Add to queue") },
            { id: "addto", label: qsTr("Add to playlist…") },
            { separator: true },
            { id: "love", label: AudioApp.isLoved(path) ? qsTr("Don't love") : qsTr("Love") },
            { id: "tags", label: qsTr("Edit tags…") },
            { id: "show", label: qsTr("Show in Files") },
            { id: "plremove", label: qsTr("Remove from this playlist"), enabled: inPlaylist === true }
        ].filter((e) => e.id !== "plremove" || inPlaylist === true))
    }
    function albumMenu(id, from, x, y) {
        menuKind = "album"; menuAlbum = id; menuPaths = AudioApp.library.albumPaths(id); menuIndex = 0
        openMenuAt(from, x, y, 230, [
            { id: "play", label: qsTr("Play") },
            { id: "shuffle", label: qsTr("Shuffle") },
            { id: "nextAll", label: qsTr("Play next") },
            { id: "queueAll", label: qsTr("Add to queue") },
            { id: "addto", label: qsTr("Add to playlist…") },
            { separator: true },
            { id: "tags", label: qsTr("Edit tags…") },
            { id: "loudness", label: qsTr("Even out loudness…") },
            { id: "show", label: qsTr("Show in Files") }
        ])
    }
    function queueMenu(index, from, x, y) {
        menuKind = "queue"; menuIndex = index; menuPaths = [AudioApp.queue.get(index).path]
        openMenuAt(from, x, y, 220, [
            { id: "qplay", label: qsTr("Play now") },
            { id: "qremove", label: qsTr("Take out of the queue") },
            { id: "addto", label: qsTr("Add to playlist…") },
            { separator: true },
            { id: "qclear", label: qsTr("Clear the queue") }
        ])
    }
    function playlistMenu(path, name, from) {
        menuKind = "playlist"; menuPlaylist = path; menuPlaylistName = name
        openMenuAt(from, 20, from.height, 200, [
            { id: "plplay", label: qsTr("Play") },
            { id: "plrename", label: qsTr("Rename…") },
            { id: "pldelete", label: qsTr("Delete…"), danger: true }
        ])
    }
    function addToMenu(from) {
        const lists = AudioApp.library.playlists.map((p) => ({ id: "pl:" + p.playlist, label: p.name }))
        menuKind = "addto"
        openMenuAt(from || frame, from ? 0 : frame.width / 2 - 110, from ? 0 : frame.height / 2 - 100, 220,
                   [{ id: "newpl", label: qsTr("New playlist…") }].concat(lists.length ? [{ separator: true }] : [], lists))
    }
    function outputMenu(from) {
        menuKind = "output"
        const devices = AudioApp.player.devices.map((d) => ({ id: "dev:" + d.name, label: d.name === "auto" ? qsTr("Same as the computer") : d.description,
                                                              checked: !AudioApp.casting && AudioApp.player.device === d.name }))
        const casts = AudioApp.cast.devices.map((d) => ({ id: "cast:" + d.id, label: qsTr("%1 (Cast)").arg(d.name), checked: AudioApp.cast.deviceId === d.id }))
        AudioApp.cast.look(true)
        const p = from.mapToItem(frame, 0, 0)
        menu.menuWidth = 260
        const list = devices.concat(casts.length ? [{ separator: true }] : [], casts, [{ separator: true }, { id: "sound", label: qsTr("Sound…") }])
        menu.openAt(Math.max(8, p.x - 200), p.y - 12 - list.length * 30, list)
    }
    function moreMenu(from) {
        const all = commands.collect(true).entries
        const ids = ["song.love", "song.addto", "song.tags", "song.show", "song.addlib", "-", "about", "quit"]
        const list = ids.map((id) => id === "-" ? { separator: true } : all.find((e) => e && e.id === id)).filter((e) => !!e)
        const p = from.mapToItem(frame, 0, 0)
        menu.menuWidth = 260
        menu.openAt(Math.max(8, p.x - 220), p.y - 12 - list.length * 30, list)
    }

    // ---- commands: one list (CommandList.qml) for the menu button, F10, the top bar and the check ----
    // "This Song" is the one playing; "This Album" the one open; "This Playlist" the one open.
    // (The right-click menus act on the row clicked: their ids are the short ones below.)
    readonly property var now: AudioApp.nowPlaying
    readonly property bool songViews: ["songs", "recent", "loved", "recordings"].indexOf(view) >= 0
    CommandList {
        id: commands
        window: root
        appName: qsTr("Audio")
        helpAbout: "app:org.zirah.Audio"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"),
                { id: "song", title: qsTr("Song"), icon: Icons.note },
                { id: "album", title: qsTr("Album"), icon: Icons.disc },
                { id: "controls", title: qsTr("Controls"), icon: Icons.play, upright: true },
                { id: "sound", title: qsTr("Sound"), icon: Icons.volume }]
        entries: () => {
            const q = AudioApp.queue
            const pl = AudioApp.player
            const now = root.now
            const song = !!now.path
            const nothing = qsTr("Nothing playing")
            const album = root.view === "album" && root.albumId > 0
            const noAlbum = qsTr("Open an album first")
            const list = root.view === "playlist" && root.playlist !== ""
            const noList = qsTr("Open a playlist first")
            const queued = q.count > 0
            const noQueue = qsTr("Nothing to play")
            const rows = []
            for (let i = 0; i < Math.min(q.count, 50); ++i) {
                const r = q.get(i)
                rows.push({ title: r.title || "", artist: r.artist || "", current: r.current === true })
            }
            const listPaths = list ? AudioApp.library.playlistPaths(root.playlist).slice(0, 50) : []
            const sleep = AudioApp.sleep
            const sleepOn = (id) => sleep.active && (sleep.mode === id || (sleep.mode === "minutes" && Math.round(sleep.minutes) === Number(id)))
            const albumSort = AudioApp.settings.albumSort || "name"
            const songSort = root.songViews ? (AudioApp.settings["sort_" + root.view] || "") : ""
            const presets = pl.eqPresets || []
            const goTo = (v, label, words) => ({ id: "go:" + v, menu: "view", label: label, checked: root.view === v, words: words })
            return [
                commands.std("open"),
                { separator: true, menu: "file" },
                { id: "newPlaylist", menu: "file", label: qsTr("New Playlist…"), words: qsTr("make list") },
                { separator: true, menu: "file" },
                { id: "playlist.play", menu: "file", label: qsTr("Play This Playlist"), enabled: list, reason: noList },
                { id: "playlist.rename", menu: "file", label: qsTr("Rename This Playlist…"), enabled: list, reason: noList, words: qsTr("name") },
                { id: "playlist.delete", menu: "file", label: qsTr("Delete This Playlist…"), enabled: list, reason: noList, words: qsTr("remove bin trash") },
                { separator: true, menu: "file" },
                { id: "quit", menu: "file", label: qsTr("Quit Zirah Audio"), shortcut: "Ctrl+Q", words: qsTr("exit stop the music close") },

                commands.std("find", { label: qsTr("Search Music"), words: qsTr("find song album artist") }),
                { id: "removeFromPlaylist", menu: "edit", label: qsTr("Remove from This Playlist"), enabled: listPaths.length > 0,
                  reason: list ? qsTr("This playlist is empty") : noList, words: qsTr("take out delete song"),
                  submenu: listPaths.map((p, i) => ({ id: "plremove:" + i, label: AudioApp.songInfo(p).title || p.split("/").pop() })) },

                goTo("albums", qsTr("Albums"), qsTr("library")),
                goTo("songs", qsTr("Songs"), qsTr("library tracks")),
                goTo("artists", qsTr("Artists"), qsTr("library bands singers")),
                goTo("recent", qsTr("Recently Added"), qsTr("new library")),
                goTo("loved", qsTr("Loved"), qsTr("favourites hearts")),
                goTo("recordings", qsTr("Recordings"), qsTr("recorder voice")),
                { separator: true, menu: "view" },
                { id: "nowPlaying", menu: "view", label: qsTr("Now Playing"), shortcut: "L", checked: root.view === "now", words: qsTr("words lyrics cover stage") },
                { id: "queuePane", menu: "view", label: qsTr("Up Next"), checked: root.pane === "queue", enabled: queued || root.pane === "queue",
                  reason: qsTr("Nothing queued"), words: qsTr("queue") },
                { id: "soundPane", menu: "view", label: qsTr("Sound Panel"), checked: root.pane === "sound", enabled: queued || root.pane === "sound",
                  reason: qsTr("Nothing queued"), words: qsTr("equalizer sleep timer speed output") },
                { id: "mini", menu: "view", label: qsTr("Mini Player"), checked: mini.visible, enabled: queued || mini.visible,
                  reason: qsTr("Nothing queued"), words: qsTr("small window on top") },
                { separator: true, menu: "view" },
                { id: "albumSort", menu: "view", label: qsTr("Sort Albums"), enabled: root.view === "albums", reason: qsTr("Only in Albums"), words: qsTr("order"),
                  submenu: [{ id: "name", label: qsTr("By Name") }, { id: "artist", label: qsTr("By Artist") }, { id: "year", label: qsTr("By Year") },
                            { id: "added", label: qsTr("Recently Added") }, { id: "plays", label: qsTr("Most Played") }]
                           .map((o) => ({ id: "albumSort:" + o.id, label: o.label, checked: albumSort === o.id })) },
                { id: "songSort", menu: "view", label: qsTr("Sort Songs"), enabled: root.songViews, reason: qsTr("Only in a list of songs"), words: qsTr("order"),
                  submenu: [{ id: "listed", s: "", label: qsTr("As Listed") }, { id: "name", s: "name", label: qsTr("By Name") },
                            { id: "artist", s: "artist", label: qsTr("By Artist") }, { id: "album", s: "album", label: qsTr("By Album") },
                            { id: "year", s: "year", label: qsTr("By Year") }, { id: "added", s: "added", label: qsTr("By Date Added") },
                            { id: "plays", s: "plays", label: qsTr("By Plays") }, { id: "length", s: "length", label: qsTr("By Length") }]
                           .map((o) => ({ id: "songSort:" + o.id, label: o.label, checked: songSort === o.s }))
                           .concat([{ separator: true },
                                    { id: "songSort:reverse", label: qsTr("Reverse Order"), checked: AudioApp.settings["desc_" + root.view] === true,
                                      enabled: songSort !== "" }]) },
                { separator: true, menu: "view" },
                { id: "back", menu: "view", label: qsTr("Back"), shortcut: "Esc",
                  enabled: root.pane !== "" || ["now", "about", "search", "album", "artist"].indexOf(root.view) >= 0,
                  reason: qsTr("Nothing to go back from") },

                { id: "song.love", menu: "song", label: song && AudioApp.isLoved(now.path) ? qsTr("Don’t Love") : qsTr("Love"),
                  enabled: now.inLibrary === true, reason: song ? qsTr("Only for songs in the library") : nothing, words: qsTr("heart favourite") },
                { id: "song.addto", menu: "song", label: qsTr("Add to a Playlist…"), enabled: song, reason: nothing },
                { id: "song.tags", menu: "song", label: qsTr("Edit Tags…"), enabled: song, reason: nothing, words: qsTr("title artist cover") },
                { id: "song.show", menu: "song", label: qsTr("Show in Files"), enabled: song, reason: nothing, words: qsTr("folder") },
                { id: "song.addlib", menu: "song", label: qsTr("Add to Library"), enabled: now.canAddToLibrary === true,
                  reason: song ? qsTr("Only for a song played from outside the library") : nothing },

                { id: "album.play", menu: "album", label: qsTr("Play This Album"), enabled: album, reason: noAlbum },
                { id: "album.shuffle", menu: "album", label: qsTr("Shuffle This Album"), enabled: album, reason: noAlbum },
                { id: "album.nextAll", menu: "album", label: qsTr("Play This Album Next"), enabled: album, reason: noAlbum, words: qsTr("queue") },
                { id: "album.queueAll", menu: "album", label: qsTr("Add This Album to the Queue"), enabled: album, reason: noAlbum },
                { id: "album.addto", menu: "album", label: qsTr("Add This Album to a Playlist…"), enabled: album, reason: noAlbum },
                { separator: true, menu: "album" },
                { id: "album.tags", menu: "album", label: qsTr("Edit This Album’s Tags…"), enabled: album, reason: noAlbum, words: qsTr("title artist cover") },
                { id: "album.loudness", menu: "album", label: qsTr("Even Out Loudness…"), enabled: album, reason: noAlbum, words: qsTr("replaygain volume measure") },
                { id: "album.show", menu: "album", label: qsTr("Show This Album in Files"), enabled: album, reason: noAlbum, words: qsTr("folder") },

                { id: "playPause", menu: "controls", label: AudioApp.playing ? qsTr("Pause") : qsTr("Play"), shortcut: "Space", enabled: queued, reason: noQueue,
                  words: qsTr("start stop resume") },
                { id: "previousTrack", menu: "controls", label: qsTr("Previous Song"), shortcut: "Ctrl+Left", enabled: queued, reason: noQueue, words: qsTr("back track") },
                { id: "nextTrack", menu: "controls", label: qsTr("Next Song"), shortcut: "Ctrl+Right", enabled: q.canGoNext, reason: queued ? qsTr("Nothing comes next") : noQueue,
                  words: qsTr("skip track") },
                { id: "seekBack5", menu: "controls", label: qsTr("Back 5 Seconds"), shortcut: "Left", enabled: queued, reason: noQueue, words: qsTr("rewind") },
                { id: "seekForward5", menu: "controls", label: qsTr("On 5 Seconds"), shortcut: "Right", enabled: queued, reason: noQueue, words: qsTr("forward skip") },
                { separator: true, menu: "controls" },
                { id: "shuffleQueue", menu: "controls", label: qsTr("Shuffle"), checked: q.shuffle, enabled: queued, reason: noQueue, words: qsTr("random order") },
                { id: "repeat", menu: "controls", label: qsTr("Repeat"), enabled: queued, reason: noQueue, words: qsTr("loop again"),
                  submenu: [{ id: "repeat:off", label: qsTr("Repeat Off"), checked: q.repeat === "off" },
                            { id: "repeat:all", label: qsTr("Repeat All"), checked: q.repeat === "all" },
                            { id: "repeat:one", label: qsTr("Repeat This Song"), checked: q.repeat === "one" }] },
                { separator: true, menu: "controls" },
                { id: "queuePlay", menu: "controls", label: qsTr("Play from the Queue"), enabled: queued, reason: qsTr("Nothing queued"), words: qsTr("up next play now"),
                  submenu: rows.map((r, i) => ({ id: "qplay:" + i, label: r.artist ? qsTr("%1 — %2").arg(r.title).arg(r.artist) : r.title, checked: r.current })) },
                { id: "queueRemove", menu: "controls", label: qsTr("Take Out of the Queue"), enabled: queued, reason: qsTr("Nothing queued"), words: qsTr("up next remove"),
                  submenu: rows.map((r, i) => ({ id: "qremove:" + i, label: r.artist ? qsTr("%1 — %2").arg(r.title).arg(r.artist) : r.title })) },
                { id: "qclear", menu: "controls", label: qsTr("Clear the Queue"), enabled: queued, reason: qsTr("Nothing queued"), words: qsTr("up next empty") },
                { separator: true, menu: "controls" },
                { id: "slower", menu: "controls", label: qsTr("Slower"), shortcut: "[", enabled: queued, reason: noQueue, words: qsTr("speed") },
                { id: "faster", menu: "controls", label: qsTr("Faster"), shortcut: "]", enabled: queued, reason: noQueue, words: qsTr("speed") },
                { id: "normalSpeed", menu: "controls", label: qsTr("Normal Speed"), shortcut: "Backspace", enabled: queued, reason: noQueue, words: qsTr("speed 1×") },
                { id: "sleep", menu: "controls", label: qsTr("Sleep Timer"), checked: sleep.active, words: qsTr("stop fade out night"),
                  submenu: [{ id: "15", label: qsTr("15 min") }, { id: "30", label: qsTr("30 min") }, { id: "60", label: qsTr("1 hour") },
                            { id: "song", label: qsTr("End of Song") }, { id: "album", label: qsTr("End of Album") }]
                           .map((o) => ({ id: "sleep:" + o.id, label: o.label, checked: sleepOn(o.id) }))
                           .concat([{ id: "sleep:off", label: qsTr("Off"), checked: !sleep.active }]) },

                { id: "mute", menu: "sound", label: qsTr("Mute"), shortcut: "M", checked: pl.muted === true, words: qsTr("sound off silence") },
                { id: "volumeUp", menu: "sound", label: qsTr("Volume Up"), shortcut: "Up", words: qsTr("louder") },
                { id: "volumeDown", menu: "sound", label: qsTr("Volume Down"), shortcut: "Down", words: qsTr("quieter softer") },
                { separator: true, menu: "sound" },
                { id: "output", menu: "sound", label: qsTr("Plays On"), words: qsTr("speakers headphones output cast tv bluetooth"),
                  submenu: pl.devices.map((d, i) => ({ id: "out:" + i, label: d.name === "auto" ? qsTr("Same as the computer") : d.description,
                                                       checked: !AudioApp.casting && pl.device === d.name }))
                           .concat(AudioApp.cast.devices.length ? [{ separator: true }] : [],
                                   AudioApp.cast.devices.map((d, i) => ({ id: "castTo:" + i, label: qsTr("%1 (Cast)").arg(d.name),
                                                                          checked: AudioApp.cast.deviceId === d.id }))) },
                { id: "equalizer", menu: "sound", label: qsTr("Equalizer"), checked: pl.eqEnabled === true, words: qsTr("bass treble eq") },
                { id: "eqPreset", menu: "sound", label: qsTr("Equalizer Setting"), enabled: presets.length > 0, reason: qsTr("No equalizer settings"),
                  words: qsTr("bass treble eq preset"),
                  submenu: presets.map((n, i) => ({ id: "eq:" + i, label: n === "Custom" ? qsTr("Mine") : qsTranslate("Audio", n),
                                                    checked: pl.eqEnabled && pl.eqPreset === n })) },

                { id: "about", menu: "help", label: qsTr("What Plays, and What Doesn’t"), words: qsTr("formats codecs") }]
        }
        onTriggered: (id) => root.run(id)
    }
    function tipOf(id) { return commands.tipOf(id) }
    function run(id) {
        // The list's commands: what they act on, then the same steps as the right-click menus
        const dot = id.indexOf(".")
        const what = dot > 0 ? id.slice(0, dot) : ""
        if (what === "song") {
            menuKind = "more"; menuPaths = now.path ? [now.path] : []; menuIndex = 0
            if (menuPaths.length === 0) return
            id = id.slice(5)
        } else if (what === "album") {
            menuKind = "album"; menuAlbum = albumId; menuPaths = AudioApp.library.albumPaths(albumId); menuIndex = 0
            id = id.slice(6)
        } else if (what === "playlist") {
            menuKind = "playlist"; menuPlaylist = playlist; menuPlaylistName = playlistName
            id = ({ play: "plplay", rename: "plrename", "delete": "pldelete" })[id.slice(9)] || ""
        }
        const colon = id.indexOf(":")
        const head = colon > 0 ? id.slice(0, colon) : id
        const arg = colon > 0 ? id.slice(colon + 1) : ""
        const n = Number(arg)
        switch (head) {
        case "newPlaylist": addingPaths = []; run("newpl"); return
        case "go": sidebar.searchText = ""; go(arg); return
        case "nowPlaying": go(view === "now" ? lastLibraryView : "now"); return
        case "queuePane": togglePane("queue"); return
        case "soundPane": togglePane("sound"); return
        case "mini": mini.toggle(); return
        case "albumSort": AudioApp.set("albumSort", arg); return
        case "songSort":
            if (!songViews) return
            if (arg === "reverse") AudioApp.set("desc_" + view, AudioApp.settings["desc_" + view] !== true)
            else { AudioApp.set("sort_" + view, arg === "listed" ? "" : arg); AudioApp.set("desc_" + view, false) }
            return
        case "back": goBack(); return
        case "find": if (!sidebarShown) go(lastLibraryView); sidebar.focusSearch(); return
        case "open": AudioApp.chooseFiles(); return
        case "plremove": case "qplay": case "qremove": if (arg !== "") menuIndex = n; break
        case "playPause": AudioApp.togglePause(); return
        case "previousTrack": AudioApp.previous(); return
        case "nextTrack": AudioApp.next(); return
        case "seekBack5": AudioApp.seekBy(-5); return
        case "seekForward5": AudioApp.seekBy(5); return
        case "shuffleQueue": AudioApp.queue.shuffle = !AudioApp.queue.shuffle; return
        case "repeat": if (arg !== "") AudioApp.queue.repeat = arg; return
        case "slower": AudioApp.player.setSpeed(AudioApp.player.speed - 0.25); return
        case "faster": AudioApp.player.setSpeed(AudioApp.player.speed + 0.25); return
        case "normalSpeed": AudioApp.player.setSpeed(1); return
        case "sleep":
            if (arg === "off") AudioApp.sleep.cancel()
            else if (arg === "song") AudioApp.sleep.endOfSong()
            else if (arg === "album") AudioApp.sleep.endOfAlbum()
            else if (arg !== "") AudioApp.sleep.startMinutes(n)
            return
        case "mute": AudioApp.player.toggleMute(); return
        case "volumeUp": AudioApp.player.setVolume(AudioApp.player.volume + 5); return
        case "volumeDown": AudioApp.player.setVolume(AudioApp.player.volume - 5); return
        case "out": { const d = AudioApp.player.devices[n]; if (d) run("dev:" + d.name); return }
        case "castTo": { const d = AudioApp.cast.devices[n]; if (d) run("cast:" + d.id); return }
        case "equalizer": AudioApp.player.setEqEnabled(!AudioApp.player.eqEnabled); return
        case "eq": { const name = (AudioApp.player.eqPresets || [])[n]; if (name) { AudioApp.player.setEqEnabled(true); AudioApp.player.setEqPreset(name) } return }
        }
        if (head === "plremove" || head === "qplay" || head === "qremove") id = head
        const paths = menuPaths
        if (id.startsWith("pl:")) {
            const target = id.slice(3)
            if (AudioApp.library.addToPlaylist(target, menuKind === "addto" && addingPaths.length ? addingPaths : paths))
                toast.show(qsTr("Added to %1").arg(AudioApp.library.playlists.find((p) => p.playlist === target)?.name ?? ""))
            return
        }
        if (id.startsWith("dev:")) { if (AudioApp.casting) AudioApp.cast.stop(); AudioApp.player.setDevice(id.slice(4)); return }
        if (id.startsWith("cast:")) { AudioApp.cast.castTo(id.slice(5), false); return }
        switch (id) {
        case "play": if (menuKind === "album") AudioApp.playAlbum(menuAlbum, 0, false); else AudioApp.play(paths, menuIndex, ""); break
        case "shuffle": AudioApp.playAlbum(menuAlbum, 0, true); break
        case "next": AudioApp.playNext([paths[menuIndex]]); toast.show(qsTr("Plays next")); break
        case "queue": AudioApp.addToQueue([paths[menuIndex]]); toast.show(qsTr("Added to the queue")); break
        case "nextAll": AudioApp.playNext(paths); toast.show(qsTr("Plays next")); break
        case "queueAll": AudioApp.addToQueue(paths); toast.show(qsTr("Added to the queue")); break
        case "addto":
            addingPaths = menuKind === "album" ? paths : [paths[menuIndex]]
            Qt.callLater(() => addToMenu(null))
            break
        case "newpl":
            ask.open(qsTr("New playlist"), addingPaths.length ? (addingPaths.length === 1 ? qsTr("With 1 song") : qsTr("With %1 songs").arg(addingPaths.length)) : "", qsTr("Make it"), "", true, false,
                     (name) => { const made = AudioApp.library.createPlaylist(name, addingPaths); addingPaths = []; if (made !== "") openPlaylist(made, name) })
            break
        case "love": AudioApp.toggleLoved(paths[menuIndex]); break
        case "tags": tags.open(menuKind === "album" ? paths : [paths[menuIndex]], "all"); break
        case "loudness": tags.open(paths, "loudness"); break
        case "show": AudioApp.showInFiles(paths[menuIndex]); break
        case "addlib": AudioApp.addToLibrary(paths[0]); break
        case "plremove": AudioApp.library.removeFromPlaylist(playlist, menuIndex); break
        case "qplay": AudioApp.queue.playIndex(menuIndex); break
        case "qremove": AudioApp.queue.remove(menuIndex); break
        case "qclear": AudioApp.queue.clear(); break
        case "plplay": AudioApp.playPlaylist(menuPlaylist, 0, false); break
        case "plrename":
            ask.open(qsTr("Rename playlist"), "", qsTr("Rename"), menuPlaylistName, true, false, (name) => {
                const renamed = AudioApp.library.renamePlaylist(menuPlaylist, name)
                if (renamed !== "" && playlist === menuPlaylist) openPlaylist(renamed, name)
            })
            break
        case "pldelete":
            ask.open(qsTr("Delete “%1”?").arg(menuPlaylistName), qsTr("The playlist goes to the bin; its songs stay in your library."), qsTr("Delete"), "", false, true, () => {
                if (AudioApp.library.deletePlaylist(menuPlaylist) && playlist === menuPlaylist) go("albums")
            })
            break
        case "sound": pane = "sound"; break
        case "about": go("about"); break
        case "quit": AudioApp.quit(); break
        }
    }
    property var addingPaths: []

    // ---- keys -----------------------------------------------------------------------------------
    readonly property bool typing: activeFocusItem !== null && activeFocusItem.hasOwnProperty("cursorPosition")
    component Key: Shortcut { enabled: !root.typing && !tags.visible && !ask.visible }
    Key { sequence: "Space"; onActivated: root.run("playPause") }
    Key { sequence: "Left"; onActivated: root.run("seekBack5") }
    Key { sequence: "Right"; onActivated: root.run("seekForward5") }
    Key { sequence: "Ctrl+Left"; onActivated: root.run("previousTrack") }
    Key { sequence: "Ctrl+Right"; onActivated: root.run("nextTrack") }
    Key { sequence: "Up"; onActivated: root.run("volumeUp") }
    Key { sequence: "Down"; onActivated: root.run("volumeDown") }
    Key { sequence: "M"; onActivated: root.run("mute") }
    Key { sequence: "L"; onActivated: root.run("nowPlaying") }
    Key { sequence: "["; onActivated: root.run("slower") }
    Key { sequence: "]"; onActivated: root.run("faster") }
    Key { sequence: "Backspace"; onActivated: root.run("normalSpeed") }
    Shortcut { sequence: "Ctrl+F"; onActivated: root.run("find") }
    Key { sequence: StandardKey.Open; onActivated: commands.run("open") }
    Shortcut { sequence: "Ctrl+Q"; onActivated: root.run("quit") }
    Shortcut { sequence: "Escape"; onActivated: root.goBack() }

    // ---- the window -----------------------------------------------------------------------------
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

            Panel {
                id: sidebarPanel
                kind: "side"
                visible: root.sidebarShown
                width: 208; height: parent.height
                Sidebar {
                    id: sidebar
                    anchors.fill: parent
                    view: root.view
                    playlist: root.playlist
                    onChosen: (v) => { searchText = ""; root.go(v) }
                    onPlaylistChosen: (p) => {
                        searchText = ""
                        root.openPlaylist(p, (AudioApp.library.playlists.find((x) => x.playlist === p) || {}).name || "")
                    }
                    onPlaylistMenu: (p, name, from) => root.playlistMenu(p, name, from)
                    onNewPlaylist: root.run("newPlaylist")
                    onSearched: (text) => {
                        root.search = text
                        if (text.trim() !== "") root.view = "search"
                        else root.go(root.lastLibraryView)
                    }
                }
            }

            Item {
                id: mainArea
                x: root.sidebarShown ? sidebarPanel.width + frame.gap : 0
                width: parent.width - x - (root.paneShown ? sidePane.width + frame.gap : 0)
                height: parent.height

                // The library's views
                Panel {
                    anchors.fill: parent
                    visible: root.view !== "now"
                    Loader {
                        anchors.fill: parent
                        sourceComponent: ({ albums: albumsView, album: albumView, artist: albumsView, artists: artistsView, songs: songsView,
                                            recent: songsView, loved: songsView, recordings: songsView, playlist: songsView, search: searchView,
                                            about: aboutView })[root.view] || albumsView
                    }
                }

                // Now playing: the black stage
                Item {
                    anchors.fill: parent
                    visible: root.view === "now"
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
                        id: stage
                        anchors.fill: parent
                        radius: Tokens.stageRadius
                        color: Tokens.stage
                        border.width: 1
                        border.color: Tokens.mono || Tokens.classic ? root.t.panelBorder : Qt.rgba(1, 1, 1, 0.14)
                        clip: true
                        NowPlaying {
                            anchors.fill: parent
                            anchors.margins: Tokens.square ? 1 : 2
                            compact: root.paneShown
                        }
                        PlayBar {
                            stage: true
                            x: 14; width: parent.width - 28
                            y: parent.height - height - 14
                            pane: root.pane
                            lyricsOn: true
                            onPaneClicked: (name) => root.togglePane(name)
                            onLyricsClicked: root.go(root.lastLibraryView)
                            onOutputClicked: (from) => root.outputMenu(from)
                            onMiniClicked: mini.toggle()
                            onMoreClicked: (from) => root.moreMenu(from)
                        }
                    }
                }

                // The playing bar, floating over the library
                PlayBar {
                    visible: root.view !== "now" && root.view !== "about" && AudioApp.queue.count > 0
                    x: 12; width: parent.width - 24
                    y: parent.height - height - 12
                    pane: root.pane
                    onPaneClicked: (name) => root.togglePane(name)
                    onLyricsClicked: root.go("now")
                    onSongClicked: root.go("now")
                    onOutputClicked: (from) => root.outputMenu(from)
                    onMiniClicked: mini.toggle()
                }
            }

            Panel {
                id: sidePane
                kind: "side"
                visible: root.paneShown
                anchors.right: parent.right
                width: 300; height: parent.height
                Loader {
                    anchors.fill: parent
                    sourceComponent: root.pane === "queue" ? queuePane : root.pane === "sound" ? soundPane : null
                }
            }
        }

        ContextMenu {
            id: menu
            onChosen: (id) => root.run(id)
        }
        TagsSheet { id: tags; demoSummary: root.demoStep === "Tags" ? "album −6.2 dB, songs −4.9 to −7.8 dB" : "" }
        AskSheet { id: ask }
        Rectangle {
            id: toast
            property string text: ""
            function show(message) { text = message; toastTimer.restart() }
            visible: toastTimer.running && text !== ""
            anchors.horizontalCenter: panels.horizontalCenter
            y: parent.height - 120
            width: Math.min(460, toastText.implicitWidth + 28); height: 34
            radius: Tokens.square ? 0 : 17
            color: Tokens.cardBg
            border.width: 1; border.color: Tokens.cardBorder
            Timer { id: toastTimer; interval: 3500 }
            Text { id: toastText; anchors.centerIn: parent; text: toast.text; color: Tokens.cardInk; font.family: root.t.font; font.pixelSize: Theme.fs(12.5) }
        }
        DropArea {
            anchors.fill: parent
            onDropped: (drop) => { if (drop.hasUrls) AudioApp.openFiles(drop.urls.map((u) => u.toString())) }
        }
    }

    // ---- the views ------------------------------------------------------------------------------
    Component {
        id: albumsView
        AlbumGrid {
            artistId: root.view === "artist" ? root.artistId : 0
            artistName: root.artistName
            onAlbumClicked: (id) => root.openAlbum(id)
            onAlbumMenu: (id, from, x, y) => root.albumMenu(id, from, x, y)
        }
    }
    Component {
        id: albumView
        AlbumPage {
            albumId: root.albumId
            onArtistClicked: (id, name) => root.openArtist(id, name)
            onSongMenu: (paths, index, from, x, y) => root.songMenu(paths, index, from, x, y, false)
            onMoreClicked: (from) => root.albumMenu(root.albumId, from, 0, from.height + 4)
        }
    }
    Component {
        id: artistsView
        ArtistsView { onArtistClicked: (id, name) => root.openArtist(id, name) }
    }
    Component {
        id: songsView
        SongTable {
            source: root.view
            key: root.view === "playlist" ? root.playlist : undefined
            heading: ({ songs: qsTr("Songs"), recent: qsTr("Recently added"), loved: qsTr("Loved"), recordings: qsTr("Recordings"),
                        playlist: root.playlistName })[root.view] || ""
            sortable: root.view !== "playlist"
            onSongMenu: (paths, index, from, x, y) => root.songMenu(paths, index, from, x, y, root.view === "playlist")
        }
    }
    Component {
        id: searchView
        SearchView {
            text: root.search
            onAlbumClicked: (id) => root.openAlbum(id)
            onArtistClicked: (id, name) => root.openArtist(id, name)
            onSongMenu: (paths, index, from, x, y) => root.songMenu(paths, index, from, x, y, false)
        }
    }
    Component {
        id: aboutView
        AboutSheet { embedded: root.demoMode; onCloseClicked: root.go(root.lastLibraryView) }
    }
    Component {
        id: queuePane
        QueuePanel { onSongMenu: (index, from, x, y) => root.queueMenu(index, from, x, y) }
    }
    Component {
        id: soundPane
        SoundPanel { onMeasureClicked: tags.open(AudioApp.library.albumPaths(AudioApp.nowPlaying.albumId || 0).length ? AudioApp.library.albumPaths(AudioApp.nowPlaying.albumId) : [AudioApp.nowPlaying.path], "loudness") }
    }

    MiniPlayer {
        id: mini
        demoMode: root.demoMode
        commands: commands
        function toggle() { visible = !visible }
        onExpandClicked: { visible = false; root.show(); root.raise(); root.requestActivate() }
    }

    Component.onCompleted: {
        if (demoStep === "Tags") tags.open(AudioApp.library.albumPaths(root.albumId), "all")
        if (demoStep === "Mini") mini.visible = true
    }
}
