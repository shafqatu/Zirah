import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App

// Check for viruses: the first time, checking, nothing known, a known virus,
// and how it works. One window; the check goes on without it.
Window {
    id: win
    readonly property string page: Check.page
    readonly property bool small: page === "first" || page === "pick" || page === "trouble"
    // As drawn, or what the screen has
    readonly property int roomW: Math.max(720, Screen.width - 40)
    readonly property int roomH: Math.max(480, Screen.height - 110)
    readonly property int wantW: Math.min(roomW, small ? 964 : 1068)
    readonly property int wantH: Math.min(roomH, page === "trouble" ? 360 : small ? Math.round(616 + (Theme.textScale - 1) * 160) : page === "how" ? 712 : 752)
    function fit() { if (win.visibility !== Window.Maximized && win.visibility !== Window.FullScreen) { win.width = wantW; win.height = wantH } }
    width: 964; height: 616
    minimumWidth: Math.min(720, roomW); minimumHeight: Math.min(page === "trouble" ? 320 : 460, roomH)
    visible: false
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: page === "how" ? qsTr("How the virus check works") : qsTr("Check for viruses")
    onWantWChanged: fit()
    onWantHChanged: fit()
    Component.onCompleted: { fit(); visible = Qt.binding(() => Check.shown) }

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
    onClosing: (e) => { e.accepted = false; Check.close() }

    // ---- every command in one list (src/ui/CommandList.qml): the menu button and F10,
    // the top bar's menus, search and the check ----
    function run(id) {
        if (id.startsWith("pick")) { const p = Check.places[Number(id.slice(4))]; if (p) Check.pick(p.key); return }
        switch (id) {
        case "get": Check.get(); break
        case "stopGetting": Check.stopGetting(); break
        case "stop": Check.stop(); break
        case "hide": Check.hide(); break
        case "lockAway": Check.decide("lock"); break
        case "deleteFound": Check.decide("delete"); break
        case "leaveThere": Check.decide("leave"); break
        case "showInFiles": Check.showInFiles(); break
        case "again": Check.again(); break
        case "eject": Check.eject(); break
        case "openOnce": Check.openOnce(); break
        case "securityCenter": Check.openSettings(); break
        case "how": if (page === "how") Check.closeHow(); else Check.showHow(); break
        }
    }
    CommandList {
        id: commands
        window: win
        appName: qsTr("Check for viruses")
        helpAbout: "app:org.zirah.VirusCheck"
        menus: [commands.stdMenu("file"), { id: "check", title: qsTr("Check"), icon: "M12 3l8 3v6c0 4.5-3.4 8.3-8 9-4.6-.7-8-4.5-8-9V6z M9 12l2 2 4-4" },
                commands.stdMenu("tools")]
        entries: () => {
            const p = win.page, f = Check.first, r = Check.result
            const files = Check.found.files || []
            const one = files.length === 1
            const getting = f.getting === true
            const noVirus = qsTr("No known virus was found")
            const decided = (id, label) => ({ id: id, menu: "check", label: label, enabled: p === "found" && !Check.busy,
                                              reason: p === "found" ? qsTr("Wait for it to finish") : noVirus })
            return [
                ...Check.places.map((x, i) => ({ id: "pick" + i, menu: "file",
                    label: x.key === "file" ? qsTr("Check a File…") : x.key === "folder" ? qsTr("Check a Folder…") : qsTr("Check “%1”").arg(x.name),
                    enabled: p === "pick", reason: qsTr("Finish this check first"), words: x.text || "" })),
                { id: "get", menu: "check", label: Check.what.name ? qsTr("Get It and Check") : qsTr("Get It"),
                  enabled: p === "first" && !getting && f.can !== false, words: qsTr("download list clamav try again"),
                  reason: p !== "first" ? qsTr("The list of known viruses is here") : getting ? qsTr("Fetching it now") : qsTr("It can’t be fetched now") },
                { id: "stopGetting", menu: "check", label: qsTr("Stop Fetching"), enabled: p === "first" && getting, reason: qsTr("Nothing is being fetched") },
                { id: "stop", menu: "check", label: qsTr("Stop Checking"), enabled: p === "checking", reason: qsTr("Nothing is being checked") },
                { id: "hide", menu: "check", label: qsTr("Hide"), enabled: p === "checking", reason: qsTr("Nothing is being checked"),
                  words: qsTr("background away go on working") },
                { separator: true, menu: "check" },
                decided("lockAway", one ? qsTr("Lock It Away") : qsTr("Lock Them Away")),
                decided("deleteFound", one ? qsTr("Delete It") : qsTr("Delete Them")),
                decided("leaveThere", one ? qsTr("Leave It There") : qsTr("Leave Them There")),
                { id: "showInFiles", menu: "check", label: qsTr("Show in Files"), enabled: p === "found" && one,
                  reason: p === "found" ? qsTr("Only for a single file") : noVirus },
                { separator: true, menu: "check" },
                { id: "again", menu: "check", label: p === "trouble" ? qsTr("Try Again") : qsTr("Check Again"),
                  enabled: p === "trouble" || (p === "none" && !!r.again), reason: qsTr("Nothing to check again") },
                { id: "eject", menu: "check", label: qsTr("Eject the Stick"), enabled: p === "none" && !!r.eject && !Check.busy,
                  reason: qsTr("No stick to eject"), words: qsTr("usb unplug") },
                { id: "openOnce", menu: "check", label: qsTr("Open Just This Once…"), enabled: p === "none" && !!r.onceTitle,
                  reason: qsTr("Not offered for this check"), words: qsTr("throwaway locker sandbox not sure") },
                { id: "securityCenter", menu: "tools", label: qsTr("Security Center"), enabled: p === "none" && !!r.away,
                  reason: qsTr("Only after locking a file away"), words: qsTr("locked away quarantine") },
                { id: "how", menu: "help", label: qsTr("How the Virus Check Works"), checked: p === "how" }
            ]
        }
        onTriggered: (id) => win.run(id)
    }

    Item {
        anchors.fill: parent
        focus: true
        Keys.onEscapePressed: Check.close()
        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            radius: win.radius
            active: win.active
            maximized: win.full
            onCloseClicked: Check.close()
            onMinimizeClicked: WindowControl.minimize(win)
            onMaximizeClicked: WindowControl.toggleMaximize(win)
            onDragStarted: WindowControl.startMove(win)
            commands: commands
        }
        Panel {
            id: panel
            x: win.t.panelGap; y: titleBar.height + (win.t.titleClear ? 0 : win.t.panelGap)
            width: parent.width - 2 * win.t.panelGap
            height: parent.height - y - win.t.panelGap
            Loader {
                id: pages
                anchors.fill: parent
                focus: true
                source: ({ pick: "PickPage.qml", first: "FirstPage.qml", checking: "CheckingPage.qml", none: "NonePage.qml", found: "FoundPage.qml", trouble: "TroublePage.qml", how: "HowPage.qml" })[win.page] || ""
                onLoaded: item.focus = true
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
    }
}
