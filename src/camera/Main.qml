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
    minimumWidth: taking ? 520 : 820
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

    // ---- keys ---------------------------------------------------------------------------------------
    readonly property bool typing: activeFocusItem !== null && activeFocusItem.hasOwnProperty("cursorPosition")
    component Key: Shortcut { enabled: !root.typing && !root.demoMode }
    Key { sequence: "Space"; onActivated: root.taking ? CameraApp.takeAndHandOver() : CameraApp.shutter() }
    Key { sequence: "Return"; onActivated: root.taking ? CameraApp.takeAndHandOver() : CameraApp.shutter() }
    Key { sequence: "P"; enabled: !root.taking; onActivated: CameraApp.mode = "photo" }
    Key { sequence: "V"; enabled: !root.taking; onActivated: CameraApp.mode = "video" }
    Key { sequence: "Q"; enabled: !root.taking; onActivated: CameraApp.mode = "qr" }
    Key { sequence: "M"; enabled: !root.taking; onActivated: CameraApp.mode = "mirror" }
    Key { sequence: "T"; onActivated: CameraApp.timer = CameraApp.timer === 0 ? 3 : CameraApp.timer === 3 ? 10 : 0 }
    Key { sequence: "F"; onActivated: CameraApp.flip = !CameraApp.flip }
    Key { sequence: "G"; onActivated: CameraApp.grid = !CameraApp.grid }
    Shortcut {
        sequence: "Escape"
        onActivated: {
            if (root.camerasOpen) root.camerasOpen = false
            else if (root.prefOpen !== "") root.prefOpen = ""
            else if (CameraApp.countdown > 0) CameraApp.cancelTimer()
            else if (CameraApp.code.kind !== undefined) CameraApp.dismissCode()
            else if (root.taking) CameraApp.cancelTake()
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
