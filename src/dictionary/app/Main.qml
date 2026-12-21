import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App
import Zirah.Dictionary

// Zirah Dictionary, design A "Reader" (10 Dec 2026): the search, the word
// list and recent words on the left; the word on the right with how it's
// said, its meanings, similar words, its family and Webster's 1913, floating
// as panels on the theme's backdrop like USB Maker. Settings are a sheet.
Window {
    id: win
    width: 1100; height: 760
    minimumWidth: 860; minimumHeight: 580
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Zirah Dictionary")

    Binding { target: Theme; property: "name"; value: Appearance.theme }
    Binding { target: Theme; property: "night"; value: Appearance.dark }
    Binding { target: Theme; property: "level"; value: Appearance.level }
    Binding {
        target: Theme; property: "wallpaper"
        value: {
            const v = (Appearance.wallpapers || {})[Appearance.theme] ?? Theme.defaultWallpaper(Appearance.theme)
            return v === "pattern" ? "" : v
        }
    }
    Binding { target: Theme; property: "accentOverride"; value: Appearance.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Appearance.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Appearance.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Appearance.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Appearance.textSize) }

    readonly property var t: Theme.t
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius

    // From the shell's Look up card, the command line or the bus
    function lookUp(word) {
        if (!word) return
        Dictionary.open(word)
        bringForward()
    }
    function showPage(p) {
        if (p === "settings") settingsSheet.open()
        else if (p === "search") sidebar.focusSearch()
    }
    function bringForward() {
        if (!visible) visible = true
        if (visibility === Window.Minimized) showNormal()
        raise(); requestActivate()
    }

    property string message: ""
    function toast(text) { if (!text) return; message = text; toastTimer.restart() }
    Timer { id: toastTimer; interval: 6000; onTriggered: win.message = "" }
    Connections { target: Dictionary; function onMessage(text) { win.toast(text) } }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequences: ["Ctrl+F", "Ctrl+L", "/"]; onActivated: sidebar.focusSearch() }
    Shortcut { sequences: ["Alt+Left", "Back"]; onActivated: Dictionary.back() }
    Shortcut { sequences: ["Alt+Right", "Forward"]; onActivated: Dictionary.forward() }
    Shortcut { sequence: "Ctrl+,"; onActivated: settingsSheet.open() }
    Shortcut { sequence: "Ctrl+Shift+C"; onActivated: entryView.copyAll() }
    Shortcut { sequence: "Ctrl+1"; onActivated: entryView.tab = "meanings" }
    Shortcut { sequence: "Ctrl+2"; onActivated: entryView.tab = "similar" }
    Shortcut { sequence: "Ctrl+3"; onActivated: entryView.tab = "family" }

    Item {
        id: frame
        anchors.fill: parent
        focus: true
        readonly property real gap: win.t.panelGap

        WindowBackdrop { anchors.fill: parent; radius: win.radius }

        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            active: win.active
            maximized: win.maximized
            radius: win.radius
            onCloseClicked: win.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }

        Panel {
            id: sidePanel
            kind: "side"
            x: frame.gap; y: titleBar.height + (win.t.titleClear ? 0 : frame.gap)
            width: 264
            height: frame.height - y - frame.gap
            Sidebar {
                id: sidebar
                anchors.fill: parent
                menu: ctx
                onOpenSettings: settingsSheet.open()
            }
        }

        Panel {
            id: contentPanel
            anchors.left: sidePanel.right; anchors.leftMargin: frame.gap
            anchors.right: parent.right; anchors.rightMargin: frame.gap
            y: sidePanel.y; height: sidePanel.height
            EntryView {
                id: entryView
                anchors.fill: parent
                onOpenSettings: settingsSheet.open()
            }
        }

        Glass {
            kind: "menu"
            visible: win.message !== ""
            z: 60
            anchors.horizontalCenter: contentPanel.horizontalCenter
            anchors.bottom: parent.bottom; anchors.bottomMargin: 30
            width: Math.min(messageText.implicitWidth + 32, contentPanel.width - 40)
            height: messageText.implicitHeight + 18
            Text {
                id: messageText
                anchors.centerIn: parent
                width: Math.min(implicitWidth, contentPanel.width - 72)
                wrapMode: Text.Wrap
                text: win.message
                color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13)
            }
            MouseArea { anchors.fill: parent; onClicked: win.message = "" }
            Accessible.role: Accessible.AlertMessage
            Accessible.name: win.message
        }

        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline && !win.maximized
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }

        SettingsSheet { id: settingsSheet; anchors.fill: parent; z: 76 }
        ContextMenu { id: ctx; anchors.fill: parent; z: 90 }
    }

    Component.onCompleted: {
        // The last word looked up, or the search
        if (!Dictionary.entry.word && Dictionary.recent.length) Dictionary.open(Dictionary.recent[0])
        sidebar.focusSearch()
    }

    // Pictures of each state (zirah-dictionary --demo WHAT): word:W, similar:W,
    // family:W, missing:W, settings, start
    function demo(what) {
        const i = String(what).indexOf(":")
        const kind = i < 0 ? what : what.slice(0, i), a = i < 0 ? "" : what.slice(i + 1)
        if (kind === "settings") { settingsSheet.open(); return }
        if (kind === "start") return
        if (a) Dictionary.open(a)
        entryView.tab = ({ similar: "similar", family: "family" })[kind] || "meanings"
    }
}
