pragma Singleton
import QtQuick

// The top bar's row, which a maximized Zirah app shares on the main screen
// (TitleBar.qml): the shell says it in shell.json "barRoom" (shell.cpp,
// setBarRoom), and registerAppTypes (src/common/zirahapp.cpp) sets it here.
// Its two ends from where reading starts and from the other end, in logical
// pixels; the window's buttons, menu button, title and tools go between.
QtObject {
    property bool join: false          // maximized windows share the row (Appearance › Top bar)
    property string screenName: ""     // the main screen, the only one with the bar
    property int barStart: 0
    property int barEnd: 0
    property int barHeight: 34
    property bool barMenus: false      // the app's menus are on the bar: no menu button of the window's own

    // Full screen and back, to maximized if it was (F11 in TitleBar.qml,
    // Window › Enter Full Screen in CommandList.qml): the windows that were
    function toggleFullScreen(w) {
        if (!w) return
        const i = wasMaximized.indexOf(w)
        if (w.visibility === Window.FullScreen) {
            // Out of full screen first, then maximized: asked the other way round (Qt's
            // showMaximized alone) Wayfire puts it back where it was before maximizing
            if (i >= 0) { wasMaximized.splice(i, 1); w.showNormal(); w.showMaximized() } else w.showNormal()
        } else {
            if (w.visibility === Window.Maximized && i < 0) wasMaximized.push(w)
            w.showFullScreen()
        }
    }
    property var wasMaximized: []
}
