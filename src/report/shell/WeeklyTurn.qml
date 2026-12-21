import QtQuick
import Zirah.Ui
import Zirah.Shell

// When Monday's card comes: the first time somebody is there after the week
// ended and was counted. Not over a warning, the clock's or his own card, a
// tour, a film or a shared screen (Do Not Disturb), and not at night. It goes
// by itself after two minutes.
Item {
    id: turn
    property bool held: false
    property string week: ""                 // the one whose card is up
    visible: false
    function look() {
        if (week !== "" || held || !Weekly.cardDue || new Date(Weekly.clock()).getHours() < 5 || Weekly.locked()) return
        week = Weekly.waiting
        Weekly.markShown(week)
        secondsLeft = 120
    }
    function go() { week = "" }
    property int secondsLeft: 0
    property bool hovered: false             // somebody is reading it
    // A little after sign-in: what isn't counted yet is, then the card
    Timer { running: true; interval: 25000; onTriggered: Weekly.when === "never" ? turn.look() : Weekly.count() }
    Timer {
        running: true; repeat: true
        interval: turn.week !== "" || (Weekly.cardDue && !turn.held) ? 5000 : 60000
        onTriggered: {
            if (turn.week === "") { turn.look(); return }
            if (Weekly.waiting !== turn.week) { turn.go(); return }
            // (out of sight while something else has his place)
            if (!turn.held && !turn.hovered && !Weekly.locked()) turn.secondsLeft -= 5
            if (turn.secondsLeft <= 0) turn.go()
        }
    }
    Connections {
        target: Weekly
        function onCounted() { turn.look() }
        function onChanged() { if (turn.week !== "" && Weekly.waiting !== turn.week) turn.go() }
    }
}
