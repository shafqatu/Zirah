pragma Singleton
import QtQuick

// Full screen and back, to maximized if it was: F11 (TitleBar.qml) and
// Window › Enter Full Screen (CommandList.qml), in every Zirah app that has no
// full screen of its own. The windows that were maximized are remembered.
QtObject {
    function toggle(w) {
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
