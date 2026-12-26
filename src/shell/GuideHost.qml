import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell
import "help/Pages.js" as Pages
import "CpItems.js" as CpItems

// The tour and "Show me on my screen" (docs/design.md "The tour and Zirah
// Help"). The professor says what to do, rings the real thing, and the person
// does it. Nothing is dimmed or held back; his card goes when it's told to.
//
// The tour is offered once to a person who is new here (shell.cpp: "tour"), a
// moment after the desktop is up, and "Not now" ends it for good; it waits in
// Help. Each of its five things can be done by the person or with "Do it for
// me". Show me only points: it opens the place a page is about (an app, a page
// of Control Panel) and never presses or changes anything there.
Item {
    id: host
    objectName: "guideHost"
    property var bar: null               // TopBar.qml
    property var dock: null
    property var launcher: null
    property var quick: null             // the quick panel's window (Popup.qml)
    property var screenSize: Qt.size(1280, 800)
    readonly property bool him: Shell.prefs["professor.show"] !== false

    // ---- what's on ----
    property string mode: ""             // "", tour, show, folders
    property real step: 0                // the tour: 0 hello, 1 to 5, n.5 praise, 6 the end, -1 as you like
    property var page: null              // the Help page being shown, and which of its steps
    property int at: 0
    property bool done: false            // its last thing was pressed
    readonly property int last: him ? 5 : 4
    Binding { target: Guide; property: "busy"; value: host.mode !== "" }
    Binding { target: Guide; property: "wantsFace"; value: host.mode === "tour" && host.step === 5 }

    readonly property var corner: mode === "tour" && step >= 1 && step < 6 ? tourCard : mode === "show" ? showCard : null
    readonly property var middle: mode === "tour" && (step === 0 || (step === 6 && !him)) ? (step === 0 ? helloCard : endCard)
                                : mode === "folders" && !him ? foldersCard : null
    readonly property var up: mode === "tour" && him && (step === 6 || step === -1) ? (step === 6 ? endCard : laterCard)
                            : mode === "folders" && him ? foldersCard : null

    // ---- the tour ----
    property int theirs: 0               // the window they opened
    property int other: 0                // the one beside it
    property var was: ({})               // where theirs was when the drag began
    property bool typing: false          // "Do it for me" types
    readonly property string firstName: String(Shell.fullName || Shell.userName || "").split(" ")[0]
    readonly property var helloCard: ({
        move: "hello", title: firstName ? qsTr("Hello, %1.").arg(firstName) : qsTr("Hello."),
        body: him ? qsTr("Shall I show you around? Five small things, about a minute. I point, you do them.")
                  : qsTr("Shall I show you around? Four small things, about a minute. A circle shows where, you do them."),
        buttons: [{ key: "go", label: qsTr("Show me around"), primary: true }, { key: "later", label: qsTr("Not now") }]
    })
    readonly property var laterCard: ({
        move: "calm", title: qsTr("As you like."), body: qsTr("I’m up here whenever you want me. The tour waits in Help."),
        buttons: [{ key: "bye", label: qsTr("Good"), primary: true }]      // "Not now" is the answer: no asking again
    })
    readonly property var endCard: ({
        move: "happy", title: qsTr("That’s all you need to start."),
        body: him ? qsTr("The rest is in Help. Press F1 in any app and it opens at the right page, or ask me here.")
                  : qsTr("The rest is in Help. Press F1 in any app and it opens at the right page."),
        buttons: [{ key: "help", label: qsTr("Open Help"), primary: true }, { key: "bye", label: qsTr("Done") }]
    })
    readonly property string theirName: windowOf(theirs).name || qsTr("the window")
    readonly property string otherName: windowOf(other).name || ""
    readonly property var tourCard: {
        const n = Math.floor(step), praise = step !== n
        const words = [null,
            [qsTr("Everything starts at the shield"), qsTr("Click it, in the top left corner. The Super key does the same.")],
            [qsTr("Type a few letters"), qsTr("Try “notes” and press Enter. It finds apps, settings and your own files.")],
            [qsTr("Put windows side by side"), (otherName ? qsTr("I opened %1 as well.").arg(otherName) + " " : "")
                + qsTr("Take %1 by its title and drag it to the left edge.").arg(theirName) + " " + qsTr("Super and the left arrow do the same.")],
            [qsTr("The signs hold the switches"), qsTr("Click them. Wi-Fi, sound, brightness and quiet time are in there.")],
            [qsTr("And this is me"), qsTr("Click my face whenever you’re stuck, and ask.") + " "
                + (Shell.prefs["sheet.hold"] === "off" ? qsTr("Super and F1 do the same.") : qsTr("To see what each key does, hold Super for %1 seconds.").arg(Say.digits(String(Shell.prefs["sheet.hold"] || "5"))))]][Math.max(1, Math.min(5, n))]
        if (praise)
            return { move: "happy", praise: true, steps: [n, last], title: [, qsTr("There it is."), qsTr("Anything opens that way."), qsTr("Half the screen each."), qsTr("All in one place.")][n] || "",
                     body: "", buttons: [] }
        return { move: "draws", steps: [n, last], title: words[0], body: words[1],
                 buttons: [{ key: "do", label: qsTr("Do it for me") }, { key: "later", label: qsTr("End the tour") }] }
    }

    // ---- the home folders' names, after a language change (homefolders.cpp) ----
    // Asked once at a sign-in, never at the one with the tour; "Keep these
    // names" holds until the language changes again.
    property var folders: []             // [{ key, from, to }]
    property var stayed: null            // renamed: the names that stayed
    property bool askedFolders: false
    function folderList() {
        // A pair is never split over two lines. Read from the right, each pair and the list are
        // right-to-left isolates: the arrow then points from the old name to the new one,
        // whatever letters the names are in (Dokument ← دستاویزات, read from the right)
        const rtl = Say.rightToLeft
        const nb = s => s.replace(/ /g, "\u00a0")   // (ڈاؤن لوڈز, Área de Trabalho)
        const pair = f => rtl ? "\u2067" + nb(f.from) + "\u00a0←\u00a0" + nb(f.to) + "\u2069" : "\u2066" + nb(f.from) + "\u00a0→\u00a0" + nb(f.to) + "\u2069"
        const shown = folders.slice(0, 3).map(pair).join(Guide.listComma())
        const list = folders.length > 3 ? qsTr("%1 and %n more", "", folders.length - 3).arg(shown) : shown
        return rtl ? "\u2067" + list + "\u2069" : list
    }
    readonly property var foldersCard: stayed === null ? ({
        move: "calm", title: qsTr("Your folders have names in another language."),
        body: qsTr("Shall I rename them? %1. What’s in them stays in them.").arg(folderList()),
        buttons: [{ key: "rename", label: qsTr("Rename them"), primary: true }, { key: "keepNames", label: qsTr("Keep these names") }]
    }) : ({
        move: "happy", title: qsTr("Renamed."),
        body: stayed.length ? qsTr("All but %1: a folder with its new name has files in it already, so it keeps its name.").arg(stayed.join(", "))
                            : qsTr("Everything in them is where it was, and Files knows the new names."),
        buttons: [{ key: "bye", label: qsTr("Good"), primary: true }]
    })

    function windowOf(id) { for (const w of Shell.windows) if (w.id === id) return w; return ({}) }
    function startTour() {
        Guide.clear()
        Shell.closePanels()
        mode = "tour"; step = 0; theirs = 0; other = 0; page = null
        Shell.setPref("tour", "done")     // asked once, whatever the answer
        askedFolders = true               // (one question a sign-in)
    }
    function ok(n) {
        if (mode !== "tour" || step !== n) return
        typing = false
        if (n >= last) { step = 6; return }
        step = n + 0.5
        onward.restart()
    }
    Timer {
        id: onward
        interval: 1500
        onTriggered: {
            if (host.mode !== "tour" || host.step === Math.floor(host.step)) return
            const n = Math.ceil(host.step)
            if (n === 3) host.beside()
            if (n === 4 || n === 5) Shell.closePanels()
            host.step = n
        }
    }
    // Something beside their window, to see what side by side means
    function beside() {
        const mine = windowOf(theirs)
        if (!mine.id) { const l = Shell.windows.filter(w => !w.minimized); if (l.length) theirs = l[l.length - 1].id }
        const want = windowOf(theirs).app === "org.zirah.Files" ? "org.zirah.Notes" : "org.zirah.Files"
        const open = Shell.windows.filter(w => w.app === want && w.id !== theirs)
        other = open.length ? open[0].id : 0
        if (!other) { waitFor = want; Shell.launch(want) }
        was = windowOf(theirs)
        front.restart()
    }
    property string waitFor: ""
    // Theirs stays in front of the one that just opened
    Timer { id: front; interval: 400; repeat: true; property int tries: 0
        onTriggered: {
            if (++tries > 15 || host.step !== 3) { stop(); tries = 0; return }
            if (host.other && host.theirs) { Shell.focusWindow(host.theirs); stop(); tries = 0 }
        }
    }
    readonly property bool isLeft: {
        const w = windowOf(theirs), s = screenSize
        return w.id !== undefined && w.x <= 12 && w.width > s.width * 0.3 && w.width < s.width * 0.7 && w.height > s.height * 0.6
    }
    onIsLeftChanged: leftSoon.restart()
    // (the drag passes through the edge: only once it stays)
    Timer { id: leftSoon; interval: 350; onTriggered: if (host.isLeft && host.mode === "tour" && host.step === 3) { if (host.other) Shell.snapWindow(host.other, "r"); host.ok(3) } }

    property int count: 0
    Connections {
        target: Shell
        function onWindowsChanged() {
            const l = Shell.windows
            if (host.waitFor) for (const w of l) if (w.app === host.waitFor && w.id !== host.theirs) { host.other = w.id; host.waitFor = "" }
            // Anything opened from the search is right, whatever it is
            if (host.mode === "tour" && host.step === 2 && l.length > host.count) {
                const fresh = l.filter(w => !host.known.includes(w.id))
                if (fresh.length) { host.theirs = fresh[fresh.length - 1].id; host.ok(2) }
            }
            if (host.step !== 2) host.remember()
            host.look()
        }
        function onOpenPanelChanged() {
            if (host.mode === "tour") {
                if (host.step === 1 && Shell.openPanel === "launcher") { host.remember(); host.ok(1) }
                else if (host.step === 4 && Shell.openPanel === "quick") host.ok(4)
                else if ((host.step === 6 || host.step === -1) && Shell.openPanel !== "") host.stop()     // on their own way
            } else if (host.mode === "show" && host.place && host.place.bar && Shell.openPanel !== "") host.hit()
            host.look()
        }
    }
    property var known: []
    function remember() { known = Shell.windows.map(w => w.id); count = known.length }

    // "Do it for me"
    function doIt() {
        if (step === 1) Shell.openPanel = "launcher"
        else if (step === 2) { typing = true; letters.n = 0; if (Shell.openPanel !== "launcher") Shell.openPanel = "launcher"; letters.restart() }
        else if (step === 3) Shell.snapWindow(theirs, "l")
        else if (step === 4) Shell.openPanel = "quick"
        else if (step === 5) ok(5)
    }
    Timer {
        id: letters
        property int n: 0
        interval: n === 0 ? 450 : n > 5 ? 700 : 140
        repeat: true
        onTriggered: {
            if (!host.typing || host.step !== 2 || !host.launcher) { stop(); return }
            ++n
            if (n <= 5) host.launcher.typeText("notes".slice(0, n))
            else { stop(); host.launcher.enter(false) }
        }
    }

    // ---- "Show me on my screen" ----
    // One after another, only the steps that have a place
    readonly property var steps: page ? Pages.shown(page) : []
    readonly property var place: mode === "show" && page && page.steps[at] ? page.steps[at].at || null : null
    readonly property var showCard: {
        if (!page) return null
        const more = steps.some(i => i > at), s = page.steps[at]
        if (done) return { move: "happy", title: qsTr("There it is."), body: page.note,
                           buttons: [{ key: "back", label: qsTr("Back to Help"), primary: true }, { key: "bye", label: qsTr("Done") }] }
        const buttons = []
        if (more) buttons.push({ key: "next", label: qsTr("Next"), primary: true })
        buttons.push({ key: "back", label: qsTr("Back to Help"), primary: !more })
        buttons.push({ key: "bye", label: qsTr("Close") })
        return { move: "draws", title: page.q, body: s.t, buttons: buttons, steps: steps.length > 1 ? [steps.indexOf(at) + 1, steps.length] : [0, 0],
                 say: s.t + " " + (where(s.at) || "") }
    }
    // Said to the screen reader: what the circle is around
    function where(p) {
        if (!p) return ""
        const name = p.item || (p.find || [])[0] || p.quick || ""
        // ("Give it back@@the lent computer": the words without their translation note)
        return name ? qsTr("The circle is around %1.").arg(String(name).replace(/@@.*/, "").replace("…", "")) : ""
    }
    function showPage(id, from) {
        const p = Pages.byId(id)
        if (!p) return
        const can = Pages.shown(p)
        if (!can.length) return
        Guide.clear()
        Shell.closePanels()
        page = p
        done = false
        mode = "show"
        go(can.includes(from) ? from : can[0])
    }
    function go(i, byHand) {
        at = i
        const p = page.steps[i].at
        // Their own click is already opening it: only opened here if nothing comes
        late.stop()
        if (byHand && p && (p.files || p.app) && !theirWindow(p)) late.restart()
        else prepare(p)
        look()
    }
    Timer { id: late; interval: 4000; onTriggered: if (host.mode === "show" && !host.done && !host.theirWindow(host.place)) host.prepare(host.place) }
    function theirWindow(p) {
        if (!p) return null
        if (!p.files) return Shell.windows.find(w => w.app === p.app) || null
        const trash = qsTr("Trash"), where = w => w.title.replace(/ — [^—]*$/, "")
        // Places without files of your own, where there's no New Folder button either
        const bare = [trash, qsTr("Applications"), qsTr("Recent"), qsTr("Network"), qsTr("Computer"), qsTr("Cloud drives"), qsTr("Recently deleted")]
        const good = Shell.windows.filter(w => w.app === "org.zirah.Files"
                                          && (p.files === "trash" ? where(w) === trash : p.files === "side" || !bare.includes(where(w))))
        return good.find(x => x.focused) || good[0] || null
    }
    // The place itself, opened as the person would: nothing in it is touched
    function prepare(p) {
        if (!p) return
        if (p.cp) Shell.launchArgs("org.zirah.ControlPanel", ["--page", "home"])
        else if (p.page) Shell.openSettingsPage(p.page)
        else if (p.files) openFiles(p)
        else if (p.app) Shell.launchOrFocus(p.app)
        else if (p.snap && Shell.windows.filter(w => !w.minimized).length === 0) Shell.launch("org.zirah.Files")
    }
    // A window of Files that has what's shown: the Trash, or a folder with files and a
    // New Folder button (a second window when the first is in the Trash or among the apps)
    function openFiles(p) {
        const w = theirWindow(p)
        if (w) Shell.focusWindow(w.id)
        else if (p.files === "trash") Shell.openTrash()
        else Shell.launch("org.zirah.Files")     // (its home folder)
    }
    function hit() {
        if (mode !== "show" || done) return
        const next = steps.find(i => i > at)
        pause.next = next === undefined ? -1 : next
        pause.restart()
    }
    Timer { id: pause; property int next: -1; interval: 700
        onTriggered: { if (host.mode !== "show") return; if (next < 0) { host.done = true; Guide.clear(); host.aim = null } else host.go(next, true) } }

    // ---- where the ring goes ----
    // { rect, kind } for the shell's own ring, or null (none, or the app draws it)
    property var aim: null
    signal keysWanted()                 // the card on the screen takes the keyboard (GuideCard.qml)
    function ring(rect, kind) { return rect && rect.width > 0 ? { rect: rect, kind: kind || "ring" } : null }
    function itemIn(window, x, y, item) {
        if (!item) return null
        // (all of it: in a window turned round for Urdu or Pashto its corner 0,0 is at the right)
        const p = item.mapToItem(null, 0, 0, item.width, item.height)
        return Qt.rect(Math.round(x + p.x), Math.round(y + p.y), Math.round(p.width), Math.round(p.height))
    }
    readonly property real launcherX: launcher ? Math.round((screenSize.width - launcher.width) / 2) : 0
    readonly property real launcherY: Shell.barHeight + 28
    // (Quick settings hang from the bar's right end; from its left one when the
    // desktop is turned round for Urdu or Pashto: src/language)
    readonly property real quickX: quick ? (Say.rightToLeft ? 6 : screenSize.width - quick.width - 6) : 0
    readonly property real quickY: Shell.barHeight + 4
    function panelUp(w) { return w && w.visible && w.sized !== false }
    function look() {
        let a = null, hear = null, app = null
        const inLauncher = words => {
            if (!panelUp(launcher) || Shell.openPanel !== "launcher") return null
            return Guide.find(launcher, words)
        }
        if (mode === "tour") {
            if (step === 1) a = ring(bar.guideRect("start"))
            else if (step === 2) {
                if (Shell.openPanel === "launcher") a = ring(panelUp(launcher) ? itemIn(launcher, launcherX, launcherY, launcher.guideField) : null, "line")
                else if (!onward.running) a = ring(bar.guideRect("start"))
            } else if (step === 3) {
                const w = windowOf(theirs)
                // Gone once they've taken hold of it
                if (w.id !== undefined && !isLeft && Math.abs(w.x - (was.x ?? w.x)) < 6 && Math.abs(w.y - (was.y ?? w.y)) < 6)
                    a = ring(Qt.rect(w.x, w.y + 4, w.width, 26), "arrow")
            } else if (step === 4) a = ring(bar.guideRect("quick"))
            else if (step === 5) a = ring(bar.guideRect("face"))
        } else if (mode === "show" && !done && place) {
            const p = place
            if (p.bar) a = ring(bar.guideRect(p.bar))
            else if (p.dock) { hear = dock.guideItem(p.dock) || dock.guideItem("all"); a = ring(dock.guideRect(p.dock) || dock.guideRect("all")) }
            else if (p.over) a = ring(bar.guideRect("over"))
            else if (p.start !== undefined) {
                if (Shell.openPanel !== "launcher") a = ring(bar.guideRect("start"))
                else {
                    const row = p.hit && launcher.query.trim().length > 1 ? inLauncher([p.hit]) : null
                    if (row) hear = row
                    a = row ? ring(itemIn(launcher, launcherX, launcherY, row)) : panelUp(launcher) ? ring(itemIn(launcher, launcherX, launcherY, launcher.guideField), "line") : null
                }
            } else if (p.quick) {
                if (Shell.openPanel !== "quick") a = ring(bar.guideRect("quick"))
                else if (panelUp(quick)) {
                    const tile = Guide.find(quick, p.quick === "Wi-Fi" ? ["Wi-Fi", "Network"] : [p.quick])
                    hear = tile
                    a = ring(itemIn(quick, quickX, quickY, tile))
                }
            } else if (p.snap) {
                const open = Shell.windows.filter(w => !w.minimized)
                const w = open.find(x => x.focused) || open[open.length - 1]
                if (w && w.x > 12) a = ring(Qt.rect(w.x, w.y + 4, w.width, 26), "arrow")
            } else if (p.cp) app = ["org.zirah.ControlPanel", [(CpItems.byId(p.cp) || {}).label || ""]]
            else if (p.page) app = ["org.zirah.ControlPanel", p.find || []]
            else if (p.files) app = ["org.zirah.Files", p.files === "item" ? ["#guideFile"] : p.files === "menu" || p.files === "trash" ? [p.item, p.on === "room" ? "#guideRoom" : "#guideFile"] : [p.item]]
            else if (p.app && p.find) app = [p.app, p.find]
        }
        if (app) Guide.markInApp(app[0], app[1])
        else { if (mode !== "show" || !place || !(place.cp || place.page || place.files || place.app)) Guide.clear(); if (hear) Guide.listen(hear) }
        if (JSON.stringify(a) !== JSON.stringify(aim)) aim = a
    }
    // The card stands at the right. When what's marked is under it, at the left
    // (the other way round for Urdu and Pashto; cardLeft is "the other corner")
    readonly property rect marked: {
        if (aim && aim.kind !== "line") return aim.rect
        const p = Guide.placed, w = p.app ? Shell.windows.find(x => x.app === p.app && x.focused) || Shell.windows.find(x => x.app === p.app && !x.minimized) : null
        return w ? Qt.rect(w.x + p.x, w.y + p.y, p.width, p.height) : Qt.rect(0, 0, 0, 0)
    }
    function under(r, left) {      // the card and some air around it, as GuideCard.qml places it
        const w = him ? 460 : 380, x = left ? 0 : screenSize.width - w - 28
        return r.width > 0 && r.x < x + w + 28 && r.x + r.width > x && r.y + r.height > screenSize.height - 400
    }
    // (the card's own corner is the bottom left on a desktop turned round)
    readonly property bool cardLeft: Say.rightToLeft ? under(marked, true) && !under(marked, false) : under(marked, false) && !under(marked, true)
    Binding { target: host.dock; property: "held"; value: host.mode === "show" && !host.done && host.place !== null && host.place !== undefined && host.place.dock !== undefined }
    onStepChanged: look()
    onModeChanged: look()
    // Things move and open by themselves: windows, tiles, panels
    Timer { interval: 300; repeat: true; running: host.mode === "show" || (host.mode === "tour" && host.step >= 1 && host.step < 6); onTriggered: host.look() }

    Connections {
        target: Guide
        function onPressed() { host.hit() }
        function onShowRequested(id, step) { host.showPage(id, step) }
        function onTourRequested() { host.startTour(); host.keysWanted() }
        function onFaceClicked() { host.ok(5) }
        // Super+F1: the card that's up gets the keyboard; at the last step it's as good as
        // a click on his face; otherwise Ask Professor (Help, with him switched off)
        function onKeyPressed() {
            if (host.mode === "tour" && host.step === 5) host.ok(5)
            else if (host.middle !== null || host.corner !== null || host.up !== null) host.keysWanted()
            else if (host.him) Shell.togglePanel("professor")
            else Guide.openHelp("")
        }
    }

    function stop() { mode = ""; page = null; folders = []; stayed = null; done = false; typing = false; aim = null; onward.stop(); pause.stop(); late.stop(); Guide.clear() }
    function pressed(key) {
        if (key === "go") { step = 1; theirs = 0; other = 0; Shell.closePanels(); remember() }
        else if (key === "later") { typing = false; onward.stop(); aim = null; Shell.closePanels(); if (him) step = -1; else stop() }
        else if (key === "do") doIt()
        else if (key === "help") { stop(); Guide.openHelp("") }
        else if (key === "bye") { stop(); Shell.closePanels() }
        else if (key === "rename") { const r = Guide.renameFolders(); Shell.foldersMoved(r.moved); stayed = r.stayed }
        else if (key === "keepNames") { Guide.keepFolderNames(); stop() }
        else if (key === "next") { const n = steps.find(i => i > at); if (n !== undefined) go(n) }
        else if (key === "back") { const id = page ? page.id : ""; stop(); Guide.openHelp(id ? "find:" + id : "") }
    }

    // Pictures (zirah-shell's ZIRAH_SHELL_PICTURE_GUIDE): "tour 1.5", "show older 0"
    function picture(what) {
        const w = what.split(" ")
        if (w[0] === "tour") { mode = "tour"; step = Number(w[1]) }
        else if (w[0] === "show") showPage(w[1], Number(w[2] || 0))
    }

    // Offered a moment after the desktop is up, with nothing else going on
    Timer {
        interval: 3500; repeat: true
        running: Shell.prefs["tour"] === "offer" && host.mode === ""
        onTriggered: if (Shell.compositorConnected && Shell.openPanel === "") {
            host.startTour()
            if (Shell.windows.length === 0) host.keysWanted()     // (never out of something they're typing in)
        }
    }
    // The folders' names: a moment after the desktop is up, once a sign-in,
    // when nothing else is going on
    Timer {
        interval: 4500; repeat: true
        running: !host.askedFolders && host.mode === "" && Shell.prefs["tour"] !== "offer"
        onTriggered: if (Shell.compositorConnected && Shell.openPanel === "") {
            host.askedFolders = true
            const list = Guide.foldersToRename()
            if (list.length) { host.folders = list; host.stayed = null; host.mode = "folders" }
        }
    }
    Timer { interval: 15000; running: host.mode === "folders" && host.stayed !== null; onTriggered: host.stop() }
    // "As you like" and the last card go by themselves
    Timer { interval: 12000; running: host.mode === "tour" && host.step === -1; onTriggered: host.stop() }
    Timer { interval: 40000; running: host.mode === "tour" && host.step === 6; onTriggered: host.stop() }
}
