import QtQuick

// Zirah's helper: the professor, in ink and watercolour (pen and ink only in
// Mono). He plays a move twice, then keeps still; a click plays it again. With
// Reduce motion he doesn't move at all. His pictures are branding/professor,
// animated WebP of 360 pixels, read from the disk one picture at a time.
//
//   Professor { width: 176; height: 176; move: "sad" }
//
// Moves: calm, hello, happy, sad, waiting, sleepy, books, surprised, thinking,
// idea, talking, watch, draws, reads.
Item {
    id: prof
    property string move: "calm"
    // Keeps going while something is under way (the hourglass, thinking), for
    // at most a minute: every picture costs a repaint
    property bool loop: false
    property bool playing: true
    // A picture of the move (0 to 35) he goes to and stays on, after playing it
    // once: his pocket watch, wound back with the versions of a file (Files)
    property int stayAt: -1
    // Off while nobody sees him: his picture isn't even read then
    property bool active: visible
    property bool clickable: true
    // What he is doing, for screen readers
    property string description: ""
    readonly property string style: Theme.t.style === "mono" ? "pen" : "ink"
    readonly property string dir: "file:///usr/share/zirah/professor/"
    implicitWidth: 176; implicitHeight: 176

    Accessible.role: Accessible.Graphic
    Accessible.name: description !== "" ? description : qsTr("The professor")

    function play() {
        film.rounds = 0
        walk.stop()
        if (Theme.reduceMotion || film.status !== AnimatedImage.Ready) { film.settle(); return }
        film.playing = false
        film.currentFrame = 0
        film.playing = prof.playing
    }
    onPlayingChanged: if (playing) play(); else film.playing = false
    onLoopChanged: if (loop && playing) play()
    onStayAtChanged: if (stayAt >= 0 && !film.playing) film.settle()

    AnimatedImage {
        id: film
        anchors.fill: parent
        source: prof.active ? prof.dir + prof.move + "-" + prof.style + ".webp" : ""
        fillMode: Image.PreserveAspectFit
        smooth: true; mipmap: true
        // Only a cached picture can be put on a frame further on (settle, below)
        cache: Theme.reduceMotion || prof.stayAt >= 0
        playing: false
        property int rounds: 0
        property int last: 0
        // Reduce motion: the middle of the move, where it says the most
        function settle() {
            playing = false
            if (status !== AnimatedImage.Ready) return
            if (prof.stayAt < 0) currentFrame = Theme.reduceMotion ? 14 : 0
            else if (Theme.reduceMotion) currentFrame = prof.stayAt
            else walk.start()
        }
        // Not at once: Qt puts a picture that isn't playing back on its first
        // frame right after it says it's ready
        onStatusChanged: if (status === AnimatedImage.Ready) Qt.callLater(prof.play)
        onCurrentFrameChanged: {
            if (playing && currentFrame < last) {
                ++rounds
                if (rounds >= (prof.stayAt >= 0 ? 1 : prof.loop ? 20 : 2)) settle()
            }
            last = currentFrame
        }
    }
    // To the picture he stays on, two at a time
    Timer {
        id: walk
        interval: 70; repeat: true
        onTriggered: {
            const left = prof.stayAt - film.currentFrame
            if (prof.stayAt < 0 || left === 0 || film.status !== AnimatedImage.Ready) { stop(); return }
            film.currentFrame += Math.sign(left) * Math.min(2, Math.abs(left))
        }
    }
    Connections { target: Theme; function onReduceMotionChanged() { prof.play() } }

    MouseArea {
        anchors.fill: parent
        enabled: prof.clickable
        cursorShape: prof.clickable ? Qt.PointingHandCursor : Qt.ArrowCursor
        onClicked: prof.play()
    }
}
