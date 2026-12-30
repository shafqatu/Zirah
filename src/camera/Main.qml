import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Camera

// Zirah Camera, as the canvas board "Zirah Camera" draws it: the window is
// the theme's backdrop (as in USB Maker); the picture fills its own content
// panel with the modes and the shutter under it; beside it a side panel with
// this camera, today's shots and where they go, or what a code holds.
// Contacts' "Take one…" (--take) is a small window of its own (TakeView).
Window {
    id: root
    objectName: "main"
    readonly property var demo: CameraApp.demo
    readonly property bool demoMode: demo.step !== undefined
    readonly property string demoStep: demoMode ? demo.step : ""
    readonly property bool taking: CameraApp.takeFor !== ""
    width: taking ? 700 : 1100
    height: taking ? 560 : 760
    // (wide enough that the tools at the right stay clear of the shutter in the middle)
    minimumWidth: taking ? 520 : 920
    minimumHeight: taking ? 440 : 560
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: taking ? qsTr("A picture for %1 · Zirah Camera").arg(CameraApp.takeFor) : qsTr("Zirah Camera")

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
    Binding { target: Theme; property: "textScale"; value: root.demoMode ? 1.0 : Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    // The cameras list over the picture
    property bool camerasOpen: demoStep === "Cameras"
    // A row of the side panel's settings, opened: photos, films, sound or ""
    property string prefOpen: ""

    function toast(message, path, video) { picture.toast(message, path || "", video === true) }

    Connections {
        target: CameraApp
        function onSaved(shot) {
            root.toast(shot.video ? qsTr("Saved to Videos › Camera") : qsTr("Saved to Pictures › Camera"), shot.path, shot.video)
            picture.savedName = shot.name + " · " + shot.size
        }
        function onMessage(text) { root.toast(text) }
        function onFlashed() { picture.flash() }
    }

    // ---- commands: one list (CommandList.qml) for the menu button, F10, the top bar and the check ----
    // What can be done with a code that was read: CodePanel.qml's buttons (l), and
    // Edit's entries (m, the same in Title Case)
    function codeActions(kind) {
        const copy = (l, m) => ({ a: "copy", l: l, m: m })
        return ({
            wifi: [{ a: "join", l: qsTr("Join…"), m: qsTr("Join…"), p: true }],
            url: [{ a: "open", l: qsTr("Open in Firefox"), m: qsTr("Open in Firefox"), p: true },
                  { a: "copyAddress", l: qsTr("Copy the address"), m: qsTr("Copy the Address") }],
            contact: [{ a: "contact", l: qsTr("Add to Contacts…"), m: qsTr("Add to Contacts…"), p: true }, copy(qsTr("Copy as text"), qsTr("Copy as Text"))],
            event: [{ a: "event", l: qsTr("Add to Calendar…"), m: qsTr("Add to Calendar…"), p: true }, copy(qsTr("Copy as text"), qsTr("Copy as Text"))],
            email: [{ a: "mail", l: qsTr("Write in Mail…"), m: qsTr("Write in Mail…"), p: true }, copy(qsTr("Copy the address"), qsTr("Copy the Address"))],
            place: [{ a: "map", l: qsTr("Show on a map in Firefox"), m: qsTr("Show on a Map in Firefox"), p: true },
                    copy(qsTr("Copy the place"), qsTr("Copy the Place"))],
            secret: [Object.assign(copy(qsTr("Copy the secret"), qsTr("Copy the Secret")), { p: true })]
        })[kind] || [Object.assign(copy(qsTr("Copy"), qsTr("Copy")), { p: true })]
    }
    CommandList {
        id: commands
        window: root
        appName: qsTr("Camera")
        helpAbout: "app:org.zirah.Camera"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("view"),
                { id: "camera", title: qsTr("Camera"), icon: "M4 8h3l2-3h6l2 3h3v11H4z M12 10a3.5 3.5 0 1 0 0 7 3.5 3.5 0 0 0 0-7z" }]
        entries: () => {
            const mode = CameraApp.mode
            const live = CameraApp.state === "live"
            const cam = CameraApp.state
            const notLive = cam === "off" ? qsTr("The camera is off") : cam === "none" ? qsTr("No camera is connected") : qsTr("The camera isn’t ready")
            const last = CameraApp.shots.last
            const hasCode = CameraApp.code.kind !== undefined
            const counting = CameraApp.countdown > 0
            const rec = CameraApp.recording
            const filming = qsTr("Only while filming")
            const list = []
            // File
            if (root.taking)
                list.push({ id: "cancelTake", menu: "file", label: qsTr("Cancel"), shortcut: "Esc", words: qsTr("close contacts") })
            list.push(
                { id: "openLast", menu: "file", label: qsTr("Open the Last Shot"), enabled: last.path !== undefined, reason: qsTr("No photos yet"),
                  words: qsTr("photo picture video pictures") },
                { id: "showLast", menu: "file", label: qsTr("Show the Last Shot in Files"), enabled: last.path !== undefined, reason: qsTr("No photos yet"),
                  words: qsTr("folder") })
            if (!root.taking) list.push(
                { id: "readPicture", menu: "file", label: qsTr("Read a Code from a Picture"), enabled: mode === "qr", reason: qsTr("Only in QR code mode"),
                  words: qsTr("qr barcode drop file") })
            list.push({ separator: true, menu: "file" },
                { id: "openPrivacy", menu: "file", label: qsTr("Open Privacy…"), enabled: cam === "off", reason: qsTr("The camera is on"),
                  words: qsTr("turn on camera control panel") },
                { id: "tryAgain", menu: "file", label: qsTr("Try Again"), enabled: cam === "error", reason: qsTr("The camera works"),
                  words: qsTr("retry restart") })
            // Edit: what a code holds
            if (!root.taking) {
                const acts = root.codeActions(hasCode ? CameraApp.code.kind : "")
                for (const a of acts)
                    list.push({ id: "code:" + a.a, menu: "edit", label: a.m, enabled: hasCode,
                                reason: qsTr("Point the camera at a code first"), words: qsTr("qr code") })
                list.push({ id: "dismissCode", menu: "edit", label: qsTr("Not Now"), shortcut: "Esc", enabled: hasCode,
                            reason: qsTr("Point the camera at a code first"), words: qsTr("qr code dismiss close") })
            }
            // View
            if (!root.taking) list.push(
                { id: "grid", menu: "view", label: qsTr("Grid"), shortcut: "G", checked: CameraApp.grid, enabled: mode !== "qr",
                  reason: qsTr("Not in QR code mode"), words: qsTr("thirds lines") },
                { id: "flip", menu: "view", label: qsTr("Flip"), shortcut: "F", checked: CameraApp.flip, enabled: mode === "photo" || mode === "video",
                  reason: qsTr("Only for photos and films"), words: qsTr("mirror turn round") },
                { id: "light", menu: "view", label: qsTr("Screen Light"), checked: mode === "mirror", enabled: mode === "qr" || mode === "mirror",
                  reason: qsTr("Only in QR code and Mirror"), words: qsTr("light your face") })
            // Camera
            const shutterLabel = mode === "video" && !root.taking ? (rec ? qsTr("Stop Filming") : qsTr("Start Filming"))
                               : counting ? qsTr("Stop the Timer") : qsTr("Take a Photo")
            list.push(
                { id: "shutter", menu: "camera", label: shutterLabel, shortcut: "Space",
                  enabled: root.taking || (live && mode !== "qr" && mode !== "mirror"),
                  reason: !live ? notLive : mode === "qr" ? qsTr("QR code mode reads codes by itself") : qsTr("Mirror takes no photos"),
                  words: qsTr("shutter photo picture record film video") })
            if (!root.taking) list.push(
                { id: "pauseFilming", menu: "camera", label: CameraApp.paused ? qsTr("Go On Filming") : qsTr("Pause Filming"), enabled: rec,
                  reason: filming, words: qsTr("resume") },
                { id: "takePhoto", menu: "camera", label: qsTr("Take a Photo While Filming"), enabled: rec, reason: filming, words: qsTr("still") },
                { separator: true, menu: "camera" },
                { id: "modePhoto", menu: "camera", label: qsTr("Photo"), shortcut: "P", checked: mode === "photo", words: qsTr("mode picture") },
                { id: "modeVideo", menu: "camera", label: qsTr("Video"), shortcut: "V", checked: mode === "video", words: qsTr("mode film record") },
                { id: "modeQr", menu: "camera", label: qsTr("QR Code"), shortcut: "Q", checked: mode === "qr", words: qsTr("mode barcode scan read") },
                { id: "modeMirror", menu: "camera", label: qsTr("Mirror"), shortcut: "M", checked: mode === "mirror", words: qsTr("mode look") })
            list.push({ separator: true, menu: "camera" },
                { id: "timer", menu: "camera", label: qsTr("Timer"), shortcut: "T", enabled: root.taking || mode === "photo", reason: qsTr("Only for photos"),
                  words: qsTr("delay countdown self"),
                  submenu: [{ id: "timer:0", label: qsTr("Off"), checked: CameraApp.timer === 0 },
                            { id: "timer:3", label: qsTr("3 Seconds"), checked: CameraApp.timer === 3 },
                            { id: "timer:10", label: qsTr("10 Seconds"), checked: CameraApp.timer === 10 }] },
                { id: "cancelTimer", menu: "camera", label: qsTr("Stop the Timer"), shortcut: "Esc", enabled: counting, reason: qsTr("No timer is counting"),
                  words: qsTr("countdown cancel") })
            if (!root.taking) list.push(
                { separator: true, menu: "camera" },
                { id: "cameras", menu: "camera", label: qsTr("Cameras"), enabled: CameraApp.cameras.length > 0,
                  reason: qsTr("No camera is connected"), words: qsTr("webcam usb switch"),
                  submenu: CameraApp.cameras.map((c, i) => ({ id: "camera:" + i, label: c.label || c.name, checked: c.name === CameraApp.camera,
                                                              enabled: c.infrared !== true, reason: c.sub || "" })) },
                { id: "sound", menu: "camera", label: qsTr("Record Sound"), checked: CameraApp.sound, enabled: mode === "video" && !rec,
                  reason: rec ? qsTr("Can’t change while filming") : qsTr("Only for films"), words: qsTr("microphone audio mute") },
                { separator: true, menu: "camera" },
                { id: "photoSettings", menu: "camera", label: qsTr("Photo Settings…"), enabled: panels.sideShown,
                  reason: qsTr("Make the window wider"), words: qsTr("size quality preferences") },
                { id: "filmSettings", menu: "camera", label: qsTr("Film Settings…"), enabled: panels.sideShown,
                  reason: qsTr("Make the window wider"), words: qsTr("video codec size preferences") },
                { id: "soundSettings", menu: "camera", label: qsTr("Sound Settings…"), enabled: panels.sideShown,
                  reason: qsTr("Make the window wider"), words: qsTr("microphone preferences") })
            return list
        }
        onTriggered: (id) => root.run(id)
    }
    function tipOf(id) { return commands.tipOf(id) }
    function run(id) {
        const [what, n] = id.split(":")
        switch (what) {
        case "cancelTake": CameraApp.cancelTake(); break
        case "openLast": if (CameraApp.shots.last.path !== undefined) CameraApp.openShot(CameraApp.shots.last.path); break
        case "showLast": if (CameraApp.shots.last.path !== undefined) CameraApp.showShot(CameraApp.shots.last.path); break
        case "readPicture": CameraApp.message(qsTr("Drop a picture with a code on the window.")); break
        case "openPrivacy": CameraApp.openPrivacy(); break
        case "tryAgain": CameraApp.tryAgain(); break
        case "code": if (CameraApp.code.kind !== undefined) CameraApp.codeAction(n); break
        case "dismissCode": CameraApp.dismissCode(); break
        case "grid": CameraApp.grid = !CameraApp.grid; break
        case "flip": CameraApp.flip = !CameraApp.flip; break
        case "light": CameraApp.mode = CameraApp.mode === "mirror" ? "photo" : "mirror"; break
        case "shutter": if (root.taking) CameraApp.takeAndHandOver(); else CameraApp.shutter(); break
        case "pauseFilming": CameraApp.togglePause(); break
        case "takePhoto": CameraApp.takePhoto(); break
        case "modePhoto": CameraApp.mode = "photo"; break
        case "modeVideo": CameraApp.mode = "video"; break
        case "modeQr": CameraApp.mode = "qr"; break
        case "modeMirror": CameraApp.mode = "mirror"; break
        case "timer":
            if (n !== undefined) CameraApp.timer = Number(n)
            else CameraApp.timer = CameraApp.timer === 0 ? 3 : CameraApp.timer === 3 ? 10 : 0
            break
        case "cancelTimer": CameraApp.cancelTimer(); break
        case "camera": if (CameraApp.cameras[Number(n)]) CameraApp.camera = CameraApp.cameras[Number(n)].name; break
        case "sound": if (!CameraApp.recording) CameraApp.sound = !CameraApp.sound; break
        case "photoSettings": prefOpen = "photos"; break
        case "filmSettings": prefOpen = "films"; break
        case "soundSettings": prefOpen = "sound"; break
        }
    }

    // ---- keys ---------------------------------------------------------------------------------------
    readonly property bool typing: activeFocusItem !== null && activeFocusItem.hasOwnProperty("cursorPosition")
    component Key: Shortcut { enabled: !root.typing && !root.demoMode }
    // (through the command list: a key does nothing where its button is hidden or greyed,
    // as T, F and G did in QR code mode)
    Key { sequence: "Space"; onActivated: commands.run("shutter") }
    Key { sequence: "Return"; onActivated: commands.run("shutter") }
    Key { sequence: "P"; enabled: !root.taking; onActivated: commands.run("modePhoto") }
    Key { sequence: "V"; enabled: !root.taking; onActivated: commands.run("modeVideo") }
    Key { sequence: "Q"; enabled: !root.taking; onActivated: commands.run("modeQr") }
    Key { sequence: "M"; enabled: !root.taking; onActivated: commands.run("modeMirror") }
    Key { sequence: "T"; onActivated: commands.run("timer") }
    Key { sequence: "F"; onActivated: commands.run("flip") }
    Key { sequence: "G"; onActivated: commands.run("grid") }
    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (root.camerasOpen) root.camerasOpen = false
            else if (root.prefOpen !== "") root.prefOpen = ""
            else if (CameraApp.countdown > 0) root.run("cancelTimer")
            else if (CameraApp.code.kind !== undefined) root.run("dismissCode")
            else if (root.taking) root.run("cancelTake")
        }
    }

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
            onCloseClicked: root.taking ? CameraApp.cancelTake() : root.close()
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
            readonly property bool sideShown: !root.taking && width >= 700

            Panel {
                id: main
                kind: "content"
                width: parent.width - (panels.sideShown ? side.width + frame.gap : 0)
                height: parent.height

                Picture {
                    id: picture
                    x: 12; y: 12
                    width: parent.width - 24
                    height: Math.max(120, Math.min(Math.round(width * 9 / 16), parent.height - 24 - 158))
                    taking: root.taking
                    onOpenPrivacy: CameraApp.openPrivacy()
                }
                Controls {
                    id: controls
                    x: 12
                    y: picture.y + picture.height + 4
                    width: parent.width - 24
                    height: parent.height - y - 8
                    taking: root.taking
                    onCamerasClicked: root.camerasOpen = !root.camerasOpen
                }
                DropArea {
                    anchors.fill: parent
                    enabled: !root.taking
                    onDropped: (drop) => { if (drop.hasUrls) CameraApp.readPicture(drop.urls[0].toString()) }
                }
            }

            Panel {
                id: side
                kind: "side"
                visible: panels.sideShown
                anchors.right: parent.right
                width: 260; height: parent.height
                Loader {
                    anchors.fill: parent
                    sourceComponent: CameraApp.mode === "qr" && CameraApp.code.kind !== undefined ? codePane : todayPane
                }
            }
            Component {
                id: todayPane
                SidePanel {
                    prefOpen: root.prefOpen
                    onPrefClicked: (which) => root.prefOpen = root.prefOpen === which ? "" : which
                }
            }
            Component { id: codePane; CodePanel { } }

            // The cameras, over the picture's right side (as on the board)
            CamerasPopup {
                visible: root.camerasOpen && !root.taking
                x: Math.max(0, main.width - width - 8)
                y: Math.max(8, picture.y + picture.height * 0.42)
                onPicked: (name) => { CameraApp.camera = name; root.camerasOpen = false }
                onDismissed: root.camerasOpen = false
            }
            PrefsPopup {
                which: root.prefOpen
                visible: root.prefOpen !== "" && panels.sideShown
                x: side.x - width - 8
                y: Math.min(parent.height - height - 8, 250)
                onDismissed: root.prefOpen = ""
            }
        }
    }
}
