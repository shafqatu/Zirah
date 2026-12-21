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

    // ---- every command, in one list (src/ui/CommandList.qml): the menu button (F10), the top bar ----
    CommandList {
        id: commands
        window: win
        appName: qsTr("Zirah Dictionary")
        helpAbout: "app:org.zirah.Dictionary"
        closeKey: "Ctrl+W"
        menus: [commands.stdMenu("edit"), commands.stdMenu("view"), commands.stdMenu("go"), commands.stdMenu("tools"),
                { id: "word", title: qsTr("Word"), icon: Look.icons.book }]
        entries: () => win.commandEntries()
        onTriggered: (id) => win.run(id)
    }
    // An icon button's tooltip: its command's name and keys (HoverTip asks the window)
    function tipOf(id) { return commands.tipOf(id) }
    function commandEntries() {
        const e = Dictionary.entry
        const found = e.found === true
        const english = Dictionary.language === ""
        const tabs = english && found && (e.groups || []).length > 0
        const noWord = qsTr("Look up a word first")
        const web = Dictionary.web || {}
        const tab = (id, label, key) => ({ id: id, menu: "view", label: label, shortcut: key, checked: tabs && entryView.tab === id,
                                           enabled: tabs, reason: noWord })
        const langs = [{ id: "lang:", label: qsTr("English"), checked: english }]
            .concat(Dictionary.languages.map((l) => ({ id: "lang:" + l.id, label: l.title, checked: Dictionary.language === l.id })))
        return [
            { id: "copyAll", menu: "edit", label: qsTr("Copy the Meanings"), shortcut: "Ctrl+Shift+C", icon: Look.icons.copy,
              enabled: found, reason: noWord },
            { separator: true, menu: "edit" },
            commands.std("find", { label: qsTr("Look Up a Word"), icon: Look.icons.search }),
            { separator: true, menu: "edit" },
            commands.std("preferences", { icon: Look.icons.gear }),
            tab("meanings", qsTr("Meanings"), "Ctrl+1"),
            tab("similar", qsTr("Similar Words"), "Ctrl+2"),
            tab("family", qsTr("Word Family"), "Ctrl+3"),
            { separator: true, menu: "view" },
            { id: "languageMenu", menu: "view", label: qsTr("Language"), submenu: langs, enabled: Dictionary.languages.length > 0,
              reason: qsTr("Get a language in Settings first") },
            { id: "back", menu: "go", label: qsTr("Back"), shortcut: "Alt+Left", icon: Look.icons.back, enabled: Dictionary.canBack,
              reason: qsTr("Nothing to go back to") },
            { id: "forward", menu: "go", label: qsTr("Forward"), shortcut: "Alt+Right", icon: Look.icons.forward, enabled: Dictionary.canForward,
              reason: qsTr("Nothing to go forward to") },
            { separator: true, menu: "go" },
            { id: "clearRecent", menu: "go", label: qsTr("Clear Recent Words"), icon: Look.icons.trash, enabled: Dictionary.recent.length > 0,
              reason: qsTr("No recent words") },
            { id: "getSpeech", menu: "tools", label: qsTr("Get Speech"), icon: Look.icons.speaker,
              enabled: !Dictionary.speech && Dictionary.speechState !== "getting" && Dictionary.addonsHere,
              reason: Dictionary.speech ? qsTr("Speech is here already") : "", words: qsTr("say pronounce add-on") },
            { id: "say", menu: "word", label: found ? qsTr("Say “%1”").arg(e.word) : qsTr("Say It"), icon: Look.icons.speaker,
              enabled: found && Dictionary.speechState !== "getting", reason: noWord, words: qsTr("pronounce speak") },
            { id: "lookOnline", menu: "word", label: Dictionary.online ? qsTr("Also Ask Wiktionary") : qsTr("Ask Wiktionary This Once"),
              icon: Look.icons.globe, enabled: english && (e.word || "") !== "" && (web.state || "") === "",
              reason: (e.word || "") === "" ? noWord : "", words: qsTr("online web") },
            { id: "openWiktionary", menu: "word", label: qsTr("Open the Page on Wiktionary"), enabled: web.state === "done" && (web.url || "") !== "",
              reason: qsTr("Ask Wiktionary first"), words: qsTr("online web browser") }
        ]
    }
    // Every command goes through here: the list, the buttons, the keys
    function run(id) {
        if (id.startsWith("lang:")) { Dictionary.setLanguage(id.slice(5)); return }
        switch (id) {
        case "copyAll": entryView.copyAll(); break
        case "find": sidebar.focusSearch(); break
        case "preferences": settingsSheet.open(); break
        case "meanings": case "similar": case "family": entryView.tab = id; break
        case "back": Dictionary.back(); break
        case "forward": Dictionary.forward(); break
        case "clearRecent": Dictionary.clearRecent(); break
        case "getSpeech": Dictionary.getSpeech(); break
        case "say": entryView.sayIt(); break
        case "lookOnline": Dictionary.lookOnline(); break
        case "openWiktionary": if (Dictionary.web.url) Qt.openUrlExternally(Dictionary.web.url); break
        }
    }

    Shortcut { sequence: "Ctrl+W"; onActivated: win.close() }
    Shortcut { sequences: ["Ctrl+F", "Ctrl+L", "/"]; onActivated: win.run("find") }
    Shortcut { sequences: ["Alt+Left", "Back"]; onActivated: win.run("back") }
    Shortcut { sequences: ["Alt+Right", "Forward"]; onActivated: win.run("forward") }
    Shortcut { sequence: "Ctrl+,"; onActivated: win.run("preferences") }
    Shortcut { sequence: "Ctrl+Shift+C"; onActivated: win.run("copyAll") }
    Shortcut { sequence: "Ctrl+1"; onActivated: win.run("meanings") }
    Shortcut { sequence: "Ctrl+2"; onActivated: win.run("similar") }
    Shortcut { sequence: "Ctrl+3"; onActivated: win.run("family") }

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
            commands: commands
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
                onOpenSettings: win.run("preferences")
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
                onOpenSettings: win.run("preferences")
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
