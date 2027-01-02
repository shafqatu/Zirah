import QtQuick
import QtQuick.Window
import Zirah.Ui
import Zirah.Shell

// The shell: one desktop per screen (ScreenDesktop.qml, the wallpaper on the
// background layer). The main screen's also carries the top bar, the dock,
// the launcher, the panels and the dialogs (MainParts.qml). Control Panel ›
// Displays chooses the main screen (Shell.mainScreen); screens plugged in or
// out get or lose their desktop.
Item {
    id: shellRoot

    // The theme follows the shell's saved settings and the effects level.
    Binding { target: Theme; property: "name"; value: Shell.themeName }
    Binding { target: Theme; property: "night"; value: Shell.dark }
    Binding { target: Theme; property: "level"; value: Shell.level }
    Binding { target: Theme; property: "accentOverride"; value: Shell.accent }
    Binding { target: Theme; property: "reduceMotion"; value: Shell.reduceMotion }
    Binding { target: Theme; property: "uiFont"; value: Shell.uiFont }
    Binding { target: Theme; property: "monoFont"; value: Shell.monoFont }
    Binding { target: Theme; property: "textScale"; value: Theme.scaleFor(Shell.textSize) }
    Binding { target: Theme; property: "wallpaper"; value: Shell.wallpaper }
    // Control Panel › Desktop & Dock › See-through: 0..100, or -1 for the
    // theme's own; Reduce transparency (Accessibility) keeps them solid
    function seeFor(key) {
        const v = Shell.prefs[key]
        if (Shell.prefs["a11y.solid"] === true) return -1
        return v === undefined || v < 0 ? -1 : Math.min(100, v) / 100
    }
    Binding { target: Theme; property: "barSee"; value: seeFor("look.bar") }
    Binding { target: Theme; property: "dockSee"; value: seeFor("look.dock") }
    Binding { target: Theme; property: "gridSee"; value: seeFor("look.grid") }
    // Appearance › See-through windows (0.9.7): the shell's cards follow it
    // (Glass.qml), the current look's own level (each look keeps its own,
    // "look.window.glass" and so on, common/windowlevel.h); Reduce
    // transparency makes windows solid in every look (0.9.14)
    Binding { target: Theme; property: "winSee"; value: Shell.prefs["a11y.solid"] === true ? 0 : seeFor("look.window." + Theme.t.style) }

    Instantiator {
        model: Qt.application.screens
        delegate: ScreenDesktop {
            required property var modelData
            target: modelData
        }
    }
    // Zirah Remote's covered screen (remotecover.h): on each of this computer's
    // own screens while someone uses it from a paired computer
    Instantiator {
        model: Qt.application.screens
        delegate: Instantiator {
            id: coverHere
            required property var modelData
            active: RemoteCover.covered && RemoteCover.realScreens.indexOf(modelData.name) >= 0
            delegate: RemoteCoverScreen { target: coverHere.modelData }
        }
    }
    // What a once-locker has done so far, under the chip on its window: that can be
    // on any screen, and a layer-shell window stays on its own (OncePanel.qml, once.h)
    Instantiator {
        model: Qt.application.screens
        delegate: Instantiator {
            id: onceHere
            required property var modelData
            // Made the first time it's needed and kept from then on, as in Lazy.qml (not with
            // it: a window in a Loader waits for the Loader's own window, and this has none)
            readonly property bool needed: Once.panel !== "" && Once.panelScreen === modelData.name
            active: false
            onNeededChanged: if (needed) active = true
            delegate: OncePanel { id: oncePanel; target: onceHere.modelData; Component.onCompleted: Shell.prepareWindow(oncePanel) }
        }
    }
    // Arrange, under a window's maximize button and over its screen: on that window's screen
    // (ArrangeScreen.qml), made the first time it's needed there, as above
    Instantiator {
        model: Qt.application.screens
        delegate: Instantiator {
            id: arrangeHere
            required property var modelData
            readonly property bool needed: Shell.openPanel === "windowarrange" && Shell.arrange.output === modelData.name
            active: false
            onNeededChanged: if (needed) active = true
            delegate: ArrangeScreen { id: arrangeScreen; target: arrangeHere.modelData; Component.onCompleted: Shell.prepareWindow(arrangeScreen) }
        }
    }
}
