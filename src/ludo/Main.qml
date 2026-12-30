import QtQuick
import QtQuick.Window
import QtMultimedia
import Zirah.Ui
import Zirah.App
import Zirah.Ludo
import "palette.js" as Pal
import "icons.js" as I

// Ludo: at one computer, or with people on the same network (other Zirah
// computers find the game by themselves; phones and any browser join by the
// QR code or the address). The host rolls every dice and checks every move;
// someone who drops off is played by the computer until they're back; only
// names, moves and reactions ever leave this computer.
//
// Pages (the Ludo board's steps): start (games nearby, step 3), New game (1),
// the waiting room (2, with the rules, 6), playing (4, someone dropping off 5)
// and the game won (7).
Window {
    id: root
    width: 1140; height: 800
    minimumWidth: 980; minimumHeight: 700
    visible: true
    color: "transparent"
    flags: Qt.Window | Qt.FramelessWindowHint
    title: qsTr("Ludo")
    property string demo: ""
    Component.onCompleted: {
        if (demo !== "") { Ludo.demo(demo); if (demo === "rules") rulesOpen = true }
        else Ludo.look(true)
    }
    // Games nearby are listened for only while Ludo is in no game of its own
    // (the start page); it sends nothing while it listens
    onRoleChanged: if (demo === "") Ludo.look(role === "")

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
    readonly property var c: Theme.c
    readonly property bool maximized: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property real radius: maximized ? 0 : t.appRadius
    // The board's colours in this look (or wooden)
    readonly property var lu: Pal.make(t.style, Theme.dark, c.square, String(c.text), String(c.bg), String(c.accent), Ludo.wooden)

    readonly property var game: Ludo.state
    readonly property string phase: game.phase || "waiting"
    readonly property string role: Ludo.role
    readonly property string page: role === "" ? "start" : role === "setup" ? "new" : role === "host" && phase === "waiting" ? "room"
                                  : role === "guest" && phase === "waiting" ? "start" : "play"
    property bool rulesOpen: false
    property int lit: -1                 // the piece the keys are on
    // The roll the next move uses: with "Roll all your 6s first" a turn has
    // up to three (6, 6 and one more), used in any order; an index into them
    property int pick: 0
    readonly property var rolls: game.rolls || []
    readonly property var options: game.options || []
    function usableIn(opts, i) { return i >= 0 && i < opts.length && ((opts[i] || {}).movable || []).length > 0 }
    function firstIn(opts) { for (let i = 0; i < opts.length; ++i) if (usableIn(opts, i)) return i; return 0 }
    function canUse(i) { return usableIn(options, i) }
    // The roll the next move uses: the picked one while it moves anything,
    // else the first that does (a binding, so it's never one that's gone)
    readonly property int rollInUse: usableIn(options, pick) ? pick : firstIn(options)
    // What that roll moves (from a host without rolls: its one dice's)
    readonly property var movable: options.length ? ((options[rollInUse] || {}).movable || []) : (game.movable || [])
    readonly property var targets: options.length ? ((options[rollInUse] || {}).targets || []) : (game.targets || [])
    function pickRoll(i) {
        if (!canUse(i)) return
        pick = i
        lit = movable.length ? movable[0] : -1
    }
    function moveWith(piece) { Ludo.move(piece, options.length ? rollInUse : -1) }
    // A piece clicked or tapped on the board. A double-click, or a second
    // tap at once, is one move: the second came before anyone could see the
    // first, and it moved whatever piece was still under the pointer (the
    // next of a stack, closing up) with the turn's next roll ("Roll all your
    // 6s first"). A click after the double-click time is a move of its own.
    property double clickedAt: 0
    function clickMove(piece) {
        const now = Date.now()
        if (now - clickedAt < Qt.styleHints.mouseDoubleClickInterval) return
        clickedAt = now
        moveWith(piece)
    }
    property string rollsSeen: ""

    // ---- words ----
    function colourName(i) { return [qsTr("Red"), qsTr("Green"), qsTr("Yellow"), qsTr("Blue")][i] || "" }
    function levelName(l) { return [qsTr("Easy"), qsTr("Normal"), qsTr("Clever")][l] || qsTr("Normal") }
    function levelNote(l) { return [qsTr("takes its time, often kind"), qsTr("steady, sometimes bold"), qsTr("plays to win")][l] || "" }
    function mine(i) { return Ludo.you.indexOf(i) >= 0 }
    // A seat's player by name: "Amira", "The computer", "Green"
    function seatName(i, s) {
        s = s || (game.seats || [])[i] || {}
        if (s.kind === "computer") return qsTr("The computer")
        if (s.kind === "empty") return qsTr("Empty")
        if (s.name) return s.name
        if (s.kind === "nearby" && !s.filled) return qsTr("open seat")
        return colourName(i)
    }
    // With "(you)" for this computer's own seat
    function seatTitle(i, s) {
        s = s || (game.seats || [])[i] || {}
        const n = seatName(i, s)
        if ((s.kind === "you" && role !== "guest") || (role === "guest" && i === (Ludo.join.you ?? -1))) return qsTr("%1 (you)", "a Ludo player's name: the one reading it").arg(n)
        return n
    }
    function whereText(s) {
        if (s.kind === "computer") return levelName(s.level)
        if (s.kind === "you" || s.kind === "here") return qsTr("this computer")
        if (s.kind === "nearby" && !s.filled) return qsTr("someone joins from another device")
        if (s.via === "phone") return s.device === "browser" ? qsTr("a browser") : qsTr("phone browser")
        return s.device || qsTr("Zirah computer")
    }
    function whereIcon(s) {
        return s.kind === "computer" ? I.P.robot : s.kind === "you" || s.kind === "here" ? I.P.display : s.via === "phone" ? I.P.phone : s.kind === "nearby" && !s.filled ? I.P.wifi : I.P.laptop
    }
    function kindName(k) { return k === "quick" ? qsTr("quick game") : k === "teams" ? qsTr("teams 2 v 2") : qsTr("classic rules") }
    function ago(ms) {
        const s = Math.max(0, Math.round((clock.now - ms) / 1000))
        return s < 10 ? qsTr("just now") : s < 60 ? qsTr("%1 s", "seconds ago").arg(s) : qsTr("%n min", "minutes ago", Math.floor(s / 60))
    }
    function logText(line) {
        const who = seatName(line.c), other = line.o !== undefined ? seatName(line.o) : ""
        switch (line.k) {
        case "out": return qsTr("%1 brought a piece out").arg(who)
        case "sent": return qsTr("%1 sent %2’s piece home").arg(who).arg(other)
        case "home": return qsTr("%1 brought a piece home").arg(who)
        case "star": return qsTr("%1 landed on a star: safe").arg(who)
        case "six": return qsTr("%1 rolled a 6 and went again").arg(who)
        case "three": return qsTr("%1 rolled three 6s: the turn passes").arg(who)
        case "none": return qsTr("%1 rolled but no piece could move").arg(who)
        case "away": return qsTr("%1 went quiet: the computer took %2").arg(who).arg(colourName(line.c))
        case "back": return qsTr("%1 is back").arg(who)
        case "handed": return qsTr("The computer plays for %1 now").arg(who)
        case "slow": return qsTr("%1 waited too long: the computer moved").arg(who)
        case "won": return qsTr("%1 won the game").arg(who)
        case "stopped": return qsTr("The host ended the game")
        }
        return ""
    }
    function reactionText(r) {
        return r === "nice" ? qsTr("Nice!") : r === "luck" ? qsTr("Good luck") : r === "oops" ? qsTr("Oops") : r === "played" ? qsTr("Well played") : ""
    }
    function whyText(w, host) {
        switch (w) {
        case "host": return qsTr("%1 said no this time.").arg(host)
        case "taken": return qsTr("Someone else took that seat. Pick another.")
        case "started": return qsTr("The game has started: nobody new can join it.")
        case "closed": return qsTr("%1 isn’t letting people in now.").arg(host)
        case "code": return qsTr("That code word isn’t right.")
        case "full": return qsTr("The game is full.")
        case "name": return qsTr("Give a first name first.")
        case "wrong": return qsTr("That computer isn’t the one that showed the game, so Ludo didn’t join it.")
        case "reach": return qsTr("Ludo couldn’t reach that computer. Is it on this Wi-Fi, with its waiting room open?")
        case "lost": return qsTr("The host went off the Wi-Fi and didn’t come back.")
        case "left": return ""
        }
        return qsTr("The link to the game closed.")
    }
    function problemText(p) {
        return p === "seats" ? qsTr("At least two seats need a player.") : p === "teams" ? qsTr("Teams need all four seats.") : p
    }

    Item { id: clock; property double now: Date.now(); Timer { interval: 5000; running: true; repeat: true; onTriggered: clock.now = Date.now() } }

    // ---- sounds (made here from sine waves, sounds/make-sounds.py) ----
    SoundEffect { id: rollSound; source: "sounds/roll.wav"; volume: 0.6 }
    SoundEffect { id: stepSound; source: "sounds/step.wav"; volume: 0.5 }
    SoundEffect { id: sentSound; source: "sounds/sent.wav"; volume: 0.6 }
    SoundEffect { id: homeSound; source: "sounds/home.wav"; volume: 0.6 }
    SoundEffect { id: winSound; source: "sounds/win.wav"; volume: 0.7 }
    property int lastRolled: 0
    onGameChanged: {
        // Each roll sounds, two 6s in a row too
        const rolled = (game.stats || {}).rolled || 0
        if (rolled > 0 && rolled !== lastRolled && (game.dice || 0) > 0 && Ludo.sound) rollSound.play()
        lastRolled = rolled
        // New rolls: the first that moves anything is picked. Read from game
        // itself: in this handler the bindings on it may not have caught up
        // yet (found in QEMU: a pick left on a roll that was used)
        const opts = game.options || []
        const seen = JSON.stringify(game.rolls || []) + "/" + game.turn + "/" + rolled + "/" + game.phase
        if (seen !== rollsSeen) { rollsSeen = seen; pick = firstIn(opts) }
        // A move that's no longer there: the keys start again
        const mv = opts.length ? ((opts[usableIn(opts, pick) ? pick : firstIn(opts)] || {}).movable || []) : (game.movable || [])
        if (mv.indexOf(lit) < 0) lit = mv.length ? mv[0] : -1
    }
    Connections {
        target: Ludo
        function onHappened(line) {
            if (!Ludo.sound || root.demo !== "") return
            if (line.k === "sent") sentSound.play()
            else if (line.k === "home") homeSound.play()
            else if (line.k === "won") winSound.play()
            else if (line.k === "out") stepSound.play()
        }
        function onReacted(colour, reaction) { playPage.showReaction(colour, reaction) }
    }

    // ---- commands ----
    Shortcut { sequence: "Ctrl+W"; onActivated: root.close() }
    CommandList {
        id: cmdList
        window: root
        appName: qsTr("Ludo")
        helpAbout: "app:org.zirah.Ludo"
        closeKey: "Ctrl+W"
        menus: [cmdList.stdMenu("view"), { id: "game", title: qsTr("Game"), icon: I.P.dice }]
        entries: () => {
            const playing = root.page === "play" && (root.phase === "roll" || root.phase === "move")
            const host = root.role === "host" || root.role === "local"
            return [
                { id: "newGame", menu: "game", label: qsTr("New Game"), shortcut: "Ctrl+N", enabled: root.role !== "guest" || root.phase === "over",
                  reason: qsTr("Leave this game first"), words: qsTr("start host play") },
                { id: "roll", menu: "game", label: qsTr("Roll the Dice"), shortcut: "Space", enabled: Ludo.myTurn && root.phase === "roll",
                  reason: qsTr("Only on a turn at this computer"), words: qsTr("throw dice") },
                { id: "rules", menu: "game", label: qsTr("Rules"), enabled: root.page === "room" || root.page === "play", reason: qsTr("Only in a game"), words: qsTr("settings switches") },
                { separator: true, menu: "game" },
                { id: "stopLetting", menu: "game", label: qsTr("Stop Letting People In"), enabled: root.role === "host" && Ludo.door.letting === true && root.phase !== "over",
                  reason: qsTr("Only while this computer hosts"), words: qsTr("close door port") },
                { id: "endGame", menu: "game", label: root.role === "guest" ? qsTr("Leave the Game") : qsTr("End Game"), enabled: root.page === "play" || root.page === "room",
                  reason: qsTr("Only in a game"), words: qsTr("quit stop finish") },
                { id: "sound", menu: "view", label: qsTr("Sound"), checked: Ludo.sound, words: qsTr("mute audio") },
                { id: "wooden", menu: "view", label: qsTr("Wooden Board"), checked: Ludo.wooden, words: qsTr("look board colours") },
                { id: "scores", menu: "view", label: qsTr("Forget This Computer’s Scoreboard"), enabled: Ludo.scores.length > 0,
                  reason: qsTr("No scores kept"), words: qsTr("clear scores wins") }
            ]
        }
        onTriggered: (id) => root.run(id)
    }
    function run(id) {
        switch (id) {
        case "newGame": Ludo.newGame(); return
        case "roll": Ludo.roll(); return
        case "rules": rulesOpen = true; return
        case "stopLetting": Ludo.stopLetting(); return
        case "endGame": endAsk(); return
        case "sound": Ludo.sound = !Ludo.sound; return
        case "wooden": Ludo.wooden = !Ludo.wooden; return
        case "scores": Ludo.forgetScores(); return
        }
    }
    function endAsk() {
        if (role === "guest") {
            confirm.ask(qsTr("Leave the game?"), qsTr("The computer plays your pieces from here on."), qsTr("Leave"), () => Ludo.leave())
            return
        }
        if (phase === "over" || phase === "waiting") { Ludo.endGame(); return }
        confirm.ask(qsTr("End this game?"), qsTr("Everyone’s game ends now, and Ludo’s door closes."), qsTr("End Game"), () => Ludo.endGame())
    }
    Shortcut { sequence: "Ctrl+N"; onActivated: root.run("newGame") }

    // The keys on the playing page: Space rolls, the arrows pick a piece, Enter
    // moves it, D picks the next of the turn's rolls
    function key(event) {
        if (page !== "play" || rulesOpen) return
        // A key held down rolls or moves once, not again by itself (Space
        // held a moment rolled, then moved a piece nobody picked)
        if (event.isAutoRepeat && [Qt.Key_Space, Qt.Key_R, Qt.Key_Return, Qt.Key_Enter].indexOf(event.key) >= 0) { event.accepted = true; return }
        const movable = root.movable
        if ((event.key === Qt.Key_Space || event.key === Qt.Key_R) && Ludo.myTurn && phase === "roll") { Ludo.roll(); event.accepted = true; return }
        if (!Ludo.myTurn || phase !== "move" || !movable.length) return
        if (event.key === Qt.Key_D && options.length > 1) {
            for (let k = 1; k < options.length; ++k)
                if (canUse((rollInUse + k) % options.length)) { pickRoll((rollInUse + k) % options.length); break }
            event.accepted = true
            return
        }
        let i = movable.indexOf(lit)
        if (event.key === Qt.Key_Right || event.key === Qt.Key_Down || event.key === Qt.Key_Tab) { lit = movable[(i + 1) % movable.length]; event.accepted = true }
        else if (event.key === Qt.Key_Left || event.key === Qt.Key_Up || event.key === Qt.Key_Backtab) { lit = movable[(i - 1 + movable.length) % movable.length]; event.accepted = true }
        else if (event.key === Qt.Key_Return || event.key === Qt.Key_Enter || event.key === Qt.Key_Space) { moveWith(lit >= 0 ? lit : movable[0]); event.accepted = true }
        else if (event.key >= Qt.Key_1 && event.key <= Qt.Key_4 && movable.indexOf(event.key - Qt.Key_1) >= 0) { moveWith(event.key - Qt.Key_1); event.accepted = true }
    }

    // The keyboard is never left in something hidden. A menu that closed (a
    // seat's Dropdown on the New game page, a player's row), a question
    // answered, a page left with its name field in use, a button gone once
    // it was used: Qt keeps the keyboard there, and the hidden item took
    // Space, Enter and the arrows from the game (the user, 31 Dec 2026: "the
    // Me player cannot roll anymore it always times out"). It goes back where
    // it was before the menu or question, if that's still there, else to the
    // page's keys (frame).
    property Item keysBefore: null   // (set while a menu or a question is open)
    function keysBack() {
        const now = activeFocusItem
        // (not while another window is in front: the window itself holds the
        // keys then, and they come back to what had them)
        if (!active || (now && now !== contentItem && now.visible)) return
        const before = keysBefore
        if (!menu.visible && !confirm.visible) keysBefore = null
        if (before && before !== now && before.visible) before.forceActiveFocus()
        else frame.forceActiveFocus()
    }
    onActiveChanged: if (active) Qt.callLater(keysBack)
    // (the command card hands them to the window itself when it closes)
    onActiveFocusItemChanged: if (!activeFocusItem || activeFocusItem === contentItem || !activeFocusItem.visible) Qt.callLater(keysBack)
    Connections {
        target: root.activeFocusItem
        function onVisibleChanged() { Qt.callLater(root.keysBack) }
    }
    Connections {
        target: menu
        function onVisibleChanged() { if (menu.visible) root.keysBefore = root.activeFocusItem; else Qt.callLater(root.keysBack) }
    }
    Connections {
        target: confirm
        function onVisibleChanged() { if (confirm.visible) root.keysBefore = root.activeFocusItem; else Qt.callLater(root.keysBack) }
    }

    Item {
        id: frame
        anchors.fill: parent
        readonly property real gap: root.t.panelGap
        focus: true
        Keys.onPressed: (event) => root.key(event)

        WindowBackdrop { anchors.fill: parent; radius: root.radius }
        TitleBar {
            id: titleBar
            width: parent.width
            title: root.title
            clear: true
            active: root.active
            maximized: root.maximized
            radius: root.radius
            commands: cmdList
            onCloseClicked: root.close()
            onMinimizeClicked: WindowControl.minimize(root)
            onMaximizeClicked: WindowControl.toggleMaximize(root)
            onDragStarted: WindowControl.startMove(root)
        }
        Panel {
            id: content
            kind: "content"
            x: frame.gap
            y: titleBar.height + (root.t.titleClear ? 0 : frame.gap)
            width: frame.width - 2 * frame.gap
            height: frame.height - y - frame.gap

            Item {
                id: pages
                anchors.fill: parent
                anchors.margins: 22
                StartPage { anchors.fill: parent; win: root; visible: root.page === "start" }
                NewGamePage { anchors.fill: parent; win: root; visible: root.page === "new" }
                RoomPage { anchors.fill: parent; win: root; visible: root.page === "room" }
                PlayPage { id: playPage; anchors.fill: parent; win: root; visible: root.page === "play" }
            }
            // Something went wrong (a port in use, the key not made)
            Rectangle {
                visible: Ludo.problem !== ""
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.bottom: parent.bottom
                anchors.bottomMargin: 16
                width: Math.min(parent.width - 60, problemWords.implicitWidth + 40)
                height: problemWords.implicitHeight + 18
                radius: root.c.radius
                color: root.lu.fx.amber.wash
                border.color: root.lu.fx.amber.line
                Words { id: problemWords; anchors.centerIn: parent; width: Math.min(implicitWidth, parent.width - 30); text: root.problemText(Ludo.problem); size: 12.5 }
            }
        }
        RulesSheet { anchors.fill: parent; win: root; visible: root.rulesOpen; onDone: root.rulesOpen = false }
        ConfirmDialog { id: confirm }
        ContextMenu { id: menu }
    }
    property alias menu: menu
}
