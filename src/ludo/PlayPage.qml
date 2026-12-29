import QtQuick
import Zirah.Ui
import Zirah.Ludo
import "icons.js" as I

// Playing (step 4), someone dropping off (5) and the game won (7): the board
// and the bar under it on the left; whose turn, the players, reactions, the
// last moves and the door in a narrow side on the right. The board takes all
// the room the side leaves (the user, 29 Dec 2026: "the sidebar should be
// small and the main board should take more space"); in a window wider than
// that, the two stay together in the middle.
Item {
    id: page
    property var win
    readonly property var lu: win.lu
    readonly property var game: win.game
    readonly property var seats: game.seats || []
    readonly property var stats: game.stats || ({})
    readonly property int turn: game.turn ?? 0
    readonly property var turnSeat: seats[turn] || ({})
    readonly property bool over: win.phase === "over"
    readonly property bool shared: win.role === "guest" || (win.role === "host" && Ludo.door.listening === true) || (win.role === "host" && Ludo.visitors.length > 0)
    readonly property var dropped: Ludo.dropped
    // Reactions on players' rows for a few seconds: colour → reaction
    property var bubbles: ({})

    function showReaction(colour, r) {
        const b = Object.assign({}, bubbles)
        b[colour] = r
        bubbles = b
        bubbleTimer.restart()
    }
    Timer { id: bubbleTimer; interval: 3500; onTriggered: page.bubbles = ({}) }
    Item { id: tick; property double now: Date.now(); Timer { interval: 1000; running: page.visible; repeat: true; onTriggered: tick.now = Date.now() } }

    function minutes() {
        if (!stats.started) return 0
        return Math.max(0, Math.round(((stats.ended || tick.now) - stats.started) / 60000))
    }
    function clockText(ms) {
        const s = Math.max(0, Math.floor((tick.now - ms) / 1000))
        return Math.floor(s / 60) + ":" + String(s % 60).padStart(2, "0")
    }
    function playing(c) { const s = seats[c]; return s && s.kind !== "empty" }

    // ---- whose turn: the words on the turn card ----
    readonly property bool away: turnSeat.kind === "nearby" && turnSeat.connected === false

    // A player's row: the host lets the computer play for them, or gives the
    // seat back; a player takes their own seat back
    function choices(c) {
        const s = seats[c] || {}
        if (over || !s.kind || s.kind === "computer" || s.kind === "empty") return []
        const name = win.seatName(c)
        if (win.role === "guest") return s.handed === true && Ludo.you.indexOf(c) >= 0 ? [{ id: "back:" + c, label: qsTr("Play again myself") }] : []
        if (s.handed === true) return [{ id: "back:" + c, label: qsTr("Let %1 play again").arg(name) }]
        return [{ id: "hand:" + c, label: qsTr("Let the computer play for %1").arg(name),
                  detail: s.kind === "nearby" ? qsTr("%1 can take the seat back from their device").arg(name) : "" }]
    }
    Connections {
        target: page.win.menu
        function onChosen(id) {
            const m = /^(hand|back):([0-3])$/.exec(id)
            if (m) Ludo.handOver(Number(m[2]), m[1] === "hand")
        }
    }
    readonly property var turnWords: {
        const dice = game.dice || 0, name = win.seatName(turn), colour = win.colourName(turn)
        const n = (game.movable || []).length
        if (game.paused) return [qsTr("The game waits for %1").arg(name), qsTr("%1 opens the same page again to take the seat back.").arg(name)]
        // Nothing to do with this dice: it stays a moment, then the next player
        if (win.phase === "pass") return [game.pass === "three" ? qsTr("%1 rolled three 6s").arg(name) : qsTr("%1 rolled %2: no piece can move").arg(name).arg(dice),
                                          qsTr("The turn passes to the next player.")]
        if (game.computer && turnSeat.handed) return [qsTr("%1’s turn: the computer, for %2").arg(colour).arg(name),
                                                     Ludo.you.indexOf(turn) >= 0 ? qsTr("Click Play again to take your seat back.") : qsTr("%1 can take the seat back at any time.").arg(name)]
        if (Ludo.myTurn) {
            const who = win.role !== "guest" && turnSeat.kind === "here" ? qsTr("%1’s turn").arg(name) : qsTr("Your turn")
            if (win.phase === "roll") return [qsTr("%1: roll the dice").arg(who), qsTr("Press Space, or click Roll.")]
            return [qsTr("%1: you rolled %2").arg(who).arg(dice),
                    n > 1 ? qsTr("%n pieces can move. Click one, or use the arrow keys and Enter.", "", n) : qsTr("One piece can move: click it, or press Enter.")]
        }
        if (game.computer && away) return [qsTr("%1’s turn: the computer, for %2").arg(colour).arg(name), dice ? qsTr("It rolled %1 and moves a piece along.").arg(dice) : qsTr("It rolls for %1.").arg(name)]
        if (game.computer && game.slow) return [qsTr("%1’s turn: the computer, for %2").arg(colour).arg(name), qsTr("%1 waited too long, so the computer moves this once.").arg(name)]
        if (turnSeat.kind === "computer") return [qsTr("%1’s turn: the computer").arg(colour), dice ? qsTr("It rolled %1.").arg(dice) : qsTr("It’s thinking.")]
        return [qsTr("%1’s turn").arg(name), win.phase === "roll" ? qsTr("Waiting for %1 to roll.").arg(name) : qsTr("%1 rolled %2 and picks a piece.").arg(name).arg(dice)]
    }

    // The side's width at every window size: room for a player's row and the
    // turn card's words, no more
    readonly property real sideWidth: 300

    Row {
        anchors.horizontalCenter: parent.horizontalCenter
        height: parent.height
        spacing: 22

        // ---- the board: as big as the page lets it be beside the side ----
        Item {
            id: boardSide
            readonly property real edge: Math.floor(Math.min(page.height, page.width - page.sideWidth - 22))
            width: boardSide.edge; height: boardSide.edge   // (qualified: "side" is the side's Column)
            Item {
                anchors.fill: parent
                Board {
                    id: board
                    anchors.fill: parent
                    game: page.game
                    lu: page.lu
                    interactive: Ludo.myTurn && page.win.phase === "move"
                    lit: page.win.lit
                    onPick: (piece) => Ludo.move(piece)
                }
                // The game is over: the board dims, shapes fly, the card says who won
                Rectangle { anchors.fill: parent; visible: page.over; radius: board.corner; color: page.lu.scrim }
                Repeater {
                    model: page.over && page.game.winner >= 0 ? 46 : 0
                    Glyph {
                        required property int index
                        readonly property real r1: (Math.sin(index * 12.9898) * 43758.5453) % 1
                        readonly property real r2: (Math.sin(index * 78.233) * 12543.123) % 1
                        colour: index % 4
                        s: (9 + Math.abs(r1) * 6) * board.f
                        fill: page.lu[index % 4].tok
                        x: (20 + Math.abs(r2) * 560) * board.f
                        y: (index % 3 ? 14 + Math.abs(r1) * 236 : 430 + Math.abs(r1) * 160) * board.f
                        rotation: Math.abs(r2) * 90
                    }
                }
                WonCard {
                    visible: page.over
                    anchors.centerIn: parent
                    width: Math.min(420 * board.f * 1.1, parent.width - 40)
                    win: page.win
                }
                DropBanner {
                    visible: !page.over && page.dropped.length > 0
                    x: 50; width: parent.width - 100
                    y: parent.height * 0.32
                    win: page.win
                    colour: page.dropped.length ? page.dropped[0] : -1
                }
            }
        }

        // ---- the side, and at its foot the game's own links ----
        Item {
            width: page.sideWidth
            height: parent.height
            Flickable {
                width: parent.width
                height: parent.height - foot.height - 12
                contentHeight: side.implicitHeight
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                Column {
                    id: side
                    width: parent.width
                    spacing: 9

                    // Whose turn: the dice, the words, and under them the button
                    Rectangle {
                        visible: !page.over
                        width: parent.width
                        height: visible ? Math.max(84, turnText.implicitHeight + 26) : 0
                        readonly property string hue: page.away || page.game.paused ? "amber" : "red"
                        radius: Theme.c.radius + 4
                        color: page.lu.fx[hue].hero
                        border.color: page.lu.fx[hue].line
                        Dice {
                            id: dice
                            x: 14
                            anchors.verticalCenter: parent.verticalCenter
                            size: 56
                            lu: page.lu
                            value: page.game.dice || 0
                        }
                        Column {
                            id: turnText
                            x: dice.x + dice.width + 12
                            width: parent.width - x - 14
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 3
                            Words { width: parent.width; text: page.turnWords[0]; size: 15; weight: Font.Bold }
                            Words { width: parent.width; text: page.turnWords[1]; size: 12; muted: true }
                            Item { width: 1; height: 5; visible: turnButtons.visible }
                            Row {
                                id: turnButtons
                                visible: rollButton.visible || playAgain.visible || goOn.visible
                                spacing: 8
                                PushButton {
                                    id: rollButton
                                    visible: Ludo.myTurn && page.win.phase === "roll"
                                    text: qsTr("Roll")
                                    primary: true
                                    icon: I.P.dice
                                    onClicked: Ludo.roll()
                                }
                                PushButton {
                                    id: playAgain
                                    visible: !page.over && page.turnSeat.handed === true && Ludo.you.indexOf(page.turn) >= 0
                                    text: qsTr("Play again", "Ludo: take your seat back from the computer")
                                    primary: true
                                    onClicked: Ludo.handOver(page.turn, false)
                                }
                                PushButton {
                                    id: goOn
                                    visible: page.game.paused === true && page.win.role !== "guest"
                                    text: qsTr("Keep going")
                                    primary: true
                                    onClicked: Ludo.keepGoing(page.turn)
                                }
                            }
                        }
                    }
                    Column {
                        visible: page.over
                        width: parent.width
                        spacing: 2
                        Words { text: qsTr("Game over"); size: 17; weight: Font.Bold }
                        Words { width: parent.width; text: qsTr("Scores stay on this computer only, if you keep them."); size: 12.5; muted: true }
                    }

                    Section {
                        width: parent.width
                        text: qsTr("Players")
                        note: page.shared && !page.over ? qsTr("the host rolls every dice") : ""
                    }
                    Repeater {
                        model: page.over ? (page.game.ranking || []) : [0, 1, 2, 3].filter(c => page.playing(c))
                        delegate: PlayerRow {
                            required property var modelData
                            width: side.width
                            win: page.win
                            colour: modelData
                            seat: page.seats[modelData] || ({})
                            places: (page.game.place || [])[modelData] || []
                            count: page.game.pieces || 4
                            now: !page.over && modelData === page.turn
                            note: page.bubbles[modelData] !== undefined ? "“" + page.win.reactionText(page.bubbles[modelData]) + "”"
                                : seat.kind === "nearby" && seat.connected === false && seat.away ? qsTr("away %1 · the computer plays for now").arg(page.clockText(seat.away))
                                : seat.handed === true ? qsTr("the computer plays for now") : ""
                            choosable: page.choices(modelData).length > 0
                            onPicked: (x, y) => {
                                const p = mapToItem(page.win.menu, x, y)
                                page.win.menu.openAt(p.x, p.y, page.choices(modelData))
                            }
                        }
                    }

                    // Reactions only (no typed chat)
                    Section { visible: page.shared && !page.over && Ludo.you.length > 0; width: parent.width; text: qsTr("Say something") }
                    Flow {
                        visible: page.shared && !page.over && Ludo.you.length > 0
                        width: parent.width
                        spacing: 6
                        Repeater {
                            model: [{ r: "nice", icon: I.P.smile }, { r: "luck", icon: I.P.star }, { r: "oops", icon: I.P.refresh }, { r: "played", icon: I.P.trophy }]
                            delegate: Rectangle {
                                id: react
                                required property var modelData
                                width: reactRow.implicitWidth + 22
                                height: 28
                                radius: Theme.c.square ? 0 : Theme.c.chipRadius
                                color: reactArea.containsMouse ? Theme.c.hover : Theme.c.card
                                border.color: Theme.c.cardBorder
                                activeFocusOnTab: true
                                Accessible.role: Accessible.Button
                                Accessible.name: page.win.reactionText(modelData.r)
                                Accessible.onPressAction: Ludo.say(modelData.r)
                                Keys.onReturnPressed: Ludo.say(modelData.r)
                                Row {
                                    id: reactRow
                                    anchors.centerIn: parent
                                    spacing: 5
                                    PathIcon { size: 13; path: react.modelData.icon; color: Theme.c.muted; anchors.verticalCenter: parent.verticalCenter }
                                    Words { text: page.win.reactionText(react.modelData.r); size: 12; weight: Font.DemiBold; wrapMode: Text.NoWrap; anchors.verticalCenter: parent.verticalCenter }
                                }
                                MouseArea { id: reactArea; anchors.fill: parent; hoverEnabled: true; cursorShape: Qt.PointingHandCursor; onClicked: Ludo.say(react.modelData.r) }
                            }
                        }
                    }

                    // When someone drops off, what happens next
                    FactCard {
                        visible: !page.over && page.seats.some(s => s.kind === "nearby" && s.connected === false)
                        width: parent.width
                        lu: page.lu
                        icon: I.P.refresh
                        title: qsTr("Coming back")
                        text: qsTr("Same browser or the same Zirah computer gets the seat back, pieces and all, for as long as this game lasts.")
                    }
                    FactCard {
                        visible: !page.over && page.seats.some(s => s.kind === "nearby" && s.connected === false)
                        width: parent.width
                        lu: page.lu
                        icon: I.P.clock
                        hue: "stone"
                        title: qsTr("Too slow?")
                        text: (page.game.rules || {}).wait > 0 ? qsTr("After %1 s the computer moves for anyone who waits too long.").arg((page.game.rules || {}).wait)
                                                             : qsTr("No timer unless the host sets one in Rules: then the computer moves for anyone who waits too long.")
                    }

                    // Where the game is played, and the door (above the last moves: the door matters more)
                    FactCard {
                        visible: !page.over && win.role === "host"
                        width: parent.width
                        lu: page.lu
                        icon: I.P.wifi
                        hue: Ludo.door.listening ? "green" : "stone"
                        below: true   // the side is narrow: the link under the words
                        title: qsTr("Hosting on %1").arg(Ludo.door.network || qsTr("this network"))
                        text: Ludo.door.listening
                              ? qsTr("%n joined", "", Ludo.door.joined || 0) + " · " + qsTr("Port %1 open on %2").arg(Ludo.door.port || 8150).arg(Ludo.door.network) + " · " + qsTr("nothing to the internet")
                              : qsTr("%n joined", "", Ludo.door.joined || 0) + " · " + qsTr("the door is shut: nobody new can join")
                        LinkText { visible: Ludo.door.letting === true; text: qsTr("Stop letting people in"); onClicked: Ludo.stopLetting() }
                    }
                    FactCard {
                        visible: !page.over && win.role === "guest"
                        width: parent.width
                        lu: page.lu
                        icon: I.P.lock
                        hue: "green"
                        title: qsTr("Playing on %1’s computer").arg(Ludo.join.host || "")
                        text: qsTr("the link is encrypted · only moves and reactions go over it")
                    }
                    Section { visible: !page.over && (page.game.log || []).length > 0; width: parent.width; text: qsTr("Last moves") }
                    Repeater {
                        model: page.over ? [] : (page.game.log || []).filter(l => page.win.logText(l) !== "").slice(-4).reverse()
                        delegate: Row {
                            required property var modelData
                            width: side.width
                            spacing: 7
                            Token { colour: modelData.c ?? 0; lu: page.lu; r: 7; anchors.verticalCenter: parent.verticalCenter; visible: modelData.c >= 0 }
                            Words { width: parent.width - 30 - agoText.width - 14; text: page.win.logText(modelData); size: 12; anchors.verticalCenter: parent.verticalCenter }
                            Words { id: agoText; text: page.win.ago(modelData.t); size: 11; muted: true; wrapMode: Text.NoWrap; anchors.verticalCenter: parent.verticalCenter }
                        }
                    }

                    // The scoreboard, kept on this computer only
                    Section {
                        visible: page.over && Ludo.scores.length > 0
                        width: parent.width
                        text: qsTr("This computer’s scoreboard")
                        link: qsTr("Forget it")
                        onLinkClicked: page.win.run("scores")
                    }
                    Repeater {
                        model: page.over ? Ludo.scores.slice(0, 6) : []
                        delegate: Row {
                            id: score
                            required property var modelData
                            required property int index
                            readonly property int most: Math.max(1, ...Ludo.scores.map(s => s.wins))
                            width: side.width
                            spacing: 8
                            Words { width: 120; text: score.modelData.computer ? qsTr("The computer") : score.modelData.name; size: 12.5; weight: Font.DemiBold; wrapMode: Text.NoWrap; anchors.verticalCenter: parent.verticalCenter }
                            Rectangle {
                                width: parent.width - 120 - 26 - 16
                                height: 8
                                radius: 4
                                anchors.verticalCenter: parent.verticalCenter
                                color: Theme.c.segBg
                                Rectangle {
                                    width: parent.width * score.modelData.wins / score.most
                                    height: parent.height
                                    radius: 4
                                    color: page.lu.fx[["green", "red", "amber", "blue", "violet", "stone"][score.index % 6]].mid
                                }
                            }
                            Words { width: 26; horizontalAlignment: Text.AlignRight; text: score.modelData.wins; size: 12; weight: Font.Bold; anchors.verticalCenter: parent.verticalCenter }
                        }
                    }

                }
            }
            // At the side's foot: the turn, how long, the kind of game; the
            // sound, the rules and the way out (under the board until 0.9.12)
            Column {
                id: foot
                anchors.bottom: parent.bottom
                width: parent.width
                spacing: 6
                Row {
                    width: parent.width
                    height: 26
                    spacing: 10
                    Tag {
                        id: turnTag
                        anchors.verticalCenter: parent.verticalCenter
                        lu: page.lu
                        text: page.over ? qsTr("Game over") : qsTr("Turn %1").arg((page.stats.turns || 0) + 1)
                    }
                    Words {
                        anchors.verticalCenter: parent.verticalCenter
                        width: parent.width - turnTag.width - 10
                        wrapMode: Text.NoWrap
                        elide: Text.ElideRight
                        size: 12; muted: true
                        text: qsTr("%n min", "minutes played", page.minutes()) + " · " + page.win.kindName((page.game.rules || {}).kind)
                    }
                }
                Row {
                    width: parent.width
                    height: 30
                    spacing: 10
                    PathIcon { id: soundIcon; anchors.verticalCenter: parent.verticalCenter; size: 15; path: Ludo.sound ? I.P.sound : I.P.mute; color: Theme.c.muted }
                    LinkText { id: soundLink; anchors.verticalCenter: parent.verticalCenter; text: Ludo.sound ? qsTr("Sound on") : qsTr("Sound off"); onClicked: Ludo.sound = !Ludo.sound }
                    LinkText { id: rulesLink; anchors.verticalCenter: parent.verticalCenter; text: qsTr("Rules"); onClicked: page.win.rulesOpen = true }
                    // (the button keeps to the side's right edge)
                    Item {
                        width: Math.max(0, parent.width - soundIcon.width - soundLink.width - rulesLink.width - (endButton.visible ? endButton.width + 40 : 30))
                        height: 1
                    }
                    PushButton {
                        id: endButton
                        anchors.verticalCenter: parent.verticalCenter
                        visible: !page.over
                        text: page.win.role === "guest" ? qsTr("Leave") : qsTr("End game")
                        onClicked: page.win.endAsk()
                    }
                }
            }
        }
    }
}
