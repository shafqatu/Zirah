import QtQuick
import Zirah.Ui

// A countdown, not drawn: length (seconds), left (seconds), running, text
// ("m:ss" in the person's digits); start(), pause(), toggle(), reset();
// done() when it reaches 0. It keeps time by the clock, not by ticks.
QtObject {
    id: cd
    property int length: 25 * 60
    property int left: length
    property bool running: false
    readonly property string text: Say.digits(Math.floor(Math.max(0, left) / 60) + ":" + String(Math.max(0, left) % 60).padStart(2, "0"))
    signal done()

    property real _end: 0
    function start() {
        if (left <= 0) left = length
        _end = Date.now() + left * 1000
        running = true
    }
    function pause() {
        if (!running) return
        _tick()
        running = false
    }
    function toggle() { running ? pause() : start() }
    function reset() {
        running = false
        left = length
    }
    function _tick() {
        const l = Math.max(0, Math.ceil((_end - Date.now()) / 1000))
        if (l !== left) left = l
        if (l === 0 && running) {
            running = false
            done()
        }
    }
    // A new length starts it again, but not while the widget is being made
    // (its own "left" is kept then)
    property bool _made: false
    Component.onCompleted: _made = true
    onLengthChanged: if (_made && !running) left = length

    property Timer _timer: Timer {
        interval: 250
        repeat: true
        running: cd.running
        onTriggered: cd._tick()
    }
}
