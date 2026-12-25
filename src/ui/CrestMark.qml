import QtQuick
import QtQuick.Window

// F, Zirah's crest: the round shield with the helmet standing in front of it
// (0.9.7, the user's "E with F"), for the sign-in and logging out. Its blue
// field shines like labradorite: every few seconds a slow flash of teal and
// green crosses it (the user, 22 Dec 2026: while starting, signing in and
// logging out; never on the top bar). The flash is drawn between the rim, ring
// and blue field (zirah-crest-under.svg) and all that stands in front of them
// (zirah-crest-over.svg), so the rays and the helmet stay steel and gold.
// With reduceMotion nothing moves: the field just looks a little green.
// branding/shine.py draws the same flash for the start-up screen.
Item {
    id: crest
    property int size: 120
    property bool shine: true
    property bool reduceMotion: Theme.reduceMotion
    // Where the flash is along the field's diagonal, bottom left to top right:
    // below 0 it hasn't come yet, above 1 it has gone
    property real phase: -0.3
    width: size; height: size

    readonly property real scale2: Math.max(2, Screen.devicePixelRatio)

    Image {
        anchors.fill: parent
        source: "file:///usr/share/zirah/zirah-crest-under.svg"
        sourceSize: Qt.size(crest.size * crest.scale2, crest.size * crest.scale2)
        smooth: true
    }
    Canvas {
        id: sheen
        anchors.fill: parent
        visible: crest.shine
        onPaint: {
            const ctx = getContext("2d")
            ctx.reset()
            ctx.clearRect(0, 0, width, height)
            ctx.scale(width / 100, height / 100)
            const p = crest.reduceMotion ? 0.62 : crest.phase
            if (p < -0.27 || p > 1.27) return
            // the flash: a band across the field's diagonal (18, 82) to (82, 18)
            const x = (t) => 18 + 64 * t, y = (t) => 82 - 64 * t
            const g = ctx.createLinearGradient(x(p - 0.26), y(p - 0.26), x(p + 0.26), y(p + 0.26))
            g.addColorStop(0, Qt.rgba(45 / 255, 212 / 255, 191 / 255, 0))
            g.addColorStop(0.27, Qt.rgba(34 / 255, 211 / 255, 238 / 255, 0.55))
            g.addColorStop(0.5, Qt.rgba(52 / 255, 211 / 255, 153 / 255, 0.85))
            g.addColorStop(0.73, Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0.45))
            g.addColorStop(1, Qt.rgba(74 / 255, 222 / 255, 128 / 255, 0))
            ctx.globalAlpha = crest.reduceMotion ? 0.5 : 1
            ctx.beginPath()
            ctx.arc(50, 50, 37.5, 0, 2 * Math.PI)     // the blue field (branding/mark.py's FIELD_R)
            ctx.fillStyle = g
            ctx.fill()
        }
    }
    Image {
        anchors.fill: parent
        source: "file:///usr/share/zirah/zirah-crest-over.svg"
        sourceSize: Qt.size(crest.size * crest.scale2, crest.size * crest.scale2)
        smooth: true
    }

    // A flash 1.2 s after it shows, then one every 7.6 s, 1.6 s to cross; after
    // the third it rests. Each flash is an animation of its own, started by a
    // timer: Qt draws a frame at every refresh for as long as any animation
    // runs, its pauses too, so one that never ended kept the sign-in screen
    // drawing 30–42 frames a second for as long as it was up (25 Dec 2026;
    // docs/design.md, "Less power and less memory"). flash() starts the three
    // again (the sign-in screen does when it wakes from dark).
    property int flashes: 3
    property int flashed: 0
    readonly property bool moving: shine && !reduceMotion && visible
    function flash() {
        flashed = 0
        sweep.stop()
        phase = -0.3
        if (moving) wait.restart()
    }
    onMovingChanged: {
        if (moving) { if (flashed < flashes && !sweep.running) wait.restart() }
        else { wait.stop(); sweep.stop(); phase = -0.3 }
    }
    Component.onCompleted: if (moving) wait.start()
    Timer {
        id: wait
        interval: crest.flashed === 0 ? 1200 : 6000
        onTriggered: sweep.restart()
    }
    NumberAnimation {
        id: sweep
        target: crest; property: "phase"
        from: -0.3; to: 1.3; duration: 1600; easing.type: Easing.InOutSine
        onFinished: {
            crest.flashed++
            if (crest.flashed < crest.flashes && crest.moving) wait.restart()
        }
    }
    onPhaseChanged: sheen.requestPaint()
    onReduceMotionChanged: sheen.requestPaint()
    onSizeChanged: sheen.requestPaint()
}
