import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App

// Zirah's problem reports: one window (the boards ReportProblem and
// ReportsAround). A crash's report to read before it goes, a problem in your
// own words, Zirah Doctor's check of this computer, what came of sending, what
// waits, a report kept here, what is kept and why, and how a report travels.
Window {
    id: win
    readonly property string page: Problems.page
    readonly property bool small: ["sent", "waiting", "gone", "off", "loading"].indexOf(page) >= 0
    readonly property int roomW: Math.max(720, Screen.width - 40)
    readonly property int roomH: Math.max(480, Screen.height - 110)
    readonly property int wantW: Math.min(roomW, small ? Math.round(860 + (Theme.textScale - 1) * 260) : 1068)
    readonly property int wantH: Math.min(roomH, small ? Math.round(580 + (Theme.textScale - 1) * 160) : 752)
    function fit() { if (win.visibility !== Window.Maximized && win.visibility !== Window.FullScreen) { win.width = wantW; win.height = wantH } }
    width: 1068; height: 752
    minimumWidth: Math.min(760, roomW); minimumHeight: Math.min(480, roomH)
    visible: false
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: page === "privacy" ? qsTr("Privacy: problem reports")
         : page === "how" ? qsTr("How a report travels")
         : page === "see" ? qsTr("Report %1").arg(Problems.seen.number || "")
         : page === "check" ? qsTr("Report a check of this computer")
         : Problems.app.name ? qsTr("Report a problem — %1", "a window's title: what it does, and the app it's about").arg(Problems.app.name)
         : qsTr("Report a problem")
    onWantWChanged: fit()
    onWantHChanged: fit()
    Component.onCompleted: { fit(); visible = true }

    // The desktop's look, live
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
    readonly property alias menu: menu
    readonly property bool full: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: full ? 0 : t.appRadius

    Connections {
        target: Problems
        function onRaise() { win.show(); win.raise(); win.requestActivate() }
    }

    // Every command findable (src/ui/CommandList.qml): the page's buttons, Edit for the
    // text the keyboard is in (the words box, or the report to copy from), and the two
    // pages about reports. No "Report a Problem…" in Help here (CommandList leaves it out).
    CommandList {
        id: commands
        window: win
        appName: qsTr("Report a problem")
        helpAbout: "app:org.zirah.Problems"
        menus: [commands.stdMenu("file"), commands.stdMenu("edit"), commands.stdMenu("go")]
        entries: () => win.commandEntries()
        onTriggered: (id) => win.run(id)
    }
    // The text box or the report the keyboard is in
    function textNow() {
        const f = win.activeFocusItem
        return f && typeof f.copy === "function" && f.selectedText !== undefined ? f : null
    }
    function commandEntries() {
        const list = []
        const busy = Problems.busy
        const seen = Problems.seen.state || ""
        if (page === "problem")
            list.push({ id: "look", menu: "file", label: qsTr("Look at the Report"), enabled: Problems.happened.trim() !== "",
                        reason: qsTr("Write what happened first") })
        if (page === "crash" || page === "look" || page === "check")
            list.push({ id: "send", menu: "file", label: qsTr("Send Report"), shortcut: "Ctrl+Return", enabled: !busy, reason: qsTr("Sending…") })
        if (page === "check")
            list.push({ id: "list", menu: "file", label: qsTr("Add to the Public List"), checked: Problems.check.list === true })
        if (page === "waiting" && Problems.waitingList.length > 0)
            list.push({ id: "dontSend", menu: "file", label: qsTr("Don’t Send"),
                        submenu: Problems.waitingList.map(w => ({ id: "dontSend:" + w.id, label: w.title })) })
        if (page === "see" && (seen === "sent" || seen === "waiting"))
            list.push({ id: "askDelete", menu: "file", label: seen !== "sent" ? qsTr("Don’t Send") : Problems.seen.listed ? qsTr("Remove from the List") : qsTr("Ask to Delete"),
                        enabled: !busy, reason: qsTr("One moment") })
        if (list.length > 0) list.push({ separator: true, menu: "file" })
        list.push({ id: "privacySettings", menu: "file", label: qsTr("Privacy Settings…") })
        const f = textNow()
        const ro = !f || f.readOnly === true
        const none = qsTr("Click in a text first")
        list.push(commands.std("undo", { enabled: !ro && f.canUndo, reason: f ? qsTr("Nothing to undo") : none }),
                  commands.std("redo", { enabled: !ro && f.canRedo, reason: f ? qsTr("Nothing to redo") : none }),
                  { separator: true, menu: "edit" },
                  commands.std("cut", { enabled: !ro && f.selectedText !== "", reason: !f ? none : ro ? qsTr("Read-only") : qsTr("Select some text first") }),
                  commands.std("copy", { enabled: !!f && f.selectedText !== "", reason: f ? qsTr("Select some text first") : none }),
                  commands.std("paste", { enabled: !ro && f.canPaste, reason: f && ro ? qsTr("Read-only") : none }),
                  commands.std("selectAll", { enabled: !!f, reason: none }))
        const leaving = ["problem", "crash", "look", "check"].indexOf(page) >= 0
        list.push({ id: "back", menu: "go", label: leaving ? qsTr("Cancel") : page === "privacy" || page === "how" ? qsTr("Back") : qsTr("Close"),
                    shortcut: "Esc" },
                  { separator: true, menu: "go" },
                  { id: "how", menu: "go", label: qsTr("How a Report Travels"), checked: page === "how" },
                  { id: "privacy", menu: "go", label: qsTr("Privacy: Problem Reports"), checked: page === "privacy" })
        return list
    }
    function run(id) {
        if (id.startsWith("dontSend:")) { Problems.dontSend(id.slice(9)); return }
        const f = textNow()
        switch (id) {
        case "look": if (page === "problem" && Problems.happened.trim() !== "") Problems.look(); break
        case "send": if ((page === "crash" || page === "look" || page === "check") && !Problems.busy) Problems.send(); break
        case "list": if (page === "check") Problems.setList(!(Problems.check.list === true)); break
        case "askDelete": if (page === "see" && !Problems.busy) Problems.askDelete(Problems.seen.id); break
        case "privacySettings": Problems.openPrivacySettings(); break
        case "undo": if (f) f.undo(); break
        case "redo": if (f) f.redo(); break
        case "cut": if (f) f.cut(); break
        case "copy": if (f) f.copy(); break
        case "paste": if (f) f.paste(); break
        case "selectAll": if (f) f.selectAll(); break
        case "back": if (page === "problem") Problems.close(); else Problems.back(); break
        case "how": Problems.showPage("how"); break
        case "privacy": Problems.showPage("privacy"); break
        }
    }
    // Send (as the button): Ctrl+Return, also from the words box
    Shortcut { sequence: "Ctrl+Return"; enabled: (win.page === "crash" || win.page === "look" || win.page === "check") && !Problems.busy; onActivated: win.run("send") }

    Item {
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: Problems.back()
        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            commands: commands
            clear: true
            radius: win.radius
            active: win.active
            maximized: win.full
            onCloseClicked: Problems.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
        }
        Panel {
            x: win.t.panelGap; y: titleBar.height + (win.t.titleClear ? 0 : win.t.panelGap)
            width: parent.width - 2 * win.t.panelGap
            height: parent.height - y - win.t.panelGap
            Loader {
                anchors.fill: parent
                focus: true
                source: ({ crash: "ReportPage.qml", look: "ReportPage.qml", check: "CheckPage.qml", problem: "ProblemPage.qml", sent: "SentPage.qml", waiting: "WaitPage.qml",
                           see: "SeePage.qml", privacy: "PrivacyPage.qml", how: "HowPage.qml", gone: "QuietPage.qml", off: "QuietPage.qml",
                           loading: "QuietPage.qml" })[win.page] || ""
                onLoaded: item.focus = true
            }
        }
        ContextMenu { id: menu; anchors.fill: parent; z: 120 }
        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }
    }
}
