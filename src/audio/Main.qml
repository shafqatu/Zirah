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
    minimumWidth: 640; minimumHeight: 440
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
        menuKind = "more"
        const now = AudioApp.nowPlaying
        menuPaths = now.path ? [now.path] : []; menuIndex = 0
        const p = from.mapToItem(frame, 0, 0)
        menu.menuWidth = 240
        const list = [
            { id: "love", label: AudioApp.isLoved(now.path || "") ? qsTr("Don't love") : qsTr("Love"), enabled: now.inLibrary === true },
            { id: "addto", label: qsTr("Add to playlist…"), enabled: !!now.path },
            { id: "tags", label: qsTr("Edit tags…"), enabled: !!now.path },
            { id: "show", label: qsTr("Show in Files"), enabled: !!now.path },
            { id: "addlib", label: qsTr("Add to library"), enabled: now.canAddToLibrary === true },
            { separator: true },
            { id: "about", label: qsTr("What plays, and what doesn't") },
            { id: "quit", label: qsTr("Quit Zirah Audio") }
        ]
        menu.openAt(Math.max(8, p.x - 200), p.y - 12 - list.length * 30, list)
    }
    function run(id) {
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
    Key { sequence: "Space"; onActivated: AudioApp.togglePause() }
    Key { sequence: "Left"; onActivated: AudioApp.seekBy(-5) }
    Key { sequence: "Right"; onActivated: AudioApp.seekBy(5) }
    Key { sequence: "Ctrl+Left"; onActivated: AudioApp.previous() }
    Key { sequence: "Ctrl+Right"; onActivated: AudioApp.next() }
    Key { sequence: "Up"; onActivated: AudioApp.player.setVolume(AudioApp.player.volume + 5) }
    Key { sequence: "Down"; onActivated: AudioApp.player.setVolume(AudioApp.player.volume - 5) }
    Key { sequence: "M"; onActivated: AudioApp.player.toggleMute() }
    Key { sequence: "L"; onActivated: root.go(root.view === "now" ? root.lastLibraryView : "now") }
    Key { sequence: "["; onActivated: AudioApp.player.setSpeed(AudioApp.player.speed - 0.25) }
    Key { sequence: "]"; onActivated: AudioApp.player.setSpeed(AudioApp.player.speed + 0.25) }
    Key { sequence: "Backspace"; onActivated: AudioApp.player.setSpeed(1) }
    Shortcut { sequence: "Ctrl+F"; onActivated: { if (!root.sidebarShown) root.go(root.lastLibraryView); sidebar.focusSearch() } }
    Shortcut { sequence: "Ctrl+Q"; onActivated: AudioApp.quit() }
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
                    onNewPlaylist: { root.addingPaths = []; root.run("newpl") }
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
        function toggle() { visible = !visible }
        onExpandClicked: { visible = false; root.show(); root.raise(); root.requestActivate() }
    }

    Component.onCompleted: {
        if (demoStep === "Tags") tags.open(AudioApp.library.albumPaths(root.albumId), "all")
        if (demoStep === "Mini") mini.visible = true
    }
}
