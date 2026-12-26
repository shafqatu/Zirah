import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App

// The professor's weekly report: the report, one thing worth a look, a quiet
// week, the earlier ones, and how he counts. One window.
Window {
    id: win
    readonly property string page: Report.page
    readonly property bool small: page === "quiet"
    // As drawn, or what the screen has
    readonly property int roomW: Math.max(720, Screen.width - 40)
    readonly property int roomH: Math.max(480, Screen.height - 110)
    readonly property int wantW: Math.min(roomW, small ? Math.round(800 + (Theme.textScale - 1) * 260) : 1068)
    readonly property int wantH: Math.min(roomH, small ? Math.round(560 + (Theme.textScale - 1) * 160) : 752)
    function fit() { if (win.visibility !== Window.Maximized && win.visibility !== Window.FullScreen) { win.width = wantW; win.height = wantH } }
    width: 1068; height: 752
    minimumWidth: Math.min(760, roomW); minimumHeight: Math.min(480, roomH)
    visible: false
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    // What it shows, then the app ("Week 52 — Weekly report"); with nothing to show yet, just the app
    readonly property string shown: page === "weeks" ? qsTr("Earlier weeks") : page === "how" ? qsTr("How the report is made") : Report.report.title || ""
    title: shown !== "" ? qsTr("%1 — Weekly report", "a window's title: what it shows, and the app").arg(shown) : qsTr("Weekly report")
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
    readonly property bool full: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: full ? 0 : t.appRadius

    Connections {
        target: Report
        function onAskedDelete(key, title) {
            confirm.ask(qsTr("Delete %1?", "Week 47").arg(title), qsTr("Its counts go for good. The other weeks stay, and so does what Zirah itself keeps: the firewall’s log and your backups."), qsTr("Delete"), () => Weekly.remove(key))
        }
        function onShow() { win.show(); win.raise(); win.requestActivate() }
    }

    // ---- commands: the pages' buttons, in the menu button's card and the top bar's menus ----
    // (the week picked in Earlier weeks; the app looked at)
    readonly property var book: page === "weeks" && pageLoader.item ? pageLoader.item.book || ({}) : ({})
    function run(id) {
        const it = Report.lookAt
        switch (id) {
        case "back": Report.back(); break
        case "report": case "weeks": case "how": case "whole": Report.go(id); break
        case "undo": if (Report.canUndo) Report.undo(); break
        case "preferences": Weekly.open("page:notifications/weekly"); break
        case "ask": Report.ask(); break
        case "openWeek": if (book.key) Report.open(book.key); break
        case "deleteWeek": if (book.key) Report.askDelete(book.key, book.title); break
        case "onlyNew":
            if (Weekly.when !== "every") break
            Weekly.when = "new"
            Report.say(qsTr("He writes only when something is new. Control Panel › Notifications changes it back."))
            break
        case "backups": Weekly.open("page:backup"); break
        case "fine": if (page === "look") Report.fine(it.id, it.app, true); break
        case "block": if (page === "look" && (it.target || "") !== "" && !Report.busy) Report.block(it.key, it.target, !lookBlocked); break
        case "diary": if (page === "look" && Weekly.diaryPage(it.key || "") !== "") Weekly.open(Weekly.diaryPage(it.key)); break
        case "putBack": if (page === "look" && Report.wayBack !== "") Weekly.open(Weekly.diaryPage(it.key) + "/back/" + Report.wayBack); break
        case "networkMonitor": Weekly.open("app:org.zirah.NetworkMonitor"); break
        }
    }
    readonly property bool lookBlocked: (Report.lookAt.target || "") !== "" && Weekly.blocked.includes(Report.lookAt.key + "|" + Report.lookAt.target)
    CommandList {
        id: commands
        window: win
        appName: qsTr("Weekly Report")
        helpAbout: "app:org.zirah.WeeklyReport"
        menus: [commands.stdMenu("edit"), commands.stdMenu("go"), { id: "week", title: qsTr("Week"), icon: WeekLook.icons.calendar }]
        entries: () => win.commandEntries()
        onTriggered: (id) => win.run(id)
    }
    Shortcut { sequences: [StandardKey.Undo]; onActivated: commands.run("undo") }
    function commandEntries() {
        const r = Report.report
        const has = Object.keys(r).length > 0
        const it = Report.lookAt
        const list = [
            commands.std("undo", { enabled: Report.canUndo, reason: qsTr("Nothing to undo") }),
            { menu: "edit", separator: true },
            commands.std("preferences", { label: qsTr("Weekly Report Settings…"), shortcut: "", words: qsTr("mondays when notifications") }),
            { id: "back", menu: "go", label: qsTr("Back"), shortcut: "Esc", enabled: Report.canGoBack, reason: qsTr("Nothing to go back to"),
              words: qsTr("return previous") },
            { menu: "go", separator: true },
            { id: "report", menu: "go", label: qsTr("The Report"), checked: page === "report" || page === "quiet" || page === "look",
              enabled: has, reason: qsTr("No report yet"), words: qsTr("this week") },
            { id: "whole", menu: "go", label: qsTr("The Whole Report"), enabled: page === "quiet", reason: qsTr("Only for a quiet week"),
              words: qsTr("everything all") },
            { id: "weeks", menu: "go", label: qsTr("Earlier Weeks"), checked: page === "weeks", words: qsTr("past older history") },
            { id: "how", menu: "go", label: qsTr("How He Counts"), checked: page === "how", words: qsTr("made records privacy") },
            { id: "ask", menu: "week", label: Report.answers ? qsTr("Ask About It…") : qsTr("Network Monitor…"), enabled: has,
              reason: qsTr("No report yet"), words: qsTr("professor question chat") },
            { id: "openWeek", menu: "week", label: book.label ? qsTr("Open Week %1").arg(book.label) : qsTr("Open Week"), enabled: !!book.key,
              reason: qsTr("Pick a week in Earlier Weeks first"), words: qsTr("show read") },
            { id: "deleteWeek", menu: "week", label: qsTr("Delete Week…"), enabled: !!book.key,
              reason: qsTr("Pick a week in Earlier Weeks first"), words: qsTr("remove forget") },
            { id: "onlyNew", menu: "week", label: qsTr("Only Write When Something’s New"), checked: Weekly.when === "new",
              enabled: Weekly.when === "every", reason: Weekly.when === "new" ? qsTr("He does already") : qsTr("He doesn’t write at the moment"),
              words: qsTr("quiet less often") }
        ]
        if (page === "report" && r.files && !r.files.on)
            list.push({ id: "backups", menu: "week", label: qsTr("Set Up Backups…"), words: qsTr("backup files") })
        if (page === "look") {
            const target = (it.target || "") !== ""
            list.push({ menu: "week", separator: true },
                      { id: "fine", menu: "week", label: qsTr("It’s Fine, Don’t Bring It Up Again"), words: qsTr("ignore ok") })
            if (target)
                list.push({ id: "block", menu: "week", label: lookBlocked ? qsTr("Let It Through Again") : qsTr("Block That One Place"),
                            enabled: !Report.busy, reason: qsTr("One moment"), words: qsTr("firewall site stop") })
            else
                list.push({ id: "networkMonitor", menu: "week", label: qsTr("Open Network Monitor…"), words: qsTr("network sites") })
            if (Weekly.diaryPage(it.key || "") !== "")
                list.push({ id: "diary", menu: "week", label: qsTr("See Its Diary"), words: qsTr("locker app history") })
            if (Report.wayBack !== "")
                list.push({ id: "putBack", menu: "week", label: qsTr("Put It Back to %1…", "an app; how it was on a day").arg(Report.wayBackDay),
                            words: qsTr("undo restore earlier") })
        }
        return list
    }

    Item {
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: if (!commands.shown) commands.run("back")
        Keys.onPressed: (e) => { if (e.key === Qt.Key_Back || (e.key === Qt.Key_Left && e.modifiers & Qt.AltModifier)) { commands.run("back"); e.accepted = true } }
        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            radius: win.radius
            active: win.active
            maximized: win.full
            onCloseClicked: Report.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
            commands: commands
        }
        Panel {
            x: win.t.panelGap; y: titleBar.height + (win.t.titleClear ? 0 : win.t.panelGap)
            width: parent.width - 2 * win.t.panelGap
            height: parent.height - y - win.t.panelGap
            Loader {
                id: pageLoader
                anchors.fill: parent
                focus: true
                source: ({ report: "ReportPage.qml", look: "LookPage.qml", quiet: "QuietPage.qml", weeks: "WeeksPage.qml", how: "HowPage.qml" })[win.page] || ""
                onLoaded: item.focus = true
            }
        }
        // What was just done, with the way back
        Glass {
            kind: "menu"
            visible: Report.toast !== ""
            anchors { horizontalCenter: parent.horizontalCenter; bottom: parent.bottom; bottomMargin: 64 }
            width: Math.min(toastRow.implicitWidth + 32, parent.width - 60); height: toastRow.implicitHeight + 20
            Row {
                id: toastRow
                anchors.centerIn: parent
                spacing: 16
                Text { width: Math.min(implicitWidth, win.width - 220); wrapMode: Text.Wrap; text: Report.toast; textFormat: Text.PlainText; color: win.t.text; font.family: win.t.font; font.pixelSize: Theme.fs(13) }
                LinkText { visible: Report.canUndo; text: qsTr("Undo"); tip: qsTr("Undo") + " (Ctrl+Z)"; onClicked: Report.undo() }
            }
        }
        // Outline for the rounded themes (the compositor draws the classic ones)
        Rectangle {
            anchors.fill: parent
            visible: win.t.appDrawsOutline
            radius: win.radius
            color: "transparent"
            border.width: 1
            border.color: win.t.winOutline
        }
        ConfirmDialog { id: confirm }
    }
}
