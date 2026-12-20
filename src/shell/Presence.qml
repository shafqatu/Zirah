import QtQuick
import Ferrix.Shell

// Keeps one of the shell's windows (a panel, the launcher, the clipboard…) on
// the screen only while it shows something.
//
// They used to stay mapped from login on, fully transparent while closed:
// every one held its pictures in the shell and in the compositor (33
// windows, ~28 MB of pixels per copy at 1440×900), and without a GPU every
// frame of the top bar was blended through the panels hanging over it
// (measured 9 Dec 2026: ~70 ms of the compositor's time per frame in a VM).
// A closed window also kept drawing whatever changed in it, unseen.
//
// Now a window comes off the screen a moment after it closes (after its fade)
// and goes back when it opens. Before going back it is laid out while still
// hidden (Shell.polishNow: Qt lays items out only as it draws), so it opens
// at its real size; beforeShow() is the window's moment to take that size.
// Every frame is drawn whole in software rendering (common/fullframes.h) and
// Repainter repaints just after the window appears, so a first frame drawn
// during Wayfire's 0x0 configure is painted over.
//
// On a graphics card every window draws in a thread of its own, with its own
// part of the card's driver and its own copies of its pictures. Off the
// screen it kept them for good: six panels opened once and closed left the
// shell 233 MB bigger (measured 20 Dec 2026 with OpenGL in a VM). So a window
// closed for a minute lets go of them (Shell.letGo), and has them made again
// when it opens; one opened again within the minute still has them.
//
//   Presence { id: presence; window: win; shown: win.open; onBeforeShow: win.fit() }
//   Component.onCompleted: { Layer.setup(win, …); presence.ready = true }
Item {
    id: p
    property var window: null
    property bool shown: false
    // Set once the window's layer (Layer.setup) is in place
    property bool ready: false
    // How long it stays on the screen after closing: its fade
    property int linger: 250
    // How long after that it keeps what it draws with
    property int keep: 60000
    signal beforeShow()
    // Its size as it went on the screen. Wayfire first gives it 0x0; words that take more
    // room just then set only its height again, and the professor's card stayed one pixel
    // wide (seen 20 Dec 2026, at sign-in).
    property int wide: 0
    property int high: 0

    function update() {
        if (!ready || !window) return
        if (shown) {
            hide.stop()
            rest.stop()
            if (!window.visible) {
                Shell.polishNow(window)
                p.beforeShow()
                wide = window.width; high = window.height
                window.visible = true
                whole.restart()
            }
        } else if (window.visible) {
            hide.restart()
        }
    }
    onShownChanged: update()
    onReadyChanged: update()
    Timer {
        id: hide
        interval: p.linger
        onTriggered: if (!p.shown && p.window) { p.window.visible = false; rest.restart() }
    }
    Timer { id: whole; interval: 400; onTriggered: if (p.window) Shell.unsquash(p.window, p.wide, p.high) }
    Timer {
        id: rest
        interval: p.keep
        onTriggered: if (!p.shown && p.window && !p.window.visible) Shell.letGo(p.window)
    }
}
