import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.App

// Travel: pack for a trip in five steps, see what's at home, unpack again.
// One window; the work goes on without it (zirah-travel-engine).
Window {
    id: win
    // What it was opened for: "" (whatever comes next), "home" (unpack), "inside"
    property string wish: TravelStart.sample === "unpack" ? "home" : TravelStart.sample === "inside" ? "inside" : TravelStart.page
    property string step: "pack"                   // pack, keys, where (while nothing has begun)
    property bool sealedNow: TravelStart.sample === "ready"     // packed in this window: the last step, with "Turn off now"
    property bool forget: false                    // "Go on" was asked on a stopped trip: back to the steps
    property string pickedCopy: ""                 // the copy "Unpack from it…" was asked for, and its drive
    property string pickedDrive: ""
    readonly property string phase: Travel.live.phase || ""
    readonly property bool known: Travel.live.phase !== undefined
    property string before: ""
    readonly property string page: {
        if (!known) return ""
        if (TravelStart.sample === "keys" || TravelStart.sample === "where") return TravelStart.sample
        if (phase === "packing") return forget && Travel.live.working !== true ? step : "seal"
        if (phase === "leaving" || phase === "sweeping") return "seal"
        if (phase === "arriving") return "home"
        if (phase === "away") return wish === "home" || wish === "inside" ? wish : "ready"
        if (phase === "home") return wish === "" || wish === "done" || wish === "home" ? "done" : wish === "copy" ? "home" : step
        return wish === "home" || wish === "copy" ? "home" : step
    }
    property alias plan: plan
    property alias menu: menu
    readonly property bool small: page === "home" || page === "done" || page === "inside"
    readonly property int roomW: Math.max(760, Screen.width - 40)
    readonly property int roomH: Math.max(480, Screen.height - 110)
    readonly property int wantW: Math.min(roomW, small ? 880 : 1068)
    readonly property int wantH: Math.min(roomH, Math.round((small ? 664 : 752) + (Theme.textScale - 1) * 160))
    function fit() { if (win.visibility !== Window.Maximized && win.visibility !== Window.FullScreen) { win.width = wantW; win.height = wantH } }
    width: 1068; height: 752
    minimumWidth: Math.min(860, roomW); minimumHeight: Math.min(480, roomH)
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: page === "home" || page === "done" ? qsTr("Welcome home") : phase === "away" ? qsTr("Travel") : qsTr("Pack for a trip")
    onWantWChanged: fit()
    onWantHChanged: fit()
    Component.onCompleted: {
        fit(); Travel.follow = true; Travel.lookAround()
        if (TravelStart.sample !== "") {           // (made up, for pictures)
            plan.from({ place: { kind: "drive", driveUuid: "AA" }, folders: ["Taxes", "Work", "Pictures/Family"], accounts: ["mail:b", "clouds", "sites"], come: [], back: "2027-01-14" })
            plan.picked = false; plan.suggest()
        }
    }

    Plan { id: plan }
    function go(to) {
        if (to === "home" || to === "inside" || to === "ready") { wish = to === "ready" ? "" : to; return }
        if (phase === "home") wish = "new"
        step = to
    }
    function askBack() { back.open() }
    function askPaper() { paper.open() }
    function askEmpty() {
        confirm.ask(Travel.trip.placeKind === "drive" ? qsTr("Empty the drive’s copy?") : qsTr("Forget the copy?"),
                    Travel.trip.placeKind === "drive" ? qsTr("The sealed copy of this trip goes from “%1”. Your other files on it stay. Have a look first that everything is back.").arg(Travel.trip.place || "")
                                                      : qsTr("Zirah forgets where it is. It doesn’t delete anything on other computers: you do that yourself."),
                    Travel.trip.placeKind === "drive" ? qsTr("Empty it") : qsTr("Forget it"), () => Travel.empty())
    }
    function seal() { forget = false; sealedNow = true; Travel.pack(plan.toJson(), plan.password) }
    /** Again after a stop: with the password still here, or asked for once more. */
    function goOn() {
        if (phase !== "packing") { Travel.goOn(); return }
        if (Travel.live.plan) plan.from(Travel.live.plan)
        if (plan.password !== "" && sealedNow) { seal(); return }
        plan.password = ""
        step = "where"; forget = true
    }
    // The password isn't needed once everything has been compared
    onPhaseChanged: {
        if (phase !== "packing" && phase !== "") plan.password = ""
        if (phase === "home" && (wish === "home" || before === "arriving" && wish === "copy")) wish = "done"
        // Unpacked from another window ("Welcome home" opens by itself): this one's "You're packed" is over
        else if (before === "away" && (phase === "arriving" || phase === "home") && wish === "") win.close()
        before = phase
    }

    // ---- every command in one list (src/ui/CommandList.qml): the menu button and F10,
    // the top bar's menus, search and the check. A step's own state is its page's.
    function run(id) {
        const p = pages.item
        switch (id) {
        case "back":
            if (page === "keys") go("pack")
            else if (page === "where") { Travel.clearProblem(); go(plan.keysStay ? "keys" : "pack") }
            else if (page === "inside") go("ready")
            break
        case "next":
            if (page === "pack" && plan.something) go(plan.keysStay ? "keys" : "where")
            else if (page === "keys" && Travel.passwordsRead) go("where")
            break
        case "tripName": askBack(); break
        case "openPasswords": Travel.readPasswords(); break
        case "bringAll": plan.keysStay = false; go("where"); break
        case "bringAnother": if (page === "keys" && p) p.bringAnother(); break
        case "seal": askPaper(); break
        case "stopSealing": if (page === "seal" && p) p.stopNow(); break
        case "giveUp": Travel.giveUp(); break
        case "goOn": goOn(); break
        case "takeOut": Travel.eject(); break
        case "fetchFile": go("inside"); break
        case "turnOff": Travel.turnOff(); break
        case "imHome": go("home"); break
        case "unpack": if (page === "home" && p) p.go(); break
        case "emptyCopy": askEmpty(); break
        }
    }
    CommandList {
        id: commands
        window: win
        appName: qsTr("Travel")
        helpAbout: "app:org.zirah.Travel"
        menus: [commands.stdMenu("go"), { id: "trip", title: qsTr("Trip"), icon: "M4 8h16v12H4z M9 8V5h6v3 M8 8v12 M16 8v12" }]
        entries: () => {
            const p = pages.item
            const at = (name) => win.page === name && !!p
            const notStep = qsTr("Not at this step")
            const sealing = at("seal") ? p : null
            const ready = at("ready") ? p : null
            return [
                { id: "back", menu: "go", label: qsTr("Back"), enabled: ["keys", "where", "inside"].includes(win.page), reason: notStep },
                { id: "next", menu: "go", label: win.page === "pack" && plan.keysStay ? qsTr("Next: Passwords") : qsTr("Next: Where It Waits"),
                  enabled: win.page === "pack" ? plan.something : win.page === "keys" && Travel.passwordsRead,
                  reason: win.page === "pack" ? qsTr("Pick something to leave at home first") : win.page === "keys" ? qsTr("Open your passwords first") : notStep },
                { id: "tripName", menu: "trip", label: qsTr("Trip Name and Day Back…"), enabled: win.page === "pack", reason: notStep, words: qsTr("return date when") },
                { separator: true, menu: "trip" },
                { id: "openPasswords", menu: "trip", label: qsTr("Open Your Passwords…"), enabled: win.page === "keys" && !Travel.passwordsRead,
                  reason: win.page === "keys" ? qsTr("They’re open") : notStep, words: qsTr("keys unlock") },
                { id: "bringAll", menu: "trip", label: qsTr("Bring All Passwords"), enabled: win.page === "keys" && !Travel.passwordsRead,
                  reason: win.page === "keys" ? qsTr("Pick them in the list") : notStep, words: qsTr("keys") },
                { id: "bringAnother", menu: "trip", label: qsTr("Bring Another Password…"), enabled: at("keys") && Travel.passwordsRead && plan.keysHome > 0,
                  reason: win.page !== "keys" ? notStep : !Travel.passwordsRead ? qsTr("Open your passwords first") : qsTr("They all come along"), words: qsTr("keys add") },
                { separator: true, menu: "trip" },
                { id: "seal", menu: "trip", label: qsTr("Seal and Take It Off…"), enabled: at("where") && plan.placed && p.strength >= 2,
                  reason: win.page === "where" ? qsTr("Pick where it waits and a strong password") : notStep, words: qsTr("pack encrypt leave") },
                { id: "stopSealing", menu: "trip", label: qsTr("Stop. Nothing Has Left Yet"), enabled: !!sealing && sealing.working && sealing.stage <= 2 && !sealing.stopping,
                  reason: qsTr("Nothing to stop now") },
                { id: "giveUp", menu: "trip", label: qsTr("Give Up. Everything Stays Here"),
                  enabled: !!sealing && !sealing.working && sealing.stage <= 2 && sealing.live.phase === "packing", reason: qsTr("Only after stopping") },
                { id: "goOn", menu: "trip", label: qsTr("Go On"), enabled: !!sealing && !sealing.working && sealing.live.phase !== undefined && sealing.live.phase !== "",
                  reason: qsTr("Only after stopping") },
                { separator: true, menu: "trip" },
                { id: "takeOut", menu: "trip", label: ready && ready.second ? qsTr("Take the Drives Out") : qsTr("Take the Drive Out"),
                  enabled: !!ready && ready.drive && ready.just && !ready.out, reason: qsTr("Only right after packing onto a drive"), words: qsTr("eject unplug") },
                { id: "fetchFile", menu: "trip", label: qsTr("Fetch a File…"), enabled: !!ready && !ready.drive,
                  reason: ready ? qsTr("Not from a drive left at home") : notStep, words: qsTr("get one file") },
                { id: "turnOff", menu: "trip", label: qsTr("Turn Off Now…"), enabled: !!ready && ready.just, reason: qsTr("Only right after packing"),
                  words: qsTr("shut down power") },
                { id: "imHome", menu: "trip", label: qsTr("I’m Home…"), enabled: !!ready && !ready.just,
                  reason: ready ? qsTr("Only once you’re away") : notStep, words: qsTr("back unpack return") },
                { id: "unpack", menu: "trip", label: at("home") && p.live.phase === "arriving" ? qsTr("Go On Unpacking") : qsTr("Unpack", "after a trip: put the computer back as it was before travel mode"),
                  enabled: at("home") && p.canUnpack, reason: win.page === "home" ? qsTr("Type the trip’s password first") : notStep, words: qsTr("home back return") },
                { id: "emptyCopy", menu: "trip", label: at("done") && !p.drive ? qsTr("Forget the Copy…") : at("done") && p.second ? qsTr("Empty the Drives’ Copies…") : qsTr("Empty the Drive’s Copy…"),
                  enabled: at("done") && p.trip.phase === "home", reason: notStep, words: qsTr("delete erase") }
            ]
        }
        onTriggered: (id) => win.run(id)
    }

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

    Item {
        anchors.fill: parent
        WindowBackdrop { anchors.fill: parent; radius: win.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: win.title
            clear: true
            radius: win.radius
            active: win.active
            maximized: win.full
            onCloseClicked: win.close()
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
                Component.onCompleted: show()
                function show() {
                    const f = ({ pack: "PackPage.qml", keys: "KeysPage.qml", where: "WherePage.qml", seal: "SealPage.qml", ready: "ReadyPage.qml", home: "HomePage.qml", done: "DonePage.qml", inside: "InsidePage.qml" })[win.page]
                    if (f) setSource(f, { win: win })
                    else source = ""
                }
                Connections { target: win; function onPageChanged() { pages.show() } }
                onLoaded: item.focus = true
            }
            Line { visible: !win.known; anchors.centerIn: parent; width: parent.width - 80; horizontalAlignment: Text.AlignHCenter; text: Travel.problem; soft: true }
            BackSheet { id: back; anchors.fill: parent; plan: win.plan }
            PaperSheet { id: paper; anchors.fill: parent; plan: win.plan; onReady: win.seal() }
            ConfirmDialog { id: confirm }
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
        ContextMenu { id: menu; anchors.fill: parent; z: 120 }
    }
}
